#include "inference/alignatt_policy.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(value) do { if (!(value)) { std::fprintf(stderr, "FAIL line %d\n", __LINE__); std::exit(1); } } while (false)

int main() {
    using namespace overlay_trans;
    const int queries = 3, frames = 32, heads = 2, content = 24;
    std::vector<float> attention(queries * frames * heads, 0.01f);
    for (int h = 0; h < heads; ++h) {
        for (int f = 0; f < frames; ++f) {
            const int query = f < 8 ? 0 : f < 16 ? 2 : 1;
            attention[(h * frames + f) * queries + query] = 0.9f;
        }
    }
    auto peaks = alignatt_peaks(attention, queries, frames, heads, content, 0, 2);
    CHECK(peaks.size() == 2);
    CHECK(peaks[0] < 8);
    CHECK(peaks[1] >= 16 && peaks[1] < content); // padding must be excluded
    CHECK(alignatt_peaks(attention, queries, frames, heads, content, 1, 1) == std::vector<int>({peaks[1]}));
    CHECK(alignatt_prefix(peaks, 0, content, 8, false) == 1);
    CHECK(alignatt_prefix(peaks, 1, content, 8, false) == 1);
    CHECK(alignatt_prefix(peaks, 1, content, 8, true) == 2);
    CHECK(alignatt_prefix({22, 2, 3}, 0, content, 8, false) == 0); // do not skip an unsafe token
    CHECK(alignatt_prefix({22, 2, 3}, 1, content, 8, false) == 3); // committed text cannot retract
    CHECK(alignatt_prefix({-1, 2}, 0, content, 8, false) == 0);
    CHECK(alignatt_prefix({2}, 0, 2, 20, false) == 0);
    CHECK(alignatt_peaks(attention, queries, frames, heads, content, 2, 2).empty());
    std::fill(attention.begin(), attention.end(), 0.1f);
    peaks = alignatt_peaks(attention, queries, frames, heads, content, 0, 2);
    CHECK(peaks == std::vector<int>({-1, -1}));
    attention[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(alignatt_peaks(attention, queries, frames, heads, content, 0, 2) == std::vector<int>({-1, -1}));
    const std::vector<std::string> japanese = {"\xE3", "\x81", "\x82", "!"};
    CHECK(alignatt_utf8_prefix(japanese, 1) == 0);
    CHECK(alignatt_utf8_prefix(japanese, 2) == 0);
    CHECK(alignatt_utf8_prefix(japanese, 3) == 3);
    CHECK(alignatt_utf8_prefix(japanese, 4) == 4);
    CHECK(alignatt_utf8_prefix({"a", "\xED\xA0\x80"}, 2) == 1); // invalid surrogate
    CHECK(alignatt_utf8_prefix({"\xF0\x9F", "\x98\x80"}, 1) == 0);
    CHECK(alignatt_utf8_prefix({"\xF0\x9F", "\x98\x80"}, 2) == 2);
    CHECK(alignatt_word_prefix({"trans", "lation", " starts"}, 1, 0, "en") == 0);
    CHECK(alignatt_word_prefix({"trans", "lation", " starts"}, 2, 0, "en") == 2);
    CHECK(alignatt_word_prefix({"translation", " starts"}, 2, 1, "en") == 1);
    CHECK(alignatt_word_prefix({"I", " don", "'t", " know"}, 2, 0, "en") == 1);
    CHECK(alignatt_word_prefix({"わかん", "ない", "。"}, 1, 0, "ja") == 0);
    CHECK(alignatt_word_prefix({"わかん", "ない", "。", "次"}, 4, 0, "ja") == 3);
    CHECK(alignatt_word_prefix({"translation", " starts"}, 2, 0, "de") == 2);
    std::puts("AlignAtt policy tests passed");
}
