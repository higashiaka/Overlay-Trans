#pragma once

#include "overlaytrans/subtitle/Subtitle.h"
#include "overlaytrans/speech/Transcribe.h"
#include "overlaytrans/translation/Translate.h"
#include "overlaytrans/translation/Context.h"
#include <cstdint>
#include "overlaytrans/audio/SpeechBuffer.h"

namespace overlaytrans::network {
// Serves one immutable batch cue on IPv4 loopback until the process is stopped.
// Port zero selects a free port. Prints the selected port and a fresh pairing token.
void serveSubtitle(const subtitle::Subtitle& subtitle, std::uint16_t port);
struct LiveOptions {
    audio::SpeechBuffer::Settings speech = audio::SpeechBuffer::Settings::environment();
    int historyMs = -1, chatMs = -1, turns = 6, chats = 12, budget = 5296;
    int margin = 0, timeout = 3800, logLevel = -1, model = 0, device = -2;
    std::string planModel;
    bool align = false, early = false;
    bool automatic = false, glossary = true, stream = true;
};
struct LiveEngines {
    speech::Recognizer recognize;
    translation::Translator translate;
    translation::Refiner refine;
    std::string provider = "default";
    std::string deviceInfo;
    bool hasGlossary = false;
    speech::StreamingRecognizer aligned;
};
struct LiveMenu {
    std::string providers;
    std::string services;
    std::function<LiveEngines(std::string, std::string, std::string, std::string, const LiveOptions&)> select;
    std::string planModels, speechModels, account;
    std::function<void(LiveMenu&,std::string,std::string)> configure;
};
void serveSelectable(const LiveMenu& menu, std::uint16_t port);
void serveLiveSubtitles(speech::Recognizer recognize, translation::Translator translate,
    std::uint16_t port, bool interim = true, translation::Refiner refine = {});
}
