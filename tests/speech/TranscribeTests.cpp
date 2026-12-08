#include "overlaytrans/speech/Transcribe.h"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
void reject(const std::vector<float>& samples, const std::string& language, const std::string& expected) {
    try {
        overlaytrans::speech::transcribe({}, samples, language);
    } catch (const std::runtime_error& error) {
        if (error.what() == expected) return;
        throw;
    }
    throw std::runtime_error("Invalid recognition input was accepted");
}
}
int main() {
    try {
        reject({}, "en", "Expected audio between one sample and 30 seconds");
        reject(std::vector<float>(480001), "en", "Expected audio between one sample and 30 seconds");
        for (float sample : {1.01f, -1.01f, std::numeric_limits<float>::infinity(),
                             std::numeric_limits<float>::quiet_NaN()})
            reject({sample}, "en", "Expected finite normalized audio samples");
        reject({0}, "invalid-language", "Unknown speech language");
        reject({0}, "en", "Cannot open speech model");
        std::cout << "Recognition input checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
