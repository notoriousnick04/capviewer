#include "v4l_util.h"

#include <cstdio>
#include <string>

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

void test_roundtrip() {
    for (const char* f : {"YUYV", "MJPG", "NV12", "RGB3"}) {
        const std::string s = f;
        CHECK(capviewer::fourcc_to_string(capviewer::fourcc_from_string(s)) == s);
    }
}

void test_known_values() {
    // V4L2 fourcc is little-endian packing of the four characters.
    CHECK(capviewer::fourcc_from_string("YUYV") == 0x56595559u);
    CHECK(capviewer::fourcc_from_string("MJPG") == 0x47504A4Du);
}

void test_invalid() {
    CHECK(capviewer::fourcc_from_string("YU") == 0u);
    CHECK(capviewer::fourcc_from_string("") == 0u);
}

}  // namespace

int main() {
    test_roundtrip();
    test_known_values();
    test_invalid();

    if (g_failures == 0) {
        std::puts("test_v4l_util: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_v4l_util: %d failure(s)\n", g_failures);
    return 1;
}
