#include "overlaytrans/audio/WavInput.h"
#ifdef OVERLAYTRANS_ENABLE_SPEECH
#include "overlaytrans/speech/Transcribe.h"
#endif
#ifdef OVERLAYTRANS_ENABLE_TRANSLATION
#include "overlaytrans/translation/Translate.h"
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
    const bool translate = command == ARGUMENT("translate") && argc == 5;
    if (!inspect && !recognize && !translate) {
        std::cerr << "Usage: overlaytrans inspect-wav FILE.wav\n"
                     "       overlaytrans transcribe MODEL.bin FILE.wav LANGUAGE\n"
                     "       overlaytrans translate MODEL.gguf TEXT.txt TARGET_LANGUAGE\n";
        return 2;
    }
    try {
        std::string language;
        if (!inspect) {
            for (auto character : Argument(argv[4])) {
                if (character < 0 || character > 127)
                    throw std::runtime_error("Expected ASCII language argument");
                language.push_back(static_cast<char>(character));
            }
        }
        if (translate) {
#ifdef OVERLAYTRANS_ENABLE_TRANSLATION
            std::ifstream input(std::filesystem::path(argv[3]), std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open translation text file");
            std::string text(4097, '\0');
            input.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(input.gcount()));
            if (input.bad()) throw std::runtime_error("Cannot read translation text file");
            std::cout << overlaytrans::translation::translate(argv[2], text, language) << '\n';
            return 0;
#else
            throw std::runtime_error("Translation is disabled in this build");
#endif
        }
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
            std::cout << overlaytrans::speech::transcribe(argv[2], samples, language) << '\n';
        }
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
