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
    // Empty means settings are memory-only (--no-config): the overlay can be
    // used, but Save reports that persistence is off.
    std::string config_path;
};

// Open the selected source and present it until the window is closed. Returns
// a process exit code.
int run_viewer(const Selection& selection, const ViewerOptions& options);

}  // namespace capviewer
