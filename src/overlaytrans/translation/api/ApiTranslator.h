#pragma once

#include "overlaytrans/translation/Translate.h"

#include <string_view>
#include "overlaytrans/translation/Context.h"

namespace overlaytrans::translation {
enum class ApiProvider { deepL, openAI };

using JsonPost = std::function<std::string(const wchar_t* host, const wchar_t* path,
    const std::string& authorization, const std::string& body)>;

using LineHandler = std::function<void(const std::string&)>;
using StreamPost = std::function<std::string(const wchar_t*, const wchar_t*,
    const std::string&, const std::string&, const LineHandler&)>;

struct LlmEndpoint {
    std::wstring host = L"api.openai.com";
    std::wstring path = L"/v1/responses";
    bool chat = false;
    bool local = false;
    std::uint16_t port = 443;
};
LlmEndpoint compatibleEndpoint(const std::string& url);
Refiner makeRefiner(std::string key, std::string model, JsonPost post, std::string glossary = "{}",
    LlmEndpoint endpoint = {}, std::string target = "Korean", StreamPost streamPost = {});
Refiner loadRefiner(std::string service = "openai", std::string target = "Korean", bool glossary = true, int timeout = 3800, std::string planModel = {});
Translator loadApiTranslator(ApiProvider provider, const std::string& sourceLanguage,
    const std::string& targetLanguage, bool glossary = true);

// Builds a provider session independently of process environment and HTTP transport.
Translator makeApiTranslator(ApiProvider provider, std::string key, std::string model,
    const std::string& sourceLanguage, const std::string& targetLanguage, JsonPost post, std::string glossary = "{}");
}
