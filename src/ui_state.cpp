#include "ui.h"

#include <algorithm>
#include <cmath>

namespace capviewer {
namespace {

constexpr int kRowCount = static_cast<int>(UiRow::Count);

float grading_default(UiRow row) {
    switch (row) {
        case UiRow::Saturation:
            return 1.0f;
        case UiRow::Brightness:
            return 0.0f;
        case UiRow::Contrast:
            return 1.0f;
        case UiRow::Gamma:
            return 1.0f;
        default:
            return 0.0f;
    }
}

bool nearly_equal(float a, float b) { return std::fabs(a - b) < 1e-6f; }

}  // namespace

bool ui_visible(const UiState& state) { return state.hud_visible || state.settings_open; }

void ui_select(UiState& state, int delta) {
    const int next = state.selected + delta;
    state.selected = ((next % kRowCount) + kRowCount) % kRowCount;
}

void ui_picker_select(UiState& state, int delta) {
    if (state.picker_count <= 0) {
        state.picker_selected = 0;
        return;
    }
    state.picker_selected =
        std::clamp(state.picker_selected + delta, 0, state.picker_count - 1);
}

void ui_adjust(UiState& state, int delta) {
    Settings& s = state.settings;
    const UiRow row = static_cast<UiRow>(state.selected);
    const Settings before = s;

    switch (row) {
        case UiRow::Theme:
            s.theme = ((s.theme + delta) % 3 + 3) % 3;
            break;
        case UiRow::Saturation:
            s.saturation += 0.05f * static_cast<float>(delta);
            break;
        case UiRow::Brightness:
            s.brightness += 0.02f * static_cast<float>(delta);
            break;
        case UiRow::Contrast:
            s.contrast += 0.05f * static_cast<float>(delta);
            break;
        case UiRow::Gamma:
            s.gamma += 0.05f * static_cast<float>(delta);
            break;
        case UiRow::AudioEnabled:
            s.audio_enabled = delta > 0;
            break;
        case UiRow::AvOffset:
            s.audio_offset_ms += 5 * delta;
            break;
        case UiRow::ForgetCard:
            if (delta != 0) {
                s.preferred_card.clear();
            }
            break;
        case UiRow::ResetDefaults:
            if (delta != 0) {
                ui_reset_defaults(state);
            }
            return;
        case UiRow::SaveClose:
        case UiRow::Count:
            return;
    }

    clamp_settings(s);
    // Compare the affected field only; audio device strings cannot change here.
    if (!nearly_equal(s.saturation, before.saturation) ||
        !nearly_equal(s.brightness, before.brightness) ||
        !nearly_equal(s.contrast, before.contrast) ||
        !nearly_equal(s.gamma, before.gamma) || s.theme != before.theme ||
        s.audio_enabled != before.audio_enabled ||
        s.audio_offset_ms != before.audio_offset_ms ||
        s.preferred_card != before.preferred_card) {
        state.dirty = true;
    }
}

void ui_reset_row(UiState& state) {
    Settings& s = state.settings;
    const UiRow row = static_cast<UiRow>(state.selected);
    const Settings before = s;

    switch (row) {
        case UiRow::Theme:
            s.theme = 0;
            break;
        case UiRow::Saturation:
        case UiRow::Brightness:
        case UiRow::Contrast:
        case UiRow::Gamma: {
            const float value = grading_default(row);
            if (row == UiRow::Saturation) {
                s.saturation = value;
            } else if (row == UiRow::Brightness) {
                s.brightness = value;
            } else if (row == UiRow::Contrast) {
                s.contrast = value;
            } else {
                s.gamma = value;
            }
            break;
        }
        case UiRow::AudioEnabled:
            s.audio_enabled = true;
            break;
        case UiRow::AvOffset:
            s.audio_offset_ms = 0;
            break;
        case UiRow::ForgetCard:
            s.preferred_card.clear();
            break;
        case UiRow::ResetDefaults:
            ui_reset_defaults(state);
            return;
        case UiRow::SaveClose:
        case UiRow::Count:
            return;
    }

    clamp_settings(s);
    if (!nearly_equal(s.saturation, before.saturation) ||
        !nearly_equal(s.brightness, before.brightness) ||
        !nearly_equal(s.contrast, before.contrast) ||
        !nearly_equal(s.gamma, before.gamma) || s.theme != before.theme ||
        s.audio_enabled != before.audio_enabled ||
        s.audio_offset_ms != before.audio_offset_ms ||
        s.preferred_card != before.preferred_card) {
        state.dirty = true;
    }
}

void ui_reset_all(UiState& state) {
    Settings defaults;
    // Device routing is machine-local; a picture reset must not lose it.
    defaults.audio_capture = state.settings.audio_capture;
    defaults.audio_playback = state.settings.audio_playback;
    defaults.preferred_card = state.settings.preferred_card;
    state.settings = defaults;
    state.dirty = true;
}

void ui_reset_defaults(UiState& state) {
    state.settings = Settings{};
    state.dirty = true;
}

UiCommand ui_handle_key(UiState& state, UiKey key, UiEvent event) {
    if (event == UiEvent::Release) {
        return UiCommand::None;
    }
    const bool press = event == UiEvent::Press;

    if (key == UiKey::F1) {
        if (press) {
            state.hud_visible = !state.hud_visible;
        }
        return UiCommand::None;
    }

    if (!state.settings_open && state.device_picker) {
        if (key == UiKey::Up) {
            ui_picker_select(state, -1);
            return UiCommand::None;
        }
        if (key == UiKey::Down) {
            ui_picker_select(state, +1);
            return UiCommand::None;
        }
        if (key == UiKey::Enter) {
            return press ? UiCommand::PickerConfirm : UiCommand::None;
        }
    }

    if (!state.settings_open) {
        if (key == UiKey::F2 && press) {
            state.settings_open = true;
        } else if (key == UiKey::Escape && press) {
            return UiCommand::Quit;
        }
        return UiCommand::None;
    }

    switch (key) {
        case UiKey::Escape:
        case UiKey::F2:
            if (press) {
                state.settings_open = false;
            }
            break;
        case UiKey::Up:
            ui_select(state, -1);
            break;
        case UiKey::Down:
            ui_select(state, +1);
            break;
        case UiKey::Left:
            ui_adjust(state, -1);
            break;
        case UiKey::Right:
            ui_adjust(state, +1);
            break;
        case UiKey::Enter:
            if (!press) {
                break;
            }
            switch (static_cast<UiRow>(state.selected)) {
                case UiRow::Theme:
                    ui_adjust(state, +1);
                    break;
                case UiRow::AudioEnabled:
                    state.settings.audio_enabled = !state.settings.audio_enabled;
                    state.dirty = true;
                    break;
                case UiRow::ResetDefaults:
                    ui_reset_defaults(state);
                    break;
                case UiRow::ForgetCard:
                    state.settings.preferred_card.clear();
                    state.dirty = true;
                    break;
                case UiRow::SaveClose:
                    return UiCommand::SaveAndClose;
                default:
                    break;
            }
            break;
        case UiKey::ResetAll:
            if (press) {
                ui_reset_all(state);
            }
            break;
        case UiKey::Save:
            if (press) {
                return UiCommand::Save;
            }
            break;
        case UiKey::F1:
            break;
    }
    return UiCommand::None;
}

}  // namespace capviewer
