#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace overlaytrans::translation {
using Translator = std::function<std::string(const std::string&)>;
}
