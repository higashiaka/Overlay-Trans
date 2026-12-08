// Compile upstream in this translation unit so the adapter can access its private
// decoder and attention tensors. CMake substitutes this file for upstream whisper.cpp.
#include "../../third_party/whisper.cpp/src/whisper.cpp"
#include "whisper_alignatt.h"
#include "alignatt_policy.h"

#include <cstdlib>

whisper_context* overlay_whisper_alignatt_init(const char* path, whisper_context_params params) {
    params.flash_attn = false; // the fused kernel does not expose attention weights
    params.dtw_token_timestamps = true;
    params.dtw_aheads_preset = WHISPER_AHEADS_N_TOP_MOST;
    params.dtw_n_top = 1;
    auto* ctx = whisper_init_from_file_with_params_no_state(path, params);
    if (!ctx) return nullptr;
    const bool multilingual = whisper_is_multilingual(ctx) != 0;
    const auto& shape = ctx->model.hparams;
    auto preset = WHISPER_AHEADS_N_TOP_MOST;
    switch (ctx->model.type) {
        case MODEL_TINY: if (shape.n_text_layer == 4) preset = multilingual ? WHISPER_AHEADS_TINY : WHISPER_AHEADS_TINY_EN; break;
        case MODEL_BASE: if (shape.n_text_layer == 6) preset = multilingual ? WHISPER_AHEADS_BASE : WHISPER_AHEADS_BASE_EN; break;
        case MODEL_SMALL: if (shape.n_text_layer == 12) preset = multilingual ? WHISPER_AHEADS_SMALL : WHISPER_AHEADS_SMALL_EN; break;
        case MODEL_MEDIUM: if (shape.n_text_layer == 24) preset = multilingual ? WHISPER_AHEADS_MEDIUM : WHISPER_AHEADS_MEDIUM_EN; break;
        case MODEL_LARGE:
            if (shape.n_vocab == 51866 && shape.n_text_layer == 4) preset = WHISPER_AHEADS_LARGE_V3_TURBO;
            else if (shape.n_vocab == 51866 && shape.n_text_layer == 32) preset = WHISPER_AHEADS_LARGE_V3;
            break; // v1/v2 cannot be distinguished safely from tensor dimensions alone
        default: break;
    }
    ctx->params.dtw_aheads_preset = preset;
    ctx->state = whisper_init_state(ctx);
    if (!ctx->state) { whisper_free(ctx); return nullptr; }
    WHISPER_LOG_INFO("AlignAtt: alignment head preset %d (last-layer fallback = %d)\n", preset, WHISPER_AHEADS_N_TOP_MOST);
    return ctx;
}

int overlay_whisper_alignatt_full(whisper_context* ctx, whisper_full_params params,
    const float* samples, int count, bool extract_attention, size_t committed, std::vector<int>& peaks) {
    peaks.clear();
    // Masks/scheduler were initialized with attention enabled. Skip upstream DTW;
    // only the replay below needs the selected heads.
    struct Restore {
        bool& value;
        bool original;
        ~Restore() { value = original; }
    } restore{ctx->params.dtw_token_timestamps, ctx->params.dtw_token_timestamps};
    static const bool profile = std::getenv("OVERLAY_ALIGNATT_PROFILE") != nullptr;
    auto& state = *ctx->state;
    const int64_t encode_before = state.t_encode_us;
    const int64_t decode_before = state.t_decode_us + state.t_batchd_us + state.t_prompt_us;
    ctx->params.dtw_token_timestamps = false;
    const int result = whisper_full(ctx, params, samples, count);
    ctx->params.dtw_token_timestamps = restore.original;
    if (result != 0 || !extract_attention) return result;
    if (!restore.original || (params.abort_callback && params.abort_callback(params.abort_callback_user_data))) return -1;

    std::vector<whisper_token> tokens;
    if (params.initial_prompt && params.initial_prompt[0]) {
        auto hint = tokenize(ctx->vocab, params.initial_prompt);
        const size_t keep = std::min(hint.size(), size_t(whisper_n_text_ctx(ctx) / 2));
        tokens.push_back(whisper_token_prev(ctx));
        tokens.insert(tokens.end(), hint.end() - keep, hint.end());
    }
    tokens.push_back(whisper_token_sot(ctx));
    if (whisper_is_multilingual(ctx)) {
        tokens.push_back(whisper_token_lang(ctx, whisper_full_lang_id(ctx)));
        tokens.push_back(whisper_token_transcribe(ctx));
    }
    tokens.push_back(whisper_token_not(ctx));
    const int first_query = static_cast<int>(tokens.size()) - 1;
    int text_count = 0;
    for (const auto& segment : ctx->state->result_all) {
        for (const auto& token : segment.tokens) {
            if (token.id < whisper_token_eot(ctx)) { tokens.push_back(token.id); ++text_count; }
        }
    }
    if (size_t(text_count) <= committed) {
        peaks.assign(text_count, -1); // The recognizer checks the committed prefix before using these.
        return 0;
    }
    if (tokens.size() > size_t(whisper_n_text_ctx(ctx))) return -1;
    const int64_t encode_us = state.t_encode_us - encode_before;
    const int64_t decode_us = state.t_decode_us + state.t_batchd_us + state.t_prompt_us - decode_before;
    const int64_t attention_started_us = profile ? ggml_time_us() : 0;
    whisper_kv_cache_clear(state.kv_self);
    whisper_batch_prep_legacy(state.batch, tokens.data(), static_cast<int>(tokens.size()), 0, 0);
    state.aheads_cross_QKs = nullptr;
    if (!whisper_decode_internal(*ctx, state, state.batch, params.n_threads, true,
            params.abort_callback, params.abort_callback_user_data)) return -1;
    const auto* tensor = state.aheads_cross_QKs;
    if (!tensor || tensor->type != GGML_TYPE_F32 || !ggml_is_contiguous(tensor)) return -1;
    std::vector<float> attention(size_t(ggml_nelements(tensor)));
    ggml_backend_tensor_get(tensor, attention.data(), 0, attention.size() * sizeof(float));
    // Encoder frames are 20ms. Exclude padding; it must never count as future speech.
    const int frames = std::min(count / 320, static_cast<int>(tensor->ne[1]));
    // Normalize over the original query set, but filter only tokens that can still be committed.
    const int first_uncommitted = static_cast<int>(committed);
    peaks = overlay_trans::alignatt_peaks(attention, static_cast<int>(tensor->ne[0]),
        static_cast<int>(tensor->ne[1]), static_cast<int>(tensor->ne[2]), frames,
        first_query + first_uncommitted, text_count - first_uncommitted);
    if (peaks.size() != size_t(text_count - first_uncommitted)) return -1;
    peaks.insert(peaks.begin(), committed, -1);
    if (params.abort_callback && params.abort_callback(params.abort_callback_user_data)) return -1;
    if (profile) {
        std::fprintf(stderr, "AlignAtt profile: audio_ms=%d tokens=%d encode_ms=%.3f decode_ms=%.3f attention_ms=%.3f\n",
            count / 16, text_count, encode_us / 1000.0, decode_us / 1000.0,
            (ggml_time_us() - attention_started_us) / 1000.0);
    }
    return 0;
}
