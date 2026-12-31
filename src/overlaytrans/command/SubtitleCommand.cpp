#include "SubtitleCommand.h"

#include "overlaytrans/audio/WavInput.h"
#include "overlaytrans/speech/Transcribe.h"
#include <fstream>
#include <stdexcept>
#include <utility>

namespace overlaytrans::command {
subtitle::Subtitle createSubtitleFromWav(const std::filesystem::path& speechModel,
    const translation::Translator& translateText, const std::filesystem::path& wav,
    const std::string& sourceLanguage, std::optional<int> gpuDevice) {
    std::ifstream input(wav, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open input file");
    const auto samples = audio::readWav(input);
    auto source = speech::transcribe(speechModel, samples, sourceLanguage, gpuDevice);
    if (source.empty()) throw std::runtime_error("No speech recognized");
    auto translated = translateText(source);
    return {std::move(source), std::move(translated),
            static_cast<std::uint32_t>((samples.size() * 1000 + 15999) / 16000)};
}
}
