#include "Transcribe.h"

#include <whisper.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace overlaytrans::speech {
std::string transcribe(const std::filesystem::path& model, std::span<const float> samples,
                       const std::string& language) {
    if (samples.empty() || samples.size() > 16000 * 30)
        throw std::runtime_error("Expected audio between one sample and 30 seconds");
    if (!std::all_of(samples.begin(), samples.end(), [](float sample) {
            return std::isfinite(sample) && sample >= -1.0f && sample <= 1.0f;
        })) throw std::runtime_error("Expected finite normalized audio samples");
    if (language != "auto" && whisper_lang_id(language.c_str()) < 0)
        throw std::runtime_error("Unknown speech language");

    // Load through filesystem streams so Windows model paths can contain Unicode.
    std::ifstream input(model, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open speech model");
    whisper_model_loader loader{};
    loader.context = &input;
    loader.read = [](void* context, void* output, size_t size) -> size_t {
        auto& stream = *static_cast<std::ifstream*>(context);
        stream.read(static_cast<char*>(output), static_cast<std::streamsize>(size));
        return static_cast<size_t>(stream.gcount());
    };
    loader.eof = [](void* context) { return static_cast<std::ifstream*>(context)->eof(); };
    loader.close = [](void*) {}; // The local stream owns the file.
    auto contextOptions = whisper_context_default_params();
    contextOptions.use_gpu = false;
    std::unique_ptr<whisper_context, decltype(&whisper_free)> context(
        whisper_init_with_params(&loader, contextOptions), whisper_free);
    if (!context) throw std::runtime_error("Cannot load speech model");
    if (!whisper_is_multilingual(context.get()) && language != "en" && language != "auto")
        throw std::runtime_error("English-only model requires en or auto language");

    auto options = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    options.n_threads = 4;
    options.language = language.c_str();
    options.translate = false;
    options.no_context = true;
    options.no_timestamps = true;
    options.print_special = false;
    options.print_progress = false;
    options.print_realtime = false;
    options.print_timestamps = false;
    if (whisper_full(context.get(), options, samples.data(), static_cast<int>(samples.size())) != 0)
        throw std::runtime_error("Speech recognition failed");
    std::string text;
    for (int i = 0; i < whisper_full_n_segments(context.get()); ++i)
        text += whisper_full_get_segment_text(context.get(), i);
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}
}
