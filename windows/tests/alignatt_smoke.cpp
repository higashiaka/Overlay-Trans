#include "inference/speech_recognizer.h"
#include "capture/audio_file_reader.h"
#include <algorithm>
#include <cstdio>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    using namespace overlay_trans;
    if (argc != 3) { std::fprintf(stderr, "usage: overlay_alignatt_smoke MODEL AUDIO\n"); return 2; }
    SpeechRecognizer recognizer;
    SttConfig config;
    config.language = "en";
    config.use_gpu = false;
    config.audio_context = 384;
    config.alignatt = true;
    if (!recognizer.init(argv[1], config)) return 1;
    AudioFileReader reader;
    if (!reader.open(argv[2], 16000, 1)) { std::fprintf(stderr, "%s\n", reader.last_error().c_str()); return 1; }
    std::vector<float> samples(6 * 16000);
    const auto count = reader.read(samples.data(), samples.size());
    samples.resize(count);
    if (count < 3 * 16000) return 1;
    std::string complete;
    size_t partials = 0;
    for (size_t end = 16000; end < count; end += 16000) {
        const auto delta = recognizer.transcribe_incremental(std::span<const float>(samples).first(end), 1, false);
        std::printf("%zu ms: [%s]\n", end / 16, delta.c_str());
        if (!delta.empty()) ++partials;
        complete += delta;
    }
    complete += recognizer.transcribe_incremental(samples, 1, true);
    std::printf("final: %s\n", complete.c_str());
    if (partials == 0 || complete.empty()) { std::fprintf(stderr, "No incremental output\n"); return 1; }
    // Same complete snapshot cannot re-emit already committed text.
    if (!recognizer.transcribe_incremental(samples, 1, true).empty()) return 1;
    // A new utterance must release the state and recognize the same audio again.
    const auto restarted = recognizer.transcribe_incremental(samples, 2, true);
    if (restarted.empty()) return 1;
    std::puts("AlignAtt model smoke passed");
}
