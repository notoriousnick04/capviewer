#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace capviewer {

inline constexpr std::size_t kNoIndex = static_cast<std::size_t>(-1);

// One advertised capture mode. fourcc is a printable V4L2 pixel format such as
// "YUYV" or "MJPG".
struct FormatCandidate {
    std::string fourcc;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double fps = 0.0;  // 0 => unknown
};

struct ScoreResult {
    int score = 0;
    std::string reason;  // human-readable breakdown, e.g. "fps -600, fmt -40, res 0"
};

// Lower latency is a higher score; see spec/SPEC.md section 2.
ScoreResult score_format(const FormatCandidate& fmt, int display_width);

// Index of the lowest-latency candidate, or kNoIndex when empty.
std::size_t choose_best(const std::vector<FormatCandidate>& candidates,
                        int display_width);

}  // namespace capviewer
