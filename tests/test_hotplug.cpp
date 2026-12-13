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

phosphor::FormatCandidate fmt(const char* fourcc, std::uint32_t w,
                               std::uint32_t h, double fps) {
    return phosphor::FormatCandidate{fourcc, w, h, fps};
}

phosphor::DeviceInfo dev(const char* path, const char* card, const char* driver,
                          std::vector<phosphor::FormatCandidate> formats) {
    phosphor::DeviceInfo d;
    d.path = path;
    d.card = card;
    d.driver = driver;
    d.formats = std::move(formats);
    return d;
}

const char* const kCard = "USB3 Video: USB3 Video";
const char* const kDriver = "uvcvideo";

void test_identity_survives_path_change() {
    const phosphor::CardIdentity wanted =
        phosphor::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    const phosphor::DeviceInfo candidate = dev("/dev/video5", kCard, kDriver, {});

    CHECK(phosphor::matches_identity(candidate, wanted));
}

void test_different_card_or_driver_rejected() {
    const phosphor::CardIdentity wanted =
        phosphor::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    CHECK(!phosphor::matches_identity(
        dev("/dev/video2", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {}), wanted));
    CHECK(!phosphor::matches_identity(
        dev("/dev/video2", kCard, "other_driver", {}), wanted));
}

void test_find_matching_picks_card_among_devices() {
    const phosphor::CardIdentity wanted =
        phosphor::identity_of(dev("/dev/video2", kCard, kDriver, {}));
    const std::vector<phosphor::DeviceInfo> devices = {
        dev("/dev/video0", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {}),
        dev("/dev/video5", kCard, kDriver, {}),
    };

    const phosphor::DeviceInfo* found = phosphor::find_matching(devices, wanted);
    CHECK(found != nullptr);
    CHECK(found != nullptr && found->path == "/dev/video5");
}

// The same card can return on a USB2 port advertising MJPG at the top fps.
// Reconnect must still select a mode the viewer can present.
void test_reconnected_usb2_card_selects_presentable_mode() {
    const phosphor::DeviceInfo card = dev(
        "/dev/video5", kCard, kDriver,
        {fmt("MJPG", 1280, 720, 30.0), fmt("YUYV", 640, 480, 30.0)});
    const phosphor::CardIdentity wanted = phosphor::identity_of(card);

    const std::vector<phosphor::DeviceInfo> matches{card};
    const phosphor::DeviceInfo* found = phosphor::find_matching(matches, wanted);
    CHECK(found != nullptr);
    if (found == nullptr) {
        return;
    }

    std::vector<phosphor::DeviceInfo> candidates{*found};
    phosphor::keep_presentable_formats(candidates);
    const phosphor::Selection sel =
        phosphor::select_device(candidates, phosphor::FormatFilter{}, 1920);
    CHECK(sel.device != nullptr);
    CHECK(sel.device != nullptr &&
          sel.device->formats[sel.format_index].fourcc == "YUYV");
}

// Before the first connection there is no identity to match: any card may
// start the player, and find_matching picks the first device offered.
void test_empty_identity_matches_first_card() {
    const phosphor::CardIdentity none;
    const phosphor::DeviceInfo webcam =
        dev("/dev/video0", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {});
    const phosphor::DeviceInfo card = dev("/dev/video2", kCard, kDriver, {});
    CHECK(phosphor::matches_identity(webcam, none));

    const std::vector<phosphor::DeviceInfo> devices{webcam, card};
    CHECK(phosphor::find_matching(devices, none) == &devices[0]);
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
