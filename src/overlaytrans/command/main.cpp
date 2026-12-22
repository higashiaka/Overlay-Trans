#include "overlaytrans/audio/WavInput.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    const bool validCommand = argc == 3 && std::wstring_view(argv[1]) == L"inspect-wav";
#else
int main(int argc, char** argv) {
    const bool validCommand = argc == 3 && std::string_view(argv[1]) == "inspect-wav";
#endif
    if (!validCommand) {
        std::cerr << "Usage: overlaytrans inspect-wav FILE.wav\n";
        return 2;
    }
    try {
        std::ifstream input(std::filesystem::path(argv[2]), std::ios::binary);
        if (!input) throw std::runtime_error("Cannot open input file");
        const auto samples = overlaytrans::audio::readWav(input);
        std::cout << "sample_rate=16000 channels=1 samples=" << samples.size()
                  << " duration_seconds=" << samples.size() / 16000.0 << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
