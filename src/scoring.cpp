#include "scoring.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace capviewer {
namespace {

// 0 = uncompressed YUV, 1 = RGB, 2 = MJPG, 3 = other, 4 = compressed video.
int format_rank(const std::string& fourcc) {
    static const char* const kYuv[] = {"YUYV", "UYVY", "YVYU", "NV12",
                                       "NV16", "NV21", "YV12", "YU12", "NV24"};
    static const char* const kRgb[] = {"RGB3", "BGR3", "RGB4", "BGR4", "RGBA",
                                       "BGRA", "AR24", "XR24", "AB24", "BA24"};
    for (const char* f : kYuv) {
        if (fourcc == f) {
            return 0;
        }
    }
    for (const char* f : kRgb) {
        if (fourcc == f) {
            return 1;
        }
    }
    if (fourcc == "MJPG" || fourcc == "JPEG") {
        return 2;
    }
    if (fourcc == "H264" || fourcc == "HEVC" || fourcc == "AVC1" || fourcc == "H265") {
        return 4;
    }
    return 3;
}

int format_penalty(int rank) {
    switch (rank) {
        case 0:
            return 0;
        case 1:
            return 10;
        case 2:
            return 40;
        case 4:
            return 250;
        default:
            return 50;
    }
}

int fps_penalty(double fps) {
    // Unknown fps is treated as 30: conservative, never rewards a guess.
    const double effective = fps > 0.0 ? fps : 30.0;
    const double capped = std::min(effective, 60.0);
    return static_cast<int>(std::lround((60.0 - capped) * 20.0));
}

}  // namespace

ScoreResult score_format(const FormatCandidate& fmt, int display_width) {
    int score = 1000;
    std::string reason;

    const int fps_pen = fps_penalty(fmt.fps);
    score -= fps_pen;
    reason += "fps " + std::to_string(-fps_pen);
    if (fmt.fps <= 0.0) {
        reason += " (unknown, assumed 30)";
    }

    const int rank = format_rank(fmt.fourcc);
    const int fmt_pen = format_penalty(rank);
    score -= fmt_pen;
    reason += ", fmt " + std::to_string(-fmt_pen);

    int res_pen = 0;
    if (fmt.width < 1280) {
        res_pen += 300;
    }
    if (display_width > 0 && static_cast<int>(fmt.width) > display_width) {
        res_pen += 100;
    }
    score -= res_pen;
    reason += ", res " + std::to_string(-res_pen);

    return {score, reason};
}

std::size_t choose_best(const std::vector<FormatCandidate>& candidates,
                        int display_width) {
    std::size_t best = kNoIndex;
    int best_score = 0;

    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const FormatCandidate& c = candidates[i];
        const int score = score_format(c, display_width).score;
        if (best == kNoIndex || score > best_score) {
            best = i;
            best_score = score;
            continue;
        }
        if (score < best_score) {
            continue;
        }

        // Equal score: prefer higher fps, then uncompressed, then larger area.
        const FormatCandidate& b = candidates[best];
        if (c.fps != b.fps) {
            if (c.fps > b.fps) {
                best = i;
            }
            continue;
        }
        const int ra = format_rank(c.fourcc);
        const int rb = format_rank(b.fourcc);
        if (ra != rb) {
            if (ra < rb) {
                best = i;
            }
            continue;
        }
        const long long area_a = static_cast<long long>(c.width) * c.height;
        const long long area_b = static_cast<long long>(b.width) * b.height;
        if (area_a > area_b) {
            best = i;
        }
    }

    return best;
}

}  // namespace capviewer
