#pragma once
#include "overlaytrans/audio/WavInput.h"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

// The product WAV reader is limited to 30 s. Longer recordings use headerless 16 kHz mono PCM16 (.pcm).
inline std::vector<float> loadRecording(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (path.extension() != ".pcm") return overlaytrans::audio::readWav(file);
    if (!file) throw std::runtime_error("Cannot open recording");
    std::vector<std::int16_t> raw(static_cast<std::size_t>(std::filesystem::file_size(path) / 2));
    file.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size() * 2));
    std::vector<float> samples(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i) samples[i] = raw[i] / 32768.f;
    return samples;
}
