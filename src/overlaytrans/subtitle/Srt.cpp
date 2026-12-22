#include "Subtitle.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace overlaytrans::subtitle {
namespace {
std::string line(const std::string& text) {
    std::string result;
    bool space = false;
    for (unsigned char character : text) {
        if (character <= 32) {
            space = !result.empty();
        } else {
            if (space) result.push_back(' ');
            result.push_back(static_cast<char>(character));
            space = false;
        }
    }
    if (result.empty()) throw std::runtime_error("Subtitle text must not be empty");
    return result;
}
}

std::string toSrt(const Subtitle& subtitle) {
    if (subtitle.durationMs == 0 || subtitle.durationMs > 30000)
        throw std::runtime_error("Expected subtitle duration from 1 to 30000 ms");
    std::ostringstream output;
    output << "1\n00:00:00,000 --> 00:00:" << std::setfill('0')
           << std::setw(2) << subtitle.durationMs / 1000 << ','
           << std::setw(3) << subtitle.durationMs % 1000 << '\n'
           << line(subtitle.source) << '\n' << line(subtitle.translation) << "\n\n";
    return output.str();
}
}
