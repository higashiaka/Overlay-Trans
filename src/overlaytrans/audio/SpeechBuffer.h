#pragma once

#include <span>
#include <vector>

namespace overlaytrans::audio {
// Accepts 100 ms frames of normalized mono audio at 16 kHz.
class SpeechBuffer {
public:
    static constexpr int maxFrames = 250;
    static constexpr int frameSamples = 1600;

    struct Settings {
        int endSilenceFrames = 5, minSpeechFrames = 2, limit = maxFrames;
        float threshold = .006f;
        int interimFrames = 25;
        bool adaptive = false;
        static Settings environment();
    };
    SpeechBuffer() = default;
    explicit SpeechBuffer(Settings options) : options_(options) {}
    struct Update {
        std::vector<float> samples;
        bool final = false;
        int leadingFrames = 0;
        int trailingFrames = 0;
        int heldFrames = 0; // Received after this utterance and kept for the next one.
    };

    // Interim hypotheses leave the utterance intact until a pause or the model input limit.
    // A recent interim transcript can qualify a pause, never force a cut during speech.
    void boundaryHint(int adjustment) { hint_ = adjustment; hintAge_ = 0; }
    Update push(std::span<const float, frameSamples> frame, bool interim = true);

private:
    float pauseLevel(float rms);
    Update split();
    Settings options_;
    std::vector<float> samples_;
    int hint_ = 0, hintAge_ = 0;
    float floor_ = 0;
    std::vector<float> levels_; // RMS of the last 8 s.
    std::vector<float> loudness_; // RMS of each buffered frame.
    int loudFrames_ = 0, softFrames_ = 0;
    int leadingFrames_ = 0;
    int speechFrames_ = 0;
    int quietFrames_ = 0;
    int lastUpdateFrame_ = 0;
};
}
