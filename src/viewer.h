#pragma once

#include <string>

#include "device.h"
#include "settings.h"

namespace capviewer {

struct ViewerOptions {
    bool fullscreen = true;
    bool full_range = false;
    bool stats = false;   // print a line of live stats once per second
    double seconds = 0.0;  // >0 => auto-quit after this many seconds

    Settings settings;
    // Original CLI format restrictions, reused when a reconnected card must be
    // re-selected after re-enumeration.
    FormatFilter filter;
    int display_width = 1920;  // scoring reference for oversize modes
    // Requested /dev/videoN (--device). Only a preference for the first
    // connection: a card may re-enumerate under another node.
    std::string device_path;
    // Only devices whose card name contains this (case-insensitive). Empty
    // means any card. Applied at launch and on every retry, so a webcam can
    // never take the slot while the capture card is unplugged.
    std::string card_filter;
    // Empty means settings are memory-only (--no-config): the overlay can be
    // used, but Save reports that persistence is off.
    std::string config_path;
};

// Open the selected source and present it until the window is closed. A null
// selection starts in the waiting state and connects when a card appears.
// Returns a process exit code.
int run_viewer(const Selection* selection, const ViewerOptions& options);

}  // namespace capviewer
