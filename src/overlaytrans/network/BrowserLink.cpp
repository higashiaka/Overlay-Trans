#include "BrowserLink.h"
#include <windows.h>
#include <wincrypt.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <functional>

namespace overlaytrans::network {
namespace {
constexpr wchar_t registry[] = L"Software\\Google\\Chrome\\NativeMessagingHosts\\com.overlaytrans.connection";
constexpr auto prefix = "chrome-extension://";
constexpr DWORD size = 4096;
bool valid(std::string_view origin) {
    return origin.starts_with(prefix) && origin.size() == std::string_view(prefix).size() + 32 &&
        origin.find_first_not_of("abcdefghijklmnop", std::string_view(prefix).size()) == origin.npos;
}
std::wstring executable() {
    std::wstring path(32768, 0);
    auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    path.resize(n);
    return path;
}
std::wstring name() {
    // Scope discovery to this install and logon session. The hash is only a namespace.
    return L"Local\\OverlayTrans.live." + std::to_wstring(std::hash<std::wstring>{}(executable()));
}
struct View {
    void* data;
    ~View() { if (data) UnmapViewOfFile(data); }
};
bool transfer(DWORD stream, void* data, DWORD count) {
    auto p = static_cast<char*>(data);
    while (count) {
        DWORD done = 0;
        auto file = GetStdHandle(stream);
        if (!(stream == STD_INPUT_HANDLE ? ReadFile(file, p, count, &done, nullptr)
                                       : WriteFile(file, p, count, &done, nullptr)) || !done) return false;
        count -= done;
        p += done;
    }
    return true;
}
}

BrowserLink::BrowserLink(int port, const std::string& token) {
    std::string body = "{\"port\":" + std::to_string(port) + ",\"token\":\"" + token + "\"}";
    DATA_BLOB raw{static_cast<DWORD>(body.size()), reinterpret_cast<BYTE*>(body.data())}, sealed{};
    if (!CryptProtectData(&raw, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &sealed)) return;
    std::unique_ptr<void, decltype(&LocalFree)> cleanup(sealed.pbData, LocalFree);
    if (sealed.cbData > size - sizeof(DWORD)) return;
    auto handle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name().c_str());
    if (!handle) return;
    const bool exists = GetLastError() == ERROR_ALREADY_EXISTS;
    mapping.reset(handle, CloseHandle);
    // A second server must never silently take over the first one's connection.
    if (exists) { mapping.reset(); return; }
    View view{MapViewOfFile(handle, FILE_MAP_WRITE, 0, 0, size)};
    if (!view.data) { mapping.reset(); return; }
    auto p = static_cast<DWORD*>(view.data);
    memcpy(p + 1, sealed.pbData, sealed.cbData);
    *p = sealed.cbData;
}

bool BrowserLink::registerHost(std::string_view origin, bool enable) {
    if (!valid(origin)) return false;
    if (!enable) {
        const auto status = RegDeleteKeyW(HKEY_CURRENT_USER, registry);
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }
    std::array<wchar_t, 32768> folder{};
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", folder.data(), static_cast<DWORD>(folder.size()));
    if (!length || length >= folder.size()) return false;
    const auto dir = std::filesystem::path(folder.data()) / "OverlayTrans";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;
    const auto path = dir / "connection.json";
    const auto app = std::filesystem::path(executable()).generic_u8string();
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << R"({"name":"com.overlaytrans.connection","description":"Overlay-Trans local connection","type":"stdio","path":")"
         << reinterpret_cast<const char*>(app.c_str()) << R"(","allowed_origins":[")" << origin << R"(/"]})";
    file.close();
    if (!file) return false;
    return RegSetKeyValueW(HKEY_CURRENT_USER, registry, nullptr, REG_SZ, path.c_str(),
        static_cast<DWORD>((path.native().size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

int BrowserLink::respond(std::wstring_view origin) {
    if (!origin.ends_with('/')) return 1;
    origin.remove_suffix(1);
    if (!valid(std::string(origin.begin(), origin.end()))) return 1;
    DWORD length = 0;
    if (!transfer(STD_INPUT_HANDLE, &length, sizeof(length)) || length == 0 || length > 128) return 1;
    std::string request(length, '\0');
    if (!transfer(STD_INPUT_HANDLE, request.data(), length) ||
        (request != R"({"type":"connect"})" && request != "\"connect\"")) return 1;
    std::string body = "{}";
    std::shared_ptr<void> handle(OpenFileMappingW(FILE_MAP_READ, FALSE, name().c_str()), CloseHandle);
    if (handle) {
        View view{MapViewOfFile(handle.get(), FILE_MAP_READ, 0, 0, size)};
        auto p = static_cast<DWORD*>(view.data);
        if (p && *p > 0 && *p <= size - sizeof(DWORD)) {
            DATA_BLOB sealed{*p, reinterpret_cast<BYTE*>(p + 1)}, raw{};
            if (CryptUnprotectData(&sealed, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &raw)) {
                body.assign(reinterpret_cast<char*>(raw.pbData), raw.cbData);
                LocalFree(raw.pbData);
            }
        }
    }
    length = static_cast<DWORD>(body.size());
    return transfer(STD_OUTPUT_HANDLE, &length, sizeof(length)) &&
        transfer(STD_OUTPUT_HANDLE, body.data(), length) ? 0 : 1;
}
}
