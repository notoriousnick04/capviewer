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

phosphor::FormatCandidate fmt(const char* fourcc, std::uint32_t w,
                               std::uint32_t h, double fps) {
    return phosphor::FormatCandidate{fourcc, w, h, fps};
}

// The viewer can only present YUYV/UYVY. Selection must never hand it a
// format like MJPG that it will immediately reject.
void test_unpresentable_formats_are_excluded() {
    phosphor::DeviceInfo d;
    d.path = "/dev/video0";
    d.formats = {
        fmt("MJPG", 1280, 720, 30.0),
        fmt("YUYV", 640, 480, 30.0),
        fmt("UYVY", 1920, 1080, 60.0),
    };
    std::vector<phosphor::DeviceInfo> devices{d};

    phosphor::keep_presentable_formats(devices);

    CHECK(devices.size() == 1);
    CHECK(devices[0].formats.size() == 2);
    CHECK(devices[0].formats[0].fourcc == "YUYV");
    CHECK(devices[0].formats[1].fourcc == "UYVY");
}

// A device whose formats are all unpresentable must be skipped by selection,
// so the app reports "no format matches" instead of starting then failing.
void test_device_with_only_unpresentable_formats_is_skipped() {
    phosphor::DeviceInfo d;
    d.path = "/dev/video1";
    d.formats = {fmt("MJPG", 1280, 720, 30.0), fmt("H264", 1920, 1080, 30.0)};
    std::vector<phosphor::DeviceInfo> devices{d};

    phosphor::keep_presentable_formats(devices);
    const phosphor::Selection sel =
        phosphor::select_device(devices, phosphor::FormatFilter{}, 1920);

    CHECK(devices[0].formats.empty());
    CHECK(sel.device == nullptr);
}

// The USB speed string drives diagnostics and the step-down decision; parse
// it defensively because sysfs may give "1.5" or nothing at all.
void test_usb_speed_parsing() {
    CHECK(phosphor::usb_speed_mbps("") == 0);
    CHECK(phosphor::usb_speed_mbps("480") == 480);
    CHECK(phosphor::usb_speed_mbps("5000") == 5000);
    CHECK(phosphor::usb_speed_mbps("10000") == 10000);
    CHECK(phosphor::usb_speed_mbps("1.5") == 1);
    CHECK(phosphor::usb_speed_mbps("garbage") == 0);
}

// Uncompressed 1080p60 needs ~1991 Mbit/s; USB2 (480) cannot carry it while
// the same mode is comfortable on USB3.
void test_link_fit_estimates() {
    const phosphor::FormatCandidate hd = fmt("YUYV", 1920, 1080, 60.0);
    CHECK(phosphor::estimated_mbps(hd) > 1980.0);
    CHECK(phosphor::estimated_mbps(hd) < 2000.0);

    CHECK(!phosphor::fits_link(hd, "480"));
    CHECK(phosphor::fits_link(hd, "5000"));
    CHECK(phosphor::fits_link(hd, ""));  // unknown link: never exclude

    const phosphor::FormatCandidate vga = fmt("YUYV", 640, 480, 30.0);
    CHECK(phosphor::fits_link(vga, "480"));
}

// On a slow link all oversized modes are removed; if none fit, the smallest
// mode is kept so the viewer still has something to try.
void test_prefer_link_fitting_formats() {
    phosphor::DeviceInfo d;
    d.path = "/dev/video2";
    d.usb_speed = "480";
    d.formats = {fmt("YUYV", 1920, 1080, 60.0), fmt("YUYV", 1280, 720, 60.0),
                 fmt("YUYV", 640, 480, 30.0)};
    phosphor::prefer_link_fitting_formats(d);
    CHECK(d.formats.size() == 1);
    CHECK(d.formats[0].width == 640);

    phosphor::DeviceInfo huge;
    huge.path = "/dev/video9";
    huge.usb_speed = "480";
    huge.formats = {fmt("YUYV", 1920, 1080, 60.0), fmt("YUYV", 1280, 720, 60.0)};
    phosphor::prefer_link_fitting_formats(huge);
    CHECK(huge.formats.size() == 1);
    CHECK(huge.formats[0].width == 1280);  // smallest bitrate kept
}

// The card filter must ignore the webcam even when the capture card is
// absent or re-enumerates; matching is a case-insensitive substring.
void test_card_name_matching() {
    CHECK(phosphor::matches_card_name("USB3 Video: USB3 Video", ""));
    CHECK(phosphor::matches_card_name("USB3 Video: USB3 Video", "USB3 Video"));
    CHECK(phosphor::matches_card_name("USB3 Video: USB3 Video", "usb3 video"));
    CHECK(phosphor::matches_card_name("USB3 Video: USB3 Video", "video"));
    CHECK(!phosphor::matches_card_name("USB2.0 HD UVC WebCam: USB2.0 HD",
                                        "USB3 Video"));
    CHECK(!phosphor::matches_card_name("USB2.0 HD UVC WebCam: USB2.0 HD", "usb3"));
}

// After filtering, the normal selection path picks a mode the viewer accepts.
void test_selection_picks_presentable_mode() {
    phosphor::DeviceInfo d;
    d.path = "/dev/video0";
    d.formats = {fmt("MJPG", 1280, 720, 30.0), fmt("YUYV", 640, 480, 30.0)};
    std::vector<phosphor::DeviceInfo> devices{d};

    phosphor::keep_presentable_formats(devices);
    const phosphor::Selection sel =
        phosphor::select_device(devices, phosphor::FormatFilter{}, 1920);

    CHECK(sel.device != nullptr);
    CHECK(sel.device->formats[sel.format_index].fourcc == "YUYV");
}

}  // namespace

int main() {
    test_unpresentable_formats_are_excluded();
    test_device_with_only_unpresentable_formats_is_skipped();
    test_usb_speed_parsing();
    test_card_name_matching();
    test_link_fit_estimates();
    test_prefer_link_fitting_formats();
    test_selection_picks_presentable_mode();

    if (g_failures == 0) {
        std::puts("test_device: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_device: %d failure(s)\n", g_failures);
    return 1;
}
