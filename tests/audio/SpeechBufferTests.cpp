#include "overlaytrans/audio/SpeechBuffer.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>

using overlaytrans::audio::SpeechBuffer;

namespace {
void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
SpeechBuffer::Settings live() {
    SpeechBuffer::Settings settings;
    settings.limit = 80;
    settings.endSilenceFrames = 4;
    settings.interimFrames = 0;
    settings.adaptive = true;
    return settings;
}
// Each frame carries its index so lost or repeated audio is visible.
std::vector<SpeechBuffer::Update> feed(SpeechBuffer& buffer, const std::vector<float>& levels) {
    std::vector<SpeechBuffer::Update> result;
    std::array<float, SpeechBuffer::frameSamples> frame{};
    for (std::size_t i = 0; i < levels.size(); ++i) {
        frame.fill(levels[i]);
        frame[0] = static_cast<float>(i) / 10000.f;
        auto update = buffer.push(frame, false);
        if (update.final) result.push_back(std::move(update));
    }
    return result;
}
int index(const SpeechBuffer::Update& update, std::size_t frame) {
    return static_cast<int>(update.samples[frame * SpeechBuffer::frameSamples] * 10000.f + .5f);
}
std::size_t length(const SpeechBuffer::Update& update) { return update.samples.size() / SpeechBuffer::frameSamples; }
}

int main() try {
    {   // Speech over music pauses every 3 s but never becomes silent.
        std::vector<float> levels;
        for (int n = 0; n < 5; ++n) {
            levels.insert(levels.end(), 30, .2f);
            levels.insert(levels.end(), 6, .05f);
        }
        SpeechBuffer buffer(live());
        const auto cues = feed(buffer, levels);
        check(cues.size() >= 4, "Missed pauses over music");
        for (const auto& cue : cues) check(cue.trailingFrames >= 3 && !cue.heldFrames, "Expected a natural ending");
    }
    {   // Without any pause, cut at the dip and keep every frame exactly once.
        std::vector<float> levels(200, .2f);
        levels[65] = .1f;
        SpeechBuffer buffer(live());
        const auto cues = feed(buffer, levels);
        check(cues.size() == 2 && length(cues[0]) == 66 && cues[0].heldFrames == 14, "Expected a cut at the dip");
        check(index(cues[1], 0) == 66, "Lost or repeated audio at the cut");
        check(cues[1].leadingFrames == 0, "Wrong start after the cut");
    }
    {   // Steady music has no contrast, so it must not turn into fragments.
        SpeechBuffer buffer(live());
        check(feed(buffer, std::vector<float>(240, .05f)).size() <= 3, "Fragmented steady music");
    }
    {   // Streaming recognition: never cut before audio that was already recognized.
        auto settings = live();
        settings.interimFrames = 10;
        SpeechBuffer buffer(settings);
        std::array<float, SpeechBuffer::frameSamples> frame{};
        std::size_t shown = 0;
        for (int i = 0; i < 80; ++i) {
            frame.fill(i == 55 ? .1f : .2f);
            const auto update = buffer.push(frame, true);
            if (!update.samples.empty() && !update.final) shown = length(update);
            if (update.final) check(length(update) > shown && shown >= 60, "Cut inside recognized audio");
        }
    }
    {   // Quiet speech in a silent room still ends normally.
        std::vector<float> levels(20, .03f);
        levels.insert(levels.end(), 10, 0.f);
        SpeechBuffer buffer(live());
        const auto cues = feed(buffer, levels);
        check(cues.size() == 1 && cues[0].trailingFrames == 4, "Changed ordinary silence");
    }
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
