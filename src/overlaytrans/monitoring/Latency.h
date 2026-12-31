#pragma once

#include <algorithm>
#include <array>
#include <numeric>
#include <string>

namespace overlaytrans::monitoring {
// A bounded window. Sort only when the metrics endpoint is queried.
class Latency {
    std::array<double, 256> values_{};
    std::size_t count_ = 0;
public:
    std::size_t count() const { return count_; }
    void add(double value) { values_[count_++ % values_.size()] = value; }

    std::string json() const {
        auto sorted = values_;
        const auto n = std::min(count_, sorted.size());
        std::sort(sorted.begin(), sorted.begin() + n);
        const auto percentile = [&](std::size_t p) {
            return std::to_string(n ? sorted[(p * n + 99) / 100 - 1] : 0);
        };
        const auto total = std::accumulate(sorted.begin(), sorted.begin() + n, 0.0);
        return "{\"count\":" + std::to_string(count_) +
            ",\"window\":" + std::to_string(n) +
            ",\"mean\":" + std::to_string(n ? total / static_cast<double>(n) : 0) +
            ",\"p50\":" + percentile(50) + ",\"p95\":" + percentile(95) +
            ",\"max\":" + percentile(100) + ",\"p99\":" + percentile(99) + "}";
    }
};
}
