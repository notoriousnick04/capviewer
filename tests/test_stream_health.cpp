#include "stream_health.h"

#include <cstdio>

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

// Complete frames mean the stream is healthy: never ask to step down.
void test_complete_frames_stay_healthy() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    bool step = false;
    for (int i = 0; i < 300; ++i) {
        step = step || h.add(true, i * 0.016);  // ~5 s of 60 fps
    }
    CHECK(!step);
}

// A stream that is mostly truncated frames for several seconds is unhealthy:
// the caller should step down once, not on every following frame.
void test_incomplete_frames_request_one_step_down() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    int requests = 0;
    for (int i = 0; i < 300; ++i) {
        if (h.add(false, i * 0.016)) {
            ++requests;
        }
    }
    CHECK(requests == 1);
}

// Short glitches right after (re)connect must not trigger a step down.
void test_short_glitch_does_not_step_down() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    bool step = false;
    for (int i = 0; i < 60; ++i) {  // ~1 s of bad frames
        step = step || h.add(false, i * 0.016);
    }
    CHECK(!step);
}

// Recovery resets the decision: a later sustained failure can request again.
void test_recovery_allows_later_request() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    bool first = false;
    for (int i = 0; i < 300; ++i) {
        first = first || h.add(false, i * 0.016);
    }
    CHECK(first);

    h.reset(10.0);
    for (int i = 0; i < 300; ++i) {
        h.add(true, 10.0 + i * 0.016);
    }
    bool second = false;
    for (int i = 0; i < 300; ++i) {
        second = second || h.add(false, 20.0 + i * 0.016);
    }
    CHECK(second);
}

// Right after (re)opening a device the first frames are often short while the
// card settles. They must not count towards the step-down decision.
void test_warmup_frames_are_ignored() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    bool step = false;
    for (int i = 0; i < 20; ++i) {  // ~0.3 s of bad frames during warm-up
        step = step || h.add(false, i * 0.016);
    }
    CHECK(!step);
    CHECK(h.total() == 0);

    // After the warm-up a healthy stream keeps total() growing.
    h.add(true, 1.5);
    CHECK(h.total() == 1);
}

// Mixed streams where the majority is complete are considered healthy.
void test_minority_incomplete_is_healthy() {
    capviewer::StreamHealth h;
    h.reset(0.0);
    bool step = false;
    for (int i = 0; i < 300; ++i) {
        step = step || h.add(i % 5 != 0, i * 0.016);  // 20% incomplete
    }
    CHECK(!step);
}

}  // namespace

int main() {
    test_complete_frames_stay_healthy();
    test_incomplete_frames_request_one_step_down();
    test_short_glitch_does_not_step_down();
    test_recovery_allows_later_request();
    test_warmup_frames_are_ignored();
    test_minority_incomplete_is_healthy();

    if (g_failures == 0) {
        std::puts("test_stream_health: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_stream_health: %d failure(s)\n", g_failures);
    return 1;
}
