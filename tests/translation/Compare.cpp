#include "overlaytrans/translation/api/ApiTranslator.h"
#include <json.hpp>
#include <chrono>
#include <fstream>
#include <iostream>

using namespace overlaytrans::translation;
using Json = nlohmann::json;

int main(int argc, char** argv) try {
    const bool real = argc >= 3 && std::string_view(argv[2]) == "--paid";
    if (argc < 2 || argc > 4 || (argc >= 3 && !real))
        throw std::runtime_error("translation_compare INPUT.jsonl [--paid [SERVICE]]");
    std::ifstream file(argv[1], std::ios::binary);
    if (!file) throw std::runtime_error("Cannot open comparison data");
    Translator machine;
    Refiner refine;
    if (real) {
        machine = loadApiTranslator(ApiProvider::deepL, "ja", "KO");
        refine = loadRefiner(argc == 4 ? argv[3] : "openai", "Korean", true, 7500);
    }
    Context previous, withChat;
    std::string line;
    std::uint64_t segment = 0;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        const auto row = Json::parse(line);
        const auto source = row.at("ja").get<std::string>();
        if (source.empty() || source.size() > 4096) throw std::runtime_error("Invalid source length");
        const auto at = row.at("end_ms").get<std::uint64_t>();
        int id = 0;
        ++segment;
        for (const auto& msg : row.at("chat"))
            withChat.add(at, std::to_string(segment) + "-" + std::to_string(++id), msg.get<std::string>());
        auto start = std::chrono::steady_clock::now();
        auto draft = real ? machine(source) : "dry-run";
        const double draftMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        for (char group : std::string("ABCDE")) {
            auto input = group == 'E' ? withChat.snapshot(segment, at, source, 10000) :
                group == 'D' ? previous.snapshot(segment, at, source, 10000) :
                Request{segment, source};
            if (group != 'B') input.draft = draft;
            start = std::chrono::steady_clock::now();
            auto result = group == 'A' || !real ? Refinement{draft} : refine(input);
            const auto elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            if (group == 'D') previous.remember(at, source, result.text);
            if (group == 'E') withChat.remember(at, source, result.text);
            Json output = {{"segment", segment}, {"group", std::string(1, group)},
                {"history", input.history.size()}, {"chat", input.chat.size()},
                {"dry_run", !real}, {"draft", !input.draft.empty()}};
            if (real) {
                output["translation"] = result.text;
                output["ms"] = elapsed + (group == 'B' ? 0 : draftMs);
                output["input_tokens"] = result.inputTokens;
                output["output_tokens"] = result.outputTokens;
            }
            std::cout << output.dump() << '\n';
        }
    }
    if (!segment) throw std::runtime_error("Empty comparison data");
} catch (const std::exception&) {
    std::cerr << "Translation comparison failed. Check input JSONL, provider configuration and quota.\n";
    return 1;
}
