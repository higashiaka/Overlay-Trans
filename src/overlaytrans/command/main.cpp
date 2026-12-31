#include "overlaytrans/audio/WavInput.h"
#ifdef OVERLAYTRANS_ENABLE_SPEECH
#include "overlaytrans/speech/Transcribe.h"
#endif
#include "overlaytrans/translation/Translate.h"
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
#include "overlaytrans/translation/api/ApiTranslator.h"
#endif
#ifdef OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE
#include "SubtitleCommand.h"
#ifdef OVERLAYTRANS_ENABLE_SERVER
#include "LiveMenu.h"
#endif
#endif
#ifdef OVERLAYTRANS_ENABLE_SERVER
#include "overlaytrans/network/SubtitleServer.h"
#include "overlaytrans/network/BrowserLink.h"
#endif

#include <filesystem>
#include <utility>
#include <charconv>
#include <cstdlib>
#include <memory>
#include <optional>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
using Argument = std::wstring_view;
#define ARGUMENT(value) L##value
#else
using Argument = std::string_view;
#define ARGUMENT(value) value
#endif

namespace {
#ifdef OVERLAYTRANS_ENABLE_SPEECH
std::optional<int> whisperGpuDevice() {
#ifdef _WIN32
    char* raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&raw, &size, "OVERLAYTRANS_WHISPER_GPU") != 0)
        throw std::runtime_error("Cannot read OVERLAYTRANS_WHISPER_GPU");
    const std::unique_ptr<char, decltype(&std::free)> value(raw, std::free);
    const char* setting = value.get();
#else
    const char* setting = std::getenv("OVERLAYTRANS_WHISPER_GPU");
#endif
    if (!setting || !*setting) return std::nullopt;
    const std::string_view index(setting);
    int device = 0;
    const auto result = std::from_chars(index.data(), index.data() + index.size(), device);
    if (result.ec != std::errc() || result.ptr != index.data() + index.size() || device < 0)
        throw std::runtime_error("OVERLAYTRANS_WHISPER_GPU must be a non-negative GPU index");
    return device;
}
#endif

bool isExternal(Argument provider) {
    return provider == ARGUMENT("@deepl") || provider == ARGUMENT("@openai");
}

overlaytrans::translation::Translator selectTranslator(Argument provider,
    const std::string& sourceLanguage, const std::string& targetLanguage) {
    using namespace overlaytrans::translation;
    if (isExternal(provider)) {
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
        return loadApiTranslator(provider == ARGUMENT("@deepl") ? ApiProvider::deepL : ApiProvider::openAI,
            sourceLanguage, targetLanguage);
#else
        throw std::runtime_error("External translation is disabled in this build");
#endif
    }
    throw std::runtime_error("Expected @deepl or @openai");
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#ifdef OVERLAYTRANS_ENABLE_SERVER
    if (argc > 1 && Argument(argv[1]).starts_with(L"chrome-extension://"))
        return overlaytrans::network::BrowserLink::respond(argv[1]);
#endif
    SetConsoleOutputCP(CP_UTF8);
#else
int main(int argc, char** argv) {
#endif
    const Argument command = argc > 1 ? argv[1] : ARGUMENT("");
    const bool inspect = command == ARGUMENT("inspect-wav") && argc == 3;
    const bool recognize = command == ARGUMENT("transcribe") && argc == 5;
    const bool translate = command == ARGUMENT("translate") && argc == 5;
    const bool exportSubtitle = command == ARGUMENT("subtitle") && argc == 8;
    const bool serve = command == ARGUMENT("serve") && argc == 8;
    const bool live = command == ARGUMENT("live") && (argc == 3 || argc == 4 || argc == 7);
    if (!live && !inspect && !recognize && !translate && !exportSubtitle && !serve) {
        std::cerr << "Usage: overlaytrans inspect-wav FILE.wav\n"
                     "       overlaytrans transcribe MODEL.bin FILE.wav LANGUAGE\n"
                     "       overlaytrans translate TRANSLATOR TEXT.txt TARGET_LANGUAGE\n"
                     "       overlaytrans subtitle SPEECH_MODEL TRANSLATOR FILE.wav SOURCE_LANGUAGE TARGET_LANGUAGE OUTPUT.srt\n"
                     "       overlaytrans serve SPEECH_MODEL TRANSLATOR FILE.wav SOURCE_LANGUAGE TARGET_LANGUAGE PORT\n"
                     "       overlaytrans live SPEECH_MODEL [PORT]  (select translation in Chrome)\n"
                     "       overlaytrans live SPEECH_MODEL TRANSLATOR SOURCE_LANGUAGE TARGET_LANGUAGE PORT\n"
                     "TRANSLATOR is @deepl, @openai or @hybrid (live ja Korean).\n";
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
        auto parsePort = [&](Argument value) {
            const auto argument = ascii(value);
            int port = 0;
            const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), port);
            if (parsed.ec != std::errc() || parsed.ptr != argument.data() + argument.size() || port < 0 || port > 65535)
                throw std::runtime_error("Expected server port from 0 to 65535");
            return static_cast<std::uint16_t>(port);
        };
        if (live) {
#if defined(OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE) && defined(OVERLAYTRANS_ENABLE_SERVER)
            if (argc < 7) {
                auto menu = overlaytrans::command::liveMenu(
                    argv[2], whisperGpuDevice());
                std::cerr << "Live translation options: " << menu.providers << " / LLM: " << menu.services << '\n';
                overlaytrans::network::serveSelectable(menu, argc == 4 ? parsePort(argv[3]) : 0);
                return 0;
            }
            const auto port = parsePort(argv[6]);
            const auto sourceLanguage = ascii(argv[4]);
            const bool hybrid = Argument(argv[3]) == ARGUMENT("@hybrid");
            overlaytrans::translation::Refiner refine;
            if (hybrid) {
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
                if (sourceLanguage != "ja" || (ascii(argv[5]) != "KO" && ascii(argv[5]) != "Korean"))
                    throw std::runtime_error("@hybrid requires ja Korean");
                refine = overlaytrans::translation::loadRefiner();
#else
                throw std::runtime_error("External translation is disabled in this build");
#endif
            }
            const auto translateText = selectTranslator(hybrid ? ARGUMENT("@deepl") : argv[3],
                sourceLanguage, ascii(argv[5]));
            const auto recognizeAudio = overlaytrans::speech::loadRecognizer(argv[2], sourceLanguage, whisperGpuDevice());
            overlaytrans::network::serveLiveSubtitles(recognizeAudio, translateText, port,
                !hybrid && !isExternal(argv[3]), std::move(refine));
            return 0;
#else
            throw std::runtime_error("Live subtitles require server, speech and translation support");
#endif
        }
        if (exportSubtitle || serve) {
#ifdef OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE
            if (serve) {
#ifndef OVERLAYTRANS_ENABLE_SERVER
                throw std::runtime_error("Subtitle server is disabled in this build");
#endif
            }
            const auto port = serve ? parsePort(argv[7]) : std::uint16_t{0};
            const auto sourceLanguage = ascii(argv[5]);
            const auto translateText = selectTranslator(argv[3], sourceLanguage, ascii(argv[6]));
            const auto subtitle = overlaytrans::command::createSubtitleFromWav(
                argv[2], translateText, argv[4], sourceLanguage, whisperGpuDevice());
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
            std::ifstream input(std::filesystem::path(argv[3]), std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open translation text file");
            std::string text(4097, '\0');
            input.read(text.data(), static_cast<std::streamsize>(text.size()));
            text.resize(static_cast<std::size_t>(input.gcount()));
            if (input.bad()) throw std::runtime_error("Cannot read translation text file");
            std::cout << selectTranslator(argv[2], "auto", language)(text) << '\n';
            return 0;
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
            std::cout << overlaytrans::speech::transcribe(argv[2], samples, language, whisperGpuDevice()) << '\n';
        }
#endif
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
