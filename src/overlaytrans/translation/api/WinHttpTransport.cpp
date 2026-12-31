#include "WinHttpTransport.h"
#include "overlaytrans/translation/Failure.h"

#include <windows.h>
#include <winhttp.h>

#include <array>
#include <thread>
#include <chrono>
#include <mutex>
#include <memory>
#include <stdexcept>

namespace overlaytrans::translation {
namespace {
struct CloseHandle {
    void operator()(HINTERNET handle) const { WinHttpCloseHandle(handle); }
};
using HttpHandle = std::unique_ptr<void, CloseHandle>;

[[noreturn]] void fail(const char* operation) {
    const auto code = GetLastError();
    throw ProviderError(code == ERROR_WINHTTP_TIMEOUT ? "timeout" : "network",
        std::string(operation) + " (WinHTTP " + std::to_string(code) + ")");
}

std::string statusReason(DWORD status) {
    switch (status) {
        case 401: return "auth";
        case 403: return "permission";
        case 404: return "model";
        case 429: return "rate_limit";
        case 456: return "usage_limit";
    }
    return status >= 500 ? "unavailable" : "request";
}

// Only the loopback ChatGPT bridge may name its own reason.
std::string failureReason(HINTERNET request, DWORD status, bool secure) {
    std::array<wchar_t, 32> value{};
    DWORD size = sizeof(value);
    if (secure || !WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, L"X-OT-Failure",
            value.data(), &size, WINHTTP_NO_HEADER_INDEX)) return statusReason(status);
    std::string reason;
    for (const auto c : std::wstring_view(value.data()))
        reason += c < 128 ? static_cast<char>(c) : '?';
    return reason;
}
}

JsonPost makeWinHttpTransport(std::uint16_t port, bool secure, int timeout) {
    return [post = makeStreamTransport(port, secure, timeout)](auto host, auto path, const auto& auth, const auto& body) {
        return post(host, path, auth, body, {});
    };
}

StreamPost makeStreamTransport(std::uint16_t port, bool secure, int timeout) {
    std::shared_ptr<void> session(WinHttpOpen(L"Overlay-Trans/0.2", secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), CloseHandle{});
    if (!session) fail("Cannot open HTTPS session");
    if (!WinHttpSetTimeouts(session.get(), 1500, 2000, 2000, timeout))
        fail("Cannot configure HTTPS timeouts");

    struct Pool {
        std::mutex lock;
        std::wstring host;
        std::shared_ptr<void> connection;
        std::chrono::steady_clock::time_point blockedUntil{};
        std::string reason;
    };
    return [session, port, secure, pool = std::make_shared<Pool>()](const wchar_t* host, const wchar_t* path,
                     const std::string& authorization, const std::string& body, const LineHandler& line) {
        if (!secure && std::wstring_view(host) != L"127.0.0.1")
            throw std::runtime_error("Plain HTTP requires a loopback endpoint");
        std::unique_lock guard(pool->lock);
        if (std::chrono::steady_clock::now() < pool->blockedUntil)
            throw ProviderError(pool->reason, "Translation provider is cooling down", true);
        if (!pool->connection || pool->host != host) {
            pool->connection.reset(WinHttpConnect(session.get(), host, port, 0), CloseHandle{});
            if (!pool->connection) fail("Cannot connect to translation API");
            pool->host = host;
        }
        const auto connection = pool->connection;
        guard.unlock();
        for (int attempt = 0; ; ++attempt) {
            const HttpHandle request(WinHttpOpenRequest(connection.get(), L"POST", path, nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
            if (!request) fail("Cannot create translation API request");
            DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
            if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)))
                fail("Cannot configure translation API redirects");

            std::wstring headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
            if (!authorization.empty())
                headers += L"Authorization: " + std::wstring(authorization.begin(), authorization.end()) + L"\r\n";
            const auto size = static_cast<DWORD>(body.size());
            if (!WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
                    const_cast<char*>(body.data()), size, size, 0) ||
                !WinHttpReceiveResponse(request.get(), nullptr)) fail("Translation API request failed");

            DWORD status = 0;
            DWORD statusSize = sizeof(status);
            if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX))
                fail("Cannot read translation API status");
            if (status == 503 && attempt == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                continue;
            }
            if (status != 200) {
                const auto reason = failureReason(request.get(), status, secure);
                if (status == 429 || status == 456 || status == 503) {
                    DWORD delay = 0;
                    DWORD length = sizeof(delay);
                    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &delay, &length, WINHTTP_NO_HEADER_INDEX) || !delay)
                        delay = status == 456 ? 300 : 5;
                    std::lock_guard cooldown(pool->lock);
                    pool->reason = reason;
                    pool->blockedUntil = std::chrono::steady_clock::now() + std::chrono::seconds(delay);
                }
                std::string hint;
                switch (status) {
                    case 401: case 403: hint = " Check the API key and account permissions."; break;
                    case 429: case 456: hint = " Check rate limits and quota."; break;
                }
                throw ProviderError(reason, "Translation API returned HTTP " + std::to_string(status) + "." + hint);
            }

            constexpr std::size_t limit = 131072;
            std::array<char, 4096> buffer{};
            std::string result;
            std::size_t total = 0;
            for (;;) {
                DWORD count = 0;
                if (!WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count))
                    fail("Cannot read translation API response");
                if (count == 0) return result;
                if ((total += count) > limit) throw std::runtime_error("Translation API response exceeds size limit");
                result.append(buffer.data(), count);
                while (line) {
                    const auto end = result.find('\n');
                    if (end == result.npos) break;
                    line(result.substr(0, end));
                    result.erase(0, end + 1);
                }
            }
        }
    };
}
}
