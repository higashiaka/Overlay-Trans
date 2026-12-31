#pragma once

#include "SubtitleServer.h"
#include "overlaytrans/audio/SpeechBuffer.h"
#include <chrono>
#include <memory>
#include <optional>

namespace overlaytrans::network {
struct LiveCue {
    subtitle::Subtitle text;
    std::uint64_t segment, revision, startMs, endMs;
    bool final;
    std::uint32_t remainingMs;
    std::string engine = "default";
    std::uint32_t latencyMs{};
};

struct FrameResult {
    std::optional<LiveCue> cue;
    std::string warning;
};

// A single active tab. Workers outlive sessions so model contexts stay thread-confined.
class LivePipeline {
public:
    using Clock = std::chrono::steady_clock;
    using Frame = std::span<const float, audio::SpeechBuffer::frameSamples>;
    LivePipeline(speech::Recognizer recognize, translation::Translator translate,
                 bool interim, std::chrono::milliseconds lifetime = std::chrono::seconds(8),
                 translation::Refiner refine = {});
    ~LivePipeline();
    bool busy() const;
    bool start(std::string id, std::string mode = "hybrid",
               std::shared_ptr<const LiveEngines> engines = {}, LiveOptions options = {});
    bool chat(const std::string& id, const std::string& batch);
    void close(const std::string& id);
    std::optional<FrameResult> push(const std::string& id, Frame frame,
        std::optional<std::uint64_t> sequence = std::nullopt);
    std::optional<std::string> metrics(const std::string& id);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
