#pragma once

#include <string>
#include <vector>

#include "settings.h"

namespace capviewer {

enum class UiKey {
    Escape,
    F1,
    F2,
    Up,
    Down,
    Left,
    Right,
    Enter,
    ResetAll,  // R
    Save,      // S
};

enum class UiEvent { Press, Repeat, Release };

enum class UiCommand { None, Save, SaveAndClose, Quit, PickerConfirm };

struct HudStats {
    double fps = 0.0;
    double p50_ms = 0.0;
    double p95_ms = 0.0;
    unsigned long long dropped = 0;
    unsigned width = 0;
    unsigned height = 0;
    std::string fourcc;
    bool tearing = false;
    bool audio_running = false;
    unsigned long long audio_underruns = 0;
    int audio_offset_ms = 0;
};

struct UiState {
    Settings settings;
    bool hud_visible = false;
    bool settings_open = false;
    int selected = 0;
    bool dirty = false;

    // Device picker, shown while waiting with no remembered card.
    bool device_picker = false;
    int picker_selected = 0;
    int picker_count = 0;

    // Transient feedback ("SAVED", "AUDIO ..."), shown until `status_until`
    // on the same monotonic clock as the caller.
    std::string status;
    double status_until = 0.0;
};

// Rows in the settings panel, in display order.
enum class UiRow {
    Theme = 0,
    Saturation,
    Brightness,
    Contrast,
    Gamma,
    AudioEnabled,
    AvOffset,
    ForgetCard,
    ResetDefaults,
    SaveClose,
    Count,
};

bool ui_visible(const UiState& state);

// Load the pixel font and install the retro style. Call once after ImGui init.
bool ui_init();

// Translate a key into a command. Navigation/adjustment happens in place.
UiCommand ui_handle_key(UiState& state, UiKey key, UiEvent event);

// Draw the HUD and/or settings panel. Call between ImGui::NewFrame() and
// ImGui::Render(); the caller renders the draw data. `now` drives the status
// message timeout and the blinking cursor.
void ui_draw(UiState& state, const HudStats& stats, double now);

// Draw the WAITING state when the capture card is gone or cannot deliver.
// `detail` is the second line (e.g. "WAITING FOR CAPTURE CARD"). Independent of
// HUD and settings visibility; call between NewFrame() and Render().
void ui_draw_no_signal(const UiState& state, double now, const std::string& detail);

// Draw the first-run device picker. `devices` are preformatted lines, one per
// capture device; `state.picker_selected` is highlighted. Call between
// NewFrame() and Render().
void ui_draw_device_picker(const UiState& state, double now,
                           const std::vector<std::string>& devices);

// Pure helpers (unit-tested without a display).
void ui_select(UiState& state, int delta);
void ui_picker_select(UiState& state, int delta);
void ui_adjust(UiState& state, int delta);
void ui_reset_row(UiState& state);
void ui_reset_all(UiState& state);
void ui_reset_defaults(UiState& state);

}  // namespace capviewer
