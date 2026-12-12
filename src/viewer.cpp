#include "viewer.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <GLES3/gl3.h>
#include <time.h>
#include <wayland-client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "audio.h"
#include "capture.h"
#include "config.h"
#include "hotplug.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "retry_countdown.h"
#include "settings.h"
#include "stats.h"
#include "stream_health.h"
#include "stream_recovery.h"
#include "tearing-control-v1-client-protocol.h"
#include "ui.h"

namespace capviewer {
namespace {

struct KeyBridge {
    UiState* ui = nullptr;
    UiCommand command = UiCommand::None;
    bool imgui_ready = true;
    bool redraw = false;
    double last_mouse_activity = 0.0;
    bool cursor_hidden = false;
    GLFWcursor* empty_cursor = nullptr;
};

enum class StreamState { Playing, Waiting };

// A normal frame gap is ~16 ms; 2 s is well beyond any hiccup. After a loss
// the viewer waits 3 s, then tries once to reopen the card, and starts the
// countdown again if that fails.
constexpr double kLossTimeout = 2.0;
constexpr double kRetryDelay = 3.0;

bool map_key(int key, UiKey& out_key) {
    switch (key) {
        case GLFW_KEY_ESCAPE:
            out_key = UiKey::Escape;
            return true;
        case GLFW_KEY_F1:
            out_key = UiKey::F1;
            return true;
        case GLFW_KEY_F2:
            out_key = UiKey::F2;
            return true;
        case GLFW_KEY_UP:
            out_key = UiKey::Up;
            return true;
        case GLFW_KEY_DOWN:
            out_key = UiKey::Down;
            return true;
        case GLFW_KEY_LEFT:
            out_key = UiKey::Left;
            return true;
        case GLFW_KEY_RIGHT:
            out_key = UiKey::Right;
            return true;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
            out_key = UiKey::Enter;
            return true;
        case GLFW_KEY_R:
            out_key = UiKey::ResetAll;
            return true;
        case GLFW_KEY_S:
            out_key = UiKey::Save;
            return true;
        default:
            return false;
    }
}

double mono_now() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
}

void cursor_pos_cb(GLFWwindow* window, double /*x*/, double /*y*/) {
    auto* bridge = static_cast<KeyBridge*>(glfwGetWindowUserPointer(window));
    if (bridge == nullptr) {
        return;
    }
    bridge->last_mouse_activity = mono_now();
    if (bridge->cursor_hidden) {
        glfwSetCursor(window, nullptr);
        // Reset the mode too: the fallback hide uses GLFW_CURSOR_HIDDEN, which
        // setting a custom cursor cannot undo on its own.
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        bridge->cursor_hidden = false;
    }
}

// Linear-interpolated percentile; `values` is sorted in place.
double percentile(std::vector<double>& values, double p) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const double idx = p * static_cast<double>(values.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(idx);
    const std::size_t hi = std::min(lo + 1, values.size() - 1);
    const double frac = idx - static_cast<double>(lo);
    return values[lo] * (1.0 - frac) + values[hi] * frac;
}

void glfw_error_cb(int code, const char* description) {
    std::fprintf(stderr, "capviewer: glfw error %d: %s\n", code, description);
}

void key_cb(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/) {
    auto* bridge = static_cast<KeyBridge*>(glfwGetWindowUserPointer(window));
    if (bridge == nullptr || bridge->ui == nullptr) {
        return;
    }
    if (!bridge->imgui_ready) {
        if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        return;
    }

    UiKey ui_key{};
    if (!map_key(key, ui_key)) {
        return;
    }

    UiEvent event = UiEvent::Press;
    if (action == GLFW_RELEASE) {
        event = UiEvent::Release;
    } else if (action == GLFW_REPEAT) {
        event = UiEvent::Repeat;
    }

    const UiCommand command = ui_handle_key(*bridge->ui, ui_key, event);
    bridge->redraw = true;
    if (command != UiCommand::None) {
        bridge->command = command;
    }
}

const char* kVertexShader = R"glsl(
#version 300 es
out vec2 v_uv;
void main() {
    // Fullscreen triangle strip, no vertex buffer.
    vec2 pos[4] = vec2[4](vec2(-1.0, -1.0), vec2(1.0, -1.0),
                          vec2(-1.0,  1.0), vec2(1.0,  1.0));
    vec2 uv[4]  = vec2[4](vec2(0.0, 1.0), vec2(1.0, 1.0),
                          vec2(0.0, 0.0), vec2(1.0, 0.0));
    gl_Position = vec4(pos[gl_VertexID], 0.0, 1.0);
    v_uv = uv[gl_VertexID];
}
)glsl";

// YUYV is packed as 4 bytes per 2 pixels: Y0 U Y1 V (UYVY swaps Y and Cb/Cr).
// We upload it as RGBA8, width/2 x height, and unpack two pixels per texel.
const char* kFragmentShader = R"glsl(
#version 300 es
precision mediump float;
in vec2 v_uv;
out vec4 out_color;

uniform sampler2D u_tex;
uniform int u_width;
uniform int u_height;
uniform bool u_full_range;
uniform bool u_uyvy;
// Grading: neutral defaults = no visible change.
uniform float u_saturation;  // 1.0
uniform float u_brightness;  // 0.0
uniform float u_contrast;    // 1.0
uniform float u_gamma;       // 1.0

void main() {
    // Map pixel center in source image -> packed texel.
    float x = v_uv.x * float(u_width);
    int px = int(clamp(floor(x), 0.0, float(u_width - 1)));
    int pair = px / 2;
    bool right = (px % 2) == 1;

    ivec2 texel_coord = ivec2(pair, int(clamp(floor(v_uv.y * float(u_height)), 0.0,
                                             float(u_height - 1))));
    vec4 p = texelFetch(u_tex, texel_coord, 0) * 255.0;

    float y;
    float cb;
    float cr;
    if (!u_uyvy) {
        // YUYV: Y0 U Y1 V -> texel (Y0, U, Y1, V)
        y = right ? p.b : p.r;
        cb = p.g;
        cr = p.a;
    } else {
        // UYVY: U Y0 V Y1 -> texel (U, Y0, V, Y1)
        y = right ? p.a : p.g;
        cb = p.r;
        cr = p.b;
    }

    float yf;
    float uf = cb - 128.0;
    float vf = cr - 128.0;
    if (u_full_range) {
        yf = y / 255.0;
    } else {
        yf = (y - 16.0) * (255.0 / 219.0) / 255.0;
        uf *= 255.0 / 224.0;
        vf *= 255.0 / 224.0;
    }

    // BT.709 limited-range YCbCr -> RGB
    vec3 rgb;
    rgb.r = yf + 1.5748 * vf / 255.0;
    rgb.g = yf - 0.1873 * uf / 255.0 - 0.4681 * vf / 255.0;
    rgb.b = yf + 1.8556 * uf / 255.0;
    rgb = clamp(rgb, 0.0, 1.0);

    // Grading (all optional; uniforms default to neutral)
    rgb = (rgb - 0.5) * u_contrast + 0.5 + vec3(u_brightness);
    float luma = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    rgb = mix(vec3(luma), rgb, u_saturation);
    rgb = pow(clamp(rgb, 0.0, 1.0), vec3(1.0 / max(u_gamma, 0.001)));

    out_color = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
)glsl";

GLuint compile_shader(GLenum type, const char* src, std::string& err) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok == GL_TRUE) {
        return s;
    }
    char log[1024]{};
    glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    err = log;
    glDeleteShader(s);
    return 0;
}

GLuint link_program(std::string& err) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVertexShader, err);
    if (vs == 0) {
        err = std::string("vertex shader: ") + err;
        return 0;
    }
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFragmentShader, err);
    if (fs == 0) {
        err = std::string("fragment shader: ") + err;
        glDeleteShader(vs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (ok == GL_TRUE) {
        return prog;
    }
    char log[1024]{};
    glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
    err = std::string("link: ") + log;
    glDeleteProgram(prog);
    return 0;
}

struct TearingState {
    wl_registry* registry = nullptr;
    wp_tearing_control_manager_v1* manager = nullptr;
    wp_tearing_control_v1* control = nullptr;

    TearingState() = default;
    TearingState(const TearingState&) = delete;
    TearingState& operator=(const TearingState&) = delete;
    ~TearingState() { release(); }

    void release() {
        if (control != nullptr) {
            wp_tearing_control_v1_destroy(control);
            control = nullptr;
        }
        if (manager != nullptr) {
            wp_tearing_control_manager_v1_destroy(manager);
            manager = nullptr;
        }
    }
};

void tearing_registry_global(void* data, wl_registry* /*registry*/, uint32_t name,
                             const char* interface, uint32_t version) {
    auto* state = static_cast<TearingState*>(data);
    if (std::strcmp(interface, wp_tearing_control_manager_v1_interface.name) == 0) {
        const uint32_t v = std::min(version, 1u);
        state->manager = static_cast<wp_tearing_control_manager_v1*>(
            wl_registry_bind(state->registry, name, &wp_tearing_control_manager_v1_interface, v));
    }
}

void tearing_registry_global_remove(void*, wl_registry*, uint32_t) {}

bool request_tearing(GLFWwindow* window, TearingState& state) {
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND) {
        return false;
    }
    wl_display* display = glfwGetWaylandDisplay();
    wl_surface* surface = glfwGetWaylandWindow(window);
    if (display == nullptr || surface == nullptr) {
        return false;
    }

    state.registry = wl_display_get_registry(display);
    static const wl_registry_listener kListener = {tearing_registry_global,
                                                  tearing_registry_global_remove};
    wl_registry_add_listener(state.registry, &kListener, &state);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);  // pick up globals bound in first pass

    bool requested = false;
    if (state.manager != nullptr) {
        state.control =
            wp_tearing_control_manager_v1_get_tearing_control(state.manager, surface);
        if (state.control != nullptr) {
            wp_tearing_control_v1_set_presentation_hint(
                state.control, WP_TEARING_CONTROL_V1_PRESENTATION_HINT_ASYNC);
            requested = true;
        }
    }

    wl_registry_destroy(state.registry);
    state.registry = nullptr;
    return requested;
}

}  // namespace

int run_viewer(const Selection* selection, const ViewerOptions& options) {
    if (selection != nullptr && selection->device == nullptr) {
        std::fputs("capviewer: no source selected\n", stderr);
        return 1;
    }

    // A remembered card wins over whatever autodetect picked: never open the
    // webcam while waiting for the capture card.
    std::string card_filter = options.card_filter;
    const bool cli_card = !options.card_filter.empty();
    if (selection != nullptr && !card_filter.empty() &&
        !matches_card_name(selection->device->card, card_filter)) {
        selection = nullptr;
    }
    // First run: nothing remembered and no explicit node. Let the user choose
    // from the picker instead of auto-selecting a device.
    if (card_filter.empty() && options.device_path.empty()) {
        selection = nullptr;
    }

    Capture capture;
    std::string err;
    if (selection != nullptr) {
        const FormatCandidate& chosen =
            selection->device->formats[selection->format_index];
        if (chosen.fourcc != "YUYV" && chosen.fourcc != "UYVY") {
            std::fprintf(stderr,
                         "capviewer: presentation currently handles YUYV/UYVY, not %s.\n"
                         "          Force one with --format YUYV (MJPG decode is task 6).\n",
                         chosen.fourcc.c_str());
            return 1;
        }
        if (chosen.width % 2 != 0) {
            std::fputs("capviewer: odd frame width is not supported\n", stderr);
            return 1;
        }

        const CaptureConfig cfg{selection->device->path, chosen.fourcc, chosen.width,
                                chosen.height, chosen.fps};
        if (!capture.open(cfg, err) || !capture.start(err)) {
            std::fprintf(stderr, "capviewer: %s\n", err.c_str());
            return 1;
        }
    }
    const CaptureConfig& actual = capture.config();

    glfwSetErrorCallback(glfw_error_cb);
    if (glfwInit() == GLFW_FALSE) {
        std::fputs("capviewer: glfwInit failed (is WAYLAND_DISPLAY set?)\n", stderr);
        return 1;
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_SAMPLES, 0);
    glfwWindowHint(GLFW_DECORATED, options.fullscreen ? GLFW_FALSE : GLFW_TRUE);

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode* mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
    const int mode_w = mode != nullptr ? mode->width : 1280;
    const int mode_h = mode != nullptr ? mode->height : 720;

    GLFWwindow* window = nullptr;
    if (options.fullscreen && monitor != nullptr) {
        window = glfwCreateWindow(mode_w, mode_h, "capviewer", monitor, nullptr);
    } else {
        window = glfwCreateWindow(mode_w * 3 / 4, mode_h * 3 / 4, "capviewer", nullptr,
                                  nullptr);
    }
    if (window == nullptr) {
        std::fputs("capviewer: could not create a window\n", stderr);
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(0);  // no vsync wait

    UiState ui;
    ui.settings = options.settings;
    KeyBridge bridge;
    bridge.ui = &ui;
    bridge.last_mouse_activity = mono_now();

    unsigned char empty_pixels[4] = {0, 0, 0, 0};
    GLFWimage empty_image{1, 1, empty_pixels};
    bridge.empty_cursor = glfwCreateCursor(&empty_image, 0, 0);

    glfwSetWindowUserPointer(window, &bridge);
    glfwSetCursorPosCallback(window, cursor_pos_cb);
    glfwSetKeyCallback(window, key_cb);

    TearingState tearing_state;
    const bool tearing = request_tearing(window, tearing_state);
    if (selection != nullptr) {
        std::string speed_note;
        if (!selection->device->usb_speed.empty()) {
            speed_note = "  usb " + selection->device->usb_speed + " Mbit/s";
        }
        std::printf("source: %s %ux%u %s @%.1f%s\n", actual.device.c_str(),
                    actual.width, actual.height, actual.fourcc.c_str(), actual.fps,
                    speed_note.c_str());
    }
    std::printf("display: %s, tearing: %s\n",
                glfwGetPlatform() == GLFW_PLATFORM_WAYLAND ? "wayland" : "other",
                tearing ? "async requested (no ack; needs allow_tearing = true)"
                        : "unavailable (no tearing-control manager)");

    // HUD and settings overlay (ImGui). No ini/log files; persistence is the
    // explicit capviewer.conf written from the overlay.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImGui::StyleColorsDark();
    const bool imgui_platform = ImGui_ImplGlfw_InitForOpenGL(window, true);
    const bool imgui_renderer = ImGui_ImplOpenGL3_Init("#version 300 es");
    if (!imgui_platform || !imgui_renderer) {
        std::fputs("capviewer: HUD unavailable (ImGui init failed)\n", stderr);
        bridge.imgui_ready = false;
        ui.hud_visible = false;
        ui.settings_open = false;
    } else if (!ui_init()) {
        std::fputs("capviewer: pixel font unavailable, using default font\n", stderr);
    }

    const GLuint program = link_program(err);
    if (program == 0) {
        std::fprintf(stderr, "capviewer: %s\n", err.c_str());
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        tearing_state.release();
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    glUseProgram(program);
    const GLint u_tex = glGetUniformLocation(program, "u_tex");
    const GLint u_width = glGetUniformLocation(program, "u_width");
    const GLint u_height = glGetUniformLocation(program, "u_height");
    const GLint u_full_range = glGetUniformLocation(program, "u_full_range");
    const GLint u_uyvy = glGetUniformLocation(program, "u_uyvy");
    const GLint u_saturation = glGetUniformLocation(program, "u_saturation");
    const GLint u_brightness = glGetUniformLocation(program, "u_brightness");
    const GLint u_contrast = glGetUniformLocation(program, "u_contrast");
    const GLint u_gamma = glGetUniformLocation(program, "u_gamma");

    glUniform1i(u_tex, 0);
    glUniform1i(u_width, static_cast<GLint>(actual.width));
    glUniform1i(u_height, static_cast<GLint>(actual.height));
    glUniform1i(u_full_range, options.full_range ? 1 : 0);
    glUniform1i(u_uyvy, actual.fourcc == "UYVY" ? 1 : 0);

    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);

    GLuint texture = 0;
    GLsizei tex_w = static_cast<GLsizei>(actual.width / 2);
    GLsizei tex_h = static_cast<GLsizei>(actual.height);

    CardIdentity wanted =
        selection != nullptr ? identity_of(*selection->device) : CardIdentity{};
    StreamState state = selection != nullptr ? StreamState::Playing
                                             : StreamState::Waiting;
    double last_frame_time = mono_now();
    double retry_at = state == StreamState::Waiting
                          ? mono_now() + (card_filter.empty() ? 0.0 : kRetryDelay)
                          : 0.0;
    bool no_matching_format = false;
    std::vector<DeviceInfo> picker_devices;
    RecoveryBackoff recovery;
    double next_recovery_at = 0.0;
    bool recovery_pending = false;
    bool texture_needs_realloc = false;

    // A UVC device can deliver short frames when the USB link cannot carry the
    // negotiated mode. Short frames are dropped, and a sustained run of them
    // steps down to a cheaper mode instead of showing garbage forever.
    StreamHealth stream_health;
    stream_health.reset(last_frame_time);
    std::size_t expected_bytes =
        static_cast<std::size_t>(actual.width) * actual.height * 2;
    unsigned long long incomplete_frames = 0;
    std::string current_usb_speed =
        selection != nullptr ? selection->device->usb_speed : std::string();

    const double started = mono_now();
    long long presented = 0;
    // Bounded window: a long session must not accumulate one double per frame.
    RollingStats<8192> latencies;
    std::vector<double> interval_latencies;
    double interval_start = started;
    unsigned long long interval_dropped = capture.dropped();

    // Rolling ~0.5s window feeding the on-screen HUD.
    std::vector<double> hud_latencies;
    double hud_window_start = started;
    double hud_fps = 0.0;
    double hud_p50 = 0.0;
    double hud_p95 = 0.0;

    Audio audio;
    bool audio_desired = ui.settings.audio_enabled;
    bool audio_start_failed = false;
    double last_audio_retry = 0.0;

    auto set_status = [&](const std::string& text) {
        ui.status = text;
        ui.status_until = mono_now() + 3.0;
    };

    auto sync_audio = [&]() {
        if (ui.settings.audio_enabled != audio_desired) {
            audio_desired = ui.settings.audio_enabled;
            if (audio_desired) {
                audio_start_failed = false;
            }
        }
        if (audio_start_failed && audio_desired) {
            const double now = mono_now();
            if (now - last_audio_retry >= 5.0) {
                audio_start_failed = false;
                last_audio_retry = now;
            }
        }
        if (audio_desired && !audio.running() && !audio_start_failed) {
            std::string audio_err;
            if (audio.start(ui.settings, audio_err)) {
                set_status("AUDIO ON");
            } else {
                audio_start_failed = true;
                last_audio_retry = mono_now();
                set_status("AUDIO FAIL");
                std::fprintf(stderr, "capviewer: audio: %s\n", audio_err.c_str());
            }
        } else if (!audio_desired && audio.running()) {
            audio.stop();
            set_status("AUDIO OFF");
        }
        if (audio.running()) {
            audio.set_offset_ms(ui.settings.audio_offset_ms);
        }
    };

    if (state == StreamState::Playing) {
        sync_audio();
    }
    if (audio.running()) {
        std::printf("audio: on  capture=%s playback=%s offset=%dms\n",
                    audio.capture_device().c_str(), audio.playback_device().c_str(),
                    ui.settings.audio_offset_ms);
    } else {
        std::printf("audio: off (%s)\n",
                    ui.settings.audio_enabled ? audio.last_error().c_str()
                                              : "disabled by settings");
    }

    bool have_frame = false;
    double last_present = -1.0e9;

    auto handle_commands = [&]() {
        const UiCommand command = bridge.command;
        bridge.command = UiCommand::None;
        if (command == UiCommand::None) {
            return;
        }
        if (command == UiCommand::Quit) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
            return;
        }
        if (command == UiCommand::PickerConfirm) {
            if (ui.picker_selected >= 0 &&
                ui.picker_selected < static_cast<int>(picker_devices.size())) {
                const DeviceInfo& chosen = picker_devices[ui.picker_selected];
                card_filter = chosen.card;
                ui.settings.preferred_card = chosen.card;
                ui.dirty = false;
                if (options.config_path.empty()) {
                    set_status("CARD SET");
                } else {
                    std::string save_err;
                    if (save_settings(options.config_path, ui.settings, save_err)) {
                        set_status("CARD SAVED");
                    } else {
                        set_status("SAVE FAILED");
                        std::fprintf(stderr, "capviewer: config: %s\n",
                                     save_err.c_str());
                    }
                }
                ui.device_picker = false;
                retry_at = mono_now();  // connect on the next pass
            }
            return;
        }

        if (options.config_path.empty()) {
            ui.dirty = false;
            set_status("CONFIG OFF");
        } else {
            std::string save_err;
            if (save_settings(options.config_path, ui.settings, save_err)) {
                ui.dirty = false;
                set_status("SAVED");
            } else {
                set_status("SAVE FAILED");
                std::fprintf(stderr, "capviewer: config: %s\n", save_err.c_str());
            }
        }
        if (command == UiCommand::SaveAndClose) {
            ui.settings_open = false;
        }
    };

    // Single funnel for every V4L2 failure: a lost stream must never exit the
    // viewer, whether it surfaced in next_frame() or release().
    auto on_stream_loss = [&]() {
        if (state != StreamState::Playing) {
            return;
        }
        std::fprintf(stderr, "capviewer: capture lost — waiting for card\n");
        capture.stop();
        audio.stop();
        audio_start_failed = false;
        have_frame = false;
        state = StreamState::Waiting;
        retry_at = mono_now() + kRetryDelay;
        no_matching_format = false;
        hud_latencies.clear();
        interval_latencies.clear();
        hud_fps = 0.0;
        hud_p50 = 0.0;
        hud_p95 = 0.0;
    };

    // (Re)open the given mode and refresh everything that depends on it.
    auto reopen = [&](const DeviceInfo& match, const FormatCandidate& cf) -> bool {
        const CaptureConfig cfg{match.path, cf.fourcc, cf.width, cf.height, cf.fps};
        std::string reopen_err;
        if (!capture.open(cfg, reopen_err) || !capture.start(reopen_err)) {
            std::fprintf(stderr, "capviewer: %s\n", reopen_err.c_str());
            capture.stop();
            return false;
        }
        glUseProgram(program);
        glUniform1i(u_width, static_cast<GLint>(actual.width));
        glUniform1i(u_height, static_cast<GLint>(actual.height));
        glUniform1i(u_full_range, options.full_range ? 1 : 0);
        glUniform1i(u_uyvy, actual.fourcc == "UYVY" ? 1 : 0);
        tex_w = static_cast<GLsizei>(actual.width / 2);
        tex_h = static_cast<GLsizei>(actual.height);
        texture_needs_realloc = true;
        expected_bytes = static_cast<std::size_t>(actual.width) * actual.height * 2;
        current_usb_speed = match.usb_speed;
        stream_health.reset(mono_now());
        last_frame_time = mono_now();
        return true;
    };

    while (glfwWindowShouldClose(window) == GLFW_FALSE) {
        ui.device_picker =
            state == StreamState::Waiting && card_filter.empty() &&
            wanted.card.empty() && wanted.driver.empty();
        glfwPollEvents();
        handle_commands();
        // The settings panel can forget the remembered card; follow it live
        // so the picker comes back without restarting.
        if (!cli_card && card_filter != ui.settings.preferred_card) {
            card_filter = ui.settings.preferred_card;
            wanted = CardIdentity{};
            retry_at = mono_now();
        }
        // Audio must not restart while the card is absent.
        if (state == StreamState::Playing) {
            sync_audio();
        }

        Frame frame;
        std::string frame_err;
        const bool got_frame = state == StreamState::Playing
                                   ? capture.next_frame(2, frame, frame_err)
                                   : false;
        bool request_step_down = false;
        if (got_frame) {
            const double frame_now = mono_now();
            last_frame_time = frame_now;
            // A short frame means the device could not transfer the whole
            // image; uploading it would show a torn, partially stale picture.
            const bool complete = frame.bytes >= expected_bytes;
            request_step_down = stream_health.add(complete, frame_now);

            if (complete) {
                const double latency = frame_now - frame.timestamp;

                glActiveTexture(GL_TEXTURE0);
                if (texture == 0 || texture_needs_realloc) {
                    if (texture == 0) {
                        glGenTextures(1, &texture);
                    }
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex_w, tex_h, 0, GL_RGBA,
                                 GL_UNSIGNED_BYTE, frame.data);
                    texture_needs_realloc = false;
                } else {
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tex_w, tex_h, GL_RGBA,
                                    GL_UNSIGNED_BYTE, frame.data);
                }
                have_frame = true;
                recovery.reset();
                next_recovery_at = 0.0;
                recovery_pending = false;

                ++presented;
                latencies.add(latency);
                interval_latencies.push_back(latency);

                hud_latencies.push_back(latency);
                const double hud_now = mono_now();
                if (hud_now - hud_window_start >= 0.5) {
                    const double span = hud_now - hud_window_start;
                    hud_fps = static_cast<double>(hud_latencies.size()) / span;
                    hud_p50 = percentile(hud_latencies, 0.50) * 1000.0;
                    hud_p95 = percentile(hud_latencies, 0.95) * 1000.0;
                    hud_latencies.clear();
                    hud_window_start = hud_now;
                }
            } else {
                ++incomplete_frames;
                if (incomplete_frames == 1 || incomplete_frames % 120 == 0) {
                    std::fprintf(stderr,
                                 "capviewer: incomplete frame (%zu of %zu bytes), "
                                 "dropped\n",
                                 frame.bytes, expected_bytes);
                }
            }
        }

        const double now = mono_now();

        // A V4L2 error or a long silence means the card is gone. Keep the
        // window alive and wait for it to come back instead of exiting.
        if (state == StreamState::Playing &&
            ((!got_frame && !frame_err.empty()) ||
             now - last_frame_time >= kLossTimeout)) {
            on_stream_loss();
        }

        if (state == StreamState::Waiting && now >= retry_at) {
            if (card_filter.empty() && wanted.card.empty() && wanted.driver.empty()) {
                // Nothing remembered yet: offer the present devices instead
                // of silently grabbing a webcam. Refreshed on every retry.
                retry_at = now + kRetryDelay;
                const ProbeResult probe = probe_devices();
                picker_devices = probe.devices;
                ui.picker_count = static_cast<int>(picker_devices.size());
                ui.picker_selected =
                    std::clamp(ui.picker_selected, 0,
                               std::max(0, ui.picker_count - 1));
            } else {
                const ProbeResult probe = probe_devices();
                std::vector<DeviceInfo> pool = probe.devices;
                const bool have_identity = !wanted.card.empty() || !wanted.driver.empty();
                if (have_identity) {
                    // Copy before clearing: match points into pool.
                    const DeviceInfo* match = find_matching(pool, wanted);
                    std::vector<DeviceInfo> matched;
                    if (match != nullptr) {
                        matched.push_back(*match);
                    }
                    pool = std::move(matched);
                } else {
                    if (!card_filter.empty()) {
                        std::erase_if(pool, [&](const DeviceInfo& d) {
                            return !matches_card_name(d.card, card_filter);
                        });
                    }
                    if (!options.device_path.empty()) {
                        std::vector<DeviceInfo> requested;
                        for (const DeviceInfo& d : pool) {
                            if (d.path == options.device_path) {
                                requested.push_back(d);
                            }
                        }
                        if (!requested.empty()) {
                            pool = std::move(requested);
                        }
                    }
                }
                keep_presentable_formats(pool);
                for (DeviceInfo& d : pool) {
                    prefer_link_fitting_formats(d);
                }
                const Selection re =
                    select_device(pool, options.filter, options.display_width);
                bool connected = false;
                if (re.device != nullptr) {
                    const FormatCandidate& cf = re.device->formats[re.format_index];
                    if (reopen(*re.device, cf)) {
                        wanted = identity_of(*re.device);
                        state = StreamState::Playing;
                        no_matching_format = false;
                        set_status("CARD RECONNECTED");
                        std::printf("reconnected %s \"%s\" %s %ux%u @%.1f\n",
                                    actual.device.c_str(), re.device->card.c_str(),
                                    actual.fourcc.c_str(), actual.width, actual.height,
                                    actual.fps);
                        connected = true;
                    }
                }
                if (!connected) {
                    retry_at = now + kRetryDelay;
                    // A card is there but nothing in it can be presented: say so
                    // instead of counting down forever with no explanation.
                    no_matching_format = re.device == nullptr && !pool.empty();
                }
            }
        }
        if (ui.settings_open) {
            bridge.last_mouse_activity = now;
            if (bridge.cursor_hidden) {
                glfwSetCursor(window, nullptr);
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
                bridge.cursor_hidden = false;
            }
        } else if (!bridge.cursor_hidden && now - bridge.last_mouse_activity >= 3.0) {
            if (bridge.empty_cursor != nullptr) {
                glfwSetCursor(window, bridge.empty_cursor);
            } else {
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
            }
            bridge.cursor_hidden = true;
        }

        // Explain a picture-less screen instead of showing plain black: either
        // the card is gone or it delivers frames the link cannot carry.
        const bool no_picture = !have_frame && incomplete_frames > 0;
        const bool show_picker =
            state == StreamState::Waiting && card_filter.empty() &&
            wanted.card.empty() && wanted.driver.empty();
        const bool show_waiting =
            (state == StreamState::Waiting && !show_picker) || no_picture;
        std::string wait_detail;
        if (state == StreamState::Waiting) {
            wait_detail =
                retry_detail(no_matching_format, retry_seconds_left(now, retry_at));
        } else {
            wait_detail = "USB LINK TOO SLOW";
        }
        if (!current_usb_speed.empty()) {
            wait_detail += "  USB " + current_usb_speed + " MBIT/S";
        }

        // Never drive ImGui backends that failed to initialize.
        const bool ui_on = bridge.imgui_ready &&
                           (ui.settings_open || ui.hud_visible || show_waiting ||
                            show_picker);
        const bool key_redraw = bridge.redraw;
        bridge.redraw = false;
        const bool redraw =
            got_frame || key_redraw || (ui_on && now - last_present >= 1.0 / 60.0);

        if (redraw) {
            int fb_w = 0;
            int fb_h = 0;
            glfwGetFramebufferSize(window, &fb_w, &fb_h);

            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_BLEND);
            glViewport(0, 0, fb_w, fb_h);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);

            if (have_frame) {
                const double src_aspect =
                    static_cast<double>(actual.width) / static_cast<double>(actual.height);
                const double dst_aspect =
                    static_cast<double>(fb_w) / static_cast<double>(std::max(fb_h, 1));
                int vp_w = fb_w;
                int vp_h = fb_h;
                if (src_aspect > dst_aspect) {
                    vp_h = static_cast<int>(fb_w / src_aspect);
                } else {
                    vp_w = static_cast<int>(fb_h * src_aspect);
                }
                glViewport((fb_w - vp_w) / 2, (fb_h - vp_h) / 2, vp_w, vp_h);

                glUseProgram(program);
                glUniform1f(u_saturation, ui.settings.saturation);
                glUniform1f(u_brightness, ui.settings.brightness);
                glUniform1f(u_contrast, ui.settings.contrast);
                glUniform1f(u_gamma, ui.settings.gamma);
                glBindVertexArray(vao);
                glBindTexture(GL_TEXTURE_2D, texture);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            }

            if (ui_on) {
                HudStats stats;
                stats.fps = hud_fps;
                stats.p50_ms = hud_p50;
                stats.p95_ms = hud_p95;
                stats.dropped = capture.dropped();
                stats.width = actual.width;
                stats.height = actual.height;
                stats.fourcc = actual.fourcc;
                stats.tearing = tearing;
                stats.audio_running = audio.running();
                stats.audio_underruns = audio.underruns();
                stats.audio_offset_ms = ui.settings.audio_offset_ms;

                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
                ui_draw(ui, stats, now);
                if (show_picker) {
                    std::vector<std::string> lines;
                    for (const DeviceInfo& d : picker_devices) {
                        std::string line = d.card + "  (" + d.path;
                        if (!d.usb_speed.empty()) {
                            line += ", " + d.usb_speed + " Mbit/s";
                        }
                        line += ")";
                        lines.push_back(std::move(line));
                    }
                    ui_draw_device_picker(ui, now, lines);
                } else if (show_waiting) {
                    ui_draw_no_signal(ui, now, wait_detail);
                }
                ImGui::Render();
                glViewport(0, 0, fb_w, fb_h);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            }

            glfwSwapBuffers(window);
            last_present = now;
        }

        if (got_frame && !capture.release(frame, frame_err)) {
            std::fprintf(stderr, "capviewer: %s\n", frame_err.c_str());
            on_stream_loss();
        }

        // The stream stayed unhealthy for a whole window. On USB2 the link
        // cannot carry the mode, so try the next best one. On a faster link
        // the mode fits and the capture session itself is wedged, so reopen
        // it the way restarting the app does, backing off between attempts.
        if (request_step_down && state == StreamState::Playing) {
            const ProbeResult probe = probe_devices();
            const DeviceInfo* match = find_matching(probe.devices, wanted);
            const int link_mbps = match != nullptr ? usb_speed_mbps(match->usb_speed) : 0;
            if (match != nullptr && recovery_action(link_mbps) == RecoveryAction::Reopen) {
                recovery_pending = true;
            } else if (match != nullptr) {
                std::vector<DeviceInfo> candidates{*match};
                keep_presentable_formats(candidates);
                std::erase_if(candidates[0].formats, [&](const FormatCandidate& c) {
                    return c.fourcc == actual.fourcc && c.width == actual.width &&
                           c.height == actual.height &&
                           std::fabs(c.fps - actual.fps) < 0.5;
                });
                prefer_link_fitting_formats(candidates[0]);
                const Selection re =
                    select_device(candidates, options.filter, options.display_width);
                if (re.device != nullptr) {
                    const FormatCandidate& cf = re.device->formats[re.format_index];
                    std::fprintf(stderr,
                                 "capviewer: stream unhealthy (%llu incomplete frames); "
                                 "stepping down to %s %ux%u @%.1f\n",
                                 incomplete_frames, cf.fourcc.c_str(), cf.width, cf.height,
                                 cf.fps);
                    capture.stop();
                    audio.stop();
                    if (reopen(*match, cf)) {
                        set_status("MODE DOWN");
                    } else {
                        state = StreamState::Waiting;
                        retry_at = now + kRetryDelay;
                    }
                } else {
                    std::fprintf(stderr,
                                 "capviewer: stream unhealthy and no lower mode left\n");
                }
            }
        }

        // A wedged session: close and reopen the same mode, with a growing
        // delay, until frames are whole again.
        if (recovery_pending && state == StreamState::Playing &&
            now >= next_recovery_at) {
            const ProbeResult probe = probe_devices();
            const DeviceInfo* match = find_matching(probe.devices, wanted);
            if (match == nullptr) {
                recovery_pending = false;  // the waiting path takes over
            } else {
                const FormatCandidate same{actual.fourcc, actual.width, actual.height,
                                           actual.fps};
                std::fprintf(stderr,
                             "capviewer: stream stuck (%llu incomplete frames); reopening "
                             "%s %ux%u @%.1f\n",
                             incomplete_frames, same.fourcc.c_str(), same.width,
                             same.height, same.fps);
                recovery_pending = false;
                capture.stop();
                audio.stop();
                if (reopen(*match, same)) {
                    next_recovery_at = mono_now() + recovery.fail();
                } else {
                    state = StreamState::Waiting;
                    retry_at = mono_now() + kRetryDelay;
                    recovery.reset();
                    next_recovery_at = 0.0;
                }
            }
        }
        if (options.stats && now - interval_start >= 1.0) {
            const double span = now - interval_start;
            const unsigned long long dropped_now = capture.dropped();
            std::printf(
                "t=%5.1fs fps=%5.1f latency p50=%5.2fms p95=%6.2fms dropped=%llu\n",
                now - started, static_cast<double>(interval_latencies.size()) / span,
                percentile(interval_latencies, 0.50) * 1000.0,
                percentile(interval_latencies, 0.95) * 1000.0,
                dropped_now - interval_dropped);
            interval_latencies.clear();
            interval_start = now;
            interval_dropped = dropped_now;
        }

        if (options.seconds > 0.0 && now - started >= options.seconds) {
            break;
        }
    }

    const double elapsed = mono_now() - started;
    const double p50 = latencies.p50() * 1000.0;
    const double p95 = latencies.p95() * 1000.0;
    std::printf(
        "presented=%lld elapsed=%.2fs fps=%.1f latency avg=%.2fms p50=%.2fms "
        "p95=%.2fms max=%.2fms dropped=%llu\n",
        presented, elapsed, elapsed > 0.0 ? static_cast<double>(presented) / elapsed : 0.0,
        latencies.avg() * 1000.0, p50, p95, latencies.max() * 1000.0,
        static_cast<unsigned long long>(capture.dropped()));

    audio.stop();

    if (texture != 0) {
        glDeleteTextures(1, &texture);
    }
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(program);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    if (bridge.empty_cursor != nullptr) {
        glfwDestroyCursor(bridge.empty_cursor);
        bridge.empty_cursor = nullptr;
    }
    tearing_state.release();
    glfwDestroyWindow(window);
    glfwTerminate();
    capture.stop();
    return 0;
}

}  // namespace capviewer
