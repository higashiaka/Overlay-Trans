// Compares endpoint settings on recorded speech without waiting for real time.
// Endpointing depends only on 100 ms frames, so queueing is computed from measured inference time.
// Output is TSV: config, file, segment, start_ms, end_ms, from_end_ms, infer_ms, forced, text.
#include "overlaytrans/audio/SpeechBuffer.h"
#include "overlaytrans/speech/Transcribe.h"
#include "Recording.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace overlaytrans;

int main(int argc, char** argv) try {
    if (argc < 4) throw std::runtime_error("segment_replay MODEL SILENCE:MARGIN[,SILENCE:MARGIN...] RECORDING...");
    const auto load = speech::loadSpeechModel(argv[1], 0);
    const std::string configs = argv[2];
    for (std::size_t from = 0; from < configs.size();) {
        const auto comma = std::min(configs.find(',', from), configs.size());
        const auto config = configs.substr(from, comma - from);
        from = comma + 1;
        const auto colon = config.find(':');
        if (colon == config.npos) throw std::runtime_error("Expected SILENCE:MARGIN");
        const auto recognize = load("ja", std::stoi(config.substr(colon + 1)));
        recognize(std::vector<float>(16000, .01f)); // Exclude one-time GPU setup.
        for (int i = 3; i < argc; ++i) {
            const auto samples = loadRecording(argv[i]);
            audio::SpeechBuffer::Settings settings; // Extension defaults, not the environment.
            settings.limit = 80;
            settings.adaptive = true;
            settings.interimFrames = 0;
            settings.endSilenceFrames = std::stoi(config.substr(0, colon));
            audio::SpeechBuffer buffer(settings);
            std::array<float, audio::SpeechBuffer::frameSamples> frame{};
            double available = 0;
            int segment = 0;
            const auto frames = samples.size() / frame.size() + 10;
            for (std::size_t n = 0; n < frames; ++n) {
                frame.fill(0);
                const auto at = n * frame.size();
                if (at < samples.size())
                    std::copy_n(samples.begin() + at, std::min(frame.size(), samples.size() - at), frame.begin());
                const auto update = buffer.push(frame, false);
                if (!update.final) continue;
                const auto begin = std::chrono::steady_clock::now();
                auto text = recognize(update.samples);
                const auto infer = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - begin).count();
                std::replace_if(text.begin(), text.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
                const double now = static_cast<double>(n + 1) * 100;
                available = std::max(available, now) + infer;
                const auto count = static_cast<double>(update.samples.size() / frame.size());
                const double last = now - update.heldFrames * 100;
                const double end = last - update.trailingFrames * 100;
                std::cout << config << '\t' << std::filesystem::path(argv[i]).stem().string() << '\t' << ++segment
                    << '\t' << last - (count - update.leadingFrames) * 100 << '\t' << end << '\t' << available - end
                    << '\t' << infer << '\t' << (update.trailingFrames == 0) << '\t' << text << std::endl;
            }
        }
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
