#pragma once

#include <istream>
#include <vector>

namespace overlaytrans::audio {
// The initial speech input contract is 16 kHz, mono, normalized float samples.
// Accepts RIFF/WAVE PCM16 only; malformed or unsupported input throws runtime_error.
// At most 30 seconds are accepted to bound the first batch recognition path.
std::vector<float> readWav(std::istream& input);
}
