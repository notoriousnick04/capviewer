#include "cli.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <utility>

#ifndef CAPVIEWER_VERSION
#define CAPVIEWER_VERSION "0.0.0"
#endif

namespace capviewer {
namespace {

bool parse_size(const std::string& s, int& w, int& h) {
    const auto x = s.find_first_of("xX");
    if (x == std::string::npos) {
        return false;
    }
    const std::string ws = s.substr(0, x);
    const std::string hs = s.substr(x + 1);
    if (ws.empty() || hs.empty()) {
        return false;
    }

    char* end = nullptr;
    errno = 0;
    const long wv = std::strtol(ws.c_str(), &end, 10);
    if (errno != 0 || *end != '\0' || wv <= 0 || wv > 16384) {
        return false;
    }
    errno = 0;
    const long hv = std::strtol(hs.c_str(), &end, 10);
    if (errno != 0 || *end != '\0' || hv <= 0 || hv > 16384) {
        return false;
    }

    w = static_cast<int>(wv);
    h = static_cast<int>(hv);
    return true;
}

bool parse_fps(const std::string& s, double& fps) {
    char* end = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &end);
    if (errno != 0 || *end != '\0' || !std::isfinite(v) || v <= 0.0 || v > 1000.0) {
        return false;
    }
    fps = v;
    return true;
}

bool parse_seconds(const std::string& s, double& seconds) {
    char* end = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &end);
    if (errno != 0 || *end != '\0' || !std::isfinite(v) || v <= 0.0) {
        return false;
    }
    seconds = v;
    return true;
}

bool parse_positive_int(const std::string& s, int& value) {
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (errno != 0 || *end != '\0' || v <= 0 || v > 10000000) {
        return false;
    }
    value = static_cast<int>(v);
    return true;
}

bool parse_int_range(const std::string& s, int lo, int hi, int& value) {
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (errno != 0 || *end != '\0' || v < lo || v > hi) {
        return false;
    }
    value = static_cast<int>(v);
    return true;
}

bool valid_fourcc(const std::string& s) {
    if (s.size() != 4) {
        return false;
    }
    for (unsigned char c : s) {
        if (c < 32 || c > 126) {
            return false;
        }
    }
    return true;
}

}  // namespace

CliResult parse_cli(int argc, const char* const* argv) {
    CliOptions opts;

    int i = 1;
    auto need_value = [&](std::string& out) -> bool {
        if (i + 1 >= argc) {
            return false;
        }
        out = argv[++i];
        return true;
    };

    for (; i < argc; ++i) {
        const std::string arg = argv[i];

        if (arg == "--help" || arg == "-h") {
            opts.help = true;
        } else if (arg == "--version") {
            opts.version = true;
        } else if (arg == "--list") {
            opts.list = true;
        } else if (arg == "--stats") {
            opts.stats = true;
        } else if (arg == "--windowed") {
            opts.fullscreen = false;
        } else if (arg == "--full-range") {
            opts.full_range = true;
        } else if (arg == "--no-config") {
            opts.no_config = true;
        } else if (arg == "--no-audio") {
            opts.no_audio = true;
        } else if (arg == "--audio-offset") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--audio-offset requires milliseconds (0-250)"};
            }
            if (!parse_int_range(v, 0, 250, opts.audio_offset_ms)) {
                return {std::nullopt,
                        "--audio-offset must be 0-250 ms, got '" + v + "'"};
            }
        } else if (arg == "--audio-capture") {
            if (!need_value(opts.audio_capture)) {
                return {std::nullopt, "--audio-capture requires an ALSA device"};
            }
        } else if (arg == "--audio-playback") {
            if (!need_value(opts.audio_playback)) {
                return {std::nullopt, "--audio-playback requires an ALSA device"};
            }
        } else if (arg == "--device") {
            if (!need_value(opts.device)) {
                return {std::nullopt, "--device requires a path"};
            }
        } else if (arg == "--card") {
            if (!need_value(opts.card)) {
                return {std::nullopt, "--card requires a name"};
            }
        } else if (arg == "--format") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--format requires a fourcc (e.g. YUYV)"};
            }
            if (!valid_fourcc(v)) {
                return {std::nullopt,
                        "--format must be exactly 4 printable characters, got '" + v + "'"};
            }
            opts.fourcc = std::move(v);
        } else if (arg == "--size") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--size requires WxH"};
            }
            if (!parse_size(v, opts.width, opts.height)) {
                return {std::nullopt, "--size must look like 1920x1080, got '" + v + "'"};
            }
        } else if (arg == "--fps") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--fps requires a number"};
            }
            if (!parse_fps(v, opts.fps)) {
                return {std::nullopt, "--fps must be a positive number, got '" + v + "'"};
            }
        } else if (arg == "--frames") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--frames requires a count"};
            }
            if (!parse_positive_int(v, opts.frames)) {
                return {std::nullopt,
                        "--frames must be a positive integer, got '" + v + "'"};
            }
        } else if (arg == "--seconds") {
            std::string v;
            if (!need_value(v)) {
                return {std::nullopt, "--seconds requires a number"};
            }
            if (!parse_seconds(v, opts.seconds)) {
                return {std::nullopt,
                        "--seconds must be a positive number, got '" + v + "'"};
            }
        } else {
            return {std::nullopt, "unknown argument '" + arg + "'"};
        }
    }

    return {std::move(opts), {}};
}

std::string usage() {
    return "capviewer - low-latency capture card viewer\n"
           "\n"
           "Usage: capviewer [options]\n"
           "\n"
           "Options:\n"
           "  -h, --help        Show this help and exit\n"
           "      --version     Show the version and exit\n"
           "      --list        List capture devices, formats and scores, then exit\n"
           "      --device P    Use a specific device node (default: autodetect)\n"
           "      --card NAME   Only use devices whose name contains NAME\n"
           "      --format F    Force a pixel format fourcc, e.g. YUYV (default: best)\n"
           "      --size WxH    Force a capture size, e.g. 1920x1080 (default: best)\n"
           "      --fps N       Force a frame rate (default: best)\n"
           "      --frames N    Capture N frames headlessly, print stats, then exit\n"
           "      --seconds N   Present for N seconds, then exit (for testing)\n"
           "      --stats       Print latency/frame statistics\n"
           "      --windowed    Windowed instead of fullscreen\n"
           "      --full-range  Treat input as full-range video (default: limited)\n"
           "      --no-config   Ignore the saved settings file (and do not save)\n"
           "      --no-audio    Disable audio capture and playback\n"
           "      --audio-offset MS  Delay audio by 0-250 ms to match display lag\n"
           "      --audio-capture D  ALSA capture device (default: auto)\n"
           "      --audio-playback D ALSA playback device (default: default)\n";
}

std::string version_string() { return CAPVIEWER_VERSION; }

}  // namespace capviewer
