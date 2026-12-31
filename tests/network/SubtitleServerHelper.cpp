#include "overlaytrans/network/SubtitleServer.h"

#include <stdexcept>
#include <string_view>

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "select") {
        overlaytrans::network::serveSelectable({"hybrid,deepl,llm", "openai,gemini",
            [](auto provider, auto service, auto source, auto target, const auto&) {
                return overlaytrans::network::LiveEngines{
                    [source](auto) { return source; },
                    [=](const auto&) { return provider + "/" + service + "/" + target; }, {}, provider};
            }}, 0);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "live") {
        overlaytrans::network::serveLiveSubtitles(
            [](std::span<const float> samples) -> std::string {
                if (samples.size() == 40000 && samples.front() == -1.0f)
                    return "interim";
                if (samples.size() == 48000 && samples.front() == -1.0f)
                    return "final";
                if (samples.size() != 14400 || samples.front() != 0 ||
                    samples[3200] != -1.0f || samples[3201] != 32767.0f / 32768.0f)
                    throw std::runtime_error("Unexpected utterance data");
                return "source";
            }, [](const std::string&) { return "translation"; }, 0);
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "hybrid") {
        overlaytrans::network::serveLiveSubtitles(
            [](auto) { return "source"; }, [](auto&) { return "draft"; }, 0, false,
            [](const auto& input) {
                return overlaytrans::translation::Refinement{input.chat.empty() ? "empty" : "context"};
            });
        return 0;
    }
    overlaytrans::network::serveSubtitle({"quote: \"\\\n\t\x01", "translation", 3000}, 0);
}
