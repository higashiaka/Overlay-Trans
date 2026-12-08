#include "overlaytrans/audio/WavInput.h"
#ifdef OVERLAYTRANS_ENABLE_SPEECH
#include "overlaytrans/speech/Transcribe.h"
#endif
#ifdef OVERLAYTRANS_ENABLE_TRANSLATION
#include "overlaytrans/translation/Translate.h"
#endif
#ifdef OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE
#include "SubtitleCommand.h"
#endif
#ifdef OVERLAYTRANS_ENABLE_SERVER
#include "overlaytrans/network/SubtitleServer.h"
#endif

#include <filesystem>
#include <charconv>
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
    const bool exportSubtitle = command == ARGUMENT("subtitle") && argc == 8;
    const bool serve = command == ARGUMENT("serve") && argc == 8;
    if (!inspect && !recognize && !translate && !exportSubtitle && !serve) {
        std::cerr << "Usage: overlaytrans inspect-wav FILE.wav\n"
                     "       overlaytrans transcribe MODEL.bin FILE.wav LANGUAGE\n"
                     "       overlaytrans translate MODEL.gguf TEXT.txt TARGET_LANGUAGE\n"
                     "       overlaytrans subtitle SPEECH_MODEL TRANSLATION_MODEL FILE.wav SOURCE_LANGUAGE TARGET_LANGUAGE OUTPUT.srt\n"
                     "       overlaytrans serve SPEECH_MODEL TRANSLATION_MODEL FILE.wav SOURCE_LANGUAGE TARGET_LANGUAGE PORT\n";
        return 2;
    }
    try {
        auto ascii = [](Argument argument) {
            std::string result;
            for (auto character : argument) {
                if (character < 0 || character > 127)
                    throw std::runtime_error("Expected ASCII language argument");
                result.push_back(static_cast<char>(character));
            }
            return result;
        };
        if (exportSubtitle || serve) {
#ifdef OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE
            int port = 0;
            if (serve) {
#ifndef OVERLAYTRANS_ENABLE_SERVER
                throw std::runtime_error("Subtitle server is disabled in this build");
#endif
                const auto argument = ascii(argv[7]);
                const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), port);
                if (parsed.ec != std::errc() || parsed.ptr != argument.data() + argument.size() || port < 0 || port > 65535)
                    throw std::runtime_error("Expected server port from 0 to 65535");
            }
            const auto subtitle = overlaytrans::command::createSubtitleFromWav(
                argv[2], argv[3], argv[4], ascii(argv[5]), ascii(argv[6]));
#ifdef OVERLAYTRANS_ENABLE_SERVER
            if (serve) {
                overlaytrans::network::serveSubtitle(subtitle, static_cast<std::uint16_t>(port));
                return 0;
            }
#endif
            const auto srt = overlaytrans::subtitle::toSrt(subtitle);
            std::ofstream output(std::filesystem::path(argv[7]), std::ios::binary);
            if (!output) throw std::runtime_error("Cannot open subtitle output file");
            output.write(srt.data(), static_cast<std::streamsize>(srt.size()));
            output.close();
            if (!output) throw std::runtime_error("Cannot write subtitle output file");
            std::cout << "Subtitle written\n";
            return 0;
#else
            throw std::runtime_error("Subtitle generation requires speech and translation support");
#endif
        }
        const auto language = inspect ? std::string() : ascii(argv[4]);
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
