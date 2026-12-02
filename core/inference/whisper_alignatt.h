#pragma once
#include <whisper.h>
#include <vector>

WHISPER_API whisper_context* overlay_whisper_alignatt_init(const char* path, whisper_context_params params);

// Project-owned adapter to whisper.cpp internals. Replays the hypothesis to extract
// actual cross-attention, without running DTW or changing upstream source files.
WHISPER_API int overlay_whisper_alignatt_full(whisper_context* context, whisper_full_params params,
    const float* samples, int count, bool extract_attention, size_t committed, std::vector<int>& peaks);
