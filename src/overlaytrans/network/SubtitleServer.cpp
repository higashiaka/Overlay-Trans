#include "SubtitleServer.h"

#include <httplib.h>
#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <iostream>
#include <stdexcept>

namespace overlaytrans::network {
namespace {
std::string quote(const std::string& value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char character : value) {
        if (character == '"' || character == '\\') {
            result.push_back('\\');
            result.push_back(static_cast<char>(character));
        } else if (character < 32) {
            result += "\\u00";
            result.push_back(hex[character >> 4]);
            result.push_back(hex[character & 15]);
        } else {
            result.push_back(static_cast<char>(character));
        }
    }
    return result + '"';
}
std::string token() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw std::runtime_error("Cannot create pairing token");
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (auto byte : bytes) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
    }
    return result;
}
}

void serveSubtitle(const subtitle::Subtitle& cue, std::uint16_t port) {
    // Reuse cue validation; JSON preserves original text including line breaks.
    subtitle::toSrt(cue);
    if (cue.source.size() > 8192 || cue.translation.size() > 8192)
        throw std::runtime_error("Subtitle text exceeds server limit");
    const auto pairingToken = token();
    const auto body = "{\"version\":1,\"source\":" + quote(cue.source) +
        ",\"translation\":" + quote(cue.translation) +
        ",\"duration_ms\":" + std::to_string(cue.durationMs) + "}";
    httplib::Server server;
    server.new_task_queue = [] { return new httplib::ThreadPool(2); };
    server.set_payload_max_length(1024);
    int selectedPort = port == 0 ? server.bind_to_any_port("127.0.0.1") :
        (server.bind_to_port("127.0.0.1", port) ? port : -1);
    if (selectedPort <= 0) throw std::runtime_error("Cannot bind subtitle server port");
    const auto host = "127.0.0.1:" + std::to_string(selectedPort);
    server.Get("/v1/subtitle", [&](const httplib::Request& request, httplib::Response& response) {
        response.set_header("Cache-Control", "no-store");
        if (request.get_header_value("Host") != host) {
            response.status = 403;
        } else if (request.get_header_value("Authorization") != "Bearer " + pairingToken) {
            response.status = 401;
        } else {
            response.set_content(body, "application/json; charset=utf-8");
        }
    });
    std::cout << "port=" << selectedPort << " token=" << pairingToken << std::endl;
    if (!server.listen_after_bind()) throw std::runtime_error("Subtitle server failed");
}
}
