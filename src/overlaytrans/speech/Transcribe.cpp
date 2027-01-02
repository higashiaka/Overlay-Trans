#include "Transcribe.h"
#include "AlignAtt.h"
#include "SpeechEvidence.h"
#include "WhisperAttention.h"
#include <array>
#include "overlaytrans/subtitle/Repetition.h"

#include <whisper.h>
#include <ggml-backend.h>

#include "overlaytrans/config/Settings.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace overlaytrans::speech {
namespace {
whisper_model_loader streamLoader(std::ifstream& input) {
    whisper_model_loader loader{};
    loader.context = &input;
    loader.read = [](void* context, void* output, size_t size) -> size_t {
        auto& stream = *static_cast<std::ifstream*>(context);
        stream.read(static_cast<char*>(output), static_cast<std::streamsize>(size));
        return static_cast<size_t>(stream.gcount());
    };
    loader.eof = [](void* context) { return static_cast<std::ifstream*>(context)->eof(); };
    loader.close = [](void*) {}; // The local stream owns the file.
    return loader;
}

using VoiceDetector = std::shared_ptr<whisper_vad_context>;
VoiceDetector voiceDetector(const std::filesystem::path& model) {
    if (!config::setting("OVERLAYTRANS_VAD",1,0,1)) return {};
    std::ifstream input(model.parent_path() / "ggml-silero-v6.2.0.bin",std::ios::binary);
    if (!input) return {};
    auto loader = streamLoader(input);
    auto params = whisper_vad_default_context_params();
    params.use_gpu = false;
    params.n_threads = 1;
    VoiceDetector detector(whisper_vad_init_with_params(&loader,params),whisper_vad_free);
    if (!detector) std::cerr << "Silero unavailable, using Whisper speech probability\n";
    return detector;
}

bool voiceCandidate(const VoiceDetector& detector, std::span<const float> samples) {
    if (std::none_of(samples.begin(),samples.end(),[](float x){return std::abs(x) > .0001f;})) return false;
    if (!detector || !whisper_vad_detect_speech(detector.get(),samples.data(),static_cast<int>(samples.size())))
        return true;
    return containsVoice({whisper_vad_probs(detector.get()),static_cast<size_t>(whisper_vad_n_probs(detector.get()))});
}

std::string decodedSpeech(whisper_context* ctx) {
    std::string text;
    for (int i=0; i<whisper_full_n_segments(ctx); ++i) {
        if (whisper_full_get_segment_no_speech_prob(ctx,i) < .85f)
            text += whisper_full_get_segment_text(ctx,i);
    }
    return containsText(text) ? text : std::string{};
}

void validateSamples(std::span<const float> samples) {
    if (samples.empty() || samples.size() > 16000 * 30)
        throw std::runtime_error("Expected audio between one sample and 30 seconds");
    if (!std::all_of(samples.begin(), samples.end(), [](float sample) {
            return std::isfinite(sample) && sample >= -1.0f && sample <= 1.0f;
        })) throw std::runtime_error("Expected finite normalized audio samples");
}
}

Recognizer loadRecognizer(const std::filesystem::path& model, const std::string& language,
                          std::optional<int> gpuDevice) {
    if (language != "auto" && whisper_lang_id(language.c_str()) < 0)
        throw std::runtime_error("Unknown speech language");

    return loadSpeechModel(model, gpuDevice)(language, config::setting("OVERLAYTRANS_AUDIO_MARGIN_MS", 0, 0, 30000));
}

bool gpuAvailable(int device) {
    int available = 0;
    for (std::size_t i = 0; i < ggml_backend_dev_count(); ++i) {
        const auto type = ggml_backend_dev_type(ggml_backend_dev_get(i));
        if (type == GGML_BACKEND_DEVICE_TYPE_GPU || type == GGML_BACKEND_DEVICE_TYPE_IGPU) ++available;
    }
    return device >= 0 && device < available;
}

static std::shared_ptr<whisper_context> openContext(const std::filesystem::path& model,
                                                    std::optional<int> gpuDevice, bool aligned) {
    if (gpuDevice && !gpuAvailable(*gpuDevice)) {
        std::cerr << "Whisper GPU unavailable, using CPU\n";
        gpuDevice.reset();
    }

    // Load through filesystem streams so Windows model paths can contain Unicode.
    std::ifstream input(model, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open speech model");
    auto loader = streamLoader(input);
    auto contextOptions = whisper_context_default_params();
    // Flash attention was slower on both Vulkan (RX 6600) and the CPU, and DTW alignment does not support it.
    contextOptions.flash_attn = false;
    if (aligned) {
        contextOptions.dtw_token_timestamps = true;
        contextOptions.dtw_aheads_preset = WHISPER_AHEADS_N_TOP_MOST;
        contextOptions.dtw_n_top = 1;
        // GGML header: magic, vocabulary, audio dimensions, text dimensions.
        std::array<std::int32_t, 10> header{};
        input.read(reinterpret_cast<char*>(header.data()), sizeof(header));
        if (!input) throw std::runtime_error("Incomplete speech model");
        input.seekg(0);
        if (header[4] == 20 && header[5] == 32 && header[8] == 20 && header[9] == 4)
            contextOptions.dtw_aheads_preset = WHISPER_AHEADS_LARGE_V3_TURBO;
        if (header[8] == 8 && header[9] == 6) contextOptions.dtw_aheads_preset = WHISPER_AHEADS_BASE;
        if (header[8] == 12 && header[9] == 12) contextOptions.dtw_aheads_preset = WHISPER_AHEADS_SMALL;
    }
    contextOptions.use_gpu = gpuDevice.has_value();
    contextOptions.gpu_device = gpuDevice.value_or(0);
    std::shared_ptr<whisper_context> context(
        whisper_init_with_params(&loader, contextOptions), whisper_free);
    if (!context && gpuDevice) {
        std::cerr << "Whisper GPU initialization failed, retrying on CPU\n";
        return openContext(model, std::nullopt, aligned);
    }
    if (!context) throw std::runtime_error("Cannot load speech model");
    if (aligned) finishAlignmentInit(context.get());
    return context;
}

static int audioWindow(whisper_context* ctx, std::size_t samples, int margin) {
    if (!margin) return 0;
    const int frames = (static_cast<int>(samples) + margin * 16 + 319) / 320;
    return std::min(whisper_n_audio_ctx(ctx), ((frames + 127) / 128) * 128);
}

RecognizerFactory loadSpeechModel(const std::filesystem::path& model, std::optional<int> gpuDevice) {
    auto context = openContext(model, gpuDevice, false);
    const auto threads = config::setting("OVERLAYTRANS_STT_THREADS", 4, 1, 24);
    // All recognizers share a single model and run on the pipeline's single STT worker.
    return [context, threads, detector = voiceDetector(model)](const std::string& language, int margin) -> Recognizer {
        if (language != "auto" && whisper_lang_id(language.c_str()) < 0)
            throw std::runtime_error("Unknown speech language");
        if (!whisper_is_multilingual(context.get()) && language != "en" && language != "auto")
            throw std::runtime_error("English-only model requires en or auto language");
        return [context, language, threads, margin, detector](std::span<const float> samples) -> std::string {
            validateSamples(samples);
            if (!voiceCandidate(detector,samples)) return {};
            auto options = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
            options.n_threads = threads;
            // Experimental only. Round up to a Vulkan-friendly bucket with acoustic margin.
            options.audio_ctx = audioWindow(context.get(), samples.size(), margin);
            options.language = language.c_str();
            options.translate = false;
            options.no_context = true;
            options.no_timestamps = true;
            options.print_special = false;
            options.print_progress = false;
            options.print_realtime = false;
            options.print_timestamps = false;
            const auto decode = [&] {
                if (whisper_full(context.get(), options, samples.data(), static_cast<int>(samples.size())) != 0)
                    throw std::runtime_error("Speech recognition failed");
                return decodedSpeech(context.get());
            };
            auto text = decode();
            // A short encoder window can cause the decoder to loop on clipped speech.
            // Retry locally once before any draft, history or external call is made.
            if (options.audio_ctx && options.audio_ctx < whisper_n_audio_ctx(context.get()) &&
                subtitle::collapseLoops(text)) {
                options.audio_ctx = 0;
                text = decode();
                subtitle::collapseLoops(text);
            }
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        };
    };
}

StreamingRecognizer loadAligned(const std::filesystem::path& model, std::optional<int> gpuDevice, int margin) {
    auto context = openContext(model, gpuDevice, true);
    if (!whisper_is_multilingual(context.get())) throw std::runtime_error("Japanese model required");
    const auto threads = config::setting("OVERLAYTRANS_STT_THREADS", 4, 1, 24);
    return [context, margin, threads, detector = voiceDetector(model), voiced = false,
            segment = std::uint64_t{}, locked = std::vector<int>{}, previous = std::vector<int>{}]
        (std::span<const float> samples, std::uint64_t id, bool final) mutable -> std::string {
        validateSamples(samples);
        if (segment != id) { segment = id; voiced = false; locked.clear(); previous.clear(); }
        // Each update extends the same audio prefix. Once voice was detected,
        // stop rescanning that prefix on every AlignAtt update.
        if (!voiced) voiced = voiceCandidate(detector,samples);
        if (!voiced) { previous.clear(); return {}; }
        auto* ctx = context.get();
        auto options = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        options.language = "ja";
        options.n_threads = threads;
        options.audio_ctx = audioWindow(ctx, samples.size(), margin);
        options.no_context = options.no_timestamps = options.single_segment = true;
        options.print_progress = options.print_realtime = options.print_timestamps = false;
        options.temperature_inc = 0;
        options.max_tokens = std::min(180, 16 + int(samples.size()/1000));
        options.logits_filter_callback_user_data = &locked;
        options.logits_filter_callback = [](whisper_context* modelCtx, whisper_state*,
                const whisper_token_data*, int pos, float* logits, void* ptr) {
            const auto& prefix = *static_cast<const std::vector<int>*>(ptr);
            if (size_t(pos) >= prefix.size()) return;
            std::fill_n(logits, whisper_n_vocab(modelCtx), -INFINITY);
            logits[prefix[pos]] = 0.f;
        };
        auto decode = [&]() {
            if (whisper_full(ctx, options, samples.data(), int(samples.size())) != 0)
                throw std::runtime_error("Aligned recognition failed");
            return decodedSpeech(ctx);
        };
        auto text = decode();
        if (subtitle::collapseLoops(text)) {
            if (!final) { previous.clear(); return {}; }
            if (options.audio_ctx) {
                options.audio_ctx = 0;
                text = decode();
                subtitle::collapseLoops(text);
            }
        }
        if (text.empty()) { previous.clear(); return {}; }
        if (!final) {
            std::vector<int> tokens{whisper_token_sot(ctx), whisper_token_lang(ctx, whisper_lang_id("ja")),
                                    whisper_token_transcribe(ctx), whisper_token_not(ctx)};
            constexpr int prompt = 4;
            for (int i = 0; i < whisper_full_n_segments(ctx); ++i)
                for (int j = 0; j < whisper_full_n_tokens(ctx, i); ++j) {
                    int token = whisper_full_get_token_id(ctx, i, j);
                    if (token >= 0 && token < whisper_token_eot(ctx)) tokens.push_back(token);
                }
            int count = int(tokens.size()) - prompt;
            // Do not freeze an unsupported first guess (especially on leading silence).
            std::vector<int> hypothesis(tokens.begin()+prompt, tokens.end());
            int agreed = int(std::mismatch(previous.begin(), previous.end(),
                hypothesis.begin(), hypothesis.end()).first - previous.begin());
            previous = std::move(hypothesis);
            if (agreed <= int(locked.size()) || count <= int(locked.size()) || !std::equal(locked.begin(), locked.end(), tokens.begin()+prompt))
                return {};
            tokens.push_back(whisper_token_eot(ctx));
            int width = 0, heads = 0;
            std::vector<float> attention;
            if (!attentionPass(ctx, tokens, threads, attention, width, heads)) return {};
            int stable = stableCount(attention, heads, width, int(tokens.size()), int(samples.size()/320),
                                     prompt-1, int(locked.size()), count);
            stable = std::min(stable, agreed);
            // Token boundaries can split a Japanese character.
            std::string prefix;
            size_t complete = 0;
            for (int i = 0; i < stable; ++i) {
                prefix += whisper_token_to_str(ctx, tokens[prompt+i]);
                if (prefix.size() == text.size() || (prefix.size() < text.size() &&
                    (static_cast<unsigned char>(text[prefix.size()]) & 0xc0) != 0x80)) complete = i+1;
            }
            if (!text.starts_with(prefix) || complete <= locked.size()) return {};
            locked.assign(tokens.begin()+prompt, tokens.begin()+prompt+complete);
            text.clear();
            for (auto token : locked) text += whisper_token_to_str(ctx, token);
            if (!containsText(text)) return {};
        }
        auto first = text.find_first_not_of(" \t\r\n");
        if (first == text.npos) return {};
        return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    };
}

std::string transcribe(const std::filesystem::path& model, std::span<const float> samples,
                       const std::string& language,
                          std::optional<int> gpuDevice) {
    validateSamples(samples);
    return loadRecognizer(model, language, gpuDevice)(samples);
}
}
