#include "scoring.h"

#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            ++g_failures;                                                \
        }                                                                \
    } while (0)

capviewer::FormatCandidate fmt(const char* fourcc, int w, int h, double fps) {
    return capviewer::FormatCandidate{fourcc, static_cast<std::uint32_t>(w),
                                      static_cast<std::uint32_t>(h), fps};
}

int score(const capviewer::FormatCandidate& c, int display_width = 1920) {
    return capviewer::score_format(c, display_width).score;
}

void test_fps_dominates() {
    CHECK(score(fmt("YUYV", 1920, 1080, 60.0)) == 1000);
    CHECK(score(fmt("YUYV", 1920, 1080, 30.0)) == 400);

    // 60fps MJPG beats 30fps uncompressed: fps is the hard floor.
    std::vector<capviewer::FormatCandidate> c = {fmt("YUYV", 1920, 1080, 30.0),
                                                 fmt("MJPG", 1920, 1080, 60.0)};
    CHECK(capviewer::choose_best(c, 1920) == 1);
    CHECK(score(c[1]) == 960);
}

void test_format_penalties() {
    CHECK(score(fmt("MJPG", 1920, 1080, 30.0)) == 360);
    CHECK(score(fmt("H264", 1920, 1080, 30.0)) == 150);
    CHECK(score(fmt("RGB3", 1920, 1080, 60.0)) == 990);
    // Uncompressed beats MJPG at the same fps.
    std::vector<capviewer::FormatCandidate> c = {fmt("MJPG", 1920, 1080, 60.0),
                                                 fmt("YUYV", 1920, 1080, 60.0)};
    CHECK(capviewer::choose_best(c, 1920) == 1);
}

void test_resolution_penalties() {
    CHECK(score(fmt("YUYV", 640, 480, 60.0)) == 700);   // too coarse
    CHECK(score(fmt("YUYV", 2560, 1440, 60.0)) == 900); // wider than display
    CHECK(score(fmt("YUYV", 2560, 1440, 60.0), 2560) == 1000);
    CHECK(score(fmt("YUYV", 640, 480, 60.0)) <
          score(fmt("YUYV", 1920, 1080, 60.0)));
}

void test_unknown_fps_is_conservative() {
    CHECK(score(fmt("YUYV", 1920, 1080, 0.0)) == 400);
}

void test_tiebreak_prefers_larger_area() {
    std::vector<capviewer::FormatCandidate> c = {fmt("YUYV", 1920, 1080, 60.0),
                                                 fmt("YUYV", 2560, 1440, 60.0)};
    CHECK(capviewer::choose_best(c, 2560) == 1);
}

void test_empty() {
    CHECK(capviewer::choose_best({}, 1920) == capviewer::kNoIndex);
}

void test_webcam_surrogate() {
    // What the attached webcam actually advertises: 720p MJPG@30 wins over
    // 720p YUYV@10 and 640x480 YUYV@30.
    std::vector<capviewer::FormatCandidate> c = {
        fmt("MJPG", 1280, 720, 30.0),
        fmt("YUYV", 1280, 720, 10.0),
        fmt("YUYV", 640, 480, 30.0),
    };
    CHECK(capviewer::choose_best(c, 1920) == 0);
    CHECK(score(c[0]) == 360);
    CHECK(score(c[1]) == 0);
    CHECK(score(c[2]) == 100);
}

}  // namespace

int main() {
    test_fps_dominates();
    test_format_penalties();
    test_resolution_penalties();
    test_unknown_fps_is_conservative();
    test_tiebreak_prefers_larger_area();
    test_empty();
    test_webcam_surrogate();

    if (g_failures == 0) {
        std::puts("test_scoring: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_scoring: %d failure(s)\n", g_failures);
    return 1;
}
