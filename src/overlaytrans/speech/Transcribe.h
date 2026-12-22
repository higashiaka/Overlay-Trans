#pragma once

#include <filesystem>
#include <span>
#include <string>

namespace overlaytrans::speech {
// Batch recognition on CPU. Input must be normalized 16 kHz mono, up to 30 seconds.
// Returns UTF-8 text (possibly empty for silence); failures throw runtime_error.
std::string transcribe(const std::filesystem::path& model, std::span<const float> samples,
                       const std::string& language);
}
