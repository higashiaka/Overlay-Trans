// Internal adapter for whisper.cpp 1.8.2. The upstream file stays unmodified.
#include <whisper.cpp>
#include "WhisperAttention.h"

namespace overlaytrans { namespace speech {
void finishAlignmentInit(whisper_context* ctx) {
    // Keep the allocated masks but do not run upstream DTW on every decode.
    ctx->params.dtw_token_timestamps = false;
}

bool attentionPass(whisper_context* ctx, const std::vector<int>& tokens, int threads,
                   std::vector<float>& weights, int& frames, int& heads) {
    auto& state = *ctx->state;
    if (tokens.empty() || tokens.size() >= size_t(whisper_n_text_ctx(ctx))) return false;
    whisper_kv_cache_clear(state.kv_self);
    whisper_batch_prep_legacy(state.batch, tokens.data(), int(tokens.size()), 0, 0);
    state.aheads_cross_QKs = nullptr;
    ctx->params.dtw_token_timestamps = true;
    const bool ok = whisper_decode_internal(*ctx, state, state.batch, threads, true, nullptr, nullptr);
    ctx->params.dtw_token_timestamps = false;
    const auto* tensor = state.aheads_cross_QKs;
    if (!ok || !tensor || tensor->type != GGML_TYPE_F32 || !ggml_is_contiguous(tensor) ||
        tensor->ne[0] != int64_t(tokens.size()) || tensor->ne[3] != 1) return false;
    frames = int(tensor->ne[1]);
    heads = int(tensor->ne[2]);
    weights.resize(ggml_nelements(tensor));
    ggml_backend_tensor_get(tensor, weights.data(), 0, weights.size() * sizeof(float));
    return true;
}
}}
