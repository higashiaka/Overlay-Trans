#include "SubtitleServer.h"
#include "LivePipeline.h"
#include "BrowserLink.h"
#include "overlaytrans/config/Settings.h"

#include <httplib.h>
#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <mutex>
#include <charconv>
#include <utility>
#include <iostream>
#include <stdexcept>

namespace overlaytrans::network {
namespace {
std::string quote(const std::string& value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char character : value) {
        if (character == '"' || character == '\\') {
            result.push_back('\\');
            result.push_back(static_cast<char>(character));
        } else if (character < 32) {
            result += "\\u00";
            result.push_back(hex[character >> 4]);
            result.push_back(hex[character & 15]);
        } else {
            result.push_back(static_cast<char>(character));
        }
    }
    return result + '"';
}
std::string token() {
    std::array<unsigned char, 16> bytes{};
    if (BCryptGenRandom(nullptr, bytes.data(), static_cast<ULONG>(bytes.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw std::runtime_error("Cannot create pairing token");
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (auto byte : bytes) {
        result.push_back(hex[byte >> 4]);
        result.push_back(hex[byte & 15]);
    }
    return result;
}

std::string cueJson(const subtitle::Subtitle& cue) {
    subtitle::toSrt(cue);
    if (cue.source.size() > 8192 || cue.translation.size() > 8192)
        throw std::runtime_error("Subtitle text exceeds server limit");
    return "{\"version\":1,\"source\":" + quote(cue.source) +
        ",\"translation\":" + quote(cue.translation) +
        ",\"duration_ms\":" + std::to_string(cue.durationMs) + "}";
}

struct LoopbackServer {
    httplib::Server server;
    const std::string pairingToken = token();
    int port;
    std::string host;

    LoopbackServer(std::uint16_t requestedPort, std::size_t payloadLimit) {
        server.new_task_queue = [] { return new httplib::ThreadPool(2); };
        server.set_payload_max_length(payloadLimit);
        port = requestedPort == 0 ? server.bind_to_any_port("127.0.0.1") :
            (server.bind_to_port("127.0.0.1", requestedPort) ? requestedPort : -1);
        if (port <= 0) throw std::runtime_error("Cannot bind subtitle server port");
        host = "127.0.0.1:" + std::to_string(port);
    }

    bool authorize(const httplib::Request& request, httplib::Response& response) const {
        response.set_header("Cache-Control", "no-store");
        const auto origin = request.get_header_value("Origin");
        constexpr std::string_view prefix = "chrome-extension://";
        const bool extension = origin.starts_with(prefix) && origin.size() == prefix.size() + 32 &&
            origin.find_first_not_of("abcdefghijklmnop", prefix.size()) == std::string::npos;
        if (!origin.empty() && !extension) response.status = 403;
        else if (request.get_header_value("Host") != host) response.status = 403;
        else if (request.get_header_value("Authorization") != "Bearer " + pairingToken) response.status = 401;
        else return true;
        return false;
    }

    void listen() {
        std::cout << "port=" << port << " token=" << pairingToken << std::endl;
        if (!server.listen_after_bind()) throw std::runtime_error("Subtitle server failed");
    }
};
}

void serveSubtitle(const subtitle::Subtitle& cue, std::uint16_t port) {
    const auto body = cueJson(cue);
    LoopbackServer local(port, 1024);
    local.server.Get("/v1/subtitle", [&](const httplib::Request& request, httplib::Response& response) {
        if (local.authorize(request, response))
            response.set_content(body, "application/json; charset=utf-8");
    });
    local.listen();
}

static void serve(speech::Recognizer recognize, translation::Translator translate,
    std::uint16_t port, bool interim, translation::Refiner refine, LiveMenu menu) {
    using audio::SpeechBuffer;
    constexpr auto frameBytes = SpeechBuffer::frameSamples * 2;
    const bool supportsChat = static_cast<bool>(refine);
    LivePipeline pipeline(std::move(recognize), std::move(translate), interim,
        std::chrono::seconds(8), std::move(refine));
    LoopbackServer local(port, frameBytes);
    BrowserLink link(local.port, local.pairingToken);
    local.server.Post("/v1/live/pair", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        if (!link.mapping || (request.body != "enable" && request.body != "disable")) {
            response.status = 409;
            return;
        }
        response.status = BrowserLink::registerHost(request.get_header_value("Origin"),
            request.body == "enable") ? 204 : 403;
    });

    local.server.Get("/v1/live/metrics", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        auto body = pipeline.metrics(request.get_header_value("X-Overlay-Session"));
        if (!body) response.status = 409;
        else response.set_content(*body, "application/json; charset=utf-8");
    });
    const auto preset = config::env("OVERLAYTRANS_REVIEW_PRESET");
    std::mutex starting, capabilities;
    local.server.Post("/v1/live/account", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        if (!menu.configure || request.get_header_value("Origin").empty()) { response.status=403; return; }
        std::unique_lock guard(starting, std::try_to_lock);
        if (!guard || (pipeline.busy() && request.body != "connect")) { response.status=409; return; }
        std::lock_guard lock(capabilities);
        if (menu.account=="pending") { response.status=409; return; }
        try {
            menu.configure(menu,"chatgpt",request.body);
            response.status=204;
        } catch (...) { response.status=502; }
    });
    local.server.Post("/v1/live/provider", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        if (!menu.configure || request.get_header_value("Origin").empty()) { response.status = 403; return; }
        std::unique_lock guard(starting, std::try_to_lock);
        if (!guard || pipeline.busy()) { response.status = 409; return; }
        std::lock_guard lock(capabilities);
        if (menu.account=="pending") { response.status=409; return; }
        try {
            auto id = request.get_header_value("X-OT-Service");
            if (id=="chatgpt") { response.status=422; return; }
            menu.configure(menu,id,request.body);
            response.status = 204;
        } catch (...) { response.status = 400; }
    });
    local.server.Get("/v1/live", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        std::unique_lock guard(starting, std::try_to_lock);
        std::lock_guard lock(capabilities);
        if (guard && menu.configure && menu.account=="pending") {
            try { menu.configure(menu,"chatgpt","status"); }
            catch (...) { response.status = 503; return; }
        }
        if (menu.configure) response.set_header("X-OT-Account",menu.account);
        if (menu.configure && preset.size()==32 && preset.find_first_not_of("abcdef0123456789")==preset.npos)
            response.set_header("X-OT-Review",preset);
        if (menu.configure) response.set_header("X-OT-Profile", "1");
        if (link.mapping) response.set_header("X-Overlay-Pair", "1");
        if (menu.select) {
            response.set_header("X-Overlay-Providers", menu.providers.empty() ? "none" : menu.providers);
            response.set_header("X-Overlay-Services", menu.services);
            response.set_header("X-OT-Plans", menu.planModels);
            response.set_header("X-OT-Models", menu.speechModels);
            response.set_header("X-OT-Align", "1");
        }
        response.status = 204;
    });

    local.server.Post("/v1/live/start", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        auto mode = request.get_header_value("X-Overlay-Mode");
        if (mode.empty()) mode = "hybrid";
        if (mode != "fast" && mode != "quality" && mode != "hybrid") {
            response.status = 400;
            return;
        }
        response.set_header("X-Overlay-Sequence", "1");
        // Reserve the start path before initializing the session.
        std::unique_lock guard(starting, std::try_to_lock);
        if (!guard || pipeline.busy() || menu.account=="pending") {
            response.status = 409;
            return;
        }
        if (menu.account=="registered" && request.get_header_value("X-Overlay-Service")=="chatgpt") {
            response.status=403; return;
        }
        LiveOptions options;
        const auto number = [&](const char* header, int fallback, int minValue, int maxValue) {
            if (!request.has_header(header)) return fallback;
            const auto text = request.get_header_value(header);
            int value{};
            const auto end = text.data() + text.size();
            const auto parsed = std::from_chars(text.data(), end, value);
            if (parsed.ec != std::errc{} || parsed.ptr != end || value < minValue || value > maxValue)
                throw std::invalid_argument("Invalid session option");
            return value;
        };
        try {
            options.planModel = request.get_header_value("X-OT-Plan");
            if (!options.planModel.empty() && (options.planModel.find(',') != std::string::npos ||
                ("," + menu.planModels + ",").find("," + options.planModel + ",") == std::string::npos))
                throw std::invalid_argument("Unknown subscription model");
            auto& speech = options.speech;
            speech.limit = number("X-OT-Limit", speech.limit, 30, 250);
            speech.endSilenceFrames = number("X-OT-Pause", speech.endSilenceFrames, 2, 10);
            speech.interimFrames = number("X-OT-Interim", 25, 0, 100);
            if (speech.interimFrames && speech.interimFrames < 10) throw std::invalid_argument("Interim");
            if (request.has_header("X-OT-Rms"))
                speech.threshold = number("X-OT-Rms", 6, 1, 100) / 1000.f;
            speech.adaptive = number("X-OT-Adaptive", 0, 0, 1) != 0;
            options.align = number("X-OT-Align", 0, 0, 1) != 0;
            options.early = number("X-OT-Early", 0, 0, 1) != 0;
            if (options.align) {
                if (!menu.select || mode == "quality") throw std::invalid_argument("AlignAtt needs previews");
                speech.interimFrames = 10;
                speech.limit = std::min(speech.limit, 100);
            }
            if (options.early && !options.align) throw std::invalid_argument("Early translation needs AlignAtt");
            options.margin = number("X-OT-Dynamic", 0, 0, 1) * 2000;
            options.historyMs = number("X-OT-History", -1, 0, 600);
            if (options.historyMs >= 0) options.historyMs *= 1000;
            options.chatMs = number("X-OT-Window", -1, 0, 60);
            if (options.chatMs >= 0) options.chatMs *= 1000;
            options.turns = number("X-OT-Turns", 6, 0, 24);
            options.chats = number("X-OT-Chats", 12, 0, 50);
            options.budget = number("X-OT-Budget", 5296, 0, 16384);
            options.automatic = number("X-OT-Automatic", 0, 0, 1) != 0;
            options.glossary = number("X-OT-Glossary", 1, 0, 1) != 0;
            options.stream = number("X-OT-Stream", 1, 0, 1) != 0;
            options.timeout = number("X-OT-Timeout", 3800, 500, 7500);
            options.logLevel = number("X-OT-Log", -1, -1, 2);
            options.model = number("X-OT-Model", 0, 0, 4);
            options.device = number("X-OT-Device", -2, -2, 1);
        } catch (const std::invalid_argument&) {
            response.status = 400;
            return;
        }
        std::shared_ptr<LiveEngines> selected;
        if (menu.select) {
            try {
                selected = std::make_shared<LiveEngines>(menu.select(
                    request.get_header_value("X-Overlay-Translator"), request.get_header_value("X-Overlay-Service"),
                    request.get_header_value("X-Overlay-Source"), request.get_header_value("X-Overlay-Target"), options));
            } catch (const std::exception&) {
                response.status = 422;
                return;
            }
        } else if (request.has_header("X-Overlay-Translator")) {
            response.status = 422;
            return;
        }
        if (supportsChat || (selected && selected->refine)) response.set_header("X-Overlay-Context", "1");
        const auto id = token();
        if (!pipeline.start(id, mode, selected, options)) response.status = 409;
        else response.set_content(id, "text/plain");
    });
    local.server.Post("/v1/live/chat", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        if (request.get_header_value("Content-Type") != "text/plain;charset=UTF-8" ||
            request.body.empty() || request.body.find('\0') != std::string::npos ||
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, request.body.data(),
                static_cast<int>(request.body.size()), nullptr, 0)) {
            response.status = 400;
            return;
        }
        response.status = pipeline.chat(request.get_header_value("X-Overlay-Session"), request.body) ? 204 : 409;
    });
    local.server.Delete("/v1/live", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        pipeline.close(request.get_header_value("X-Overlay-Session"));
        response.status = 204;
    });
    local.server.Post("/v1/live", [&](const httplib::Request& request, httplib::Response& response) {
        if (!local.authorize(request, response)) return;
        if (request.get_header_value("Content-Type") != "application/octet-stream") {
            response.status = 415;
            return;
        }
        if (request.body.size() != frameBytes) {
            response.status = 400;
            return;
        }
        std::array<float, SpeechBuffer::frameSamples> samples{};
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const int bits = static_cast<unsigned char>(request.body[2 * i]) +
                256 * static_cast<unsigned char>(request.body[2 * i + 1]);
            samples[i] = (bits < 32768 ? bits : bits - 65536) / 32768.0f;
        }

        const auto id = request.get_header_value("X-Overlay-Session");
        std::optional<std::uint64_t> sequence;
        if (request.has_header("X-Overlay-Sequence")) {
            const auto value = request.get_header_value("X-Overlay-Sequence");
            std::uint64_t number = 0;
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, number);
            if (parsed.ec != std::errc{} || parsed.ptr != end || number == 0) {
                response.status = 400;
                return;
            }
            sequence = number;
        }
        auto result = pipeline.push(id, samples, sequence);
        if (!result) {
            response.status = 409;
            return;
        }
        if (!result->warning.empty()) response.set_header("X-Overlay-Warning", result->warning);
        if (!result->cue) {
            response.status = 204;
            return;
        }
        const auto& cue = *result->cue;
        auto body = cueJson(cue.text);
        if (request.get_header_value("X-Overlay-Events") == "1") {
            body.pop_back();
            body += ",\"session_id\":" + quote(id) +
                ",\"segment_id\":" + std::to_string(cue.segment) +
                ",\"revision\":" + std::to_string(cue.revision) +
                ",\"status\":" + quote(cue.final ? "final" : "partial") +
                ",\"start_ms\":" + std::to_string(cue.startMs) +
                ",\"end_ms\":" + std::to_string(cue.endMs) +
                ",\"engine\":" + quote(cue.engine) +
                ",\"latency_ms\":" + std::to_string(cue.latencyMs) +
                ",\"expires_in_ms\":" + std::to_string(cue.remainingMs) + "}";
        }
        response.set_content(body, "application/json; charset=utf-8");
    });
    local.listen();
}

void serveSelectable(const LiveMenu& menu, std::uint16_t port) {
    serve({}, {}, port, false, {}, menu);
}

void serveLiveSubtitles(speech::Recognizer recognize, translation::Translator translate,
    std::uint16_t port, bool interim, translation::Refiner refine) {
    serve(std::move(recognize), std::move(translate), port, interim, std::move(refine), {});
}
}
