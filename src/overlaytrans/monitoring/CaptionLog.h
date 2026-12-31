#pragma once
#include "overlaytrans/config/Settings.h"
#include <condition_variable>
#include <fstream>
#include <atomic>
#include <algorithm>
#include <deque>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>

namespace overlaytrans::monitoring {
// Keep console I/O off the capture and inference threads.
class CaptionLog {
    const int defaultLevel = config::setting("OVERLAYTRANS_CAPTION_LOG", 2, 0, 2);
    std::atomic<int> level{defaultLevel};
    const std::string path = config::env("OVERLAYTRANS_METRICS_JSONL");
    std::mutex mutex;
    std::condition_variable_any changed;
    std::deque<std::string> pending;
    unsigned skipped = 0;
    std::jthread writer{[this](std::stop_token stop) {
        std::ofstream metrics;
        if (!path.empty()) metrics.open(path, std::ios::app);
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, stop, [&] { return !pending.empty(); });
            if (pending.empty()) break;
            auto line = std::move(pending.front());
            pending.pop_front();
            const auto lost = skipped;
            skipped = 0;
            lock.unlock();
            if (lost) std::cerr << "[caption] dropped log lines=" << lost << '\n';
            if (line.starts_with("{")) {
                if (metrics.is_open()) metrics << line << std::flush;
                if (level) std::cerr << "[stats] " << line;
            } else std::cerr << line;
            lock.lock();
        }
    }};
public:
    void configure(int value) { level = value < 0 ? defaultLevel : std::min(defaultLevel, value); }
    void summary(std::string json) {
        std::lock_guard lock(mutex);
        if (pending.size() >= 256) { ++skipped; return; }
        pending.push_back(std::move(json) + "\n");
        changed.notify_one();
    }
    template<class... Fields>
    void stage(std::uint64_t session, std::uint64_t segment, std::uint64_t revision,
               std::string_view name, std::string_view text, const Fields&... fields) {
        if (!level) return;
        std::ostringstream out;
        out << "[live " << session << " #" << segment << '.' << revision << "] " << name
            << std::fixed << std::setprecision(1);
        (out << ... << fields);
        if (level == 2 && !text.empty()) {
            out << " | ";
            for (unsigned char c : text)
                out << static_cast<char>(c < 32 || c == 127 ? ' ' : c);
        }
        out << '\n';
        std::lock_guard lock(mutex);
        if (pending.size() == 256) { ++skipped; return; }
        pending.push_back(out.str());
        changed.notify_one();
    }
};
}
