#pragma once

#include <filesystem>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

namespace overlaytrans::speech {
bool gpuAvailable(int device);
using Recognizer = std::function<std::string(std::span<const float>)>;
using StreamingRecognizer = std::function<std::string(std::span<const float>, std::uint64_t, bool)>;
StreamingRecognizer loadAligned(const std::filesystem::path& model, std::optional<int> gpuDevice, int margin);
using RecognizerFactory = std::function<Recognizer(const std::string&, int)>;
RecognizerFactory loadSpeechModel(const std::filesystem::path& model, std::optional<int> gpuDevice);
Recognizer loadRecognizer(const std::filesystem::path& model, const std::string& language,
    std::optional<int> gpuDevice = std::nullopt);

// Batch recognition. Input must be normalized 16 kHz mono, up to 30 seconds.
// Returns UTF-8 text (possibly empty for silence); failures throw runtime_error.
std::string transcribe(const std::filesystem::path& model, std::span<const float> samples,
                       const std::string& language,
    std::optional<int> gpuDevice = std::nullopt);
}
