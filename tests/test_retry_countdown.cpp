#include "retry_countdown.h"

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

// The overlay shows whole seconds, rounded up, and never a negative value.
void test_counts_down_whole_seconds() {
    CHECK(capviewer::retry_seconds_left(0.0, 3.0) == 3);
    CHECK(capviewer::retry_seconds_left(0.5, 3.0) == 3);
    CHECK(capviewer::retry_seconds_left(1.0, 3.0) == 2);
    CHECK(capviewer::retry_seconds_left(2.0, 3.0) == 1);
    CHECK(capviewer::retry_seconds_left(2.9, 3.0) == 1);
    CHECK(capviewer::retry_seconds_left(3.0, 3.0) == 0);
    CHECK(capviewer::retry_seconds_left(9.0, 3.0) == 0);
}

}  // namespace

int main() {
    test_counts_down_whole_seconds();

    if (g_failures == 0) {
        std::puts("test_retry_countdown: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_retry_countdown: %d failure(s)\n", g_failures);
    return 1;
}
