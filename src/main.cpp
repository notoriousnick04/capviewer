#include <time.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "capture.h"
#include "cli.h"
#include "config.h"
#include "device.h"
#include "scoring.h"
#include "settings.h"
#include "viewer.h"

namespace {

// The viewer targets the eDP-1 panel; used only to score oversize modes.
constexpr int kDisplayWidth = 1920;

double mono_now() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
}

bool presentable(const phosphor::FormatCandidate& f) {
    return f.fourcc == "YUYV" || f.fourcc == "UYVY";
}

void print_list(const std::vector<phosphor::DeviceInfo>& devices) {
    for (const phosphor::DeviceInfo& d : devices) {
        const std::string speed_note =
            d.usb_speed.empty() ? std::string() : "  usb " + d.usb_speed + " Mbit/s";
        std::printf("%s  %s [%s]%s\n", d.path.c_str(), d.card.c_str(), d.driver.c_str(),
                    speed_note.c_str());

        // Mark the best mode the viewer can actually present, so --list agrees
        // with what autodetect selects for normal playback.
        std::vector<phosphor::FormatCandidate> displayable;
        std::vector<std::size_t> index_map;
        for (std::size_t i = 0; i < d.formats.size(); ++i) {
            if (presentable(d.formats[i])) {
                displayable.push_back(d.formats[i]);
                index_map.push_back(i);
            }
        }
        const std::size_t best_local = phosphor::choose_best(displayable, kDisplayWidth);
        const std::size_t best = best_local == phosphor::kNoIndex
                                     ? phosphor::kNoIndex
                                     : index_map[best_local];

        for (std::size_t i = 0; i < d.formats.size(); ++i) {
            const phosphor::FormatCandidate& f = d.formats[i];
            const phosphor::ScoreResult s = phosphor::score_format(f, kDisplayWidth);
            std::printf("  %s %4ux%-4u @%5.1f  score=%4d  (%s)%s%s\n", f.fourcc.c_str(),
                        f.width, f.height, f.fps, s.score, s.reason.c_str(),
                        i == best ? "  <- best" : "",
                        presentable(f) ? "" : "  [not presentable]");
        }
        std::puts("");
    }
}

std::string describe_filter(const phosphor::FormatFilter& f) {
    std::string s;
    if (!f.fourcc.empty()) {
        s += " format=" + f.fourcc;
    }
    if (f.width > 0) {
        s += " size=" + std::to_string(f.width) + "x" + std::to_string(f.height);
    }
    if (f.fps > 0.0) {
        s += " fps=" + std::to_string(f.fps);
    }
    return s.empty() ? std::string("(none)") : s;
}

// Task 3: prove frames flow at source rate before any pixels are presented.
int run_headless(const phosphor::Selection& sel, int frame_count) {
    const phosphor::FormatCandidate& f = sel.device->formats[sel.format_index];
    const phosphor::CaptureConfig cfg{sel.device->path, f.fourcc, f.width, f.height, f.fps};

    phosphor::Capture capture;
    std::string err;
    if (!capture.open(cfg, err) || !capture.start(err)) {
        std::fprintf(stderr, "phosphor: %s\n", err.c_str());
        return 1;
    }

    const phosphor::CaptureConfig& actual = capture.config();
    std::printf("capturing %s %ux%u @%.1f on %s — %d frames\n", actual.fourcc.c_str(),
                actual.width, actual.height, actual.fps, actual.device.c_str(), frame_count);

    const double started = mono_now();
    int got = 0;
    int non_monotonic = 0;
    double last_timestamp = -1.0;
    double delay_sum = 0.0;
    double delay_max = 0.0;

    while (got < frame_count) {
        phosphor::Frame frame;
        std::string frame_err;
        if (!capture.next_frame(1000, frame, frame_err)) {
            if (!frame_err.empty()) {
                std::fprintf(stderr, "phosphor: %s\n", frame_err.c_str());
                break;
            }
            continue;
        }

        if (last_timestamp >= 0.0 && frame.timestamp < last_timestamp) {
            ++non_monotonic;
        }
        last_timestamp = frame.timestamp;

        const double queue_delay = mono_now() - frame.timestamp;
        delay_sum += queue_delay;
        delay_max = std::max(delay_max, queue_delay);

        std::string release_err;
        if (!capture.release(frame, release_err)) {
            std::fprintf(stderr, "phosphor: %s\n", release_err.c_str());
            break;
        }
        ++got;
    }

    const double elapsed = mono_now() - started;
    const double fps = elapsed > 0.0 ? static_cast<double>(got) / elapsed : 0.0;
    std::printf(
        "frames=%d elapsed=%.2fs fps=%.1f dropped=%llu non_monotonic=%d "
        "queue_delay avg=%.2fms max=%.2fms\n",
        got, elapsed, fps, static_cast<unsigned long long>(capture.dropped()),
        non_monotonic, got > 0 ? (delay_sum / got) * 1000.0 : 0.0, delay_max * 1000.0);

    capture.stop();
    return got == frame_count ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    const phosphor::CliResult parsed = phosphor::parse_cli(argc, argv);
    if (!parsed.options) {
        std::fprintf(stderr, "phosphor: %s\n\n%s", parsed.error.c_str(),
                     phosphor::usage().c_str());
        return 2;
    }

    const phosphor::CliOptions& o = *parsed.options;
    if (o.help) {
        std::fputs(phosphor::usage().c_str(), stdout);
        return 0;
    }
    if (o.version) {
        std::printf("phosphor %s\n", phosphor::version_string().c_str());
        return 0;
    }

    const phosphor::ProbeResult probe = phosphor::probe_devices();
    if (probe.devices.empty() && (o.list || o.frames > 0)) {
        std::fputs("phosphor: no capture devices found\n", stderr);
        for (const std::string& w : probe.warnings) {
            std::fprintf(stderr, "  %s\n", w.c_str());
        }
        return 1;
    }

    if (o.list) {
        std::printf("capture devices: %zu\n\n", probe.devices.size());
        print_list(probe.devices);
        return 0;
    }

    std::vector<phosphor::DeviceInfo> candidates = probe.devices;
    if (!o.card.empty()) {
        candidates.erase(
            std::remove_if(candidates.begin(), candidates.end(),
                           [&](const phosphor::DeviceInfo& d) {
                               return !phosphor::matches_card_name(d.card, o.card);
                           }),
            candidates.end());
    }
    if (!o.device.empty()) {
        candidates.erase(
            std::remove_if(candidates.begin(), candidates.end(),
                           [&](const phosphor::DeviceInfo& d) { return d.path != o.device; }),
            candidates.end());
    }

    // Headless capture can exercise any advertised format; presentation can
    // only display packed YUYV/UYVY. Filter for the normal playback path so
    // autodetect never selects a mode the viewer would immediately reject.
    if (o.frames == 0) {
        phosphor::keep_presentable_formats(candidates);
        // On a USB2 link uncompressed 1080p60 cannot fit; prefer a mode the
        // link can carry instead of starting at the top and dropping frames.
        for (phosphor::DeviceInfo& d : candidates) {
            phosphor::prefer_link_fitting_formats(d);
        }
    }

    const phosphor::FormatFilter filter{o.fourcc, o.width, o.height, o.fps};
    const phosphor::Selection sel =
        phosphor::select_device(candidates, filter, kDisplayWidth);
    if (sel.device == nullptr && o.frames > 0) {
        std::fprintf(stderr, "phosphor: no format matches%s. Try --list.\n",
                     describe_filter(filter).c_str());
        return 1;
    }

    if (sel.device != nullptr) {
        const phosphor::FormatCandidate& f = sel.device->formats[sel.format_index];
        std::printf("selected %s \"%s\" %s %ux%u @%.1f  score=%d\n",
                    sel.device->path.c_str(), sel.device->card.c_str(),
                    f.fourcc.c_str(), f.width, f.height, f.fps, sel.score);
    }

    if (o.frames > 0) {
        return run_headless(sel, o.frames);
    }

    phosphor::Settings settings;
    const std::string config_path =
        o.no_config ? std::string() : phosphor::config_path();
    if (!config_path.empty()) {
        const std::string load_path = phosphor::config_path_for_load();
        std::string cfg_err;
        if (phosphor::load_settings(load_path, settings, cfg_err)) {
            std::printf("settings: %s\n", load_path.c_str());
        } else if (!cfg_err.empty()) {
            std::fprintf(stderr, "phosphor: config: %s\n", cfg_err.c_str());
        }
    }

    if (o.no_audio) {
        settings.audio_enabled = false;
    }
    if (o.audio_offset_ms >= 0) {
        settings.audio_offset_ms = o.audio_offset_ms;
    }
    if (!o.audio_capture.empty()) {
        settings.audio_capture = o.audio_capture;
    }
    if (!o.audio_playback.empty()) {
        settings.audio_playback = o.audio_playback;
    }
    phosphor::clamp_settings(settings);

    phosphor::ViewerOptions vo;
    vo.fullscreen = o.fullscreen;
    vo.full_range = o.full_range;
    vo.stats = o.stats;
    vo.seconds = o.seconds;
    vo.settings = settings;
    vo.filter = filter;
    vo.display_width = kDisplayWidth;
    vo.device_path = o.device;
    vo.card_filter = !o.card.empty() ? o.card : settings.preferred_card;
    vo.config_path = config_path;
    return phosphor::run_viewer(sel.device != nullptr ? &sel : nullptr, vo);
}
