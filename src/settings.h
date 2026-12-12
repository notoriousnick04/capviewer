#pragma once

#include <algorithm>
#include <string>

namespace capviewer {

// User-tunable state. Persisted (optionally) by config.cpp and driven at runtime
// by the retro settings overlay.
struct Settings {
    float saturation = 1.0f;   // 0..2, 1 = neutral
    float brightness = 0.0f;   // -0.5..0.5, 0 = neutral
    float contrast = 1.0f;     // 0.5..2, 1 = neutral
    float gamma = 1.0f;        // 0.5..2.5, 1 = neutral
    int theme = 0;             // 0 = phosphor, 1 = amber, 2 = famicom

    bool audio_enabled = true;
    int audio_offset_ms = 0;   // delay audio to match display latency
    std::string audio_capture = "auto";   // "auto" => find the USB card
    std::string audio_playback = "default";  // ALSA/PipeWire sink

    // Card name remembered from the device picker. Empty => show the picker
    // on the next launch instead of auto-selecting a device.
    std::string preferred_card;
};

inline void clamp_settings(Settings& s) {
    s.saturation = std::clamp(s.saturation, 0.0f, 2.0f);
    s.brightness = std::clamp(s.brightness, -0.5f, 0.5f);
    s.contrast = std::clamp(s.contrast, 0.5f, 2.0f);
    s.gamma = std::clamp(s.gamma, 0.5f, 2.5f);
    s.theme = std::clamp(s.theme, 0, 2);
    s.audio_offset_ms = std::clamp(s.audio_offset_ms, 0, 250);
    if (s.audio_capture.empty()) {
        s.audio_capture = "auto";
    }
    if (s.audio_playback.empty()) {
        s.audio_playback = "default";
    }
}

}  // namespace capviewer
