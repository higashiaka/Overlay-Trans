#include "inference/recognition_worker.h"
#include "inference/speech_recognizer.h"
#include "audio/vad_segmenter.h"
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <tuple>
#include <vector>

#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "FAIL line %d\n", __LINE__); std::exit(1); } } while (false)

namespace {
std::mutex gate;
std::condition_variable changed;
bool entered = false, release = false;
std::vector<std::tuple<uint64_t, bool, size_t>> calls;
}

// The worker is real; only inference is controlled so backlog/coalescing is deterministic.
namespace overlay_trans {
struct SpeechRecognizer::Impl {};
SpeechRecognizer::SpeechRecognizer() : impl_(std::make_unique<Impl>()) {}
SpeechRecognizer::~SpeechRecognizer() = default;
bool SpeechRecognizer::alignatt_enabled() const { return true; }
std::string SpeechRecognizer::transcribe(std::span<const float>, std::stop_token) { std::abort(); }
std::string SpeechRecognizer::transcribe_incremental(std::span<const float> samples, uint64_t id,
                                                     bool final, std::stop_token) {
    std::unique_lock lock(gate);
    calls.emplace_back(id, final, samples.size());
    entered = true;
    changed.notify_all();
    if (calls.size() == 1) CHECK(changed.wait_for(lock, std::chrono::seconds(10), [] { return release; }));
    return std::to_string(samples.size());
}
}

int main() {
    using namespace overlay_trans;
    SpeechRecognizer recognizer;
    std::vector<std::string> text;
    std::vector<uint32_t> gaps;
    std::vector<int64_t> timestamps;
    std::vector<uint64_t> stream_ids;
    RecognitionWorker worker(recognizer, [&](const RecognizedSpeech& speech) {
        text.push_back(speech.text);
        gaps.push_back(speech.silence_before_ms);
        timestamps.push_back(speech.source_ended_at_ms);
        stream_ids.push_back(speech.stream_id);
        CHECK(speech.audio_session == "session");
    });
    std::vector<float> samples(64, 0.5f);
    worker.submit_update({.samples = std::span<const float>(samples).first(16), .stream_id = 1}, "session", 1000);
    {
        std::unique_lock lock(gate);
        CHECK(changed.wait_for(lock, std::chrono::seconds(10), [] { return entered; }));
    }
    worker.submit_update({.samples = std::span<const float>(samples).first(32), .stream_id = 1}, "session", 2000);
    worker.submit_update({.samples = std::span<const float>(samples).first(48), .stream_id = 1}, "session", 3000);
    worker.submit({.samples = samples, .stream_id = 1}, "session", 4000);
    worker.submit({.samples = std::span<const float>(samples).first(32), .silence_before_ms = 500, .stream_id = 2}, "session", 5000);
    {
        std::lock_guard lock(gate);
        release = true;
        changed.notify_all();
    }
    worker.wait_until_idle();
    CHECK(calls.size() == 4);
    CHECK(calls[0] == std::make_tuple(uint64_t{1}, false, size_t{16}));
    CHECK(calls[1] == std::make_tuple(uint64_t{1}, false, size_t{48}));
    CHECK(calls[2] == std::make_tuple(uint64_t{1}, true, size_t{64}));
    CHECK(calls[3] == std::make_tuple(uint64_t{2}, true, size_t{32}));
    CHECK(text == std::vector<std::string>({"16", "48", "64", "32"}));
    CHECK(gaps == std::vector<uint32_t>({SpeechSegment::NO_PREVIOUS_SEGMENT, 0, 0, 500}));
    CHECK(timestamps == std::vector<int64_t>({1000, 3000, 4000, 5000}));
    CHECK(stream_ids == std::vector<uint64_t>({1, 1, 1, 2}));
    std::puts("Recognition streaming queue tests passed");
}
