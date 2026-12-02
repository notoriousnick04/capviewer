#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "scoring.h"

namespace capviewer {

struct DeviceInfo {
    std::string path;    // /dev/videoN
    std::string card;    // human name from the driver
    std::string driver;  // uvcvideo, ...
    std::vector<FormatCandidate> formats;
};

struct ProbeResult {
    std::vector<DeviceInfo> devices;
    std::vector<std::string> warnings;  // devices skipped, reasons
};

// Enumerate /dev/video*, keep capture+streaming nodes, list their formats.
ProbeResult probe_devices();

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

// Apply the filter, score what remains, and pick the best device+format.
Selection select_device(const std::vector<DeviceInfo>& devices,
                        const FormatFilter& filter, int display_width);

}  // namespace capviewer
