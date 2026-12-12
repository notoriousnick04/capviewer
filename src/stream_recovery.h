#pragma once

#include <algorithm>

namespace capviewer {

// What to do when frame completeness stays bad for a whole window.
enum class RecoveryAction { StepDown, Reopen };

// USB2 (<= 480 Mbit/s) cannot carry the mode, so lowering it is the only
// useful move. On a faster link the mode fits, so the capture session itself
// is wedged: reopen the same mode, like restarting the app. An unknown speed
// is treated as fast, because stepping down would not explain the failure.
inline RecoveryAction recovery_action(int link_mbps) {
    return link_mbps > 0 && link_mbps <= 480 ? RecoveryAction::StepDown
                                            : RecoveryAction::Reopen;
}

// Exponential backoff for repeated same-mode reopens: 3 s doubling up to 30 s.
// A stream that recovers resets it.
class RecoveryBackoff {
public:
    static constexpr double kInitialSeconds = 3.0;
    static constexpr double kMaxSeconds = 30.0;

    double delay() const { return delay_; }

    // Record one attempt and return the wait before the next one.
    double fail() {
        const double wait = delay_;
        delay_ = std::min(delay_ * 2.0, kMaxSeconds);
        return wait;
    }

    void reset() { delay_ = kInitialSeconds; }

private:
    double delay_ = kInitialSeconds;
};

}  // namespace capviewer
