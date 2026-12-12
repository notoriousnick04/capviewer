#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace capviewer {

// Bounded sample window for session statistics. The present loop produces one
// sample per frame; keeping all of them for the whole session would grow
// without bound, so only the newest N are retained. All methods are O(N).
template <std::size_t N>
class RollingStats {
public:
    void add(double value) {
        if (size_ < N) {
            values_[size_++] = value;
        } else {
            sum_ -= values_[pos_];
            values_[pos_] = value;
        }
        pos_ = (pos_ + 1) % N;
        sum_ += value;
    }

    std::size_t count() const { return size_; }

    void clear() {
        values_.fill(0.0);
        pos_ = 0;
        size_ = 0;
        sum_ = 0.0;
    }

    double avg() const { return size_ == 0 ? 0.0 : sum_ / static_cast<double>(size_); }

    double max() const {
        if (size_ == 0) {
            return 0.0;
        }
        double result = values_[0];
        for (std::size_t i = 1; i < size_; ++i) {
            result = std::max(result, values_[i]);
        }
        return result;
    }

    double p50() const { return percentile(0.50); }
    double p95() const { return percentile(0.95); }

private:
    double percentile(double p) const {
        if (size_ == 0) {
            return 0.0;
        }
        std::vector<double> sorted(values_.begin(), values_.begin() + size_);
        std::sort(sorted.begin(), sorted.end());
        const double idx = p * static_cast<double>(sorted.size() - 1);
        const std::size_t lo = static_cast<std::size_t>(idx);
        const std::size_t hi = std::min(lo + 1, sorted.size() - 1);
        const double frac = idx - static_cast<double>(lo);
        return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
    }

    std::array<double, N> values_{};
    std::size_t pos_ = 0;
    std::size_t size_ = 0;
    double sum_ = 0.0;
};

}  // namespace capviewer
