#pragma once

#include <cmath>

namespace capviewer {

// Whole seconds left on a retry countdown, rounded up, never negative.
inline int retry_seconds_left(double now, double retry_at) {
    const double left = retry_at - now;
    if (!(left > 0.0)) {
        return 0;
    }
    return static_cast<int>(std::ceil(left));
}

}  // namespace capviewer
