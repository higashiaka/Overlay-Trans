#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace overlaytrans::subtitle {
// Match within one hypothesis only. Compare complete UTF-8 characters while
// retaining original byte offsets so punctuation and the suffix survive edits.
inline bool collapseLoops(std::string& text) {
    if (text.size() < 12 || text.size() > 8192) return false;
    struct Glyph { std::string_view value; std::size_t offset; };
    std::vector<Glyph> glyphs;
    const std::string_view input(text);
    for (std::size_t i = 0; i < input.size();) {
        const auto start = i++;
        while (i < input.size() && (static_cast<unsigned char>(input[i]) & 0xc0) == 0x80) ++i;
        const auto c = input.substr(start, i - start);
        if (c.size() == 1 && std::string_view(" \r\n\t,.!?").find(c) != std::string_view::npos) continue;
        if (c == "\xe3\x80\x82" || c == "\xe3\x80\x81" || c == "\xef\xbc\x81" || c == "\xef\xbc\x9f" || c == "\xe2\x80\xa6") continue;
        glyphs.push_back({c, start});
    }
    const auto n = glyphs.size();
    // For each period, a streak of (copies - 1) * period equal pairs proves
    // adjacent copies. Avoid repeated substring allocation and unbounded retries.
    std::size_t first = n, last = n, unit = 0;
    for (std::size_t period = 1; period <= std::min<std::size_t>(256, n / 2); ++period) {
        const auto copies = period == 1 ? 20u : period == 2 ? 7u : period == 3 ? 4u : 3u;
        std::size_t streak = 0;
        for (std::size_t i = period; i <= n; ++i) {
            if (i < n && glyphs[i].value == glyphs[i - period].value) {
                ++streak;
                continue;
            }
            const auto count = 1 + streak / period;
            const auto start = i - streak - period;
            // Only collapse two copies if the entire long sentence is doubled.
            const bool doubled = period >= 10 && n == 2 * period && streak == period;
            if ((count >= copies || doubled) && (count - 1) * period > last - first) {
                first = start;
                last = start + (count - 1) * period;
                unit = period;
            }
            streak = 0;
        }
    }
    if (!unit) return false;
    // A short interjection repeated a few times can also match a multiple
    // of its true period. Keep it until the short-unit threshold is reached.
    for (std::size_t k = 1; k < unit && k <= 3; ++k) {
        if (unit % k != 0) continue;
        std::size_t j = k;
        while (j < unit && glyphs[first + j].value == glyphs[first + j - k].value) ++j;
        if (j == unit) return false;
    }
    text.erase(glyphs[first].offset, glyphs[last].offset - glyphs[first].offset);
    return true;
}
}
