#include "cli.h"

#include <cstdio>
#include <initializer_list>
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

capviewer::CliResult parse(std::initializer_list<const char*> args) {
    std::vector<const char*> argv;
    argv.push_back("capviewer");
    for (const char* a : args) {
        argv.push_back(a);
    }
    return capviewer::parse_cli(static_cast<int>(argv.size()), argv.data());
}

void test_defaults() {
    auto r = parse({});
    CHECK(r.options.has_value());
    CHECK(r.options->fullscreen);
    CHECK(!r.options->stats);
    CHECK(r.options->device.empty());
    CHECK(r.options->fourcc.empty());
    CHECK(r.options->width == 0 && r.options->height == 0);
    CHECK(r.options->fps == 0.0);
    CHECK(r.options->frames == 0);
    CHECK(r.options->seconds == 0.0);
    CHECK(!r.options->no_config);
    CHECK(!r.options->no_audio);
    CHECK(!r.options->version);
    CHECK(r.options->audio_offset_ms == -1);
}

void test_flags() {
    auto r = parse({"--help", "--list", "--stats", "--windowed", "--full-range",
                    "--version"});
    CHECK(r.options.has_value());
    CHECK(r.options->help);
    CHECK(r.options->list);
    CHECK(r.options->stats);
    CHECK(!r.options->fullscreen);
    CHECK(r.options->full_range);
    CHECK(r.options->version);

    auto extra = parse({"--no-config", "--no-audio"});
    CHECK(extra.options.has_value());
    CHECK(extra.options->no_config);
    CHECK(extra.options->no_audio);
}

void test_values() {
    auto r = parse({"--device", "/dev/video0", "--format", "YUYV", "--size",
                    "1920x1080", "--fps", "60"});
    CHECK(r.options.has_value());
    CHECK(r.options->device == "/dev/video0");
    CHECK(r.options->fourcc == "YUYV");
    CHECK(r.options->width == 1920 && r.options->height == 1080);
    CHECK(r.options->fps == 60.0);

    auto upper = parse({"--size", "1280X720"});
    CHECK(upper.options.has_value());
    CHECK(upper.options->width == 1280 && upper.options->height == 720);

    auto frac = parse({"--fps", "59.94"});
    CHECK(frac.options.has_value());
    CHECK(frac.options->fps > 59.9 && frac.options->fps < 60.0);

    auto frames = parse({"--frames", "300"});
    CHECK(frames.options.has_value());
    CHECK(frames.options->frames == 300);

    auto seconds = parse({"--seconds", "2.5"});
    CHECK(seconds.options.has_value());
    CHECK(seconds.options->seconds > 2.4 && seconds.options->seconds < 2.6);

    auto audio = parse({"--audio-offset", "120", "--audio-capture", "hw:0,0",
                        "--audio-playback", "pulse"});
    CHECK(audio.options.has_value());
    CHECK(audio.options->audio_offset_ms == 120);
    CHECK(audio.options->audio_capture == "hw:0,0");
    CHECK(audio.options->audio_playback == "pulse");

    auto card = parse({"--card", "USB3 Video"});
    CHECK(card.options.has_value());
    CHECK(card.options->card == "USB3 Video");
}

void test_failures() {
    CHECK(!parse({"--size", "1920"}).options);
    CHECK(!parse({"--size", "0x720"}).options);
    CHECK(!parse({"--size", "1920x"}).options);
    CHECK(!parse({"--size", "x1080"}).options);
    CHECK(!parse({"--size", "abcxdef"}).options);
    CHECK(!parse({"--fps", "0"}).options);
    CHECK(!parse({"--fps", "-60"}).options);
    CHECK(!parse({"--fps", "abc"}).options);
    CHECK(!parse({"--format", "TOOLONG"}).options);
    CHECK(!parse({"--format", "YU"}).options);
    CHECK(!parse({"--device"}).options);
    CHECK(!parse({"--card"}).options);
    CHECK(!parse({"--frames", "0"}).options);
    CHECK(!parse({"--frames", "-1"}).options);
    CHECK(!parse({"--frames", "abc"}).options);
    CHECK(!parse({"--frames"}).options);
    CHECK(!parse({"--seconds", "0"}).options);
    CHECK(!parse({"--seconds", "-1"}).options);
    CHECK(!parse({"--seconds", "abc"}).options);
    CHECK(!parse({"--seconds"}).options);
    CHECK(!parse({"--audio-offset", "251"}).options);
    CHECK(!parse({"--audio-offset", "-1"}).options);
    CHECK(!parse({"--audio-offset", "abc"}).options);
    CHECK(!parse({"--audio-offset"}).options);
    CHECK(!parse({"--audio-capture"}).options);
    CHECK(!parse({"--audio-playback"}).options);
    CHECK(!parse({"--nonsense"}).options);
    CHECK(!parse({"positional"}).options);
}

}  // namespace

int main() {
    test_defaults();
    test_flags();
    test_values();
    test_failures();

    if (g_failures == 0) {
        std::puts("test_cli: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_cli: %d failure(s)\n", g_failures);
    return 1;
}
