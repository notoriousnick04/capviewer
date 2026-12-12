#include "device.h"

#include <cstdio>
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

capviewer::FormatCandidate fmt(const char* fourcc, std::uint32_t w,
                               std::uint32_t h, double fps) {
    return capviewer::FormatCandidate{fourcc, w, h, fps};
}

// The viewer can only present YUYV/UYVY. Selection must never hand it a
// format like MJPG that it will immediately reject.
void test_unpresentable_formats_are_excluded() {
    capviewer::DeviceInfo d;
    d.path = "/dev/video0";
    d.formats = {
        fmt("MJPG", 1280, 720, 30.0),
        fmt("YUYV", 640, 480, 30.0),
        fmt("UYVY", 1920, 1080, 60.0),
    };
    std::vector<capviewer::DeviceInfo> devices{d};

    capviewer::keep_presentable_formats(devices);

    CHECK(devices.size() == 1);
    CHECK(devices[0].formats.size() == 2);
    CHECK(devices[0].formats[0].fourcc == "YUYV");
    CHECK(devices[0].formats[1].fourcc == "UYVY");
}

// A device whose formats are all unpresentable must be skipped by selection,
// so the app reports "no format matches" instead of starting then failing.
void test_device_with_only_unpresentable_formats_is_skipped() {
    capviewer::DeviceInfo d;
    d.path = "/dev/video1";
    d.formats = {fmt("MJPG", 1280, 720, 30.0), fmt("H264", 1920, 1080, 30.0)};
    std::vector<capviewer::DeviceInfo> devices{d};

    capviewer::keep_presentable_formats(devices);
    const capviewer::Selection sel =
        capviewer::select_device(devices, capviewer::FormatFilter{}, 1920);

    CHECK(devices[0].formats.empty());
    CHECK(sel.device == nullptr);
}

// The USB speed string drives diagnostics and the step-down decision; parse
// it defensively because sysfs may give "1.5" or nothing at all.
void test_usb_speed_parsing() {
    CHECK(capviewer::usb_speed_mbps("") == 0);
    CHECK(capviewer::usb_speed_mbps("480") == 480);
    CHECK(capviewer::usb_speed_mbps("5000") == 5000);
    CHECK(capviewer::usb_speed_mbps("10000") == 10000);
    CHECK(capviewer::usb_speed_mbps("1.5") == 1);
    CHECK(capviewer::usb_speed_mbps("garbage") == 0);
}

// After filtering, the normal selection path picks a mode the viewer accepts.
void test_selection_picks_presentable_mode() {
    capviewer::DeviceInfo d;
    d.path = "/dev/video0";
    d.formats = {fmt("MJPG", 1280, 720, 30.0), fmt("YUYV", 640, 480, 30.0)};
    std::vector<capviewer::DeviceInfo> devices{d};

    capviewer::keep_presentable_formats(devices);
    const capviewer::Selection sel =
        capviewer::select_device(devices, capviewer::FormatFilter{}, 1920);

    CHECK(sel.device != nullptr);
    CHECK(sel.device->formats[sel.format_index].fourcc == "YUYV");
}

}  // namespace

int main() {
    test_unpresentable_formats_are_excluded();
    test_device_with_only_unpresentable_formats_is_skipped();
    test_usb_speed_parsing();
    test_selection_picks_presentable_mode();

    if (g_failures == 0) {
        std::puts("test_device: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_device: %d failure(s)\n", g_failures);
    return 1;
}
