#pragma once
#include <charconv>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>

namespace overlaytrans::config {
inline std::string env(const char* key) {
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&raw, &size, key)) throw std::runtime_error(std::string("Cannot read ") + key);
    std::unique_ptr<char, decltype(&std::free)> value(raw, std::free);
    return raw ? raw : "";
#else
    auto raw = std::getenv(key);
    return raw ? raw : "";
#endif
}

template<class T>
T setting(const char* key, T fallback, T low, T high) {
    auto text = env(key);
    if (text.empty()) return fallback;
    T parsed{};
    auto end = text.data() + text.size();
    auto result = std::from_chars(text.data(), end, parsed);
    if (result.ec != std::errc{} || result.ptr != end || !(parsed >= low && parsed <= high))
        throw std::runtime_error(std::string("Invalid setting: ") + key);
    return parsed;
}
}
