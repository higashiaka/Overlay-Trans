#pragma once

#include "net/https_client.h"
#include <charconv>
#include <regex>

namespace overlay_trans {

inline bool parse_omniroute_url(const std::string& base_url, HttpsRequest& request) {
    static const std::regex pattern(R"(^(https?)://(\[[0-9a-fA-F:]+\]|[a-zA-Z0-9.-]+)(?::([0-9]+))?(/[^?#\s]*)?$)");
    std::smatch match;
    if (!std::regex_match(base_url, match, pattern)) return false;
    request.secure = match[1] == "https";
    request.host = match[2];
    if (request.host.front() == '[') request.host = request.host.substr(1, request.host.size() - 2);
    request.port = request.secure ? 443 : 80;
    if (match[3].matched) {
        unsigned port = 0;
        const auto text = match[3].str();
        const auto result = std::from_chars(text.data(), text.data() + text.size(), port);
        if (result.ec != std::errc{} || port == 0 || port > 65535) return false;
        request.port = static_cast<uint16_t>(port);
    }
    request.path = match[4];
    while (!request.path.empty() && request.path.back() == '/') request.path.pop_back();
    request.path += "/chat/completions";
    return true;
}

}  // namespace overlay_trans
