#include "overlaytrans/network/LivePipeline.h"
#include "overlaytrans/monitoring/Latency.h"
#include "overlaytrans/subtitle/Repetition.h"
#include "overlaytrans/translation/Failure.h"

#include <array>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;
using overlaytrans::network::LivePipeline;
using overlaytrans::network::FrameResult;

namespace {
void check(bool ok) {
    if (!ok) throw std::runtime_error("Live pipeline invariant failed");
}

const std::array<float, 1600> silence{};
FrameResult utterance(LivePipeline& pipeline, const std::string& id) {
    auto speech = silence;
    speech.fill(.5f);
    for (int i = 0; i < 2; ++i) pipeline.push(id, speech);
    for (int i = 0; i < 4; ++i) pipeline.push(id, silence);
    return pipeline.push(id, silence).value();
}

FrameResult poll(LivePipeline& pipeline, const std::string& id) {
    const auto deadline = LivePipeline::Clock::now() + 3s;
    do {
        auto result = pipeline.push(id, silence).value();
        if (result.cue || !result.warning.empty()) return result;
        std::this_thread::sleep_for(1ms);
    } while (LivePipeline::Clock::now() < deadline);
    throw std::runtime_error("Timed out waiting for cue");
}

void independentStages() {
    std::promise<void> blocked, release, recognized;
    auto gate = release.get_future();
    int count = 0;
    LivePipeline pipeline([&](auto) {
        if (++count == 8) recognized.set_value();
        return std::to_string(count);
    }, [&](const auto& source) {
        if (source == "1") {
            blocked.set_value();
            gate.wait_for(5s);
        }
        return source;
    }, false);
    check(pipeline.start("one"));
    utterance(pipeline, "one");
    check(blocked.get_future().wait_for(2s) == std::future_status::ready);
    for (int i = 2; i <= 8; ++i) check(utterance(pipeline, "one").warning.empty());
    check(recognized.get_future().wait_for(2s) == std::future_status::ready);
    check(utterance(pipeline, "one").warning.starts_with("overload segment=9 range_ms="));
    release.set_value();
    for (unsigned i = 1; i <= 8; ++i) {
        const auto cue = poll(pipeline, "one").cue.value();
        check(cue.final && cue.segment == i && cue.revision == 1);
        check(cue.text.translation == std::to_string(i));
        check(cue.startMs == (i - 1) * 700 && cue.endMs == cue.startMs + 200);
    }
    const auto metrics = pipeline.metrics("one").value();
    check(metrics.find("\"dropped\":1") != std::string::npos);
    check(metrics.find("\"pending_finals\":0") != std::string::npos);
}

void cancelAndRestart() {
    std::promise<void> blocked, release;
    auto gate = release.get_future();
    int count = 0;
    LivePipeline pipeline([&](auto) { return std::to_string(++count); },
        [&](const auto& source) {
            if (source == "1") {
                blocked.set_value();
                gate.wait_for(5s);
            }
            return source;
        }, true);
    check(pipeline.start("old"));
    utterance(pipeline, "old");
    check(blocked.get_future().wait_for(2s) == std::future_status::ready);
    pipeline.close("old");
    check(pipeline.start("new"));
    check(!pipeline.push("old", silence) && !pipeline.metrics("old"));
    utterance(pipeline, "new");
    release.set_value();
    auto cue = poll(pipeline, "new").cue.value();
    check(cue.segment == 1 && cue.text.translation == "2");
}

void stalePartial() {
    std::promise<void> blocked, release;
    auto gate = release.get_future();
    int count = 0;
    LivePipeline pipeline([&](auto) {
        if (++count == 1) {
            blocked.set_value();
            gate.wait_for(5s);
        }
        return std::to_string(count);
    }, [](const auto& source) { return source; }, true);
    check(pipeline.start("tab"));
    auto frame = silence;
    frame.fill(.1f);
    for (int i = 0; i < 25; ++i) pipeline.push("tab", frame);
    check(blocked.get_future().wait_for(2s) == std::future_status::ready);
    for (int i = 0; i < 25; ++i) pipeline.push("tab", frame);
    for (int i = 0; i < 5; ++i) pipeline.push("tab", silence);
    release.set_value();
    auto cue = poll(pipeline, "tab").cue.value();
    check(cue.final && cue.revision == 3 && cue.text.source == "2");
}

void contextualTranslation() {
    using namespace overlaytrans::translation;
    int calls = 0;
    LivePipeline pipeline([](auto) { return "source"; }, [&](const auto&) {
        if (++calls > 2) throw std::runtime_error("no draft");
        return "draft";
    }, false, 8s, [&](const Request& input) -> Refinement {
        if (input.segment == 1 && input.chat.size() == 1 && input.chat[0] == "keyword" &&
            input.draft == "draft" && input.stream == "game") return {"corrected", 40, 5};
        if (input.segment == 3 && input.history.size() == 2 &&
            input.history[0].second == "corrected" && input.draft.empty()) return {"direct"};
        throw std::runtime_error("no refinement");
    });
    check(pipeline.start("tab"));
    check(!pipeline.chat("wrong", "id\tsecret"));
    check(pipeline.chat("tab", "stream\tgame\nid\tkeyword\nid\tspam\n2\tkeyword\n3\thttps://spam"));
    utterance(pipeline, "tab");
    auto preview = poll(pipeline, "tab").cue.value();
    check(!preview.final && preview.engine == "deepl" && preview.revision == 1);
    auto result = poll(pipeline, "tab").cue.value();
    check(result.final && result.revision == 2 && result.text.translation == "corrected");
    for (int i = 2; i <= 4; ++i) {
        utterance(pipeline, "tab");
        bool received = false;
        for (int n = 0; n < 5; ++n) {
            auto event = poll(pipeline, "tab");
            if (!event.cue || !event.cue->final) continue;
            check(event.cue->text.translation == (i == 2 ? "draft" : i == 3 ? "direct" : "source"));
            received = true;
            break;
        }
        check(received);
    }
    check(pipeline.metrics("tab")->find("\"input_tokens\":40") != std::string::npos);
    for (const std::string mode : {"quality", "fast"}) {
        pipeline.close("tab");
        calls = 0;
        check(pipeline.start("tab", mode));
        check(pipeline.chat("tab", "stream\tgame\n1\tkeyword"));
        utterance(pipeline, "tab");
        auto only = poll(pipeline, "tab").cue.value();
        check(only.final && only.engine == (mode == "quality" ? "llm" : "deepl"));
    }
}

void expireAndFail() {
    LivePipeline expired([](auto) { return "ja"; },
        [](const auto&) { std::this_thread::sleep_for(40ms); return "ko"; }, false, 15ms);
    check(expired.start("tab"));
    auto result = utterance(expired, "tab");
    if (result.warning.empty()) result = poll(expired, "tab");
    check(!result.cue && result.warning.starts_with("expired segment=1"));
    int calls = 0;
    LivePipeline failure([](auto) { return "ja"; }, [&](const auto&) {
        if (!calls++) throw std::runtime_error("private");
        return "ko";
    }, false);
    check(failure.start("tab"));
    utterance(failure, "tab");
    check(poll(failure, "tab").warning.starts_with("translation_failed segment=1"));
    utterance(failure, "tab");
    check(poll(failure, "tab").cue.value().segment == 2);
}
}

// Recognition slower than speech must still deliver some captions instead of expiring all of them.
void slowRecognition() {
    LivePipeline pipeline([](auto) { std::this_thread::sleep_for(200ms); return "ja"; },
        [](const auto&) { return "ko"; }, false, 300ms);
    check(pipeline.start("slow"));
    int delivered = 0;
    bool explained = false;
    const auto collect = [&](const FrameResult& result) {
        delivered += result.cue.has_value();
        explained |= result.warning.starts_with("expired") && result.warning.ends_with("reason=slow_stt");
    };
    for (int i = 0; i < 15; ++i) {
        collect(utterance(pipeline, "slow"));
        for (int n = 0; n < 12; ++n) {
            std::this_thread::sleep_for(10ms);
            collect(pipeline.push("slow", silence).value());
        }
    }
    std::cout << "slow_recognition_delivered=" << delivered << std::endl;
    check(explained && delivered >= 4);
}

void speechOnlyAndCloud() {
    using overlaytrans::network::LiveEngines;
    LivePipeline pipeline({}, {}, false);
    auto recognize = [](auto) { return "speech"; };
    auto speech = std::make_shared<LiveEngines>(LiveEngines{recognize, {}, {}, "stt"});
    check(pipeline.start("local", "hybrid", speech));
    auto frame = silence;
    frame.fill(.25f);
    for (int i = 0; i < 25; ++i) pipeline.push("local", frame);
    auto partial = poll(pipeline, "local").cue.value();
    check(!partial.final && partial.engine == "original" && partial.text.translation == "speech");
    auto final = poll(pipeline, "local").cue.value();
    check(final.final && final.revision > partial.revision && final.engine == "original");
    pipeline.close("local");

    std::promise<void> release;
    auto gate = release.get_future();
    auto cloud = std::make_shared<LiveEngines>(LiveEngines{recognize, [&](auto) {
        gate.wait();
        return "translated";
    }, {}, "deepl"});
    check(pipeline.start("external", "hybrid", cloud));
    utterance(pipeline, "external");
    auto first = poll(pipeline, "external");
    release.set_value();
    check(first.cue && !first.cue->final && first.cue->engine == "original");
    auto translated = poll(pipeline, "external").cue.value();
    check(translated.final && translated.revision > first.cue->revision && translated.text.translation == "translated");
    pipeline.close("external");

    cloud->translate = [](auto) -> std::string { throw std::runtime_error("unavailable"); };
    check(pipeline.start("failure", "quality", cloud));
    utterance(pipeline, "failure");
    auto fallback = poll(pipeline, "failure");
    check(fallback.warning.starts_with("deepl_failed") && fallback.cue && fallback.cue->engine == "original");
}

void policyAndBacklog() {
    using namespace overlaytrans;
    std::promise<void> release, started;
    auto gate = release.get_future();
    network::LiveOptions options;
    options.automatic = true;
    auto engines = std::make_shared<network::LiveEngines>();
    engines->recognize = [](auto) { return "\xe3\x81\xaf\xe3\x81\x84"; };
    engines->translate = [](auto&) { return "\xeb\x84\xa4"; };
    engines->refine = [&](const auto& r) {
        if (r.segment == 1) { started.set_value(); gate.wait_for(3s); }
        return translation::Refinement{"stale"};
    };
    LivePipeline pipeline({}, {}, false);
    check(pipeline.start("overload", "hybrid", engines));
    auto first = started.get_future();
    for (unsigned i = 1; i <= 12; ++i) {
        utterance(pipeline, "overload");
        auto cue = poll(pipeline, "overload").cue.value();
        check(cue.segment == i && cue.engine == "deepl");
        if (i == 1) check(first.wait_for(1s) == std::future_status::ready);
        if (i > 4) check(cue.final);
    }
    check(pipeline.metrics("overload")->find("\"peak_llm\":3") != std::string::npos);
    pipeline.close("overload");
    check(pipeline.start("auto", "hybrid", engines, options));
    release.set_value();
    utterance(pipeline,"auto");
    auto skipped = poll(pipeline,"auto").cue.value();
    check(skipped.final && skipped.engine == "deepl");
    check(pipeline.metrics("auto")->find("\"skipped\":1") != std::string::npos);
}

void repetitionGuard() {
    using overlaytrans::subtitle::collapseLoops;
    using namespace overlaytrans::translation;
    std::string clipped = "\xe3\x82\xac\xe3\x82\xb9\xe3\x83\x86\xe3\x83\xab";
    auto loop = clipped + clipped + clipped + clipped;
    check(collapseLoops(loop) && loop == clipped);
    auto normal = std::string("yes, yes! Very very good.");
    check(!collapseLoops(normal));
    std::string laugh = "ha ha ha ha ha ha";
    check(!collapseLoops(laugh));
    auto doubled = std::string("Where are you? Where are you?");
    check(collapseLoops(doubled) && doubled == "Where are you?");
    const std::string ko = "\xec\x98\xa4\xeb\x8a\x98 \xeb\xb0\xa9\xec\x86\xa1";
    auto repeated = ko + ". " + ko + "! " + ko + ".";
    const auto expected = ko + ".";
    int requests = 0;
    LivePipeline pipeline([](auto) { return "speech"; },
        [&](auto&) { return repeated; }, false, 8s, [&](const Request& r) -> Refinement {
            if (r.draft != expected) return {};
            if (r.segment == 2 && (r.history.size() != 1 ||
                r.history.front().second != "start " + expected + " end")) return {};
            ++requests;
            return {"start " + repeated + " end"};
        });
    check(pipeline.start("loops"));
    for (int i = 0; i < 2; ++i) {
        utterance(pipeline, "loops");
        check(poll(pipeline, "loops").cue.value().text.translation == expected);
        check(poll(pipeline, "loops").cue.value().text.translation == "start " + expected + " end");
    }
    check(requests == 2);
    const auto stats = pipeline.metrics("loops").value();
    check(stats.find("\"draft_loops\":2") != std::string::npos);
    check(stats.find("\"review_loops\":2") != std::string::npos);
}

void continuousSpeech() {
    using Buffer = overlaytrans::audio::SpeechBuffer;
    Buffer::Settings options;
    options.limit = 80;
    options.endSilenceFrames = 4;
    options.interimFrames = 0;
    options.adaptive = true;
    Buffer buffer(options);
    auto frame = silence;
    frame.fill(.004f);
    for (int i = 0; i < 100; ++i) check(buffer.push(frame).samples.empty());
    frame.fill(.2f);
    int finals = 0;
    for (int i = 0; i < 320; ++i) {
        auto update = buffer.push(frame);
        if (!update.samples.empty()) {
            check(update.final && update.samples.size() == 80 * 1600);
            ++finals;
        }
    }
    check(finals == 4);
}

void delayedReview() {
    using namespace overlaytrans::translation;
    std::promise<void> started, second;
    std::promise<bool> history;
    int n = 0;
    LivePipeline pipeline([&](auto) { return std::to_string(++n); },
        [&](const auto& source) {
            if (source == "2") second.set_value();
            return "draft" + source;
        }, false, 8s, [&](const Request& r) -> Refinement {
            if (r.segment == 1) {
                started.set_value();
                std::this_thread::sleep_for(5s);
                return {"first"};
            }
            history.set_value(r.history.size() == 1 && r.history.front().second == "first");
            return {"second"};
        });
    check(pipeline.start("delay"));
    utterance(pipeline, "delay");
    started.get_future().wait();
    check(poll(pipeline, "delay").cue->segment == 1);
    const auto start = LivePipeline::Clock::now();
    utterance(pipeline, "delay");
    check(second.get_future().wait_for(1s) == std::future_status::ready);
    auto draft = poll(pipeline, "delay").cue.value();
    check(!draft.final && draft.segment == 2);
    std::cout << "second_draft_ms=" << std::chrono::duration<double, std::milli>(
        LivePipeline::Clock::now() - start).count() << std::endl;
    auto ready = history.get_future();
    check(ready.wait_for(6s) == std::future_status::ready && ready.get());
    // The first review finished after the second draft and still reaches the previous line.
    auto late = poll(pipeline, "delay").cue.value();
    check(late.final && late.segment == 1 && late.text.translation == "first");
    auto final = poll(pipeline, "delay").cue.value();
    check(final.final && final.segment == 2 && final.text.translation == "second");
    const auto stats = pipeline.metrics("delay").value();
    check(stats.find("\"stale\":0,\"late\":1") != stats.npos);
}

// Only the utterance displayed just before the current one can be updated.
void lateReview() {
    std::promise<void> release, started;
    auto gate = release.get_future();
    int n = 0;
    LivePipeline pipeline([&](auto) { return std::to_string(++n); }, {}, false);
    auto engines = std::make_shared<overlaytrans::network::LiveEngines>();
    engines->provider = "llm";
    engines->recognize = [&](auto) { return std::to_string(++n); };
    engines->refine = [&](const auto& r) {
        if (r.segment == 1) { started.set_value(); gate.wait_for(5s); }
        return overlaytrans::translation::Refinement{"reviewed" + std::to_string(r.segment)};
    };
    check(pipeline.start("late", "hybrid", engines));
    for (unsigned i = 1; i <= 3; ++i) {
        utterance(pipeline, "late");
        auto cue = poll(pipeline, "late").cue.value();
        check(!cue.final && cue.segment == i && cue.engine == "original");
        if (i == 1) started.get_future().wait();
    }
    release.set_value();
    for (unsigned i = 2; i <= 3; ++i) {
        auto cue = poll(pipeline, "late").cue.value();
        check(cue.final && cue.segment == i && cue.text.translation == "reviewed" + std::to_string(i));
    }
    const auto stats = pipeline.metrics("late").value();
    check(stats.find("\"stale\":1,\"late\":1") != stats.npos);
}

void streamingReview() {
    using namespace overlaytrans;
    network::LiveOptions options;
    options.align = true;
    auto engines = std::make_shared<network::LiveEngines>();
    engines->provider = "hybrid";
    engines->aligned = [](auto, auto, bool) { return "sample"; };
    engines->translate = [](auto&) { return "draft"; };
    engines->refine = [](const auto& r) {
        r.preview("part");
        return translation::Refinement{"complete"};
    };
    LivePipeline pipeline({}, {}, false);
    check(pipeline.start("review", "hybrid", engines, options));
    utterance(pipeline, "review");
    auto cue = poll(pipeline, "review").cue.value();
    while (cue.engine != "llm") cue = poll(pipeline, "review").cue.value();
    check(!cue.final && cue.text.translation == "part");
    auto final = poll(pipeline, "review").cue.value();
    check(final.final && final.revision > cue.revision && final.text.translation == "complete");
}

void reviewFailureReasons() {
    using namespace overlaytrans::translation;
    int calls = 0;
    LivePipeline pipeline([](auto) { return "source"; }, [](const auto&) { return "draft"; }, false, 8s,
        [&](const Request&) -> Refinement {
            if (++calls == 3) throw std::runtime_error("private");
            throw ProviderError("usage_limit", "private", calls == 2);
        });
    check(pipeline.start("tab", "quality"));
    for (const std::string reason : {"usage_limit", "usage_limit", "invalid_response"}) {
        utterance(pipeline, "tab");
        auto result = poll(pipeline, "tab");
        const auto warning = result.warning;
        while (!result.cue) result = poll(pipeline, "tab");
        check(warning.starts_with("llm_failed") && warning.ends_with(" reason=" + reason));
        check(result.cue->final && result.cue->text.translation == "draft");
    }
    const auto stats = pipeline.metrics("tab").value();
    check(stats.find(R"("llm_failures":{"invalid_response":1,"usage_limit":2},"llm_paused":1)") != stats.npos);
    check(stats.find(R"("llm_ms":{"count":2,)") != stats.npos);
}

void alignedDraft(bool early) {
    using namespace overlaytrans;
    const std::string prefix = "abc123456789\xe3\x80\x82";
    const std::string id = "aligned";
    network::LiveOptions options;
    options.align = true;
    options.early = early;
    options.speech.interimFrames = 10;
    auto engines = std::make_shared<network::LiveEngines>();
    engines->recognize = [](auto) { return "unexpected"; };
    engines->provider = "deepl";
    engines->aligned = [prefix](auto, auto, bool final) { return prefix + (final ? "tail" : ""); };
    std::vector<std::string> requests;
    engines->translate = [&](const auto& source) {
        requests.push_back(source);
        return std::string(source == prefix ? "first" : "last");
    };
    LivePipeline pipeline({}, {}, false);
    check(pipeline.start(id, "hybrid", engines, options));
    auto voice = silence;
    voice.fill(.3f);
    for (int i = 0; i < 10; ++i) pipeline.push(id, voice);
    if (early) {
        for (int i = 0; i < 1000 && pipeline.metrics(id)->find("\"early_drafts\":1") == std::string::npos; ++i)
            std::this_thread::sleep_for(1ms);
        auto preview = pipeline.push(id, silence).value().cue.value();
        check(!preview.final && preview.text.translation == "first");
    }
    auto cue = poll(pipeline, id).cue.value();
    while (!cue.final) cue = poll(pipeline, id).cue.value();
    check(cue.text.translation == (early ? "first last" : "last"));
    if (early) check(requests == std::vector<std::string>{prefix, "tail"});
    else check(requests == std::vector<std::string>{prefix + "tail"});
}

void emptyRecognition() {
    int calls = 0;
    LivePipeline pipeline([&](auto) { return ++calls == 1 ? "" : "voice"; },
        [](const auto& text) { return text; },false);
    check(pipeline.start("quiet"));
    utterance(pipeline,"quiet");
    utterance(pipeline,"quiet");
    check(poll(pipeline,"quiet").cue.value().text.translation == "voice");
    auto stats = pipeline.metrics("quiet").value();
    check(stats.find("\"empty_stt_finals\":1") != stats.npos);
    check(stats.find("\"translation_ms\":{\"count\":1,") != stats.npos);
}

int main() {
    emptyRecognition();
    streamingReview();
    reviewFailureReasons();
    alignedDraft(true);
    alignedDraft(false);
    policyAndBacklog();
    repetitionGuard();
    continuousSpeech();
    delayedReview();
    lateReview();
    slowRecognition();
    speechOnlyAndCloud();
    overlaytrans::audio::SpeechBuffer speech;
    auto frame = silence;
    frame.fill(.25f);
    for (int i = 1; i < speech.maxFrames; ++i)
        check(speech.push(frame, false).samples.empty());
    auto final = speech.push(frame, false);
    check(final.final && final.samples.size() == 400000 && final.trailingFrames == 0);
    for (int i = 0; i < 80; ++i) speech.push(frame, false);
    check(!speech.push(silence, false).final);
    check(!speech.push(silence, false).final);
    check(speech.push(silence, false).final);
    LivePipeline ordered([](auto) { return "source"; }, [](auto&) { return "translation"; }, false);
    check(ordered.start("ordered"));
    check(ordered.push("ordered", silence, 1).has_value());
    check(ordered.push("ordered", silence, 1).has_value());
    check(!ordered.push("ordered", silence, 3));
    check(ordered.push("ordered", silence, 2).has_value());
    check(!ordered.push("ordered", silence, 1));
    independentStages();
    cancelAndRestart();
    stalePartial();
    expireAndFail();
    contextualTranslation();
    overlaytrans::monitoring::Latency window;
    for (int i = 1; i <= 300; ++i) window.add(i);
    check(window.json().find("\"p50\":172.") != std::string::npos);
    check(window.json().find("\"p99\":298.") != std::string::npos);
}
