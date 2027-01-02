#include "LivePipeline.h"
#include "overlaytrans/subtitle/Repetition.h"
#include "overlaytrans/monitoring/Latency.h"
#include "overlaytrans/monitoring/CaptionLog.h"

#include "overlaytrans/config/Settings.h"
#include "overlaytrans/translation/Failure.h"
#include <map>
#include <sstream>
#include <charconv>
#include <array>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <mutex>
#include <thread>
#include <utility>

namespace overlaytrans::network {
namespace {
using Clock = LivePipeline::Clock;
using namespace std::chrono_literals;
using monitoring::Latency;

double ms(Clock::duration elapsed) {
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

// Deliberately narrow allowlist. Negations, irony, incomplete clauses, names
// and untranslated kana must never be skipped on the basis of length alone.
bool clearReply(std::string source, std::string draft) {
    if (source.ends_with("。")) source.resize(source.size() - 3);
    if (draft.ends_with(".")) draft.pop_back();
    return (source == "はい" && draft == "네") ||
        (source == "ありがとう" && (draft == "고마워" || draft == "감사합니다")) ||
        (source == "おはよう" && draft == "좋은 아침");
}

struct Stats {
    Clock::time_point started = Clock::now();
    Latency llmWait, endpoint, ttft, deepL, llm, context, draftDelay;
    std::uint64_t earlyDrafts{}, emptyFinals{};
    std::uint64_t draftLoops{}, reviewLoops{};
    std::uint64_t kept{}, stale{}, late{}, finalized{}, depth{};
    std::uint64_t skipped{}, refined{}, drafts{}, received{}, selected{}, peakLlm{};
    std::uint64_t inputTokens{}, outputTokens{}, fallbacks{}, characters{}, llmPaused{};
    std::map<std::string, std::uint64_t> llmFailures;
    Latency sttWait, stt, rtf, translationWait, translation, dispatchWait, fromStart, fromEnd;
    std::uint64_t dropped{}, expired{}, failed{}, merged{}, delivered{}, peak{};
    std::string json(const std::string& queues) const {
        const auto perHour = 3600000. / std::max(1., ms(Clock::now() - started));
        const auto rate = [](auto success, auto total) {
            return std::to_string(total ? static_cast<double>(success) / total : 0.);
        };
        std::string failures;
        for (const auto& [reason, count] : llmFailures)
            failures += (failures.empty() ? "\"" : ",\"") + reason + "\":" + std::to_string(count);
        return "{\"llm_failures\":{" + failures + "},\"llm_paused\":" + std::to_string(llmPaused) +
            ",\"early_drafts\":" + std::to_string(earlyDrafts) + ",\"draft_loops\":" + std::to_string(draftLoops) +
            ",\"empty_stt_finals\":" + std::to_string(emptyFinals) +
            ",\"review_loops\":" + std::to_string(reviewLoops) + ",\"finalized\":" + std::to_string(finalized) +
            ",\"stale\":" + std::to_string(stale) + ",\"late\":" + std::to_string(late) + ",\"peak_ready\":" + std::to_string(depth) +
            ",\"kept_rate\":" + rate(kept, drafts) +
            ",\"draft_rate\":" + rate(drafts, deepL.count()) +
            ",\"refine_rate\":" + rate(refined, llm.count()) +
            ",\"skip_rate\":" + rate(skipped, llm.count() + skipped) +
            ",\"chars_per_hour\":" + std::to_string(perHour * characters) +
            ",\"tokens_per_hour\":" + std::to_string(perHour * (inputTokens + outputTokens)) +
            ",\"llm_wait_ms\":" + llmWait.json() + ",\"endpoint_ms\":" + endpoint.json() +
            ",\"ttft_ms\":" + ttft.json() + ",\"skipped\":" + std::to_string(skipped) +
            ",\"refined\":" + std::to_string(refined) + ",\"drafts\":" + std::to_string(drafts) +
            ",\"chat_received\":" + std::to_string(received) + ",\"chat_selected\":" + std::to_string(selected) +
            ",\"peak_llm\":" + std::to_string(peakLlm) + ",\"draft_from_end_ms\":" + draftDelay.json() + ",\"deepl_ms\":" + deepL.json() + ",\"llm_ms\":" + llm.json() +
            ",\"context_ms\":" + context.json() + ",\"input_tokens\":" + std::to_string(inputTokens) +
            ",\"output_tokens\":" + std::to_string(outputTokens) + ",\"fallbacks\":" + std::to_string(fallbacks) +
            ",\"deepl_chars\":" + std::to_string(characters) + ",\"stt_wait_ms\":" + sttWait.json() + ",\"stt_ms\":" + stt.json() +
            ",\"rtf\":" + rtf.json() + ",\"translation_wait_ms\":" + translationWait.json() +
            ",\"translation_ms\":" + translation.json() + ",\"dispatch_wait_ms\":" + dispatchWait.json() +
            ",\"from_start_ms\":" + fromStart.json() + ",\"from_end_ms\":" + fromEnd.json() +
            ",\"dropped\":" + std::to_string(dropped) + ",\"expired\":" + std::to_string(expired) +
            ",\"failed\":" + std::to_string(failed) + ",\"merged\":" + std::to_string(merged) +
            ",\"delivered\":" + std::to_string(delivered) + ",\"peak_finals\":" + std::to_string(peak) + queues + "}";
    }
};

struct Job {
    LiveCue cue;
    std::vector<float> samples;
    Clock::time_point start, end, queued;
    bool detached = false;
    std::string prefix, prefixDraft;
    std::string_view remainder() const {
        return std::string_view(cue.text.source).substr(prefix.size());
    }
    std::string draft(const translation::Translator& translate) const {
        auto rest = remainder();
        if (!prefixDraft.empty() && (rest.find_first_not_of(" .!?\t\r\n") == rest.npos || rest == "。" || rest == "！" || rest == "？"))
            return prefixDraft;
        auto tail = translate(std::string(rest));
        if (prefixDraft.empty() || tail.empty()) return tail;
        return prefixDraft + " " + tail;
    }
};
using Queue = std::deque<Job>;

struct Session {
    std::string id, mode;
    std::shared_ptr<const LiveEngines> engines;
    translation::Context context;
    Clock::time_point lastFrame = Clock::now();
    audio::SpeechBuffer buffer;
    // Timestamp history covers the maximum 25 s segment, including pre-roll.
    std::array<Clock::time_point, audio::SpeechBuffer::maxFrames> arrivals{};
    std::uint64_t frames{}, segment = 1, revision{}, finals{};
    LiveOptions options;
    Queue audio, transcripts, refinements, ready;
    std::uint64_t shown{}, shownRevision{}, shownBefore{};
    Stats stats;
    std::string warning, partial;
    std::uint64_t partialSegment{}, earlyAttempt{}, earlySegment{};
    std::string earlySource, earlyDraft;
    Clock::duration recognition{}; // Most recent finalized utterance that reached the model.
    Clock::time_point nextSummary = Clock::now() + 30s;
    std::optional<FrameResult> lastResponse;
    Clock::time_point sent;

    void report(const LiveCue& cue, const char* reason, const std::string& cause = {}) {
        warning = std::string(reason) + " segment=" + std::to_string(cue.segment) +
            " range_ms=" + std::to_string(cue.startMs) + "-" + std::to_string(cue.endMs);
        if (!cause.empty()) warning += " reason=" + cause;
        std::cerr << "Live: " << warning << '\n';
    }

    void finish(const Job& job) {
        if (job.cue.final && !job.detached) --finals;
    }

    void publish(Job job) {
        if (ready.size() >= 16) {
            finish(ready.front());
            ready.pop_front();
            ++stats.dropped;
        }
        ready.push_back(std::move(job));
        stats.depth = std::max<std::uint64_t>(stats.depth, ready.size());
    }

    void retirePartial(Queue& queue) {
        if (!queue.empty() && !queue.back().cue.final && queue.back().cue.engine != "deepl") {
            queue.pop_back();
            ++stats.merged;
        }
    }

    bool obsolete(const Job& job) {
        if (job.cue.final || (job.cue.segment == segment && job.cue.revision == revision))
            return false;
        ++stats.merged;
        return true;
    }

    // The renderer keeps the previous utterance above the current one, so its
    // translation is still useful after the next utterance has appeared.
    bool late(const LiveCue& cue) const {
        return cue.segment < shown && cue.segment >= shownBefore &&
            (cue.engine == "deepl" || (cue.engine == "llm" && cue.final));
    }

    // When recognition falls behind, starting a job that cannot finish in time makes
    // every later one late too. Skip it while newer finalized speech is waiting.
    bool hopeless(const Job& job, Clock::duration lifetime) {
        if (!job.cue.final || Clock::now() - job.end + recognition < lifetime ||
            std::none_of(audio.begin(), audio.end(), [](const Job& next) { return next.cue.final; })) return false;
        return expired(job, {}, "slow_stt");
    }

    bool expired(const Job& job, Clock::duration lifetime, const char* cause = "") {
        if (Clock::now() - job.end < lifetime) return false;
        ++stats.expired;
        if (job.cue.final) report(job.cue, "expired", cause);
        finish(job);
        return true;
    }
};
}

struct LivePipeline::Impl {
    std::shared_ptr<const LiveEngines> defaults;
    const double inputPrice = config::setting("OVERLAYTRANS_INPUT_PER_MILLION", 0., 0., 100000.);
    const double outputPrice = config::setting("OVERLAYTRANS_OUTPUT_PER_MILLION", 0., 0., 100000.);
    const double characterPrice = config::setting("OVERLAYTRANS_DEEPL_PER_MILLION", 0., 0., 100000.);
    const int historyWindow = config::setting("OVERLAYTRANS_HISTORY_MS", 60000, 0, 600000);
    const int chatWindow = config::setting("OVERLAYTRANS_CHAT_WINDOW_MS", 10000, 0, 60000);
    bool interim;
    std::chrono::milliseconds lifetime;
    std::mutex mutex;
    std::condition_variable_any changed;
    std::optional<Session> active;
    std::uint64_t generation = 0;
    monitoring::CaptionLog log;
    // Destroy workers before the state they access.
    std::jthread sttWorker, translationWorker, llmWorker;

    Impl(speech::Recognizer r, translation::Translator t, bool partial, std::chrono::milliseconds ttl, translation::Refiner refiner)
        : defaults(std::make_shared<LiveEngines>(LiveEngines{std::move(r), std::move(t), std::move(refiner)})),
          interim(partial), lifetime(ttl),
          sttWorker([this](std::stop_token stop) { run(stop, true); }),
          translationWorker([this](std::stop_token stop) { run(stop, false); }),
          llmWorker([this](std::stop_token stop) { refineLoop(stop); }) {}

    bool contextual(Job& job, std::uint64_t current, const std::string& mode, const LiveEngines& engines) {
        auto& cue = job.cue;
        auto& text = cue.text;
        const auto start = Clock::now();
        std::string draft;
        try {
            if (engines.translate) draft = job.draft(engines.translate);
        } catch (const std::exception&) {
            // LLM can translate directly if the draft provider is unavailable.
        }
        const auto afterDraft = Clock::now();
        const bool repeated = subtitle::collapseLoops(draft);
        std::unique_lock guard(mutex);
        if (!active || generation != current) return true;
        auto& s = *active;
        if (repeated) ++s.stats.draftLoops;
        if (draft.size() > 8192) draft.clear();
        if (engines.translate) {
            s.stats.deepL.add(ms(afterDraft - start));
            log.stage(current, cue.segment, cue.revision, "DeepL", draft,
                " api_ms=", ms(afterDraft - start), " since_end_ms=", ms(afterDraft - job.end),
                draft.empty() ? " failed" : "");
        }
        if (engines.translate && draft.empty()) {
            ++s.stats.fallbacks;
            s.report(cue, "deepl_failed");
        } else if (!draft.empty()) {
            s.stats.characters += std::count_if(job.remainder().begin(), job.remainder().end(),
                [](unsigned char c) { return (c & 0xc0) != 0x80; });
            text.translation = draft;
            cue.engine = "deepl";
            ++s.stats.drafts;
            s.context.remember(cue.endMs, text.source, draft, cue.segment);
            const auto remaining = lifetime - (Clock::now() - job.end);
            const char* reason = mode == "fast" ? "draft_only" :
                remaining < 350ms ? "deadline" : s.refinements.size() >= 3 ? "backlog" :
                s.options.automatic && !engines.hasGlossary && clearReply(text.source, draft) ? "clear_reply" :
                s.options.automatic && (remaining < 1500ms || s.refinements.size() >= 2) ? "pressure" : nullptr;
            if (reason) {
                ++s.stats.skipped;
                ++s.stats.kept;
                log.stage(current, cue.segment, cue.revision, "Skip", {}, " reason=", reason);
                return false;
            }
            if (mode == "hybrid") {
                auto preview = job;
                preview.cue.final = false;
                preview.queued = Clock::now();
                s.publish(std::move(preview));
                ++cue.revision;
            }
        }
        if (s.refinements.size() >= 3) {
            ++s.stats.skipped;
            s.report(cue, "llm_backlog");
            text.translation = text.source;
            cue.engine = "original";
            return false;
        }
        // Release the audio/draft budget before handing work to the bounded review queue.
        s.finish(job);
        job.detached = true;
        job.queued = Clock::now();
        s.stats.translation.add(ms(job.queued - start));
        s.refinements.push_back(std::move(job));
        s.stats.peakLlm = std::max<std::uint64_t>(s.stats.peakLlm, s.refinements.size());
        changed.notify_all();
        return true;
    }

    void refineLoop(std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::unique_lock guard(mutex);
            if (!changed.wait(guard, stop, [&] { return active && !active->refinements.empty(); })) return;
            auto& s = *active;
            Job job = std::move(s.refinements.front());
            s.refinements.pop_front();
            if (s.expired(job, lifetime)) continue;
            const auto current = generation;
            auto engines = s.engines;
            auto& cue = job.cue;
            auto& text = cue.text;
            const auto& draft = text.translation;
            const auto wait = ms(Clock::now() - job.queued);
            s.stats.llmWait.add(wait);
            const auto& opt = s.options;
            const auto snapshotStart = Clock::now();
            auto input = s.context.snapshot(cue.segment, cue.endMs, text.source, opt.chatMs, opt.historyMs,
                opt.turns, opt.chats, opt.budget);
            s.stats.selected = input.chat.size();
            if (!opt.stream) input.stream.clear();
            input.draft = draft;
            if (opt.align && s.mode == "hybrid") {
                input.preview = [this, current, &job, last = Clock::time_point{}](std::string part) mutable {
                    const auto now = Clock::now();
                    if (part.empty() || now - last < std::chrono::milliseconds(100)) return;
                    std::lock_guard lock(mutex);
                    if (!active || current != generation || active->shown > job.cue.segment ||
                        now - job.end >= lifetime) return;
                    subtitle::collapseLoops(part);
                    auto preview = job;
                    preview.cue.final = false;
                    preview.cue.engine = "llm";
                    preview.cue.text.translation = std::move(part);
                    preview.queued = now;
                    ++job.cue.revision;
                    active->publish(std::move(preview));
                    last = now;
                };
            }
            input.timeoutMs = std::min(opt.timeout, std::max(500,
                static_cast<int>(ms(lifetime - (Clock::now() - job.end)))));
            const auto contextTime = ms(Clock::now() - snapshotStart);
            s.stats.context.add(contextTime);
            log.stage(current, cue.segment, cue.revision, "Context", {},
                " build_ms=", contextTime, " received=", s.stats.received, " depth=", s.refinements.size(), " history=", input.history.size(), " chat=", input.chat.size());
            guard.unlock();

            const auto llmStart = Clock::now();
            translation::Refinement result;
            std::string cause = "invalid_response";
            bool paused = false;
            try {
                result = engines->refine(input);
                if (result.text.size() > 8192) result.text.clear();
            } catch (const translation::ProviderError& error) {
                cause = error.reason;
                paused = error.paused;
            } catch (const std::exception&) {
                // Keep the draft or show the original if both providers failed.
            }
            const auto llmEnd = Clock::now();
            const bool repeated = subtitle::collapseLoops(result.text);
            guard.lock();
            if (!active || generation != current) continue;
            if (repeated) ++s.stats.reviewLoops;
            if (result.ttftMs) s.stats.ttft.add(static_cast<double>(result.ttftMs));
            // A paused request never left this PC, so it must not lower the measured API time.
            if (!paused) s.stats.llm.add(ms(llmEnd - llmStart));
            log.stage(current, cue.segment, cue.revision, "LLM", result.text,
                " queue_ms=", wait, " ttft_ms=", result.ttftMs, " api_ms=", ms(llmEnd - llmStart), " since_end_ms=", ms(llmEnd - job.end),
                " glossary=", result.terms, " tokens_in=", result.inputTokens, " tokens_out=", result.outputTokens,
                result.text.empty() ? " failed reason=" + cause + (paused ? " paused" : "") : std::string());
            s.stats.inputTokens += result.inputTokens;
            s.stats.outputTokens += result.outputTokens;
            if (!draft.empty() && (result.text.empty() || draft == result.text)) ++s.stats.kept;
            if (!result.text.empty()) {
                text.translation = std::move(result.text);
                cue.engine = "llm";
                ++s.stats.refined;
                s.context.remember(cue.endMs, text.source, text.translation, cue.segment);
            } else {
                ++s.stats.fallbacks;
                ++s.stats.llmFailures[cause];
                if (paused) ++s.stats.llmPaused;
                s.report(cue, "llm_failed", cause);
                if (draft.empty()) {
                    text.translation = text.source;
                    cue.engine = "original";
                }
            }
            if (s.expired(job, lifetime)) continue;
            if (cue.segment < s.shown && !s.late(cue)) { ++s.stats.stale; continue; }
            job.queued = llmEnd;
            s.publish(std::move(job));
        }
    }

    // At most one early clause per utterance. A single draft worker also
    // owns the tail request, so finalization cannot race the prefix cache.
    void earlyClause(Job& job, std::uint64_t current, const LiveEngines& engines) {
        auto& cue = job.cue;
        const auto begin = Clock::now();
        std::string draft;
        try { draft = engines.translate(cue.text.source); }
        catch (const std::exception&) { return; }
        if (draft.empty() || draft.size() > 8192) return;
        subtitle::collapseLoops(draft);
        std::lock_guard lock(mutex);
        if (!active || current != generation) return;
        auto& s = *active;
        s.earlySegment = cue.segment;
        s.earlySource = cue.text.source;
        s.earlyDraft = draft;
        ++s.stats.earlyDrafts;
        s.stats.characters += std::count_if(s.earlySource.begin(), s.earlySource.end(),
            [](unsigned char c) { return (c & 0xc0) != 0x80; });
        log.stage(current, cue.segment, cue.revision, "DeepL-early", draft,
                  " api_ms=", ms(Clock::now() - begin));
        if (cue.segment != s.segment || s.expired(job, lifetime)) return;
        cue.engine = "deepl";
        cue.text.translation = std::move(draft);
        job.queued = Clock::now();
        s.publish(std::move(job));
    }

    void run(std::stop_token stop, bool stt) {
        const auto input = stt ? &Session::audio : &Session::transcripts;
        while (!stop.stop_requested()) {
            std::unique_lock lock(mutex);
            if (!changed.wait(lock, stop, [&] { return active && !((*active).*input).empty(); })) return;
            auto& queue = (*active).*input;
            Job job = std::move(queue.front());
            queue.pop_front();
            if (active->expired(job, lifetime, stt ? "slow_stt" : "")) continue;
            if (stt && active->hopeless(job, lifetime)) continue;
            const auto current = generation;
            const auto mode = active->mode;
            auto engines = active->engines;
            if (!stt && job.cue.final && active->earlySegment == job.cue.segment &&
                job.cue.text.source.starts_with(active->earlySource)) {
                job.prefix = active->earlySource;
                job.prefixDraft = active->earlyDraft;
            }
            const auto begin = Clock::now();
            (stt ? active->stats.sttWait : active->stats.translationWait).add(ms(begin - job.queued));
            if (!stt) log.stage(current, job.cue.segment, job.cue.revision, "Translate", {},
                " queue_ms=", ms(begin - job.queued));
            lock.unlock();

            bool failed = false, repeated = false;
            try {
                if (stt) {
                    job.cue.text.source = engines->aligned ? engines->aligned(job.samples, job.cue.segment, job.cue.final) :
                        engines->recognize(job.samples);
                    std::vector<float>().swap(job.samples);
                    failed = job.cue.text.source.size() > 8192;
                } else {
                    if (!job.cue.final && engines->aligned) {
                        earlyClause(job, current, *engines);
                        continue;
                    }
                    if (engines->refine) {
                        if (contextual(job, current, mode, *engines)) continue;
                    }
                    else {
                        job.cue.engine = engines->provider;
                        job.cue.text.translation = job.draft(engines->translate);
                        repeated = subtitle::collapseLoops(job.cue.text.translation);
                    }
                    failed = job.cue.text.translation.size() > 8192;
                    if (!failed) subtitle::toSrt(job.cue.text);
                }
            } catch (const std::exception&) {
                failed = true;
            }
            const auto completed = Clock::now();
            lock.lock();
            // Synchronous providers may finish after DELETE. Never publish into another session.
            if (!active || generation != current || stop.stop_requested()) continue;
            auto& s = *active;
            if (repeated) ++s.stats.draftLoops;
            const double elapsed = ms(completed - begin);
            (stt ? s.stats.stt : s.stats.translation).add(elapsed);
            if (stt) {
                if (job.cue.final && !failed && job.cue.text.source.empty()) ++s.stats.emptyFinals;
                if (job.cue.final) s.stats.endpoint.add(ms(job.queued - job.end));
                // Silence rejected before the model says nothing about its speed.
                if (job.cue.final && !job.cue.text.source.empty()) s.recognition = completed - begin;
                s.stats.rtf.add(elapsed / job.cue.text.durationMs);
                log.stage(current, job.cue.segment, job.cue.revision,
                    job.cue.final ? "STT" : "STT-partial", job.cue.text.source,
                    " audio_ms=", job.cue.text.durationMs, " endpoint_ms=", ms(job.queued - job.end),
                    " queue_ms=", ms(begin - job.queued), " infer_ms=", elapsed, " rtf=", elapsed / job.cue.text.durationMs,
                    " since_end_ms=", ms(completed - job.end), failed ? " failed" : "");
            } else if (!engines->refine) {
                const bool deepL = engines->provider == "deepl";
                if (deepL) {
                    s.stats.deepL.add(elapsed);
                    if (!failed && !job.cue.text.translation.empty()) {
                        ++s.stats.drafts;
                        ++s.stats.kept;
                        s.stats.characters += std::count_if(job.remainder().begin(), job.remainder().end(),
                            [](unsigned char c) { return (c & 0xc0) != 0x80; });
                    }
                }
                log.stage(current, job.cue.segment, job.cue.revision, deepL ? "DeepL" : "Translation",
                    job.cue.text.translation, " api_ms=", elapsed, " since_end_ms=", ms(completed - job.end),
                    failed || job.cue.text.translation.empty() ? " failed" : "");
            }
            if (s.obsolete(job)) continue;
            if (stt && !failed && !job.cue.final && !job.cue.text.source.empty()) {
                if (s.partialSegment != job.cue.segment) s.partial.clear();
                s.partialSegment = job.cue.segment;
                const auto& next = job.cue.text.source;
                if (s.partial == next) { ++s.stats.merged; continue; }
                auto stable = std::mismatch(next.begin(), next.end(), s.partial.begin(), s.partial.end()).first;
                while (stable != next.end() && (static_cast<unsigned char>(*stable) & 0xc0) == 0x80) --stable;
                log.stage(current, job.cue.segment, job.cue.revision, "Partial", {},
                    " stable_bytes=", stable - next.begin(), " mutable_bytes=", next.end() - stable);
                s.partial = next;
                const bool terminal = next.ends_with("。") || next.ends_with("！") ||
                    next.ends_with("？") || next.ends_with("です") || next.ends_with("ます");
                const bool continued = next.ends_with("て") || next.ends_with("けど") ||
                    next.ends_with("ので") || next.ends_with("は") || next.ends_with("を") ||
                    next.ends_with("ちょっと") || next.ends_with("、");
                s.buffer.boundaryHint(terminal ? -1 : continued ? 2 : 0);
            }
            if (!stt && engines->provider == "deepl" && (failed || job.cue.text.translation.empty())) {
                job.cue.text.translation = job.cue.text.source;
                job.cue.engine = "original";
                failed = false;
                ++s.stats.fallbacks;
                s.report(job.cue, "deepl_failed");
            }
            if (failed || job.cue.text.source.empty()) {
                if (failed) {
                    ++s.stats.failed;
                    s.report(job.cue, stt ? "stt_failed" : "translation_failed");
                }
                s.finish(job);
                continue;
            }
            if (s.expired(job, lifetime, stt ? "slow_stt" : "")) continue;
            if (!stt && engines->refine && job.cue.final && job.cue.engine != "original")
                s.context.remember(job.cue.endMs, job.cue.text.source, job.cue.text.translation, job.cue.segment);
            job.queued = completed;
            const auto& provider = engines->provider;
            if (stt && ((!job.cue.final && engines->refine) || provider == "stt" || provider == "deepl" || provider == "hybrid" || provider == "llm")) {
                // An explicitly enabled, stable Japanese clause is the only
                // exception to final-only external translation.
                if (!job.cue.final && engines->aligned && engines->translate && s.options.early &&
                    s.earlyAttempt != job.cue.segment && s.transcripts.empty()) {
                    auto& source = job.cue.text.source;
                    auto boundary = source.find("。");
                    if (boundary != source.npos) source.resize(boundary + std::string_view("。").size());
                    if (source.size() >= 15 && (source.ends_with("。") || source.ends_with("！") ||
                        source.ends_with("？") || source.ends_with("です") || source.ends_with("ます") ||
                        source.ends_with("ました") || source.ends_with("でした"))) {
                        s.earlyAttempt = job.cue.segment;
                        s.transcripts.push_back(std::move(job));
                        changed.notify_all();
                        continue;
                    }
                }
                const bool translate = job.cue.final && provider != "stt";
                if (provider == "stt" || (mode != "quality" && s.earlySegment != job.cue.segment)) {
                    auto preview = job;
                    preview.cue.engine = "original";
                    preview.cue.text.translation = preview.cue.text.source;
                    if (translate) {
                        preview.cue.final = false;
                        ++job.cue.revision;
                    }
                    s.publish(std::move(preview));
                }
                if (!translate) continue;
            }
            if (stt) s.transcripts.push_back(std::move(job));
            else s.publish(std::move(job));
            changed.notify_all();
        }
    }

    void ingest(Session& s, Frame frame) {
        const auto now = Clock::now();
        s.lastFrame = now;
        s.arrivals[s.frames++ % s.arrivals.size()] = now;
        const auto& provider = s.engines->provider;
        const bool liveText = provider == "stt" || provider == "deepl" || provider == "hybrid" || provider == "llm";
        if (now >= s.nextSummary) {
            log.summary(s.stats.json({}));
            s.nextSummary = now + 30s;
        }
        const bool idle = s.audio.empty() && s.transcripts.empty() && s.finals == 0;
        auto update = s.buffer.push(frame, idle && (interim || liveText) && (provider == "stt" || s.mode != "quality"));
        if (update.samples.empty()) return;

        const auto count = update.samples.size() / audio::SpeechBuffer::frameSamples;
        const auto last = s.frames - update.heldFrames;
        const auto first = last - count + update.leadingFrames;
        const auto end = last - update.trailingFrames;
        LiveCue cue{{{}, {}, static_cast<std::uint32_t>(count * 100)}, s.segment, ++s.revision,
                    first * 100, end * 100, update.final, 0};
        s.retirePartial(s.audio);
        if (!s.engines->aligned || update.final) s.retirePartial(s.transcripts);
        s.retirePartial(s.ready);
        if (update.final) {
            ++s.segment;
            s.revision = 0;
            ++s.stats.finalized;
            // Bound finalized audio through draft delivery. Review has its own limit.
            if (s.finals >= 8) {
                ++s.stats.dropped;
                s.report(cue, "overload");
                return;
            }
            s.stats.peak = std::max(s.stats.peak, ++s.finals);
        }
        s.audio.push_back({std::move(cue), std::move(update.samples),
            s.arrivals[first % s.arrivals.size()] - 100ms,
            s.arrivals[(end - 1) % s.arrivals.size()], now});
        changed.notify_all();
    }
};

LivePipeline::LivePipeline(speech::Recognizer r, translation::Translator t, bool interim,
                           std::chrono::milliseconds lifetime, translation::Refiner refine)
    : impl_(std::make_unique<Impl>(std::move(r), std::move(t), interim, lifetime, std::move(refine))) {}
LivePipeline::~LivePipeline() = default;

bool LivePipeline::busy() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->active && Clock::now() - impl_->active->lastFrame < 5s;
}

bool LivePipeline::start(std::string id, std::string mode,
                         std::shared_ptr<const LiveEngines> engines, LiveOptions options) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->active && Clock::now() - impl_->active->lastFrame < 5s) return false;
    ++impl_->generation;
    impl_->active.emplace().id = std::move(id);
    impl_->active->engines = engines ? std::move(engines) : impl_->defaults;
    impl_->active->mode = std::move(mode);
    if (options.historyMs < 0) options.historyMs = impl_->historyWindow;
    if (options.chatMs < 0) options.chatMs = impl_->chatWindow;
    impl_->log.configure(options.logLevel);
    impl_->active->options = options;
    impl_->active->buffer = audio::SpeechBuffer(options.speech);
    return true;
}

bool LivePipeline::chat(const std::string& id, const std::string& batch) {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->active || impl_->active->id != id || !impl_->active->engines->refine || batch.size() > 3200) return false;
    auto& s = *impl_->active;
    std::istringstream lines(batch);
    std::string line;
    for (int n = 0; n < 16 && std::getline(lines, line); ++n) {
        const auto split = line.find('\t');
        if (split == std::string::npos) continue;
        auto key = line.substr(0, split);
        if (key == "stream") s.context.stream(line.substr(split + 1));
        else {
            ++s.stats.received;
            auto at = s.frames * 100;
            const auto colon = key.find(':');
            if (key.starts_with('@') && colon != key.npos && colon > 1) {
                std::uint64_t age{};
                const auto end = key.data() + colon;
                const auto parsed = std::from_chars(key.data() + 1, end, age);
                if (parsed.ec != std::errc{} || parsed.ptr != end || age > 60000) continue;
                at -= std::min(at, age);
                key.erase(0, colon + 1);
            }
            s.context.add(at, key, line.substr(split + 1));
        }
    }
    return true;
}

void LivePipeline::close(const std::string& id) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->active && impl_->active->id == id) {
        impl_->log.summary(impl_->active->stats.json({}));
        impl_->active.reset();
    }
}

std::optional<FrameResult> LivePipeline::push(const std::string& id, Frame frame,
        std::optional<std::uint64_t> sequence) {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->active || impl_->active->id != id) return {};
    auto& s = *impl_->active;
    // An ambiguous connection failure can be retried without replaying input or billing twice.
    if (sequence && s.lastResponse && *sequence == s.frames) {
        auto replay = *s.lastResponse;
        if (replay.cue) {
            const auto age = ms(Clock::now() - s.sent);
            if (age >= replay.cue->remainingMs) replay.cue.reset();
            else replay.cue->remainingMs -= static_cast<std::uint32_t>(age);
        }
        return replay;
    }
    if ((sequence && *sequence != s.frames + 1) || (!sequence && s.lastResponse)) return {};
    FrameResult result;
    while (!s.ready.empty()) {
        auto job = std::move(s.ready.front());
        s.ready.pop_front();
        if (s.expired(job, impl_->lifetime)) continue;
        const bool late = s.late(job.cue);
        if ((job.cue.segment < s.shown && !late) || (job.cue.segment == s.shown && job.cue.revision <= s.shownRevision)) {
            ++s.stats.stale;
            s.finish(job);
            continue;
        }
        if (late) ++s.stats.late;
        else {
            if (job.cue.segment != s.shown) s.shownBefore = s.shown;
            s.shown = job.cue.segment;
            s.shownRevision = job.cue.revision;
        }
        const auto now = Clock::now();
        s.stats.dispatchWait.add(ms(now - job.queued));
        if (job.cue.engine == "deepl" && !job.detached) s.stats.draftDelay.add(ms(now - job.end));
        if (job.cue.final) {
            s.stats.fromStart.add(ms(now - job.start));
            s.stats.fromEnd.add(ms(now - job.end));
        }
        impl_->log.stage(impl_->generation, job.cue.segment, job.cue.revision,
            job.cue.final ? "Send-final" : "Send-preview", {}, " engine=", job.cue.engine,
            " queue_ms=", ms(now - job.queued), " depth=", s.ready.size(), " since_end_ms=", ms(now - job.end),
            " since_start_ms=", ms(now - job.start));
        ++s.stats.delivered;
        s.finish(job);
        job.cue.latencyMs = static_cast<std::uint32_t>(ms(now - job.end));
        job.cue.remainingMs = static_cast<std::uint32_t>(
            std::max(1.0, ms(impl_->lifetime - (now - job.end))));
        result.cue = std::move(job.cue);
        break;
    }
    impl_->ingest(s, frame);
    result.warning = std::exchange(s.warning, {});
    if (sequence) {
        s.sent = Clock::now();
        s.lastResponse = result;
    }
    return result;
}

std::optional<std::string> LivePipeline::metrics(const std::string& id) {
    Stats snapshot;
    std::string queues;
    {
        std::lock_guard lock(impl_->mutex);
        if (!impl_->active || impl_->active->id != id) return {};
        const auto& s = *impl_->active;
        snapshot = s.stats;
        auto info = s.engines->deviceInfo;
        std::erase_if(info, [](unsigned char c) { return c < 32 || c >= 127 || c == '"' || c == '\\'; });
        queues = ",\"device\":\"" + info + "\",\"llm_queue\":" + std::to_string(s.refinements.size()) +
            ",\"audio_queue\":" + std::to_string(s.audio.size()) +
            ",\"translation_queue\":" + std::to_string(s.transcripts.size()) +
            ",\"cue_queue\":" + std::to_string(s.ready.size()) +
            ",\"pending_finals\":" + std::to_string(s.finals);
    }
    if (impl_->inputPrice > 0 && impl_->outputPrice > 0 && impl_->characterPrice > 0) {
        const auto cost = (impl_->inputPrice * static_cast<double>(snapshot.inputTokens) +
            impl_->outputPrice * static_cast<double>(snapshot.outputTokens) +
            impl_->characterPrice * static_cast<double>(snapshot.characters)) / 1000000.;
        queues += ",\"estimated_cost\":" + std::to_string(cost);
    }
    return snapshot.json(queues);
}
}
