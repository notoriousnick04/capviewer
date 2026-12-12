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

void select_row(capviewer::UiState& s, capviewer::UiRow row) {
    s.selected = static_cast<int>(row);
}

void test_visibility_and_keys() {
    capviewer::UiState s;
    CHECK(!s.hud_visible);
    CHECK(!capviewer::ui_visible(s));

    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::F1,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
    CHECK(s.hud_visible);
    CHECK(capviewer::ui_visible(s));

    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::F2,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
    CHECK(s.settings_open);

    // Escape closes the overlay instead of quitting.
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Escape,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
    CHECK(!s.settings_open);

    // Escape with no overlay quits.
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Escape,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::Quit);

    // F1 toggles the HUD even while settings are open.
    s.settings_open = true;
    const bool before = s.hud_visible;
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::F1,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
    CHECK(s.hud_visible != before);

    // Releases are ignored.
    s.settings_open = false;
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::F2,
                                   capviewer::UiEvent::Release) ==
          capviewer::UiCommand::None);
    CHECK(!s.settings_open);
}

void test_navigation() {
    capviewer::UiState s;
    const int count = static_cast<int>(capviewer::UiRow::Count);

    s.selected = 0;
    capviewer::ui_select(s, -1);
    CHECK(s.selected == count - 1);
    capviewer::ui_select(s, +1);
    CHECK(s.selected == 0);
    capviewer::ui_select(s, count + 2);
    CHECK(s.selected == 2);
}

void test_grading() {
    capviewer::UiState s;
    select_row(s, capviewer::UiRow::Saturation);
    capviewer::ui_adjust(s, +1);
    CHECK(s.settings.saturation > 1.049f && s.settings.saturation < 1.051f);
    CHECK(s.dirty);

    for (int i = 0; i < 100; ++i) {
        capviewer::ui_adjust(s, -1);
    }
    CHECK(s.settings.saturation == 0.0f);

    select_row(s, capviewer::UiRow::Brightness);
    for (int i = 0; i < 100; ++i) {
        capviewer::ui_adjust(s, +1);
    }
    CHECK(s.settings.brightness == 0.5f);

    select_row(s, capviewer::UiRow::Gamma);
    for (int i = 0; i < 100; ++i) {
        capviewer::ui_adjust(s, -1);
    }
    CHECK(s.settings.gamma == 0.5f);
    capviewer::ui_reset_row(s);
    CHECK(s.settings.gamma == 1.0f);
}

void test_theme_and_audio() {
    capviewer::UiState s;
    select_row(s, capviewer::UiRow::Theme);
    CHECK(s.settings.theme == 0);
    capviewer::ui_adjust(s, -1);
    CHECK(s.settings.theme == 2);
    capviewer::ui_adjust(s, +1);
    CHECK(s.settings.theme == 0);

    select_row(s, capviewer::UiRow::AudioEnabled);
    CHECK(s.settings.audio_enabled);
    capviewer::ui_adjust(s, -1);
    CHECK(!s.settings.audio_enabled);
    capviewer::ui_adjust(s, +1);
    CHECK(s.settings.audio_enabled);

    // Enter toggles a boolean row.
    s.settings.audio_enabled = true;
    s.settings_open = true;
    capviewer::ui_handle_key(s, capviewer::UiKey::Enter, capviewer::UiEvent::Press);
    CHECK(!s.settings.audio_enabled);

    select_row(s, capviewer::UiRow::AvOffset);
    for (int i = 0; i < 100; ++i) {
        capviewer::ui_adjust(s, +1);
    }
    CHECK(s.settings.audio_offset_ms == 250);
    capviewer::ui_reset_row(s);
    CHECK(s.settings.audio_offset_ms == 0);
}

void test_reset_and_save_keys() {
    capviewer::UiState s;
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

    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::ResetAll,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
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

    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Save,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::Save);
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Save,
                                   capviewer::UiEvent::Release) ==
          capviewer::UiCommand::None);

    select_row(s, capviewer::UiRow::ResetDefaults);
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Enter,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::None);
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

    select_row(s, capviewer::UiRow::SaveClose);
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Enter,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::SaveAndClose);
}

void test_repeat_navigation() {
    capviewer::UiState s;
    s.settings_open = true;
    s.selected = 0;
    capviewer::ui_handle_key(s, capviewer::UiKey::Down, capviewer::UiEvent::Repeat);
    CHECK(s.selected == 1);
}

// The device picker is driven with Up/Down/Enter while the settings panel is
// closed, and its cursor never leaves the probed device list.
void test_device_picker_keys() {
    capviewer::UiState s;
    s.device_picker = true;
    s.picker_count = 3;
    s.picker_selected = 0;

    capviewer::ui_handle_key(s, capviewer::UiKey::Down, capviewer::UiEvent::Press);
    CHECK(s.picker_selected == 1);
    capviewer::ui_handle_key(s, capviewer::UiKey::Down, capviewer::UiEvent::Repeat);
    CHECK(s.picker_selected == 2);
    capviewer::ui_handle_key(s, capviewer::UiKey::Down, capviewer::UiEvent::Press);
    CHECK(s.picker_selected == 2);  // clamped at the end
    capviewer::ui_handle_key(s, capviewer::UiKey::Up, capviewer::UiEvent::Press);
    CHECK(s.picker_selected == 1);

    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Enter,
                                   capviewer::UiEvent::Press) ==
          capviewer::UiCommand::PickerConfirm);
    CHECK(capviewer::ui_handle_key(s, capviewer::UiKey::Enter,
                                   capviewer::UiEvent::Release) ==
          capviewer::UiCommand::None);

    // An empty list keeps the cursor at zero.
    s.picker_count = 0;
    s.picker_selected = 0;
    capviewer::ui_picker_select(s, +1);
    CHECK(s.picker_selected == 0);
}

// FORGET CARD clears the remembered device so the picker appears next time.
void test_forget_card_row() {
    capviewer::UiState s;
    s.settings.preferred_card = "USB3 Video: USB3 Video";
    select_row(s, capviewer::UiRow::ForgetCard);
    capviewer::ui_adjust(s, +1);
    CHECK(s.settings.preferred_card.empty());
    CHECK(s.dirty);

    s.settings.preferred_card = "USB3 Video: USB3 Video";
    s.dirty = false;
    s.settings_open = true;
    capviewer::ui_handle_key(s, capviewer::UiKey::Enter, capviewer::UiEvent::Press);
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
