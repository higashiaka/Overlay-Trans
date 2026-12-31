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

// Background music can stay above any fixed threshold. Compare a pause with the recent
// background and speech levels instead. Zero means there is not enough contrast to judge.
float SpeechBuffer::pauseLevel(float rms) {
    constexpr std::size_t window = 80, minimum = 30;
    if (levels_.size() == window) levels_.erase(levels_.begin());
    levels_.push_back(rms);
    if (levels_.size() < minimum) return 0;
    auto sorted = levels_;
    std::sort(sorted.begin(), sorted.end());
    const float background = sorted[sorted.size() / 10], speech = sorted[sorted.size() * 9 / 10];
    if (speech < background * 2) return 0;
    return std::min(background * 1.5f, background + .2f * (speech - background));
}

// Out of room: cut at the quietest recent moment and keep the rest for the next utterance.
SpeechBuffer::Update SpeechBuffer::split() {
    const int count = static_cast<int>(loudness_.size());
    // Streaming recognition may already have committed text up to the last interim update.
    const int first = std::max(count - std::min(30, options_.limit / 3), lastUpdateFrame_ + 1);
    int cut = count - 1;
    for (int i = cut - 1; i >= first; --i)
        if (loudness_[i] < loudness_[cut]) cut = i;
    // The quiet frame itself ends the utterance.
    ++cut;
    Update result{{samples_.begin(), samples_.begin() + cut * frameSamples}, true, leadingFrames_, 0, count - cut};
    samples_.erase(samples_.begin(), samples_.begin() + cut * frameSamples);
    loudness_.erase(loudness_.begin(), loudness_.begin() + cut);
    const auto voiced = [&](float rms) { return rms >= std::max(options_.threshold, floor_ * 2.f); };
    speechFrames_ = static_cast<int>(std::count_if(loudness_.begin(), loudness_.end(), voiced));
    leadingFrames_ = static_cast<int>(std::find_if(loudness_.begin(), loudness_.end(), voiced) - loudness_.begin());
    quietFrames_ = static_cast<int>(std::find_if(loudness_.rbegin(), loudness_.rend(), voiced) - loudness_.rbegin());
    loudFrames_ = softFrames_ = lastUpdateFrame_ = hint_ = 0;
    return result;
}

SpeechBuffer::Update SpeechBuffer::push(std::span<const float, frameSamples> frame, bool interim) {
    constexpr int preRollFrames = 2;
    const auto rmsThreshold = std::max(options_.threshold, floor_ * 2.f);
    const auto energy = std::inner_product(frame.begin(), frame.end(), frame.begin(), 0.0f);
    const bool voiced = energy >= frameSamples * rmsThreshold * rmsThreshold;

    const float rms = std::sqrt(energy / frameSamples);
    if (options_.adaptive && !voiced && !speechFrames_) {
        // Only learn from quiet frames to avoid adapting to continuous speech.
        floor_ += .08f * (std::min(rms, options_.threshold * 1.5f) - floor_);
    }
    samples_.insert(samples_.end(), frame.begin(), frame.end());
    loudness_.push_back(rms);
    const float level = options_.adaptive ? pauseLevel(rms) : 0;
    if (voiced) {
        if (!speechFrames_) leadingFrames_ = static_cast<int>(samples_.size() / frameSamples) - 1;
        ++speechFrames_;
        quietFrames_ = 0;
    } else if (speechFrames_ == 0) {
        if (samples_.size() > preRollFrames * frameSamples) {
            samples_.erase(samples_.begin(), samples_.begin() + frameSamples);
            loudness_.erase(loudness_.begin());
        }
    } else {
        ++quietFrames_;
    }
    // Only end on relative quiet after speech stood out, so music alone is not cut into fragments.
    if (speechFrames_ && level > 0 && rms >= level) {
        ++loudFrames_;
        softFrames_ = 0;
    } else if (loudFrames_ && level > 0) ++softFrames_;
    else softFrames_ = 0;

    const auto frameCount = static_cast<int>(samples_.size() / frameSamples);
    // Accept a shorter pause in long utterances before a forced mid-word cut.
    int pause = frameCount >= (options_.adaptive ? 40 : 80) && options_.endSilenceFrames > 3
        ? 3 : options_.endSilenceFrames;
    if (options_.adaptive) {
        if (speechFrames_ <= 6) pause = std::max(pause, 5);
        else if (hint_ && hintAge_++ < 10) pause = std::clamp(pause + hint_, 3, 6);
    }
    const bool softEnd = loudFrames_ >= 4 && softFrames_ >= pause;
    const bool ended = quietFrames_ >= pause || softEnd;
    if (!ended && frameCount < options_.limit) {
        if (!interim || !options_.interimFrames || options_.limit - frameCount < 10 || !voiced || speechFrames_ < 8 || speechFrames_ < options_.minSpeechFrames || frameCount - lastUpdateFrame_ < options_.interimFrames)
            return {};
        lastUpdateFrame_ = frameCount;
        return {samples_, false, leadingFrames_, 0};
    }
    const bool enoughSpeech = speechFrames_ >= options_.minSpeechFrames;
    if (!ended && enoughSpeech && options_.adaptive) return split();
    const int trailing = std::max(quietFrames_, softEnd ? softFrames_ : 0);
    hint_ = 0;
    speechFrames_ = 0;
    quietFrames_ = 0;
    lastUpdateFrame_ = 0;
    loudFrames_ = softFrames_ = 0;
    loudness_.clear();
    auto utterance = std::exchange(samples_, {});
    return enoughSpeech ? Update{std::move(utterance), true, leadingFrames_, trailing} : Update{};
}
}
