#include "stats.h"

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

// A long session must not grow the latency buffer without bound: only the
// newest N samples are kept for the final stats.
void test_window_keeps_newest_samples() {
    capviewer::RollingStats<4> s;
    for (int i = 1; i <= 6; ++i) {
        s.add(static_cast<double>(i));
    }

    CHECK(s.count() == 4);
    CHECK(s.avg() > 4.499 && s.avg() < 4.501);  // (3 + 4 + 5 + 6) / 4
    CHECK(s.max() == 6.0);
}

void test_percentiles_over_window() {
    capviewer::RollingStats<8> s;
    for (int i = 1; i <= 8; ++i) {
        s.add(static_cast<double>(i));
    }

    CHECK(s.p50() > 4.499 && s.p50() < 4.501);
    CHECK(s.p95() > 7.649 && s.p95() < 7.651);
}

void test_empty_and_clear() {
    capviewer::RollingStats<4> s;
    CHECK(s.count() == 0);
    CHECK(s.avg() == 0.0);
    CHECK(s.max() == 0.0);
    CHECK(s.p50() == 0.0);
    CHECK(s.p95() == 0.0);

    s.add(9.0);
    CHECK(s.count() == 1);
    s.clear();
    CHECK(s.count() == 0);
    CHECK(s.max() == 0.0);
}

}  // namespace

int main() {
    test_window_keeps_newest_samples();
    test_percentiles_over_window();
    test_empty_and_clear();

    if (g_failures == 0) {
        std::puts("test_stats: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_stats: %d failure(s)\n", g_failures);
    return 1;
}
