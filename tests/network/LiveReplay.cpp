// Real-time local PCM replay. No credentials, provider calls or transcript logging required.
#include "overlaytrans/network/LivePipeline.h"
#include "../speech/Recording.h"
#include <array>
#include <algorithm>
#include <thread>
#include <iostream>

using namespace std::chrono_literals;
using namespace overlaytrans;

int main(int argc, char** argv) try {
    if (argc < 4 || argc > 5) throw std::runtime_error("live_replay MODEL WAV full|dynamic|align|early [REPEAT]");
    const bool early = std::string_view(argv[3]) == "early";
    const bool align = early || std::string_view(argv[3]) == "align";
    const int repeat = argc == 5 ? std::stoi(argv[4]) : 3;
    const bool dynamic = std::string_view(argv[3]) != "full";
    const auto samples = loadRecording(argv[2]);
    network::LiveOptions options;
    options.logLevel = 1;
    options.align = align;
    options.early = early;
    options.speech.limit = 80;
    options.speech.endSilenceFrames = 4;
    options.speech.interimFrames = align ? 10 : 0;
    options.speech.adaptive = true;
    auto recognize = align ? speech::Recognizer{} : speech::loadSpeechModel(argv[1], 0)("ja", dynamic ? 2000 : 0);
    network::LivePipeline pipeline({}, {}, false);
    auto engines = std::make_shared<network::LiveEngines>(network::LiveEngines{
        recognize, [](auto&) { std::this_thread::sleep_for(385ms); return "draft"; },
        [](auto&) { std::this_thread::sleep_for(1683ms); return translation::Refinement{"final"}; },
        "hybrid"});
    if (align) engines->aligned = speech::loadAligned(argv[1], 0, 2000);
    pipeline.start("replay", "hybrid", engines, options);
    auto next = network::LivePipeline::Clock::now();
    std::uint64_t segment{}, revision{};
    int drafts = 0, finals = 0;
    const auto push = [&](const auto& frame) {
        std::this_thread::sleep_until(next += 100ms);
        const auto event = pipeline.push("replay", frame).value();
        if (!event.cue) return;
        const auto& cue = *event.cue;
        if (cue.segment < segment || (cue.segment == segment && cue.revision <= revision))
            throw std::runtime_error("Out of order");
        segment = cue.segment;
        revision = cue.revision;
        drafts += cue.engine == "deepl";
        finals += cue.engine == "llm";
    };
    std::array<float, 1600> frame{};
    for (int n = 0; n < repeat; ++n) {
        for (std::size_t at = 0; at < samples.size(); at += frame.size()) {
            frame.fill(0);
            std::copy_n(samples.begin() + at, std::min(frame.size(), samples.size() - at), frame.begin());
            push(frame);
        }
        frame.fill(0);
        for (int i = 0; i < 10; ++i) push(frame);
    }
    for (int i = 0; i < 40; ++i) push(frame);
    std::cout << pipeline.metrics("replay").value() << std::endl;
    return drafts && finals ? 0 : 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return 1;
}
