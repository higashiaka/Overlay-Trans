#include "SpeechBuffer.h"

#include "overlaytrans/config/Settings.h"
#include <numeric>
#include <cmath>
#include <algorithm>
#include <utility>

namespace overlaytrans::audio {
SpeechBuffer::Settings SpeechBuffer::Settings::environment() {
    Settings settings;
    settings.limit = config::setting("OVERLAYTRANS_MAX_FRAMES", 250, 10, maxFrames);
    settings.endSilenceFrames = config::setting("OVERLAYTRANS_SILENCE_FRAMES", 5, 1, settings.limit - 3);
    settings.minSpeechFrames = config::setting("OVERLAYTRANS_MIN_SPEECH_FRAMES", 2, 1, settings.limit - 2);
    settings.threshold = config::setting("OVERLAYTRANS_RMS", .006f, .00001f, 1.f);
    return settings;
}

SpeechBuffer::Update SpeechBuffer::push(std::span<const float, frameSamples> frame, bool interim) {
    constexpr int preRollFrames = 2;
    const auto rmsThreshold = std::max(options_.threshold, floor_ * 2.f);
    const auto energy = std::inner_product(frame.begin(), frame.end(), frame.begin(), 0.0f);
    const bool voiced = energy >= frameSamples * rmsThreshold * rmsThreshold;

    if (options_.adaptive && !voiced && !speechFrames_) {
        // Only learn from quiet frames to avoid adapting to continuous speech.
        const float rms = std::sqrt(energy / frameSamples);
        floor_ += .08f * (std::min(rms, options_.threshold * 1.5f) - floor_);
    }
    samples_.insert(samples_.end(), frame.begin(), frame.end());
    if (voiced) {
        if (!speechFrames_) leadingFrames_ = static_cast<int>(samples_.size() / frameSamples) - 1;
        ++speechFrames_;
        quietFrames_ = 0;
    } else if (speechFrames_ == 0) {
        if (samples_.size() > preRollFrames * frameSamples)
            samples_.erase(samples_.begin(), samples_.begin() + frameSamples);
    } else {
        ++quietFrames_;
    }

    const auto frameCount = static_cast<int>(samples_.size() / frameSamples);
    // Accept a shorter pause in long utterances before a forced mid-word cut.
    int pause = frameCount >= (options_.adaptive ? 40 : 80) && options_.endSilenceFrames > 3
        ? 3 : options_.endSilenceFrames;
    if (options_.adaptive) {
        if (speechFrames_ <= 6) pause = std::max(pause, 5);
        else if (hint_ && hintAge_++ < 10) pause = std::clamp(pause + hint_, 3, 6);
    }
    const bool ended = quietFrames_ >= pause;
    if (!ended && frameCount < options_.limit) {
        if (!interim || !options_.interimFrames || options_.limit - frameCount < 10 || !voiced || speechFrames_ < 8 || speechFrames_ < options_.minSpeechFrames || frameCount - lastUpdateFrame_ < options_.interimFrames)
            return {};
        lastUpdateFrame_ = frameCount;
        return {samples_, false, leadingFrames_, 0};
    }
    const bool enoughSpeech = speechFrames_ >= options_.minSpeechFrames;
    const int trailing = quietFrames_;
    hint_ = 0;
    speechFrames_ = 0;
    quietFrames_ = 0;
    lastUpdateFrame_ = 0;
    auto utterance = std::exchange(samples_, {});
    if (!ended && enoughSpeech && options_.adaptive)
        samples_.assign(utterance.end() - frameSamples, utterance.end());
    return enoughSpeech ? Update{std::move(utterance), true, leadingFrames_, trailing} : Update{};
}
}
