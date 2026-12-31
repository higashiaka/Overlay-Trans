#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace overlaytrans::speech {
// The decoder tensor is indexed by head, audio frame, query. Query i
// predicts token i+1. Ignore padded frames and withhold the first uncertain
// token and everything after it, even when a later peak points backwards.
inline int stableCount(std::span<const float> data, int heads, int width, int queries,
                       int frames, int first, int committed, int count) {
    if (frames <= 20 || frames > width || heads <= 0 || first < 0 || first + count > queries ||
        committed < 0 || count < committed || data.size() != size_t(heads) * width * queries)
        return committed;
    std::vector<float> sum(size_t(frames) * count), normalized(size_t(frames) * queries);
    for (int h = 0; h < heads; ++h) {
        for (int f = 0; f < frames; ++f) {
            const auto row = data.subspan((size_t(h) * width + f) * queries, queries);
            float mean = 0, variance = 0;
            for (float x : row) mean += x;
            mean /= queries;
            for (float x : row) variance += (x - mean) * (x - mean);
            const float scale = 1.f / std::sqrt(variance / queries + 1e-9f);
            if (!std::isfinite(scale)) return committed;
            for (int q = first + committed; q < first + count; ++q)
                normalized[f * queries + q] = (row[q] - mean) * scale;
        }
        for (int t = committed; t < count; ++t) {
            for (int f = 0; f < frames; ++f) {
                std::array<float, 7> window;
                for (int d = -3; d <= 3; ++d)
                    window[d + 3] = normalized[std::clamp(f + d, 0, frames - 1) * queries + first + t];
                std::nth_element(window.begin(), window.begin() + 3, window.end());
                sum[t * frames + f] += window[3];
            }
        }
    }
    for (int t = committed; t < count; ++t) {
        auto begin = sum.begin() + t * frames;
        auto [low, high] = std::minmax_element(begin, begin + frames);
        if (*high - *low < 1e-5f || high - begin >= frames - 20) return t;
    }
    return count;
}
}
