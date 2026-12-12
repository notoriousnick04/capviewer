#include "hotplug.h"

#include <cstdio>
#include <utility>
#include <vector>

#include "device.h"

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

capviewer::DeviceInfo dev(const char* path, const char* card, const char* driver,
                          std::vector<capviewer::FormatCandidate> formats) {
    capviewer::DeviceInfo d;
    d.path = path;
    d.card = card;
    d.driver = driver;
    d.formats = std::move(formats);
    return d;
}

const char* const kCard = "USB3 Video: USB3 Video";
const char* const kDriver = "uvcvideo";

void test_identity_survives_path_change() {
    const capviewer::CardIdentity wanted =
        capviewer::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    const capviewer::DeviceInfo candidate = dev("/dev/video5", kCard, kDriver, {});

    CHECK(capviewer::matches_identity(candidate, wanted));
}

void test_different_card_or_driver_rejected() {
    const capviewer::CardIdentity wanted =
        capviewer::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    CHECK(!capviewer::matches_identity(
        dev("/dev/video2", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {}), wanted));
    CHECK(!capviewer::matches_identity(
        dev("/dev/video2", kCard, "other_driver", {}), wanted));
}

void test_find_matching_picks_card_among_devices() {
    const capviewer::CardIdentity wanted =
        capviewer::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    const std::vector<capviewer::DeviceInfo> devices = {
        dev("/dev/video0", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {}),
        dev("/dev/video5", kCard, kDriver, {}),
    };

    const capviewer::DeviceInfo* found = capviewer::find_matching(devices, wanted);
    CHECK(found != nullptr);
    CHECK(found != nullptr && found->path == "/dev/video5");
}

// The same card can return on a USB2 port advertising MJPG at the top fps.
// Reconnect must still select a mode the viewer can present.
void test_reconnected_usb2_card_selects_presentable_mode() {
    const capviewer::DeviceInfo card = dev(
        "/dev/video5", kCard, kDriver,
        {fmt("MJPG", 1280, 720, 30.0), fmt("YUYV", 640, 480, 30.0)});
    const capviewer::CardIdentity wanted = capviewer::identity_of(card);

    const std::vector<capviewer::DeviceInfo> matches{card};
    const capviewer::DeviceInfo* found = capviewer::find_matching(matches, wanted);
    CHECK(found != nullptr);
    if (found == nullptr) {
        return;
    }

    std::vector<capviewer::DeviceInfo> candidates{*found};
    capviewer::keep_presentable_formats(candidates);
    const capviewer::Selection sel =
        capviewer::select_device(candidates, capviewer::FormatFilter{}, 1920);
    CHECK(sel.device != nullptr);
    CHECK(sel.device != nullptr &&
          sel.device->formats[sel.format_index].fourcc == "YUYV");
}

// Before the first connection there is no identity to match: any card may
// start the player, and find_matching picks the first device offered.
void test_empty_identity_matches_first_card() {
    const capviewer::CardIdentity none;
    const capviewer::DeviceInfo webcam =
        dev("/dev/video0", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {});
    const capviewer::DeviceInfo card = dev("/dev/video2", kCard, kDriver, {});
    CHECK(capviewer::matches_identity(webcam, none));

    const std::vector<capviewer::DeviceInfo> devices{webcam, card};
    CHECK(capviewer::find_matching(devices, none) == &devices[0]);
}

}  // namespace

int main() {
    test_identity_survives_path_change();
    test_different_card_or_driver_rejected();
    test_find_matching_picks_card_among_devices();
    test_reconnected_usb2_card_selects_presentable_mode();
    test_empty_identity_matches_first_card();

    if (g_failures == 0) {
        std::puts("test_hotplug: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_hotplug: %d failure(s)\n", g_failures);
    return 1;
}
