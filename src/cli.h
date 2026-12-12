#pragma once

#include <optional>
#include <string>

namespace capviewer {

// Everything the CLI can influence. Empty/zero means "let autodetect decide".
struct CliOptions {
    bool help = false;
    bool version = false;
    bool list = false;
    bool stats = false;
    bool fullscreen = true;
    bool full_range = false;
    bool no_config = false;
    bool no_audio = false;

    std::string device;   // e.g. /dev/video0
    std::string card;     // only devices whose card name contains this
    std::string fourcc;   // e.g. YUYV
    int width = 0;        // 0 => autodetect
    int height = 0;       // 0 => autodetect
    double fps = 0.0;     // 0 => autodetect
    int frames = 0;       // >0 => capture that many frames headlessly and exit
    double seconds = 0.0;  // >0 => presentation auto-quits after this long

    // Audio overrides. offset < 0 means "keep the config/default value".
    int audio_offset_ms = -1;
    std::string audio_capture;
    std::string audio_playback;
};

struct CliResult {
    std::optional<CliOptions> options;  // set on success
    std::string error;                  // set on failure
};

// Parse argv. Never exits, never prints.
CliResult parse_cli(int argc, const char* const* argv);

// Human-readable usage text (ends with a newline).
std::string usage();

// Project version, from the CMake project() version.
std::string version_string();

}  // namespace capviewer
