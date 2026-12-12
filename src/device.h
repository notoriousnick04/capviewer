#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "scoring.h"

namespace capviewer {

struct DeviceInfo {
    std::string path;       // /dev/videoN
    std::string card;       // human name from the driver
    std::string driver;     // uvcvideo, ...
    std::string usb_speed;  // "480" (USB2), "5000"/"10000" (USB3), may be empty
    std::vector<FormatCandidate> formats;
};

struct ProbeResult {
    std::vector<DeviceInfo> devices;
    std::vector<std::string> warnings;  // devices skipped, reasons
};

// Enumerate /dev/video*, keep capture+streaming nodes, list their formats.
ProbeResult probe_devices();

// Parse the sysfs USB speed string ("480", "5000", "1.5", ...) into Mbit/s.
// Returns 0 when unknown. 480 means USB2, which cannot carry 1080p60 YUYV.
int usb_speed_mbps(const std::string& speed);

// Case-insensitive substring match of a device's card name. An empty filter
// matches everything; used to ignore other capture devices like a webcam.
bool matches_card_name(const std::string& card, const std::string& filter);

// Estimated uncompressed bitrate of a mode in Mbit/s (conservative 2 bytes
// per pixel for every format).
double estimated_mbps(const FormatCandidate& format);

// Whether the mode is expected to fit the USB link. Unknown speed => true,
// so a missing sysfs value never excludes a mode.
bool fits_link(const FormatCandidate& format, const std::string& usb_speed);

// Keep only modes that fit the link, unless none do, in which case the
// smallest-bitrate mode is kept so there is still something to try.
void prefer_link_fitting_formats(DeviceInfo& device);

// Manual overrides. Empty/zero fields mean "no restriction".
struct FormatFilter {
    std::string fourcc;
    int width = 0;
    int height = 0;
    double fps = 0.0;
};

struct Selection {
    const DeviceInfo* device = nullptr;
    std::size_t format_index = kNoIndex;
    int score = 0;
};

// Drop formats the presenter cannot display. The viewer only handles
// packed YUYV/UYVY, so leaving e.g. MJPG in the candidate set lets scoring
// pick a mode that presentation then immediately rejects.
void keep_presentable_formats(std::vector<DeviceInfo>& devices);

// Apply the filter, score what remains, and pick the best device+format.
Selection select_device(const std::vector<DeviceInfo>& devices,
                        const FormatFilter& filter, int display_width);

}  // namespace capviewer
