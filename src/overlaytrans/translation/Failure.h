#pragma once
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace overlaytrans::translation {
// Fixed names only: they reach logs, metrics and the extension. Keep in step with chatgpt/Failure.mjs.
inline constexpr std::array<std::string_view, 14> failureReasons{
    "usage_limit", "rate_limit", "auth", "consent", "permission", "model", "request", "timeout",
    "incomplete", "invalid_response", "refused", "unavailable", "network", "busy"};

class ProviderError : public std::runtime_error {
public:
    // paused: rejected locally during a cooldown, without contacting the provider.
    ProviderError(std::string_view reason, const std::string& message, bool paused = false)
        : std::runtime_error(message), paused(paused),
          reason(std::find(failureReasons.begin(), failureReasons.end(), reason) != failureReasons.end()
              ? reason : "invalid_response") {}
    const bool paused;
    const std::string reason;
};
}
