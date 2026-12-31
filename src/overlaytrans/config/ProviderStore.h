#pragma once
#include <algorithm>
#include "Settings.h"
#include "overlaytrans/translation/api/WinHttpTransport.h"
#include "overlaytrans/translation/api/ApiTranslator.h"

namespace overlaytrans::config {
struct Provider {
    const char *id, *key, *model, *url;
};
inline constexpr Provider providers[] = {
    {"deepl","DEEPL_API_KEY",nullptr,nullptr},
    {"openai","OPENAI_API_KEY","OPENAI_TRANSLATION_MODEL",nullptr},
    {"claude","ANTHROPIC_API_KEY","ANTHROPIC_TRANSLATION_MODEL",nullptr},
    {"gemini","GEMINI_API_KEY","GEMINI_TRANSLATION_MODEL",nullptr},
    {"openrouter","OPENROUTER_API_KEY","OPENROUTER_TRANSLATION_MODEL",nullptr},
    {"omniroute","OMNIROUTE_API_KEY","OMNIROUTE_MODEL","OMNIROUTE_URL"},
    {"compatible","OVERLAYTRANS_LLM_KEY","OVERLAYTRANS_LLM_MODEL","OVERLAYTRANS_LLM_URL"}
};

inline std::string profileRequest(const std::string& id, const std::string& data) {
    auto port = setting<int>("OVERLAYTRANS_PROFILE_PORT",0,1,65535);
    auto secret = env("OVERLAYTRANS_PROFILE_SECRET");
    if (!port || secret.size()!=64) throw std::runtime_error("Missing profile connection");
    auto post = translation::makeWinHttpTransport(static_cast<std::uint16_t>(port),false);
    return post(L"127.0.0.1",L"/profile","Bearer "+secret,id+"\n"+data);
}

// One credential keeps the endpoint and its key together. Never merge a new URL with an old key.
inline void applyProvider(const Provider& p, const std::string& data) {
    auto a = data.find('\n'), b = data.rfind('\n');
    if (a == b || data.find('\n', a+1) != b ||
        data.find_first_of("\r\0",0,2) != data.npos ||
        std::any_of(data.begin(),data.end(),[](unsigned char c){ return c != '\n' && (c < 32 || c > 126); }))
        throw std::invalid_argument("Invalid credential");
    auto key = data.substr(0,a), model = data.substr(a+1,b-a-1), url = data.substr(b+1);
    const bool remove = data == "\n\n";
    if (!remove) {
        bool local = false;
        if (p.url) local = translation::compatibleEndpoint(url).local;
        if ((!local && key.empty()) || key.size()>512 || key.find(' ') != key.npos ||
            model.size()>256 || (!p.model && !model.empty()) || (!p.url && !url.empty()) ||
            ((p.url || std::string_view(p.id)=="claude") && model.empty()))
            throw std::invalid_argument("Invalid API settings");
    }
    if (profileRequest(p.id,data) != "OK") throw std::runtime_error("Cannot save profile");
#ifdef _WIN32
    if (_putenv_s(p.key,key.c_str()) || (p.model && _putenv_s(p.model,model.c_str())) ||
        (p.url && _putenv_s(p.url,url.c_str()))) throw std::runtime_error("Cannot apply settings");
#else
    auto put = [](const char* name,const std::string& value) { if(name) setenv(name,value.c_str(),1); };
    put(p.key,key); put(p.model,model); put(p.url,url);
#endif
}

}
