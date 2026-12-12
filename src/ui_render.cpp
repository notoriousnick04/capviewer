#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "embedded_font.h"
#include "imgui.h"

namespace capviewer {
namespace {

struct Palette {
    ImU32 bg;
    ImU32 bg_band;
    ImU32 border;
    ImU32 border_dim;
    ImU32 text;
    ImU32 dim;
    ImU32 accent;
    ImU32 accent_dim;
    ImU32 selected_bg;
    ImU32 scan;
    ImU32 title;
};

const Palette kPhosphor = {
    IM_COL32(5, 16, 8, 238),    IM_COL32(8, 24, 10, 238),
    IM_COL32(54, 150, 78, 255), IM_COL32(28, 76, 42, 255),
    IM_COL32(154, 255, 176, 255), IM_COL32(82, 152, 100, 255),
    IM_COL32(214, 255, 168, 255), IM_COL32(44, 118, 62, 255),
    IM_COL32(46, 120, 66, 96),  IM_COL32(0, 0, 0, 42),
    IM_COL32(240, 255, 206, 255),
};

const Palette kAmber = {
    IM_COL32(19, 12, 4, 238),    IM_COL32(27, 17, 5, 238),
    IM_COL32(168, 108, 34, 255), IM_COL32(86, 54, 18, 255),
    IM_COL32(255, 202, 96, 255), IM_COL32(172, 124, 54, 255),
    IM_COL32(255, 240, 172, 255), IM_COL32(122, 76, 20, 255),
    IM_COL32(128, 82, 22, 96),   IM_COL32(0, 0, 0, 46),
    IM_COL32(255, 248, 208, 255),
};

const Palette kFamicom = {
    IM_COL32(20, 11, 19, 238),   IM_COL32(29, 15, 26, 238),
    IM_COL32(154, 52, 62, 255),  IM_COL32(84, 28, 40, 255),
    IM_COL32(246, 238, 228, 255), IM_COL32(174, 140, 132, 255),
    IM_COL32(255, 96, 84, 255),  IM_COL32(120, 42, 52, 255),
    IM_COL32(120, 36, 48, 96),   IM_COL32(0, 0, 0, 42),
    IM_COL32(255, 236, 210, 255),
};

const Palette& palette_for(int theme) {
    switch (theme) {
        case 1:
            return kAmber;
        case 2:
            return kFamicom;
        default:
            return kPhosphor;
    }
}

ImFont* g_font = nullptr;
ImFont* g_font_large = nullptr;

void draw_text(ImDrawList* draw, ImVec2 pos, ImU32 color, const std::string& text) {
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, color, text.c_str(),
                  text.c_str() + text.size());
}

void draw_text(ImDrawList* draw, ImVec2 pos, ImU32 color, const char* text) {
    draw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), pos, color, text);
}

void push_nearest_sampling(ImDrawList* draw) {
    const ImDrawCallback cb = ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest;
    if (cb != nullptr) {
        draw->AddCallback(cb);
    }
}

void pop_nearest_sampling(ImDrawList* draw) {
    const ImDrawCallback cb = ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear;
    if (cb != nullptr) {
        draw->AddCallback(cb);
    }
}

void draw_panel(ImDrawList* draw, ImVec2 min, ImVec2 max, const Palette& p) {
    draw->AddRectFilled(min, max, p.bg);
    const float band_bottom = min.y + (max.y - min.y) * 0.55f;
    draw->AddRectFilled(min, ImVec2(max.x, band_bottom), p.bg_band);

    // Scanlines stay inside the panel; the video underneath is untouched.
    for (float y = min.y + 2.0f; y < max.y - 2.0f; y += 4.0f) {
        draw->AddLine(ImVec2(min.x + 2.0f, y), ImVec2(max.x - 2.0f, y), p.scan, 1.0f);
    }

    draw->AddRect(min, max, p.border, 0.0f, 0, 2.0f);
    draw->AddRect(ImVec2(min.x + 3.0f, min.y + 3.0f),
                  ImVec2(max.x - 3.0f, max.y - 3.0f), p.border_dim, 0.0f, 0, 1.0f);

    // Chunky corner blocks: cheap 8-bit hardware flavour.
    constexpr float kCorner = 7.0f;
    draw->AddRectFilled(min, ImVec2(min.x + kCorner, min.y + kCorner), p.accent_dim);
    draw->AddRectFilled(ImVec2(max.x - kCorner, min.y), ImVec2(max.x, min.y + kCorner),
                        p.accent_dim);
    draw->AddRectFilled(ImVec2(min.x, max.y - kCorner), ImVec2(min.x + kCorner, max.y),
                        p.accent_dim);
    draw->AddRectFilled(ImVec2(max.x - kCorner, max.y - kCorner), max, p.accent_dim);
}

void draw_hud(const UiState& state, const HudStats& stats, double now) {
    const Palette& p = palette_for(state.settings.theme);
    constexpr float kWidth = 342.0f;
    constexpr float kHeight = 204.0f;

    ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##hud", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + kWidth, min.y + kHeight);
    draw_panel(draw, min, max, p);
    push_nearest_sampling(draw);

    char line[96];
    ImGui::PushFont(g_font_large, 24.0f);
    std::snprintf(line, sizeof(line), "%.1f FPS", stats.fps);
    draw_text(draw, ImVec2(min.x + 16.0f, min.y + 13.0f), p.accent, line);
    ImGui::PopFont();

    // Blinking pixel block, like a power LED.
    if (std::fmod(now, 1.0) < 0.5) {
        draw->AddRectFilled(ImVec2(max.x - 20.0f, min.y + 18.0f),
                            ImVec2(max.x - 12.0f, min.y + 26.0f), p.accent);
    }

    ImGui::PushFont(g_font, 16.0f);
    float y = min.y + 50.0f;
    const float x = min.x + 16.0f;
    const float step = 21.0f;

    std::snprintf(line, sizeof(line), "P50 %.2f MS", stats.p50_ms);
    draw_text(draw, ImVec2(x, y), p.text, line);
    y += step;

    std::snprintf(line, sizeof(line), "P95 %.2f MS", stats.p95_ms);
    draw_text(draw, ImVec2(x, y), p.text, line);
    y += step;

    std::snprintf(line, sizeof(line), "DROP %llu", stats.dropped);
    draw_text(draw, ImVec2(x, y), p.text, line);
    y += step;

    std::snprintf(line, sizeof(line), "SRC %uX%u %s", stats.width, stats.height,
                  stats.fourcc.c_str());
    draw_text(draw, ImVec2(x, y), p.text, line);
    y += step;

    draw_text(draw, ImVec2(x, y), stats.tearing ? p.accent : p.dim,
              stats.tearing ? "TEAR ASYNC" : "TEAR OFF");
    y += step;

    if (stats.audio_running) {
        if (stats.audio_underruns > 0) {
            std::snprintf(line, sizeof(line), "AUDIO %+03dMS U%llu", stats.audio_offset_ms,
                          stats.audio_underruns);
        } else {
            std::snprintf(line, sizeof(line), "AUDIO %+03dMS", stats.audio_offset_ms);
        }
        draw_text(draw, ImVec2(x, y), p.accent, line);
    } else {
        draw_text(draw, ImVec2(x, y), p.dim, "AUDIO OFF");
    }
    y += step;

    draw_text(draw, ImVec2(x, y), p.dim, "F1 HUD  F2 SET");
    ImGui::PopFont();

    pop_nearest_sampling(draw);
    ImGui::End();
}

std::string value_for(const Settings& s, UiRow row) {
    char buf[64];
    switch (row) {
        case UiRow::Theme: {
            static const char* const kNames[] = {"PHOSPHOR", "AMBER", "FAMICOM"};
            return kNames[std::clamp(s.theme, 0, 2)];
        }
        case UiRow::Saturation:
            std::snprintf(buf, sizeof(buf), "%d%%",
                          static_cast<int>(std::lround(s.saturation * 100.0f)));
            return buf;
        case UiRow::Brightness:
            std::snprintf(buf, sizeof(buf), "%+d%%",
                          static_cast<int>(std::lround(s.brightness * 100.0f)));
            return buf;
        case UiRow::Contrast:
            std::snprintf(buf, sizeof(buf), "%d%%",
                          static_cast<int>(std::lround(s.contrast * 100.0f)));
            return buf;
        case UiRow::Gamma:
            std::snprintf(buf, sizeof(buf), "%.2f", s.gamma);
            return buf;
        case UiRow::AudioEnabled:
            return s.audio_enabled ? "ON" : "OFF";
        case UiRow::AvOffset:
            std::snprintf(buf, sizeof(buf), "%dMS", s.audio_offset_ms);
            return buf;
        case UiRow::ForgetCard:
            return s.preferred_card.empty() ? "NONE" : s.preferred_card;
        case UiRow::ResetDefaults:
        case UiRow::SaveClose:
        case UiRow::Count:
            return {};
    }
    return {};
}

const char* label_for(UiRow row) {
    switch (row) {
        case UiRow::Theme:
            return "THEME";
        case UiRow::Saturation:
            return "SATURATION";
        case UiRow::Brightness:
            return "BRIGHTNESS";
        case UiRow::Contrast:
            return "CONTRAST";
        case UiRow::Gamma:
            return "GAMMA";
        case UiRow::AudioEnabled:
            return "AUDIO";
        case UiRow::AvOffset:
            return "A/V DELAY";
        case UiRow::ForgetCard:
            return "FORGET CARD";
        case UiRow::ResetDefaults:
            return "RESET DEFAULTS";
        case UiRow::SaveClose:
            return "SAVE & CLOSE";
        case UiRow::Count:
            break;
    }
    return "";
}

void draw_settings(const UiState& state, const HudStats& stats, double now) {
    const Palette& p = palette_for(state.settings.theme);
    constexpr float kWidth = 664.0f;
    constexpr float kHeight = 530.0f;

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##settings", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + kWidth, min.y + kHeight);
    draw_panel(draw, min, max, p);
    draw->PushClipRect(min, max, true);
    push_nearest_sampling(draw);

    ImGui::PushFont(g_font_large, 24.0f);
    const std::string title =
        state.dirty ? "CAPVIEWER // VIDEO *" : "CAPVIEWER // VIDEO";
    draw_text(draw, ImVec2(min.x + 20.0f, min.y + 18.0f), p.title, title);
    if (std::fmod(now, 1.0) < 0.5) {
        draw->AddRectFilled(ImVec2(min.x + 22.0f + ImGui::CalcTextSize(title.c_str()).x,
                                   min.y + 36.0f),
                            ImVec2(min.x + 30.0f + ImGui::CalcTextSize(title.c_str()).x,
                                   min.y + 42.0f),
                            p.accent);
    }
    ImGui::PopFont();

    ImGui::PushFont(g_font, 16.0f);
    draw_text(draw, ImVec2(min.x + 20.0f, min.y + 52.0f), p.dim, "PICTURE + AUDIO");

    draw->AddLine(ImVec2(min.x + 18.0f, min.y + 80.0f),
                  ImVec2(max.x - 18.0f, min.y + 80.0f), p.border_dim, 1.0f);

    const Settings& s = state.settings;
    const float rows_y = min.y + 94.0f;
    const float row_step = 34.0f;
    const float label_x = min.x + 46.0f;
    const float value_right = max.x - 44.0f;

    for (int i = 0; i < static_cast<int>(UiRow::Count); ++i) {
        const UiRow row = static_cast<UiRow>(i);
        const bool selected = i == state.selected;
        const float row_y = rows_y + static_cast<float>(i) * row_step;
        const float row_top = row_y - 5.0f;
        const float row_bottom = row_y + row_step - 9.0f;

        if (selected) {
            draw->AddRectFilled(ImVec2(min.x + 14.0f, row_top),
                                ImVec2(max.x - 14.0f, row_bottom), p.selected_bg);
            draw->AddRectFilled(ImVec2(min.x + 14.0f, row_top),
                                ImVec2(min.x + 18.0f, row_bottom), p.accent);
            draw_text(draw, ImVec2(min.x + 24.0f, row_y), p.accent, ">");
        }

        draw_text(draw, ImVec2(label_x, row_y), selected ? p.text : p.dim, label_for(row));

        if (row == UiRow::ResetDefaults || row == UiRow::SaveClose ||
            row == UiRow::ForgetCard) {
            const char* action = "ENTER";
            const float width = ImGui::CalcTextSize(action).x;
            draw_text(draw, ImVec2(value_right - width, row_y),
                      selected ? p.accent : p.dim, action);
            continue;
        }

        const std::string value = value_for(s, row);
        const float width = ImGui::CalcTextSize(value.c_str()).x;
        const float value_x = value_right - width;
        draw_text(draw, ImVec2(value_x, row_y), selected ? p.accent : p.text, value);

        if (selected) {
            draw_text(draw, ImVec2(value_x - 28.0f, row_y), p.dim, "<");
            draw_text(draw, ImVec2(value_right + 10.0f, row_y), p.dim, ">");
        }
    }

    // Audio health is useful while tuning the offset; keep it out of the way.
    if (stats.audio_running && stats.audio_underruns > 0) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "U%llu", stats.audio_underruns);
        const float width = ImGui::CalcTextSize(buf).x;
        draw_text(draw, ImVec2(max.x - 24.0f - width, min.y + 52.0f), p.dim, buf);
    }

    const float footer_y = min.y + 452.0f;
    draw->AddLine(ImVec2(min.x + 18.0f, footer_y - 10.0f),
                  ImVec2(max.x - 18.0f, footer_y - 10.0f), p.border_dim, 1.0f);
    draw_text(draw, ImVec2(min.x + 20.0f, footer_y), p.dim,
              "UP/DOWN SELECT  L/R ADJUST");
    draw_text(draw, ImVec2(min.x + 20.0f, footer_y + 24.0f), p.dim,
              "R RESET  S SAVE  ESC CLOSE");

    if (!state.status.empty() && now < state.status_until) {
        const float width = ImGui::CalcTextSize(state.status.c_str()).x;
        draw_text(draw, ImVec2(max.x - 24.0f - width, footer_y + 24.0f), p.accent,
                  state.status);
    }

    ImGui::PopFont();
    pop_nearest_sampling(draw);
    draw->PopClipRect();
    ImGui::End();
}

void draw_no_signal(const UiState& state, double now, const std::string& detail) {
    const Palette& p = palette_for(state.settings.theme);
    constexpr float kWidth = 420.0f;
    constexpr float kHeight = 132.0f;

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##no_signal", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + kWidth, min.y + kHeight);
    draw_panel(draw, min, max, p);
    push_nearest_sampling(draw);

    ImGui::PushFont(g_font_large, 24.0f);
    draw_text(draw, ImVec2(min.x + 24.0f, min.y + 28.0f), p.title, "NO SIGNAL");
    ImGui::PopFont();

    ImGui::PushFont(g_font, 16.0f);
    draw_text(draw, ImVec2(min.x + 24.0f, min.y + 74.0f), p.text, detail);
    if (std::fmod(now, 1.0) < 0.5) {
        draw->AddRectFilled(ImVec2(max.x - 28.0f, min.y + 28.0f),
                            ImVec2(max.x - 20.0f, min.y + 36.0f), p.accent);
    }
    ImGui::PopFont();

    pop_nearest_sampling(draw);
    ImGui::End();
}

void draw_device_picker(const UiState& state, double now,
                        const std::vector<std::string>& devices) {
    const Palette& p = palette_for(state.settings.theme);
    constexpr float kWidth = 560.0f;
    const std::size_t rows = std::max<std::size_t>(devices.size(), 1);
    const float kHeight = 132.0f + 26.0f * static_cast<float>(rows);

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(kWidth, kHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin("##device_picker", nullptr, flags)) {
        ImGui::End();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + kWidth, min.y + kHeight);
    draw_panel(draw, min, max, p);
    push_nearest_sampling(draw);

    ImGui::PushFont(g_font_large, 24.0f);
    draw_text(draw, ImVec2(min.x + 24.0f, min.y + 24.0f), p.title,
              "SELECT CAPTURE DEVICE");
    ImGui::PopFont();

    if (std::fmod(now, 1.0) < 0.5) {
        draw->AddRectFilled(ImVec2(max.x - 28.0f, min.y + 24.0f),
                            ImVec2(max.x - 20.0f, min.y + 32.0f), p.accent);
    }

    ImGui::PushFont(g_font, 16.0f);
    if (devices.empty()) {
        draw_text(draw, ImVec2(min.x + 24.0f, min.y + 68.0f), p.dim,
                  "NO CAPTURE DEVICES FOUND");
    } else {
        for (std::size_t i = 0; i < devices.size(); ++i) {
            const bool selected =
                static_cast<int>(i) == state.picker_selected;
            const float y = min.y + 68.0f + 26.0f * static_cast<float>(i);
            draw_text(draw, ImVec2(min.x + 24.0f, y),
                      selected ? p.accent : p.dim, selected ? ">" : " ");
            draw_text(draw, ImVec2(min.x + 40.0f, y),
                      selected ? p.text : p.dim, devices[i]);
        }
    }
    draw_text(draw, ImVec2(min.x + 24.0f, max.y - 30.0f), p.dim,
              "ENTER = USE   F2 = SETTINGS");
    ImGui::PopFont();

    pop_nearest_sampling(draw);
    ImGui::End();
}

}  // namespace

bool ui_init() {
    ImGuiIO& io = ImGui::GetIO();

    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 1;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;

    g_font = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(kPressStart2P), static_cast<int>(kPressStart2PSize),
        16.0f, &cfg);
    if (g_font == nullptr) {
        g_font = io.Fonts->AddFontDefault();
    }

    cfg = ImFontConfig{};
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 1;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    g_font_large = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(kPressStart2P), static_cast<int>(kPressStart2PSize),
        24.0f, &cfg);
    if (g_font_large == nullptr) {
        g_font_large = g_font;
    }

    io.FontDefault = g_font;

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 0.0f;
    style.PopupRounding = 0.0f;
    style.GrabRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.WindowBorderSize = 0.0f;
    style.FrameBorderSize = 0.0f;
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.FramePadding = ImVec2(4.0f, 3.0f);
    style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(kPhosphor.text);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    return g_font != nullptr;
}

void ui_draw(UiState& state, const HudStats& stats, double now) {
    if (g_font == nullptr) {
        return;
    }
    if (state.settings_open) {
        draw_settings(state, stats, now);
    }
    if (state.hud_visible) {
        draw_hud(state, stats, now);
    }
}

void ui_draw_no_signal(const UiState& state, double now, const std::string& detail) {
    if (g_font == nullptr) {
        return;
    }
    draw_no_signal(state, now, detail);
}

void ui_draw_device_picker(const UiState& state, double now,
                           const std::vector<std::string>& devices) {
    if (g_font == nullptr) {
        return;
    }
    draw_device_picker(state, now, devices);
}

}  // namespace capviewer
