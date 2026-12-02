#include "spsc_ring.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <thread>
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

void test_capacity_and_fifo() {
    capviewer::SpscRing<int> ring;
    ring.reset(10);
    CHECK(ring.capacity() == 16);
    CHECK(ring.available() == 0);

    const int a[] = {0, 1, 2, 3, 4};
    CHECK(ring.push(a, 5) == 5);
    CHECK(ring.available() == 5);

    int out[16] = {};
    CHECK(ring.pop(out, 3) == 3);
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2);
    CHECK(ring.available() == 2);

    // Wrap around the buffer end.
    const int b[] = {5, 6, 7, 8, 9, 10, 11};
    CHECK(ring.push(b, 7) == 7);
    CHECK(ring.available() == 9);
    CHECK(ring.pop(out, 9) == 9);
    const int expected[] = {3, 4, 5, 6, 7, 8, 9, 10, 11};
    for (int i = 0; i < 9; ++i) {
        CHECK(out[i] == expected[i]);
    }
    CHECK(ring.available() == 0);
}

void test_overflow_keeps_old_data() {
    capviewer::SpscRing<int> ring;
    ring.reset(4);  // capacity 4
    const int a[] = {1, 2, 3};
    CHECK(ring.push(a, 3) == 3);

    const int b[] = {4, 5, 6};
    CHECK(ring.push(b, 3) == 1);  // only room for 4
    CHECK(ring.available() == 4);

    int out[4] = {};
    CHECK(ring.pop(out, 4) == 4);
    CHECK(out[0] == 1 && out[1] == 2 && out[2] == 3 && out[3] == 4);
}

void test_discard() {
    capviewer::SpscRing<int> ring;
    ring.reset(8);
    const int a[] = {0, 1, 2, 3, 4, 5};
    CHECK(ring.push(a, 6) == 6);
    ring.discard(4);
    CHECK(ring.available() == 2);

    int out[2] = {};
    CHECK(ring.pop(out, 2) == 2);
    CHECK(out[0] == 4 && out[1] == 5);

    ring.discard(10);  // more than available is fine
    CHECK(ring.available() == 0);
}

void test_threaded_stream() {
    capviewer::SpscRing<std::int32_t> ring;
    ring.reset(1024);
    constexpr std::int32_t kCount = 200000;

    std::atomic<bool> producer_done{false};
    std::atomic<std::int32_t> produced{0};

    std::thread producer([&]() {
        std::int32_t next = 0;
        while (next < kCount) {
            const std::int32_t chunk = (kCount - next) < 97 ? (kCount - next) : 97;
            std::int32_t buf[97];
            for (std::int32_t i = 0; i < chunk; ++i) {
                buf[i] = next + i;
            }
            const std::size_t wrote = ring.push(buf, static_cast<std::size_t>(chunk));
            next += static_cast<std::int32_t>(wrote);
            if (wrote == 0) {
                std::this_thread::yield();
            }
        }
        produced.store(next);
        producer_done.store(true);
    });

    std::int32_t expected = 0;
    std::int32_t buf[128];
    bool order_ok = true;
    while (expected < kCount) {
        const std::size_t got = ring.pop(buf, 128);
        for (std::size_t i = 0; i < got; ++i) {
            if (buf[i] != expected) {
                order_ok = false;
            }
            ++expected;
        }
        if (got == 0) {
            std::this_thread::yield();
        }
    }

    producer.join();
    CHECK(order_ok);
    CHECK(expected == kCount);
    CHECK(produced.load() == kCount);
    CHECK(producer_done.load());
    CHECK(ring.available() == 0);
}

}  // namespace

int main() {
    test_capacity_and_fifo();
    test_overflow_keeps_old_data();
    test_discard();
    test_threaded_stream();

    if (g_failures == 0) {
        std::puts("test_audio_ring: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_audio_ring: %d failure(s)\n", g_failures);
    return 1;
}
