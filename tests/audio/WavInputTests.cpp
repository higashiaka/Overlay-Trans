#include "overlaytrans/audio/WavInput.h"
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void put(std::string& bytes, unsigned value, int count) {
    for (int i = 0; i < count; ++i) bytes.push_back(static_cast<char>((value >> (8 * i)) & 255));
}
std::string wav(bool metadata = false) {
    std::string body = "WAVE";
    if (metadata) {
        body += "JUNK";
        put(body, 1, 4);
        body += "x";
        body.push_back(0);
    }
    body += "fmt "; put(body, 16, 4);
    put(body, 1, 2); put(body, 1, 2); put(body, 16000, 4);
    put(body, 32000, 4); put(body, 2, 2); put(body, 16, 2);
    body += "data"; put(body, 6, 4);
    put(body, 0, 2); put(body, 32767, 2); put(body, 32768, 2);
    std::string result = "RIFF"; put(result, static_cast<unsigned>(body.size()), 4);
    return result + body;
}
auto parse(const std::string& bytes) {
    std::istringstream input(bytes, std::ios::binary);
    return overlaytrans::audio::readWav(input);
}
void require(bool condition) {
    if (!condition) throw std::runtime_error("Test assertion failed");
}
void reject(const std::string& bytes) {
    try { parse(bytes); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("Malformed WAV was accepted");
}
}
int main() {
    try {
        for (bool metadata : {false, true}) {
            const auto samples = parse(wav(metadata));
            require(samples.size() == 3 && samples[0] == 0 && samples[2] == -1);
            require(std::abs(samples[1] - 32767.0f / 32768) < 0.000001f);
        }
        const auto valid = wav();
        for (std::size_t i = 0; i < valid.size(); ++i) reject(valid.substr(0, i));
        auto invalid = valid; invalid[0] = 'X'; reject(invalid);
        invalid = valid; invalid[24] = 0; reject(invalid); // sample rate
        invalid = valid; invalid[22] = 2; reject(invalid); // stereo
        invalid = valid; invalid[34] = 8; reject(invalid); // bit depth
        invalid = valid; invalid[40] = 7; reject(invalid); // odd data size
        invalid = valid; invalid[40] = 0; reject(invalid); // empty data
        invalid = valid; invalid[4] = 255; reject(invalid); // RIFF boundary
        invalid = valid; invalid[7] = 127; reject(invalid); // resource limit
        invalid = valid; invalid[36] = 'X'; reject(invalid); // missing data
        // Oversized declared audio is rejected before allocating sample storage.
        invalid = valid;
        invalid.resize(40);
        put(invalid, 960002, 4);
        invalid.resize(44 + 960002, 0);
        const auto riffSize = static_cast<unsigned>(invalid.size() - 8);
        for (int i = 0; i < 4; ++i) invalid[4 + i] = static_cast<char>((riffSize >> (8 * i)) & 255);
        reject(invalid);
        std::cout << "WAV normalization, metadata, truncation and format checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
