#include "omniroute_translator.h"
#include "translation_prompt.h"
#include "text/katakana.h"
#include "text/korean_style.h"
#include <nlohmann/json.hpp>
#include <cstdio>

namespace overlay_trans {

OmniRouteTranslator::OmniRouteTranslator(std::unique_ptr<HttpsClient> client, TranslatorConfig config,
    std::string base_url, std::string api_key, std::string model)
    : client_(std::move(client)), config_(std::move(config)), model_(std::move(model)) {
    if (!parse_omniroute_url(base_url, request_)) request_.host.clear();
    request_.headers = {{"content-type", "application/json"}};
    if (!api_key.empty()) request_.headers.emplace_back("authorization", "Bearer " + api_key);
}

void OmniRouteTranslator::set_stream_info(const std::string& info) {
    if (stream_info_ != info) history_.clear();
    stream_info_ = info;
}

std::string OmniRouteTranslator::translate(std::string_view text, std::span<const std::string> chat,
    bool replace_previous, const PartialCallback& on_partial) {
    return translate_with_draft(text, chat, replace_previous, on_partial, {});
}

std::string OmniRouteTranslator::translate_with_draft(std::string_view text, std::span<const std::string> chat,
    bool replace_previous, const PartialCallback& on_partial, const std::string& draft) {
    if (request_.host.empty() || model_.empty()) return {};
    if (replace_previous && !history_.empty()) history_.pop_back();
    nlohmann::json messages = nlohmann::json::array();
    messages.push_back({{"role", "system"}, {"content", build_system_prompt(config_, stream_info_)}});
    for (const auto& [source, translation] : history_) {
        messages.push_back({{"role", "user"}, {"content", source}});
        messages.push_back({{"role", "assistant"}, {"content", translation}});
    }
    const auto user = build_user_message(std::string(text), chat, draft);
    messages.push_back({{"role", "user"}, {"content", user}});
    request_.body = nlohmann::json{{"model", model_}, {"messages", messages},
        {"max_tokens", config_.max_output_tokens}, {"stream", false}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    std::string response;
    const int status = client_->post(request_, [&](std::string_view data) { response.append(data); });
    if (status != 200) {
        std::fprintf(stderr, "OmniRoute: HTTP %d\n", status);
        return {};
    }
    const auto body = nlohmann::json::parse(response, nullptr, false);
    if (!body.is_object() || !body.contains("choices") || !body["choices"].is_array() || body["choices"].empty()) return {};
    const auto& choice = body["choices"][0];
    if (!choice.is_object() || !choice.contains("message") || !choice["message"].is_object()) return {};
    const auto& message = choice["message"];
    if (!message.contains("content") || !message["content"].is_string()) return {};
    std::string translation = message["content"].get<std::string>();
    if (translation.empty()) return {};
    if (config_.target_language == "Korean") translation = to_casual_korean(katakana_to_hangul(translation));
    // Keep individual turns and the history bounded for long-running broadcasts.
    if (user.size() <= 8192 && translation.size() <= 8192) history_.emplace_back(user, translation);
    while (history_.size() > config_.context_lines) history_.erase(history_.begin());
    if (on_partial) on_partial(translation);
    return translation;
}

}  // namespace overlay_trans
