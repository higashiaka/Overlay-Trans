// Real-time local PCM replay. No credentials, provider calls or transcript logging required.
// align-full and early-full use AlignAtt with the full audio context. CUES.tsv receives recognized text, so keep it local:
// segment, revision, start_ms, end_ms, arrival_ms (audio clock), engine, final, source.
#include "overlaytrans/network/LivePipeline.h"
#include "../speech/Recording.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <utility>
#include <thread>
#include <iostream>

using namespace std::chrono_literals;
using namespace overlaytrans;

int main(int argc, char** argv) try {
    if (argc < 4 || argc > 6) throw std::runtime_error("live_replay MODEL WAV full|dynamic|align|align-full|early|early-full [REPEAT [CUES.tsv]]");
    const bool early = std::string_view(argv[3]).starts_with("early");
    const bool alignFull = std::string_view(argv[3]) == "align-full" || std::string_view(argv[3]) == "early-full";
    const bool align = early || alignFull || std::string_view(argv[3]) == "align";
    const int repeat = argc >= 5 ? std::stoi(argv[4]) : 3;
    const bool dynamic = !alignFull && std::string_view(argv[3]) != "full";
    std::ofstream cues;
    if (argc == 6) cues.open(argv[5], std::ios::binary);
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
    if (align) engines->aligned = speech::loadAligned(argv[1], 0, dynamic ? 2000 : 0);
    pipeline.start("replay", "hybrid", engines, options);
    const auto start = network::LivePipeline::Clock::now();
    auto next = start;
    std::uint64_t segment{}, before{};
    std::map<std::uint64_t, std::uint64_t> revisions;
    int drafts = 0, finals = 0;
    const auto push = [&](const auto& frame) {
        std::this_thread::sleep_until(next += 100ms);
        const auto event = pipeline.push("replay", frame).value();
        if (!event.cue) return;
        const auto& cue = *event.cue;
        // Translations of the previously displayed utterance may follow the next utterance.
        auto& revision = revisions[cue.segment];
        if (cue.revision <= revision || (cue.segment < segment && (cue.segment < before || cue.engine == "original")))
            throw std::runtime_error("Out of order");
        if (cue.segment > segment) before = std::exchange(segment, cue.segment);
        revision = cue.revision;
        drafts += cue.engine == "deepl";
        finals += cue.engine == "llm";
        if (!cues.is_open()) return;
        auto source = cue.text.source;
        std::replace_if(source.begin(), source.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
        cues << cue.segment << '\t' << cue.revision << '\t' << cue.startMs << '\t' << cue.endMs << '\t'
            << std::chrono::duration<double, std::milli>(network::LivePipeline::Clock::now() - start).count() << '\t'
            << cue.engine << '\t' << cue.final << '\t' << source << '\n';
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
