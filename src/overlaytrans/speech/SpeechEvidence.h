#pragma once
#include <span>
#include <string_view>

namespace overlaytrans::speech {
// Three adjacent Silero windows (~96 ms) keep short interjections eligible. At .3 quiet
// replies pass; at .15 Whisper started to invent closing phrases over background music.
inline bool containsVoice(std::span<const float> probabilities) {
    int run = 0;
    for (float p : probabilities) {
        run = p >= .3f ? run + 1 : 0;
        if (run >= 3) return true;
    }
    return false;
}

inline bool containsText(std::string_view input) {
    while (!input.empty()) {
        const auto c = static_cast<unsigned char>(input.front());
        if (c < 128) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
            input.remove_prefix(1);
            continue;
        }
        bool skipped = false;
        for (std::string_view mark : {"！","？","…","。","、","〜","～","　","「","」","『","』","・","ー","♪","♫","（","）","，","．","—","‥"}) {
            if (input.starts_with(mark)) {
                input.remove_prefix(mark.size());
                skipped = true;
                break;
            }
        }
        if (!skipped) return true;
    }
    return false;
}
}
