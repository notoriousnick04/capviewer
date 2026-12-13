#include "ui.h"

#include <cstdio>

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

void select_row(phosphor::UiState& s, phosphor::UiRow row) {
    s.selected = static_cast<int>(row);
}

void test_visibility_and_keys() {
    phosphor::UiState s;
    CHECK(!s.hud_visible);
    CHECK(!phosphor::ui_visible(s));

    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::F1,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(s.hud_visible);
    CHECK(phosphor::ui_visible(s));

    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::F2,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(s.settings_open);

    // Escape closes the overlay instead of quitting.
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Escape,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(!s.settings_open);

    // Escape with no overlay quits.
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Escape,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::Quit);

    // F1 toggles the HUD even while settings are open.
    s.settings_open = true;
    const bool before = s.hud_visible;
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::F1,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(s.hud_visible != before);

    // Releases are ignored.
    s.settings_open = false;
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::F2,
                                   phosphor::UiEvent::Release) ==
          phosphor::UiCommand::None);
    CHECK(!s.settings_open);
}

void test_navigation() {
    phosphor::UiState s;
    const int count = static_cast<int>(phosphor::UiRow::Count);

    s.selected = 0;
    phosphor::ui_select(s, -1);
    CHECK(s.selected == count - 1);
    phosphor::ui_select(s, +1);
    CHECK(s.selected == 0);
    phosphor::ui_select(s, count + 2);
    CHECK(s.selected == 2);
}

void test_grading() {
    phosphor::UiState s;
    select_row(s, phosphor::UiRow::Saturation);
    phosphor::ui_adjust(s, +1);
    CHECK(s.settings.saturation > 1.049f && s.settings.saturation < 1.051f);
    CHECK(s.dirty);

    for (int i = 0; i < 100; ++i) {
        phosphor::ui_adjust(s, -1);
    }
    CHECK(s.settings.saturation == 0.0f);

    select_row(s, phosphor::UiRow::Brightness);
    for (int i = 0; i < 100; ++i) {
        phosphor::ui_adjust(s, +1);
    }
    CHECK(s.settings.brightness == 0.5f);

    select_row(s, phosphor::UiRow::Gamma);
    for (int i = 0; i < 100; ++i) {
        phosphor::ui_adjust(s, -1);
    }
    CHECK(s.settings.gamma == 0.5f);
    phosphor::ui_reset_row(s);
    CHECK(s.settings.gamma == 1.0f);
}

void test_theme_and_audio() {
    phosphor::UiState s;
    select_row(s, phosphor::UiRow::Theme);
    CHECK(s.settings.theme == 0);
    phosphor::ui_adjust(s, -1);
    CHECK(s.settings.theme == 2);
    phosphor::ui_adjust(s, +1);
    CHECK(s.settings.theme == 0);

    select_row(s, phosphor::UiRow::AudioEnabled);
    CHECK(s.settings.audio_enabled);
    phosphor::ui_adjust(s, -1);
    CHECK(!s.settings.audio_enabled);
    phosphor::ui_adjust(s, +1);
    CHECK(s.settings.audio_enabled);

    // Enter toggles a boolean row.
    s.settings.audio_enabled = true;
    s.settings_open = true;
    phosphor::ui_handle_key(s, phosphor::UiKey::Enter, phosphor::UiEvent::Press);
    CHECK(!s.settings.audio_enabled);

    select_row(s, phosphor::UiRow::AvOffset);
    for (int i = 0; i < 100; ++i) {
        phosphor::ui_adjust(s, +1);
    }
    CHECK(s.settings.audio_offset_ms == 250);
    phosphor::ui_reset_row(s);
    CHECK(s.settings.audio_offset_ms == 0);
}

void test_reset_and_save_keys() {
    phosphor::UiState s;
    s.settings.saturation = 1.8f;
    s.settings.brightness = 0.3f;
    s.settings.contrast = 0.7f;
    s.settings.gamma = 2.2f;
    s.settings.theme = 2;
    s.settings.audio_offset_ms = 120;
    s.settings.audio_capture = "hw:4,0";
    s.settings.audio_playback = "pulse";
    s.settings.preferred_card = "USB3 Video: USB3 Video";
    s.settings_open = true;

    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::ResetAll,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(s.settings.saturation == 1.0f);
    CHECK(s.settings.brightness == 0.0f);
    CHECK(s.settings.contrast == 1.0f);
    CHECK(s.settings.gamma == 1.0f);
    CHECK(s.settings.theme == 0);
    CHECK(s.settings.audio_offset_ms == 0);
    // Device routing survives a picture reset.
    CHECK(s.settings.audio_capture == "hw:4,0");
    CHECK(s.settings.audio_playback == "pulse");
    CHECK(s.settings.preferred_card == "USB3 Video: USB3 Video");
    CHECK(s.dirty);

    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Save,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::Save);
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Save,
                                   phosphor::UiEvent::Release) ==
          phosphor::UiCommand::None);

    select_row(s, phosphor::UiRow::ResetDefaults);
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Enter,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::None);
    CHECK(s.settings.saturation == 1.0f);
    CHECK(s.settings.brightness == 0.0f);
    CHECK(s.settings.contrast == 1.0f);
    CHECK(s.settings.gamma == 1.0f);
    CHECK(s.settings.theme == 0);
    CHECK(s.settings.audio_enabled);
    CHECK(s.settings.audio_offset_ms == 0);
    CHECK(s.settings.audio_capture == "auto");
    CHECK(s.settings.audio_playback == "default");
    CHECK(s.settings.preferred_card.empty());

    select_row(s, phosphor::UiRow::SaveClose);
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Enter,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::SaveAndClose);
}

void test_repeat_navigation() {
    phosphor::UiState s;
    s.settings_open = true;
    s.selected = 0;
    phosphor::ui_handle_key(s, phosphor::UiKey::Down, phosphor::UiEvent::Repeat);
    CHECK(s.selected == 1);
}

// The device picker is driven with Up/Down/Enter while the settings panel is
// closed, and its cursor never leaves the probed device list.
void test_device_picker_keys() {
    phosphor::UiState s;
    s.device_picker = true;
    s.picker_count = 3;
    s.picker_selected = 0;

    phosphor::ui_handle_key(s, phosphor::UiKey::Down, phosphor::UiEvent::Press);
    CHECK(s.picker_selected == 1);
    phosphor::ui_handle_key(s, phosphor::UiKey::Down, phosphor::UiEvent::Repeat);
    CHECK(s.picker_selected == 2);
    phosphor::ui_handle_key(s, phosphor::UiKey::Down, phosphor::UiEvent::Press);
    CHECK(s.picker_selected == 2);  // clamped at the end
    phosphor::ui_handle_key(s, phosphor::UiKey::Up, phosphor::UiEvent::Press);
    CHECK(s.picker_selected == 1);

    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Enter,
                                   phosphor::UiEvent::Press) ==
          phosphor::UiCommand::PickerConfirm);
    CHECK(phosphor::ui_handle_key(s, phosphor::UiKey::Enter,
                                   phosphor::UiEvent::Release) ==
          phosphor::UiCommand::None);

    // An empty list keeps the cursor at zero.
    s.picker_count = 0;
    s.picker_selected = 0;
    phosphor::ui_picker_select(s, +1);
    CHECK(s.picker_selected == 0);
}

// FORGET CARD clears the remembered device so the picker appears next time.
void test_forget_card_row() {
    phosphor::UiState s;
    s.settings.preferred_card = "USB3 Video: USB3 Video";
    select_row(s, phosphor::UiRow::ForgetCard);
    phosphor::ui_adjust(s, +1);
    CHECK(s.settings.preferred_card.empty());
    CHECK(s.dirty);

    s.settings.preferred_card = "USB3 Video: USB3 Video";
    s.dirty = false;
    s.settings_open = true;
    phosphor::ui_handle_key(s, phosphor::UiKey::Enter, phosphor::UiEvent::Press);
    CHECK(s.settings.preferred_card.empty());
    CHECK(s.dirty);
}

}  // namespace

int main() {
    test_visibility_and_keys();
    test_navigation();
    test_grading();
    test_theme_and_audio();
    test_reset_and_save_keys();
    test_repeat_navigation();
    test_device_picker_keys();
    test_forget_card_row();

    if (g_failures == 0) {
        std::puts("test_ui_state: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_ui_state: %d failure(s)\n", g_failures);
    return 1;
}
