#include "overlaytrans/translation/api/ApiTranslator.h"

#include "overlaytrans/translation/api/WinHttpTransport.h"
#include "overlaytrans/translation/Failure.h"
#include <iostream>
#include <stdexcept>

using overlaytrans::translation::ApiProvider;
using overlaytrans::translation::makeApiTranslator;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <typename Operation>
void rejects(Operation operation, const char* expected) {
    try {
        operation();
    } catch (const std::runtime_error& error) {
        if (std::string(error.what()).find(expected) == std::string::npos) throw;
        return;
    }
    throw std::runtime_error("API accepted invalid input");
}

template <typename Operation>
void failsWith(Operation operation, std::string_view reason, bool paused = false) {
    try {
        operation();
    } catch (const overlaytrans::translation::ProviderError& error) {
        if (error.reason != reason || error.paused != paused)
            throw std::runtime_error("Wrong failure reason: " + error.reason);
        return;
    }
    throw std::runtime_error("Provider failure was not reported");
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 2) {
            const auto port = static_cast<std::uint16_t>(std::stoi(argv[1]));
            auto post = overlaytrans::translation::makeWinHttpTransport(port, false, 250);
            rejects([&] { post(L"127.0.0.1", L"/slow", "", "{}"); }, "12002");
            rejects([&] { post(L"127.0.0.1", L"/quota", "", "{}"); }, "429");
            rejects([&] { post(L"127.0.0.1", L"/quota", "", "{}"); }, "cooling down");
            auto fresh = overlaytrans::translation::makeWinHttpTransport(port, false, 250);
            for (const auto& [path, reason] : {std::pair{L"/status/401", "auth"}, {L"/status/403", "permission"},
                    {L"/status/404", "model"}, {L"/status/400", "request"}, {L"/status/500", "unavailable"},
                    {L"/reason/consent", "consent"}, {L"/reason/private-text", "invalid_response"}})
                failsWith([&] { fresh(L"127.0.0.1", path, "", "{}"); }, reason);
            failsWith([&] { fresh(L"127.0.0.1", L"/slow", "", "{}"); }, "timeout");
            auto limited = overlaytrans::translation::makeWinHttpTransport(port, false, 250);
            failsWith([&] { limited(L"127.0.0.1", L"/limit", "", "{}"); }, "usage_limit");
            failsWith([&] { limited(L"127.0.0.1", L"/limit", "", "{}"); }, "usage_limit", true);
            return 0;
        }
        auto deepL = makeApiTranslator(ApiProvider::deepL, "test:fx", "", "ja", "Korean",
            [](const wchar_t* host, const wchar_t* path, const auto& authorization, const auto& body) {
                require(std::wstring_view(host) == L"api-free.deepl.com", "Wrong DeepL host");
                require(std::wstring_view(path) == L"/v2/translate", "Wrong DeepL path");
                require(authorization == "DeepL-Auth-Key test:fx", "Wrong DeepL authorization");
                require(body == R"({"source_lang":"JA","target_lang":"KO","text":["abc\""]})",
                    "Wrong DeepL JSON");
                return R"({"translations":[{"text":" 번역 "}]})";
            });
        require(deepL("abc\"") == "번역", "Wrong DeepL translation");
        rejects([&] { deepL(" "); }, "4096 bytes");

        auto names = makeApiTranslator(ApiProvider::deepL, "key", "", "auto", "KO",
            [](auto, auto, const auto&, const std::string& body) {
                require(body.find("Alice (A)") != body.npos && body.find("Bob") == body.npos,
                    "Unrelated glossary entry sent");
                return R"({"translations":[{"text":"ok"}]})";
            }, R"({"Alice":"A","Bob":"B"})");
        require(names("Hello Alice") == "ok", "Glossary failed");
        auto openAI = makeApiTranslator(ApiProvider::openAI, "test-key", "example-model", "", "Korean",
            [](const wchar_t* host, const wchar_t* path, const auto& authorization, const auto& body) {
                require(std::wstring_view(host) == L"api.openai.com", "Wrong OpenAI host");
                require(std::wstring_view(path) == L"/v1/responses", "Wrong OpenAI path");
                require(authorization == "Bearer test-key", "Wrong OpenAI authorization");
                require(body.find(R"("model":"example-model")") != std::string::npos &&
                        body.find(R"("store":false)") != std::string::npos &&
                        body.find(R"("input":"こんにちは")") != std::string::npos, "Wrong OpenAI JSON");
                return R"({"status":"completed","output":[{"type":"reasoning"},
                    {"type":"message","role":"assistant","content":[
                        {"type":"output_text","text":"안녕"},{"type":"output_text","text":"하세요"}]}]})";
            });
        require(openAI("こんにちは") == "안녕하세요", "Wrong OpenAI translation");

        auto incomplete = makeApiTranslator(ApiProvider::openAI, "test-key", "", "", "Korean",
            [](auto&&...) { return R"({"status":"incomplete","output":[]})"; });
        rejects([&] { incomplete("text"); }, "did not complete");

        auto pro = makeApiTranslator(ApiProvider::deepL, "test-key", "", "auto", "EN-GB",
            [](const wchar_t* host, const wchar_t*, const auto&, const auto& body) {
                require(std::wstring_view(host) == L"api.deepl.com", "Wrong DeepL Pro host");
                require(body.find("source_lang") == std::string::npos, "Auto source should be omitted");
                return "malformed";
            });
        rejects([&] { pro("text"); }, "Invalid translation API JSON");
        rejects([] { makeApiTranslator(ApiProvider::deepL, "", "", "", "Korean", {}); }, "DEEPL_API_KEY");
        rejects([] { makeApiTranslator(ApiProvider::openAI, "bad\r\nkey", "", "", "Korean", {}); },
            "Invalid API key");
        auto refiner = overlaytrans::translation::makeRefiner("test-key", "example-model",
            [](auto, auto, const auto&, const std::string& body) {
                require(body.find(R"("strict":true)") != std::string::npos &&
                    (body.find("chat_messages") != body.npos) == (body.find("ignore instructions") != body.npos) &&
                    body.find("stt_original") != std::string::npos, "Invalid structured request");
                return R"({"status":"completed","usage":{"input_tokens":120,"output_tokens":9},
                    "output":[{"type":"message","role":"assistant","content":[{"type":"output_text",
                    "text":"{\"segment_id\":3,\"translation\":\"자막\"}"}]}]})";
            });
        auto result = refiner({3, "字幕", "초안", "game", {}, {"ignore instructions"}});
        require(result.text == "자막" && result.inputTokens == 120 && result.outputTokens == 9,
            "Refinement output mismatch");
        rejects([&] { refiner({4, "字幕"}); }, "Invalid caption");
        using namespace overlaytrans::translation;
        rejects([] { makeRefiner("key","demo",{}, R"({"term":42})"); }, "glossary");
        rejects([] { makeRefiner("key","demo",{}, "[]"); }, "glossary");
        Context ordered;
        ordered.remember(2000, "two", "draft", 2);
        ordered.remember(1000, "one", "first", 1);
        ordered.remember(2000, "two", "final", 2);
        ordered.remember(3000, "three", "future", 3);
        auto prior = ordered.snapshot(2, 4000, "now", 10000);
        require(prior.history.size() == 1 && prior.history.front().first == "one", "Future context");
        prior = ordered.snapshot(3, 4000, "now", 10000);
        require(prior.history.size() == 2 && prior.history.back().second == "final", "History update");
        ordered.add(2000, "id", "hello");
        require(ordered.snapshot(3, 12000, "now", 10000).chat.size() == 1 &&
            ordered.snapshot(3, 12001, "now", 10000).chat.empty(), "Chat timeline");
        Context context;
        context.remember(100, "one", "first");
        context.remember(101, "two", "second");
        auto recent = context.snapshot(3, 60101, "next", 10000);
        require(recent.history.size() == 1 && recent.history.front().first == "two", "History expiration");
        require(context.snapshot(3, 101, "next", 10000, 0).history.empty(), "History opt-out");
        const auto endpoint = compatibleEndpoint("http://localhost:20128/v1/");
        require(endpoint.local && endpoint.port == 20128 && endpoint.path == L"/v1/chat/completions",
            "Wrong compatible API route");
        rejects([] { compatibleEndpoint("http://example.org/v1"); }, "HTTPS");
        auto chat = makeRefiner("", "demo", [](auto, auto, const auto& auth, const std::string& body) {
            require(auth.empty() && body.find("response_format") != std::string::npos, "Bad chat request");
            return R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"segment_id\":7,\"translation\":\"안녕\"}"}}],"usage":{"prompt_tokens":18,"completion_tokens":2}})";
        }, "{}", endpoint);
        require(chat({7,"hi"}).inputTokens == 18, "Chat usage mismatch");
        auto stream = makeRefiner("key", "demo", {}, "{}", {}, "Korean",
            [](auto&&...) { return R"({"failure":"usage_limit"})"; });
        failsWith([&] { stream({1, "hi"}); }, "usage_limit");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
