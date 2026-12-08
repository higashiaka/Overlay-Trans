#include "inference/omniroute_translator.h"
#include "inference/drafted_translator.h"
#include "net/winhttp_client.h"
#include "server/subtitle_server.h"
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <stdexcept>
#include <thread>

using namespace overlay_trans;
using nlohmann::json;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct FakeClient final : HttpsClient {
    HttpsRequest last;
    int status = 200;
    std::string response = R"({"choices":[{"message":{"content":"translated text"}}]})";
    int post(const HttpsRequest& request, const DataCallback& on_data) override {
        last = request;
        const size_t split = response.size() / 2;
        on_data(response.substr(0, split));
        on_data(response.substr(split));
        return status;
    }
};

struct Draft final : Translator {
    void set_stream_info(const std::string&) override {}
    std::string translate(std::string_view, std::span<const std::string>, bool, const PartialCallback&) override {
        return "draft translation";
    }
};

int main() {
    try {
        HttpsRequest endpoint;
        check(parse_omniroute_url("http://localhost:20128/v1/", endpoint) &&
            endpoint.host == "localhost" && endpoint.port == 20128 && !endpoint.secure &&
            endpoint.path == "/v1/chat/completions", "Local API root parsed incorrectly");
        check(parse_omniroute_url("https://router.example/api/v1", endpoint) && endpoint.secure &&
            endpoint.port == 443 && endpoint.path == "/api/v1/chat/completions", "HTTPS root parsed incorrectly");
        check(parse_omniroute_url("http://[::1]:20128/v1", endpoint) && endpoint.host == "::1", "IPv6 root rejected");
        for (const auto* url : {"ftp://localhost/v1", "http://localhost:0/v1", "http://localhost:65536/v1",
            "http://user:password@localhost/v1", "http://localhost/v1?key=secret", "http://localhost\r\nx/v1"}) {
            check(!parse_omniroute_url(url, endpoint), "Invalid URL accepted");
        }
        TranslatorConfig config;
        config.target_language = "English";
        config.reference_drafts = true;
        config.context_lines = 2;
        auto fake = std::make_unique<FakeClient>();
        auto* transport = fake.get();
        OmniRouteTranslator translator(std::move(fake), config, "http://localhost:20128/v1", "test-key", "combo/test");
        std::string partial;
        const std::vector<std::string> chat{"viewer: context"};
        check(translator.translate_with_draft("first source", chat, false,
            [&](std::string_view text) { partial = text; }, "draft source") == "translated text", "Translation failed");
        check(partial == "translated text", "Translation callback missing");
        const auto body = json::parse(transport->last.body);
        check(body["model"] == "combo/test" && body["stream"] == false, "Model or response mode lost");
        const auto user = body["messages"].back()["content"].get<std::string>();
        check(user.find("first source") != std::string::npos && user.find("draft source") != std::string::npos &&
            user.find("viewer: context") != std::string::npos, "Source, draft, or chat missing");
        check(transport->last.headers.back().second == "Bearer test-key", "Authentication missing");
        translator.translate("second source", {}, false, {});
        check(json::parse(transport->last.body)["messages"].size() == 4, "History missing");
        translator.translate("replacement", {}, true, {});
        check(transport->last.body.find("second source") == std::string::npos, "Replaced subtitle leaked into history");
        translator.translate("third source", {}, false, {});
        translator.translate("fourth source", {}, false, {});
        check(json::parse(transport->last.body)["messages"].size() == 6, "History is unbounded");
        translator.set_stream_info("new stream");
        translator.translate("fresh source", {}, false, {});
        check(json::parse(transport->last.body)["messages"].size() == 2, "Stream change kept stale history");
        for (const auto* response : {"invalid json", "{}", R"({"choices":[]})",
            R"({"choices":[{"message":{"content":null}}]})"}) {
            transport->response = response;
            check(translator.translate("source", {}, false, {}).empty(), "Malformed response accepted");
        }
        transport->status = 429;
        check(translator.translate("source", {}, false, {}).empty(), "HTTP failure accepted");
        auto failing = std::make_unique<FakeClient>();
        failing->status = 503;
        DraftedTranslator hybrid(std::make_unique<Draft>(),
            std::make_unique<OmniRouteTranslator>(std::move(failing), config, "http://localhost:20128/v1", "", "test"),
            "English", true);
        partial.clear();
        check(hybrid.translate("source", {}, false, [&](std::string_view value) { partial = value; }) ==
            "draft translation" && partial == "draft translation", "Remote failure lost DeepL draft preview/fallback");

        // Exercise the actual WinHTTP transport against a local OpenAI-compatible gateway.
        httplib::Server gateway;
        gateway.Post("/v1/chat/completions", [](const httplib::Request& request, httplib::Response& response) {
            if (request.get_header_value("Authorization") != "Bearer local-test" || json::parse(request.body)["model"] != "local-model") {
                response.status = 400;
                return;
            }
            response.set_content(R"({"choices":[{"message":{"content":"gateway translation"}}]})", "application/json");
        });
        const int port = gateway.bind_to_any_port("127.0.0.1");
        check(port > 0, "Could not bind fake gateway");
        std::jthread listener([&] { gateway.listen_after_bind(); });
        OmniRouteTranslator live(std::make_unique<WinHttpClient>(), config,
            "http://127.0.0.1:" + std::to_string(port) + "/v1", "local-test", "local-model");
        const auto live_result = live.translate("source", {}, false, {});
        gateway.stop();
        listener.join();
        check(live_result == "gateway translation", "WinHTTP did not reach local OmniRoute endpoint");

        TranslationSettings saved;
        SubtitleServer server;
        check(server.start({.port = port, .token = "test-token", .get_settings = [&] { return saved; },
            .save_settings = [&](const TranslationSettings& settings) { saved = settings; return true; },
            .get_cli_status = [](const std::string& provider) { return CliAccountStatus{true, provider == "claude", false, "test"}; }}),
            "Could not start settings server");
        httplib::Client client("127.0.0.1", port);
        client.set_default_headers({{"Authorization", "Bearer test-token"}});
        json settings{{"source_language", "ja"}, {"target_language", "English"}, {"translator", "remote"},
            {"llm_service", "omniroute"}, {"omniroute_url", "http://localhost:20128/v1"},
            {"omniroute_model", "test-combo"}, {"omniroute_key", "private-key"}};
        auto result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 200 && saved.omniroute_key == "private-key", "Remote-only required DeepL or CLI login");
        result = client.Get("/v1/settings");
        check(result && result->status == 200 && result->body.find("private-key") == std::string::npos &&
            json::parse(result->body)["has_omniroute_key"] == true, "Settings endpoint exposed API key");
        settings.erase("omniroute_key");
        settings["translator"] = "remote-hybrid";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 400, "Hybrid accepted without DeepL key");
        settings["deepl_key"] = "draft-key";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 200 && saved.omniroute_key == "private-key", "Hybrid failed or lost retained key");
        settings["llm_service"] = "claude";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 200, "DeepL+Claude rejected");
        settings["llm_service"] = "codex";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 409, "Unconnected CLI accepted");
        settings["llm_service"] = "invalid";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 400, "Invalid remote service accepted");
        settings["llm_service"] = "omniroute";
        settings["omniroute_url"] = "bad-url";
        result = client.Post("/v1/settings", settings.dump(), "application/json");
        check(result && result->status == 400, "Invalid OmniRoute URL accepted");
        server.stop();
        std::puts("OmniRoute transport, prompts, history, fallback, and settings tests passed.");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
