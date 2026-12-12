#pragma once

#include <cmath>
#include <string>

namespace capviewer {

// Whole seconds left on a retry countdown, rounded up, never negative.
inline int retry_seconds_left(double now, double retry_at) {
    const double left = retry_at - now;
    if (!(left > 0.0)) {
        return 0;
    }
    return static_cast<int>(std::ceil(left));
}

// Second line of the waiting overlay. A present card with nothing the viewer
// can present gets an explanation instead of a countdown that never ends.
inline std::string retry_detail(bool card_without_format, int seconds_left) {
    if (card_without_format) {
        return "NO MATCHING FORMAT";
    }
    return "RETRYING IN " + std::to_string(seconds_left) + "S";
}

}  // namespace capviewer
