#pragma once
#include "overlaytrans/config/Settings.h"
#include "overlaytrans/network/SubtitleServer.h"
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
#include "overlaytrans/config/ProviderStore.h"
#endif
#include <stdexcept>
#include <sstream>

namespace overlaytrans::command {
inline void add(std::string& list, const std::string& item) {
    if (!list.empty()) list += ',';
    list += item;
}
inline void refreshProviders(network::LiveMenu& menu) {
    menu.providers.clear();
    menu.services.clear();

#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
    if (!config::env("OVERLAYTRANS_PLAN_SECRET").empty()) add(menu.services, "chatgpt");
    if (!config::env("OPENAI_API_KEY").empty()) add(menu.services, "openai");
    if (!config::env("GEMINI_API_KEY").empty()) add(menu.services, "gemini");
    if (!config::env("OVERLAYTRANS_LLM_URL").empty() && !config::env("OVERLAYTRANS_LLM_MODEL").empty())
        add(menu.services, "compatible");
    if (!config::env("ANTHROPIC_API_KEY").empty() && !config::env("ANTHROPIC_TRANSLATION_MODEL").empty())
        add(menu.services, "claude");
    if (!config::env("OPENROUTER_API_KEY").empty()) add(menu.services, "openrouter");
    if (!config::env("OMNIROUTE_MODEL").empty()) add(menu.services, "omniroute");
    const bool deepl = !config::env("DEEPL_API_KEY").empty();
    if (deepl && !menu.services.empty()) add(menu.providers, "hybrid");
    if (deepl) add(menu.providers, "deepl");
    if (!menu.services.empty()) add(menu.providers,"llm");

#endif
    add(menu.providers, "stt");
}
inline network::LiveMenu liveMenu(std::filesystem::path initial, std::optional<int> initialGpu) {
    auto recognize = speech::loadSpeechModel(initial, initialGpu);
    using namespace translation;
    network::LiveMenu menu;
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
    if (!config::env("OVERLAYTRANS_PROFILE_SECRET").empty()) {
        config::profileRequest("ready","");
        menu.configure = [](network::LiveMenu& current, std::string id, std::string data) {
            if (id == "chatgpt") {
                if (data != "status" && data != "connect" && data != "replace" && data != "approve" && data != "logout")
                    throw std::invalid_argument("Unknown account action");
                std::istringstream reply(config::profileRequest(id,data));
                std::string state, port, secret, model, allowed;
                std::getline(reply,state);
                if (state == "ready" || state == "registered") {
                    std::getline(reply,port);
                    std::getline(reply,secret);
                    std::getline(reply,model);
                    std::getline(reply,allowed);
                    if (secret.size()!=64 || port.empty() || port.find_first_not_of("0123456789")!=port.npos ||
                        allowed.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._,")!=allowed.npos ||
                        model.empty() || (","+allowed+",").find(","+model+",")==std::string::npos)
                        throw std::runtime_error("Invalid account bridge");
                } else if (state != "idle" && state != "failed" && state != "pending")
                    throw std::runtime_error("Invalid account status");
                _putenv_s("OVERLAYTRANS_PLAN_PORT",port.c_str());
                _putenv_s("OVERLAYTRANS_PLAN_SECRET",secret.c_str());
                _putenv_s("OVERLAYTRANS_PLAN_MODEL",model.c_str());
                _putenv_s("OVERLAYTRANS_PLAN_MODELS",allowed.c_str());
                current.planModels = allowed;
                current.account = state;
                refreshProviders(current);
                return;
            }
            for (const auto& p : config::providers) if (id == p.id) {
                config::applyProvider(p, data);
                refreshProviders(current);
                return;
            }
            throw std::invalid_argument("Unknown provider");
        };
        menu.configure(menu,"chatgpt","status");
    }
#endif
    refreshProviders(menu);
    static constexpr const char* models[] = {"", "ggml-kotoba-whisper-v2.0-q5_0.bin",
        "ggml-base.bin", "ggml-small.bin", "ggml-large-v3-turbo-q5_0.bin"};
    menu.speechModels = "0";
    for (int i = 1; i <= 4; ++i) {
        std::error_code error;
        if (std::filesystem::is_regular_file(initial.parent_path() / models[i], error))
            add(menu.speechModels, std::to_string(i));
    }
    menu.planModels = config::env("OVERLAYTRANS_PLAN_MODELS");
    if (menu.planModels.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._,") != std::string::npos)
        menu.planModels.clear();
    menu.select = [recognize, initial, initialGpu, loaded = initial, gpu = initialGpu](std::string provider, std::string service,
        std::string source, std::string target, const network::LiveOptions& options) mutable -> network::LiveEngines {
        if (source.empty()) source = "ja";
        if (target.empty()) target = "Korean";
        if (provider.empty()) provider = "stt";
        if (service.empty()) { network::LiveMenu current; refreshProviders(current); service = current.services.substr(0,current.services.find(',')); }
        if ((source != "ja" && source != "auto" && source != "ko" && source != "en") ||
            (target != "Korean" && target != "English" && target != "Japanese"))
            throw std::runtime_error("Unsupported languages");
        const auto path = options.model ? initial.parent_path() / models[options.model] : initial;
        auto device = initialGpu;
        if (options.device == -1) device.reset();
        if (options.device >= 0) device = options.device;
        if (device && !speech::gpuAvailable(*device)) device.reset();
        network::LiveEngines result;
        result.provider = provider;
        if (options.align) {
            if (source != "ja") throw std::runtime_error("AlignAtt requires Japanese");
            recognize = {};
            result.aligned = speech::loadAligned(path, device, options.margin);
        } else if (!recognize || loaded != path || gpu != device) {
            recognize = speech::loadSpeechModel(path, device);
            loaded = path;
            gpu = device;
        }
        if (!options.align) result.recognize = recognize(source, options.margin);
        result.deviceInfo = path.filename().string() + (device ? " Vulkan " + std::to_string(*device) : " CPU");
        if (options.align) result.deviceInfo += " AlignAtt";
        if (service == "chatgpt" && (provider == "hybrid" || provider == "llm"))
            result.deviceInfo += " / " + (options.planModel.empty() ? config::env("OVERLAYTRANS_PLAN_MODEL") : options.planModel);
        if (provider == "stt") return result;
#ifdef OVERLAYTRANS_ENABLE_API_TRANSLATION
        if (provider == "hybrid" || provider == "deepl")
            result.translate = loadApiTranslator(ApiProvider::deepL, source, target, options.glossary);
        if (provider == "hybrid" || provider == "llm") result.refine = loadRefiner(service, target, options.glossary, options.timeout, options.planModel);
        result.hasGlossary = options.glossary && !config::env("OVERLAYTRANS_GLOSSARY").empty();
        if (result.translate || result.refine) return result;
#endif
        throw std::runtime_error("Unavailable translation provider");
    };
    return menu;
}
}
