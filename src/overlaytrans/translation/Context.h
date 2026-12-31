#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace overlaytrans::translation {
struct Request {
    std::uint64_t segment{};
    std::string source, draft, stream;
    std::vector<std::pair<std::string, std::string>> history;
    std::vector<std::string> chat;
    int timeoutMs = 3800;
    // Synchronous callback valid only during the refiner call.
    std::function<void(std::string)> preview;
};
struct Refinement {
    std::string text;
    std::uint64_t inputTokens{}, outputTokens{}, ttftMs{}, terms{};
};
using Refiner = std::function<Refinement(const Request&)>;

// Owned by one live session. Times use the same 100 ms timeline as PCM.
class Context {
    struct Message {
        std::uint64_t at;
        std::string id, text;
    };
    std::deque<Message> messages_;
    struct Turn { std::uint64_t at, segment; std::string source, translation; };
    std::deque<Turn> history_;
    std::string stream_;
public:
    void stream(std::string value) {
        if (value.size() <= 512) stream_ = std::move(value);
    }
    void add(std::uint64_t at, std::string id, std::string text) {
        if (id.empty() || id.size() > 96 || text.empty() || text.size() > 240 ||
            text.find("://") != std::string::npos || text.find_first_not_of(" \t\r\n") == std::string::npos)
            return;
        while (!messages_.empty() && messages_.front().at + 60000 < at) messages_.pop_front();
        for (const auto& m : messages_) if (m.id == id) return;
        messages_.push_back({at, std::move(id), std::move(text)});
        if (messages_.size() > 500) messages_.pop_front();
    }
    void remember(std::uint64_t at, const std::string& ja, const std::string& ko, std::uint64_t segment = 0) {
        if (ja.size() + ko.size() > 2048) return;
        auto pos = std::lower_bound(history_.begin(), history_.end(), at,
            [](const Turn& turn, auto time) { return turn.at < time; });
        if (pos != history_.end() && pos->at == at) *pos = {at, segment, ja, ko};
        else history_.insert(pos, {at, segment, ja, ko});
        if (history_.size() > 32) history_.pop_front();
    }
    Request snapshot(std::uint64_t segment, std::uint64_t end, const std::string& source,
                     std::uint64_t window, std::uint64_t historyWindow = 60000,
                     std::size_t turns = 6, std::size_t chats = 12, std::size_t budget = 5296) const {
        Request r{segment, source, {}, stream_, {}, {}};

        for (auto i = history_.rbegin(); i != history_.rend(); ++i) {
            if (r.history.size() >= turns) break;
            if (i->segment >= segment || !historyWindow || i->at > end || end - i->at > historyWindow) continue;
            auto cost = i->source.size() + i->translation.size();
            if (cost > budget) break;
            budget -= cost;
            r.history.emplace_back(i->source, i->translation);
        }
        std::reverse(r.history.begin(), r.history.end());
        std::map<std::string, int> scores;
        for (const auto& m : messages_) {
            if (!window || m.at + window < end || m.at > end + 3000) continue;
            auto& score = scores[m.text];
            score = std::min(score + 1, 5);
        }
        std::vector<std::pair<int, std::string>> ranked;
        for (const auto& [text, count] : scores) {
            int score = count;
            // Match complete UTF-8 substrings of at least two Japanese characters.
            for (std::size_t i = 0; i + 6 <= text.size(); ++i) {
                if ((static_cast<unsigned char>(text[i]) & 0xf0) == 0xe0 &&
                    (static_cast<unsigned char>(text[i + 3]) & 0xf0) == 0xe0 &&
                    source.find(text.substr(i, 6)) != std::string::npos) {
                    score += 8;
                    break;
                }
            }
            ranked.emplace_back(score, text);
        }
        std::sort(ranked.rbegin(), ranked.rend());
        budget = std::min<std::size_t>(1200, budget);
        for (const auto& entry : ranked) {
            if (r.chat.size() >= chats) break;
            if (entry.second.size() > budget) continue;
            budget -= entry.second.size();
            r.chat.push_back(entry.second);
        }
        return r;
    }
};
}
