#include "audio/vad_segmenter.h"
#include <whisper.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Exercise the real segmenter with repeatable VAD probabilities, without a model.
struct whisper_vad_context { std::vector<float> probabilities; };
whisper_vad_context_params whisper_vad_default_context_params() { return {}; }
whisper_vad_context* whisper_vad_init_from_file_with_params(const char*, whisper_vad_context_params) {
    return new whisper_vad_context;
}
void whisper_vad_free(whisper_vad_context* context) { delete context; }
void whisper_vad_reset_state(whisper_vad_context*) {}
bool whisper_vad_detect_speech_no_reset(whisper_vad_context* context, const float* samples, int count) {
    context->probabilities.clear();
    for (int i = 0; i < count; i += 512) context->probabilities.push_back(samples[i]);
    return true;
}
float* whisper_vad_probs(whisper_vad_context* context) { return context->probabilities.data(); }
namespace overlay_trans { void quiet_whisper_log() {} }

#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "FAIL line %d\n", __LINE__); std::exit(1); } } while (false)

int main() {
    using namespace overlay_trans;
    for (const uint32_t buffer_ms : {1000u, 3000u, 6000u}) {
        VadSegmenter vad;
        VadConfig config;
        config.max_speech_ms = buffer_ms;
        config.speech_pad_ms = 0;
        config.forced_cut_lookback_ms = std::min(1500u, buffer_ms / 2);
        std::vector<float> emitted;
        size_t cuts = 0;
        const size_t limit = ((buffer_ms * 16 + 511) / 512) * 512;
        CHECK(vad.init("unused", config, {.on_segment = [&](const SpeechSegment& segment) {
            CHECK(segment.samples.size() <= limit);
            if (cuts == 0) CHECK(segment.samples.size() == limit); // newest equal minimum
            else CHECK(segment.silence_before_ms == 0);
            emitted.insert(emitted.end(), segment.samples.begin(), segment.samples.end());
            ++cuts;
        }}));
        std::vector<float> input(limit * 3, 0.9f);
        // Feed arbitrary transport boundaries, including partial VAD windows.
        for (size_t i = 0; i < input.size(); i += 713) {
            vad.process(input.data() + i, std::min(size_t{713}, input.size() - i));
        }
        vad.flush();
        CHECK(cuts == 3);
        CHECK(emitted == input); // no lost or duplicated audio at forced cuts
    }

    // A weaker boundary retains its suffix; flush must deliver it exactly once.
    VadSegmenter vad;
    VadConfig config;
    config.speech_pad_ms = 0;
    config.max_speech_ms = 1024;
    config.forced_cut_lookback_ms = 512;
    std::vector<float> emitted;
    size_t first_cut = 0;
    CHECK(vad.init("unused", config, {.on_segment = [&](const SpeechSegment& segment) {
        if (emitted.empty()) first_cut = segment.samples.size();
        emitted.insert(emitted.end(), segment.samples.begin(), segment.samples.end());
    }}));
    std::vector<float> input(16384, 0.9f);
    std::fill(input.begin() + 24 * 512, input.begin() + 25 * 512, 0.3f);
    vad.process(input.data(), input.size());
    vad.flush();
    CHECK(first_cut == 25 * 512);
    CHECK(emitted == input);

    // The short-tail exception must not admit a standalone short noise burst after reset.
    vad.reset();
    emitted.clear();
    std::vector<float> short_burst(7 * 512, 0.9f);
    vad.process(short_burst.data(), short_burst.size());
    vad.flush();
    CHECK(emitted.empty());

    // Streaming snapshots are cumulative, finalization keeps the same ID, and reset starts a new ID.
    VadSegmenter streaming;
    config.max_speech_ms = 3000;
    config.stream_interval_ms = 1000;
    config.early_silence_ms = 0;
    uint64_t active_id = 0, final_id = 0;
    size_t previous_size = 0, updates = 0;
    CHECK(streaming.init("unused", config, {
        .on_segment = [&](const SpeechSegment& segment) { final_id = segment.stream_id; },
        .on_update = [&](const SpeechSegment& segment) {
            if (active_id) CHECK(segment.stream_id == active_id);
            active_id = segment.stream_id;
            CHECK(segment.samples.size() > previous_size);
            previous_size = segment.samples.size();
            ++updates;
        }}));
    std::vector<float> continuous(80 * 512, 0.9f);
    streaming.process(continuous.data(), continuous.size());
    CHECK(updates == 2);
    streaming.flush();
    CHECK(final_id == active_id && active_id != 0);
    const uint64_t old_id = active_id;
    streaming.reset();
    active_id = 0;
    previous_size = 0;
    streaming.process(continuous.data(), continuous.size());
    CHECK(active_id > old_id);

    VadSegmenter bounded;
    config.forced_cut_lookback_ms = 1500;
    size_t last_snapshot = 0, finals = 0;
    emitted.clear();
    CHECK(bounded.init("unused", config, {
        .on_segment = [&](const SpeechSegment& segment) {
            CHECK(segment.samples.size() >= last_snapshot);
            last_snapshot = 0;
            emitted.insert(emitted.end(), segment.samples.begin(), segment.samples.end());
            ++finals;
        },
        .on_update = [&](const SpeechSegment& segment) { last_snapshot = segment.samples.size(); }}));
    continuous.assign(200 * 512, 0.9f);
    // A weak point older than the most recent snapshot must not move committed audio to the next ID.
    std::fill(continuous.begin() + 50 * 512, continuous.begin() + 51 * 512, 0.3f);
    bounded.process(continuous.data(), continuous.size());
    bounded.flush();
    CHECK(finals >= 2);
    CHECK(emitted == continuous);
    std::puts("VAD buffer tests passed");
}
