#pragma once

#include <cstdint>
#include <string>

namespace overlaytrans::subtitle {
// One batch cue covering the entire short input recording, starting at zero.
struct Subtitle {
    std::string source;
    std::string translation;
    std::uint32_t durationMs;
};

std::string toSrt(const Subtitle& subtitle);
}
