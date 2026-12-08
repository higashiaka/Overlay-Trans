#pragma once

#include "inference/translator.h"
#include "omniroute_url.h"
#include <vector>

namespace overlay_trans {

class OmniRouteTranslator final : public Translator {
public:
    OmniRouteTranslator(std::unique_ptr<HttpsClient> client, TranslatorConfig config,
                        std::string base_url, std::string api_key, std::string model);
    void set_stream_info(const std::string& info) override;
    std::string translate(std::string_view text, std::span<const std::string> chat,
                          bool replace_previous, const PartialCallback& on_partial) override;
    std::string translate_with_draft(std::string_view text, std::span<const std::string> chat,
        bool replace_previous, const PartialCallback& on_partial, const std::string& draft) override;
private:
    std::unique_ptr<HttpsClient> client_;
    TranslatorConfig config_;
    HttpsRequest request_;
    std::string model_;
    std::string stream_info_;
    std::vector<std::pair<std::string, std::string>> history_;
};

}  // namespace overlay_trans
