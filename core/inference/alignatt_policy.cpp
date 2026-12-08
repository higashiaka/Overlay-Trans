#include "alignatt_policy.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace overlay_trans {

std::vector<int> alignatt_peaks(const std::vector<float>& attention, int queries,
    int audio_context, int heads, int content_frames, int first_query, int count) {
    if (queries <= 0 || heads <= 0 || content_frames <= 0 || content_frames > audio_context ||
        first_query < 0 || count < 0 || first_query + count > queries ||
        attention.size() != size_t(queries) * audio_context * heads) return {};

    std::vector<int> peaks(count, -1);
    std::vector<float> normalized(size_t(count) * content_frames * heads);
    // Standardize over query tokens for each head/frame, as in Whisper alignment.
    for (int h = 0; h < heads; ++h) {
        for (int f = 0; f < content_frames; ++f) {
            const float* row = attention.data() + (size_t(h) * audio_context + f) * queries;
            double mean = 0, variance = 0;
            for (int q = 0; q < queries; ++q) {
                if (!std::isfinite(row[q])) return std::vector<int>(count, -1);
                mean += row[q];
            }
            mean /= queries;
            for (int q = 0; q < queries; ++q) variance += (row[q] - mean) * (row[q] - mean);
            const double deviation = std::sqrt(variance / queries + 1e-9);
            for (int t = 0; t < count; ++t) {
                normalized[(size_t(h) * count + t) * content_frames + f] =
                    static_cast<float>((row[first_query + t] - mean) / deviation);
            }
        }
    }
    // Seven-frame median filter in time, reflection padding, then average alignment heads.
    for (int t = 0; t < count; ++t) {
        float best = -std::numeric_limits<float>::infinity();
        float worst = std::numeric_limits<float>::infinity();
        for (int f = 0; f < content_frames; ++f) {
            float score = 0;
            for (int h = 0; h < heads; ++h) {
                float window[7];
                for (int k = -3; k <= 3; ++k) {
                    int frame = f + k;
                    if (content_frames == 1) frame = 0;
                    while (frame < 0 || frame >= content_frames) {
                        frame = frame < 0 ? -frame : 2 * content_frames - frame - 2;
                    }
                    window[k + 3] = normalized[(size_t(h) * count + t) * content_frames + frame];
                }
                std::nth_element(window, window + 3, window + 7);
                score += window[3] / heads;
            }
            if (!std::isfinite(score)) { peaks[t] = -1; break; }
            worst = std::min(worst, score);
            if (score > best) { best = score; peaks[t] = f; }
        }
        if (best - worst <= 1e-6f) peaks[t] = -1; // uniform/invalid attention cannot establish alignment
    }
    return peaks;
}

size_t alignatt_prefix(const std::vector<int>& peaks, size_t committed,
    int content_frames, int guard_frames, bool final) {
    if (committed > peaks.size()) return committed;
    if (final) return peaks.size();
    size_t end = committed;
    while (end < peaks.size() && peaks[end] >= 0 &&
           peaks[end] < content_frames - guard_frames) ++end;
    return end;
}

size_t alignatt_utf8_prefix(const std::vector<std::string>& pieces, size_t accepted) {
    size_t boundary = 0;
    int remaining = 0;
    unsigned char low = 0x80, high = 0xBF;
    for (size_t i = 0; i < std::min(accepted, pieces.size()); ++i) {
        for (unsigned char byte : pieces[i]) {
            if (remaining) {
                if (byte < low || byte > high) return boundary;
                low = 0x80; high = 0xBF;
                --remaining;
            } else if (byte < 0x80) {
                continue;
            } else if (byte >= 0xC2 && byte <= 0xDF) {
                remaining = 1;
            } else if (byte >= 0xE0 && byte <= 0xEF) {
                remaining = 2;
                low = byte == 0xE0 ? 0xA0 : 0x80;
                high = byte == 0xED ? 0x9F : 0xBF;
            } else if (byte >= 0xF0 && byte <= 0xF4) {
                remaining = 3;
                low = byte == 0xF0 ? 0x90 : 0x80;
                high = byte == 0xF4 ? 0x8F : 0xBF;
            } else return boundary;
        }
        if (remaining == 0) boundary = i + 1;
    }
    return boundary;
}

size_t alignatt_word_prefix(const std::vector<std::string>& pieces, size_t accepted,
    size_t committed, const std::string& language) {
    if (language != "en" && language != "ja") return accepted;
    const auto is_space = [](char value) {
        return value == ' ' || value == '\t' || value == '\r' || value == '\n';
    };
    size_t boundary = committed;
    std::string prefix;
    const auto ends_with = [&](const std::string& suffix) {
        return prefix.size() >= suffix.size() &&
            prefix.compare(prefix.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    for (size_t i = 0; i < accepted; ++i) {
        prefix += pieces[i];
        if (i < committed || prefix.empty()) continue;
        const char trailing = prefix.back();
        const bool punctuation = trailing == '.' || trailing == '!' || trailing == '?';
        const bool japanese_punctuation = language == "ja" &&
            (ends_with("\u3002") || ends_with("\u3001") || ends_with("\uFF01") || ends_with("\uFF1F"));
        const bool english_space = language == "en" && i + 1 < pieces.size() &&
            !pieces[i + 1].empty() && is_space(pieces[i + 1].front());
        if (punctuation || japanese_punctuation || english_space ||
            (language == "en" && is_space(trailing))) {
            boundary = i + 1;
        }
    }
    return boundary;
}

}  // namespace overlay_trans
