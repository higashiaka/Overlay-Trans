#pragma once

#include <cstddef>
#include <vector>
#include <string>

namespace overlay_trans {

// Attention layout: [head][audio frame][query token], already softmaxed over audio.
// Query i predicts text token i+1, so first_query refers to the preceding query.
std::vector<int> alignatt_peaks(const std::vector<float>& attention, int queries,
    int audio_context, int heads, int content_frames, int first_query, int count);

// Stop at the first token attending to the trailing guard region. Never revise a committed prefix.
size_t alignatt_prefix(const std::vector<int>& peaks, size_t committed,
    int content_frames, int guard_frames, bool final);

// Byte BPE tokens may end inside a Unicode character; return the last complete token boundary.
size_t alignatt_utf8_prefix(const std::vector<std::string>& pieces, size_t accepted);

// Keep an ambiguous trailing word or clause for the next snapshot.
size_t alignatt_word_prefix(const std::vector<std::string>& pieces, size_t accepted,
    size_t committed, const std::string& language);

}  // namespace overlay_trans
