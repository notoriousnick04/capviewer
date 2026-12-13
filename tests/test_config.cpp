#include "config.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "settings.h"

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

void test_parse_and_clamp() {
    phosphor::Settings s;
    std::string err;
    const std::string text =
        "# comment\n"
        "\n"
        "  saturation = 1.25\n"
        "brightness=-0.1\n"
        "contrast = 1.5\n"
        "gamma = 9.0\n"
        "theme = 7\n"
        "audio_enabled = no\n"
        "audio_offset_ms = 999\n"
        "audio_capture = hw:3,0\n"
        "audio_playback = pulse\n"
        "preferred_card = USB3 Video\n"
        "unknown_future_key = whatever\n";

    CHECK(phosphor::parse_settings(text, s, err));
    CHECK(err.empty());
    CHECK(s.saturation > 1.249f && s.saturation < 1.251f);
    CHECK(s.brightness < -0.099f && s.brightness > -0.101f);
    CHECK(s.contrast > 1.499f && s.contrast < 1.501f);
    CHECK(s.gamma > 2.499f && s.gamma < 2.501f);  // clamped to 2.5
    CHECK(s.theme == 2);                         // clamped to 2
    CHECK(!s.audio_enabled);
    CHECK(s.audio_offset_ms == 250);             // clamped
    CHECK(s.audio_capture == "hw:3,0");
    CHECK(s.audio_playback == "pulse");
    CHECK(s.preferred_card == "USB3 Video");
}

void test_bad_input() {
    phosphor::Settings s;
    s.saturation = 0.7f;
    std::string err;

    CHECK(!phosphor::parse_settings("saturation 1.2\n", s, err));
    CHECK(!err.empty());
    CHECK(s.saturation > 0.699f && s.saturation < 0.701f);  // untouched

    // Malformed values are ignored, not fatal.
    CHECK(phosphor::parse_settings("saturation = banana\n", s, err));
    CHECK(s.saturation > 0.699f && s.saturation < 0.701f);

    CHECK(phosphor::parse_settings("audio_offset_ms = -20\n", s, err));
    CHECK(s.audio_offset_ms == 0);
}

void test_roundtrip() {
    phosphor::Settings in;
    in.saturation = 0.85f;
    in.brightness = 0.12f;
    in.contrast = 1.30f;
    in.gamma = 1.45f;
    in.theme = 2;
    in.audio_enabled = false;
    in.audio_offset_ms = 85;
    in.audio_capture = "hw:1,0";
    in.audio_playback = "default";
    in.preferred_card = "USB3 Video: USB3 Video";

    const std::string text = phosphor::serialize_settings(in);
    CHECK(text.find("saturation = 0.8500") != std::string::npos);
    CHECK(text.find("audio_offset_ms = 85") != std::string::npos);
    CHECK(text.find("preferred_card = USB3 Video: USB3 Video") != std::string::npos);

    phosphor::Settings out;
    std::string err;
    CHECK(phosphor::parse_settings(text, out, err));
    CHECK(out.theme == in.theme);
    CHECK(!out.audio_enabled);
    CHECK(out.audio_offset_ms == in.audio_offset_ms);
    CHECK(out.audio_capture == in.audio_capture);
    CHECK(out.audio_playback == in.audio_playback);
    CHECK(out.preferred_card == in.preferred_card);
    CHECK(out.gamma > 1.449f && out.gamma < 1.451f);
}

void test_save_load() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("phosphor-test-" + std::to_string(static_cast<long>(::getpid())));
    const std::filesystem::path path = root / "nested" / "phosphor.conf";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);

    phosphor::Settings in;
    in.saturation = 1.4f;
    in.brightness = -0.25f;
    in.theme = 1;
    in.audio_enabled = false;
    in.audio_offset_ms = 140;

    std::string err;
    CHECK(phosphor::save_settings(path.string(), in, err));
    CHECK(err.empty());
    CHECK(std::filesystem::exists(path));
    CHECK(!std::filesystem::exists(path.string() + ".tmp"));

    phosphor::Settings out;
    err.clear();
    CHECK(phosphor::load_settings(path.string(), out, err));
    CHECK(err.empty());
    CHECK(out.theme == 1);
    CHECK(!out.audio_enabled);
    CHECK(out.audio_offset_ms == 140);
    CHECK(out.saturation > 1.399f && out.saturation < 1.401f);
    CHECK(out.brightness < -0.249f && out.brightness > -0.251f);

    // Missing file is not an error.
    const std::string missing = (root / "nope.conf").string();
    err.clear();
    CHECK(!phosphor::load_settings(missing, out, err));
    CHECK(err.empty());

    std::filesystem::remove_all(root, ec);
}

void test_config_path_rejects_relative_xdg() {
    // XDG_CONFIG_HOME must be absolute; a relative value must not be used.
    const char* old = std::getenv("XDG_CONFIG_HOME");
    const std::string saved = old != nullptr ? old : "";
    const bool had = old != nullptr;
    const char* home = std::getenv("HOME");
    const std::string expected = (home != nullptr && *home != '\0')
                                     ? std::string(home) + "/.config/phosphor/phosphor.conf"
                                     : std::string();

    CHECK(::setenv("XDG_CONFIG_HOME", "relative/config", 1) == 0);
    CHECK(phosphor::config_path() == expected);

    if (had) {
        ::setenv("XDG_CONFIG_HOME", saved.c_str(), 1);
    } else {
        ::unsetenv("XDG_CONFIG_HOME");
    }
}

void test_config_path() {
    const char* old = std::getenv("XDG_CONFIG_HOME");
    std::string saved = old != nullptr ? old : "";
    const bool had = old != nullptr;

    CHECK(::setenv("XDG_CONFIG_HOME", "/tmp/xdg-test", 1) == 0);
    CHECK(phosphor::config_path() == "/tmp/xdg-test/phosphor/phosphor.conf");

    CHECK(::unsetenv("XDG_CONFIG_HOME") == 0);
    const std::string home = phosphor::config_path();
    CHECK(home.empty() || home.find("/phosphor/phosphor.conf") != std::string::npos);

    if (had) {
        ::setenv("XDG_CONFIG_HOME", saved.c_str(), 1);
    } else {
        ::unsetenv("XDG_CONFIG_HOME");
    }
}

void test_config_path_for_load() {
    // The pre-rename config is still read when the new location is absent,
    // so saved settings survive the rename.
    const char* old_xdg = std::getenv("XDG_CONFIG_HOME");
    const std::string saved = old_xdg != nullptr ? old_xdg : "";
    const bool had = old_xdg != nullptr;

    std::error_code ec;
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() /
        ("phosphor-config-test-" + std::to_string(static_cast<long>(::getpid())));
    std::filesystem::remove_all(root, ec);
    CHECK(::setenv("XDG_CONFIG_HOME", root.c_str(), 1) == 0);

    // Nothing on disk: load from the new location.
    CHECK(phosphor::config_path_for_load() ==
          (root / "phosphor" / "phosphor.conf").string());

    // Only the legacy file exists: use it.
    std::filesystem::create_directories(root / "capviewer", ec);
    {
        std::ofstream(root / "capviewer" / "capviewer.conf") << "hue = 1\n";
    }
    CHECK(phosphor::legacy_config_path() ==
          (root / "capviewer" / "capviewer.conf").string());
    CHECK(phosphor::config_path_for_load() ==
          (root / "capviewer" / "capviewer.conf").string());

    // Once the new file exists it wins.
    std::filesystem::create_directories(root / "phosphor", ec);
    {
        std::ofstream(root / "phosphor" / "phosphor.conf") << "hue = 2\n";
    }
    CHECK(phosphor::config_path_for_load() ==
          (root / "phosphor" / "phosphor.conf").string());

    std::filesystem::remove_all(root, ec);

    if (had) {
        ::setenv("XDG_CONFIG_HOME", saved.c_str(), 1);
    } else {
        ::unsetenv("XDG_CONFIG_HOME");
    }
}

}  // namespace

int main() {
    test_parse_and_clamp();
    test_bad_input();
    test_roundtrip();
    test_save_load();
    test_config_path_rejects_relative_xdg();
    test_config_path();
    test_config_path_for_load();

    if (g_failures == 0) {
        std::puts("test_config: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_config: %d failure(s)\n", g_failures);
    return 1;
}
