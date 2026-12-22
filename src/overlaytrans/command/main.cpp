#include "overlaytrans/audio/WavInput.h"
#ifdef OVERLAYTRANS_ENABLE_SPEECH
#include "overlaytrans/speech/Transcribe.h"
#endif

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
using Argument = std::wstring_view;
#define ARGUMENT(value) L##value
int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
#else
using Argument = std::string_view;
#define ARGUMENT(value) value
int main(int argc, char** argv) {
#endif
    const Argument command = argc > 1 ? argv[1] : ARGUMENT("");
    const bool inspect = command == ARGUMENT("inspect-wav") && argc == 3;
    const bool recognize = command == ARGUMENT("transcribe") && argc == 5;
    if (!inspect && !recognize) {
        std::cerr << "Usage: overlaytrans inspect-wav FILE.wav\n"
                     "       overlaytrans transcribe MODEL.bin FILE.wav LANGUAGE\n";
        return 2;
    }
    try {
#ifndef OVERLAYTRANS_ENABLE_SPEECH
        if (recognize) throw std::runtime_error("Speech recognition is disabled in this build");
#endif
        std::ifstream input(std::filesystem::path(argv[inspect ? 2 : 3]), std::ios::binary);
        if (!input) throw std::runtime_error("Cannot open input file");
        const auto samples = overlaytrans::audio::readWav(input);
        if (inspect) {
            std::cout << "sample_rate=16000 channels=1 samples=" << samples.size()
                      << " duration_seconds=" << samples.size() / 16000.0 << '\n';
        }
#ifdef OVERLAYTRANS_ENABLE_SPEECH
        else {
            const Argument argument = argv[4];
            std::string language;
            for (auto character : argument) {
                if (character < 0 || character > 127)
                    throw std::runtime_error("Expected ASCII speech language code");
                language.push_back(static_cast<char>(character));
            }
            std::cout << overlaytrans::speech::transcribe(argv[2], samples, language) << '\n';
        }
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
