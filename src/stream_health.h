#pragma once

#include <cstddef>

namespace capviewer {

// Watches frame completeness over a time window and decides when the capture
// mode is too expensive for the link (e.g. 1080p60 over USB2 delivers mostly
// truncated frames). Header-only and allocation-free.
class StreamHealth {
public:
    // How long an unhealthy stream must persist before asking to step down.
    static constexpr double kWindowSeconds = 3.0;
    // Ignore tiny sample counts so a reconnect hiccup cannot trigger.
    static constexpr std::size_t kMinSamples = 30;
    // Right after (re)opening, the card settles and often emits short frames.
    static constexpr double kWarmupSeconds = 1.0;

    void reset(double now) {
        window_start_ = now;
        warmup_until_ = now + kWarmupSeconds;
        total_ = 0;
        incomplete_ = 0;
        requested_ = false;
    }

    // Record one dequeued frame. Returns true exactly once per unhealthy
    // window when the majority of frames could not be transferred whole.
    bool add(bool complete, double now) {
        if (now < warmup_until_) {
            return false;  // settling transients are not evidence of poor link
        }
        ++total_;
        if (!complete) {
            ++incomplete_;
        }
        if (requested_ || now - window_start_ < kWindowSeconds ||
            total_ < kMinSamples) {
            return false;
        }
        if (incomplete_ * 2 > total_) {
            requested_ = true;
            return true;
        }
        // Healthy window: start a fresh one so old samples cannot mask a
        // later degradation.
        window_start_ = now;
        total_ = 0;
        incomplete_ = 0;
        return false;
    }

    std::size_t total() const { return total_; }
    std::size_t incomplete() const { return incomplete_; }

private:
    double window_start_ = 0.0;
    double warmup_until_ = 0.0;
    std::size_t total_ = 0;
    std::size_t incomplete_ = 0;
    bool requested_ = false;
};

}  // namespace capviewer
