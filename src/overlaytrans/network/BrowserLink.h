#pragma once
#include <memory>
#include <string>
#include <string_view>

namespace overlaytrans::network {
// Only a running server holds this user-encrypted, volatile rendezvous.
struct BrowserLink {
    std::shared_ptr<void> mapping;
    BrowserLink(int port, const std::string& token);
    static bool registerHost(std::string_view origin, bool enable);
    static int respond(std::wstring_view origin);
};
}
