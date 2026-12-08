#include "WavInput.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace overlaytrans::audio {
namespace {
void read(std::istream& input, char* bytes, std::streamsize size) {
    if (!input.read(bytes, size)) throw std::runtime_error("Truncated WAV input");
}
std::uint32_t number(std::istream& input, int size) {
    std::array<char, 4> bytes{};
    read(input, bytes.data(), size);
    std::uint32_t value = 0;
    for (int i = 0; i < size; ++i)
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
    return value;
}
bool tag(std::istream& input, std::string_view expected) {
    std::array<char, 4> bytes{};
    read(input, bytes.data(), 4);
    return std::string_view(bytes.data(), 4) == expected;
}
void skip(std::istream& input, std::uint32_t count) {
    input.ignore(count);
    if (input.gcount() != count) throw std::runtime_error("Truncated WAV chunk");
}
}

std::vector<float> readWav(std::istream& input) {
    if (!tag(input, "RIFF")) throw std::runtime_error("Expected RIFF WAV input");
    const auto riffSize = number(input, 4);
    if (riffSize < 4 || !tag(input, "WAVE")) throw std::runtime_error("Invalid WAVE header");
    // Bound metadata too, so even hostile files cannot cause unbounded reads.
    if (riffSize > 2 * 1024 * 1024) throw std::runtime_error("WAV exceeds input limit");
    std::uint32_t remaining = riffSize - 4;
    bool formatSeen = false;
    bool dataSeen = false;
    std::vector<float> samples;
    while (remaining != 0) {
        if (remaining < 8) throw std::runtime_error("Invalid WAV chunk header");
        std::array<char, 4> id{};
        read(input, id.data(), 4);
        const auto size = number(input, 4);
        remaining -= 8;
        if (size > remaining || (size & 1u) > remaining - size)
            throw std::runtime_error("WAV chunk exceeds RIFF boundary");
        const std::string_view name(id.data(), 4);
        if (name == "fmt ") {
            if (formatSeen || size < 16) throw std::runtime_error("Invalid WAV format chunk");
            const auto encoding = number(input, 2);
            const auto channels = number(input, 2);
            const auto rate = number(input, 4);
            const auto byteRate = number(input, 4);
            const auto alignment = number(input, 2);
            const auto bits = number(input, 2);
            if (encoding != 1 || channels != 1 || rate != 16000 ||
                byteRate != 32000 || alignment != 2 || bits != 16)
                throw std::runtime_error("Expected 16000 Hz mono PCM16 WAV");
            skip(input, size - 16);
            formatSeen = true;
        } else if (name == "data") {
            if (!formatSeen || dataSeen || size == 0 || size % 2 || size > 16000 * 2 * 30)
                throw std::runtime_error("Expected one nonempty audio chunk, at most 30 seconds");
            samples.reserve(size / 2);
            for (std::uint32_t i = 0; i < size / 2; ++i) {
                const auto raw = number(input, 2);
                const int signedSample = raw >= 32768 ? static_cast<int>(raw) - 65536 : static_cast<int>(raw);
                samples.push_back(static_cast<float>(signedSample) / 32768.0f);
            }
            dataSeen = true;
        } else {
            skip(input, size);
        }
        skip(input, size & 1u);
        remaining -= size + (size & 1u);
    }
    if (!dataSeen) throw std::runtime_error("Missing WAV audio chunk");
    return samples;
}
}
