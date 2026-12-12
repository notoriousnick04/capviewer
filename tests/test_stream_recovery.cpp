#include "stream_recovery.h"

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

// USB2 cannot carry the mode, so lowering it is the only useful move. On a
// faster (or unknown) link the mode fits, so the session itself is wedged and
// must be reopened, like restarting the app.
void test_recovery_action_by_link_speed() {
    CHECK(capviewer::recovery_action(480) == capviewer::RecoveryAction::StepDown);
    CHECK(capviewer::recovery_action(5000) == capviewer::RecoveryAction::Reopen);
    CHECK(capviewer::recovery_action(10000) == capviewer::RecoveryAction::Reopen);
    CHECK(capviewer::recovery_action(0) == capviewer::RecoveryAction::Reopen);
}

// Repeated reopens wait 3, 6, 12, 24, then stay at 30 seconds; a healthy
// frame starts over at 3.
void test_recovery_backoff_doubles_and_caps() {
    capviewer::RecoveryBackoff b;
    CHECK(b.delay() == 3.0);
    CHECK(b.fail() == 3.0);
    CHECK(b.delay() == 6.0);
    CHECK(b.fail() == 6.0);
    CHECK(b.fail() == 12.0);
    CHECK(b.fail() == 24.0);
    CHECK(b.fail() == 30.0);
    CHECK(b.fail() == 30.0);
    b.reset();
    CHECK(b.delay() == 3.0);
}

}  // namespace

int main() {
    test_recovery_action_by_link_speed();
    test_recovery_backoff_doubles_and_caps();

    if (g_failures == 0) {
        std::puts("test_stream_recovery: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_stream_recovery: %d failure(s)\n", g_failures);
    return 1;
}
