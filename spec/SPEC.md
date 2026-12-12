# Spec: capviewer — Low-Latency Capture Card Viewer — V2

Status: approved (2026-12-01). V1 shipped; V2 (retro settings overlay, audio
bridge, optional config) integrated.

## Objective

A native Linux application that displays a video capture card's feed on screen
with the minimum added latency the hardware and display stack allow. The user
plays a console through a capture card into their PC and watches the PC output;
input feel is the thing being protected, so delay is the enemy — not feature
count.

Success means: console aiming and timing feel native, and added latency is
*measured* to be at or near one frame, versus the several frames added by OBS
and MPV.

Single capability: **capture → present, fast**. V1 added a minimal stats HUD
(FPS, latency). V2 adds a retro settings overlay for picture grading, an
in-app ALSA audio bridge with a tunable A/V offset, and optional config
persistence — all without changing the video hot path or adding a frame.

## Tech Stack

- **Language:** C++20, compiled with `g++`/`clang++`.
- **Build:** CMake (present in environment; `meson` is not).
- **Capture:** raw V4L2 ioctls (`VIDIOC_*`), `mmap` streaming. No libv4l2
  conversion layer in the hot path (libv4l2 may be used only as a fallback for
  devices that require it).
- **Presentation:** EGL + OpenGL ES 3.x, native Wayland (`wl_compositor`,
  `xdg-shell`, `wp_tearing_control_v1`). X11/XWayland fallback.
- **Window/input:** GLFW 3.4 (Wayland-capable), vendored via CMake
  `FetchContent`. GLFW does not expose tearing-control, so the app binds
  `wp_tearing_control_v1` itself on the `wl_surface` from
  `glfwGetWaylandWindow()`.
- **HUD / overlay:** Dear ImGui v1.92.9 (`imgui_impl_opengl3` ES3 backend,
  `IMGUI_IMPL_OPENGL_ES3`), vendored via CMake `FetchContent`. Text uses an
  embedded OFL pixel font (Press Start 2P) sampled nearest-neighbour.
- **Audio:** ALSA (`libasound`) directly — capture from the capture card's UAC
  node, playback to the default sink. Two threads + a lock-free SPSC ring; the
  present loop never blocks on audio.
- **JPEG decode (MJPG devices only):** libjpeg-turbo 3.x — deferred; the real
  card is YUYV 1080p60, so decode is not on the critical path.
- **Dependencies are vendored** through CMake `FetchContent`; the build needs no
  root installs. System packages used: EGL/GLES, wayland-client, ALSA,
  `wayland-scanner`.
- **No** GStreamer, **no** FFmpeg pipeline, **no** GTK/Qt, **no** OBS.

### Target environment (verified)

| Item | Value |
|---|---|
| Session | Hyprland (wlroots Wayland), XWayland `:1` |
| GPU | Intel Iris Xe (`/dev/dri/renderD128`) |
| CPU | 13th Gen Intel i7-1355U, 12 threads |
| EGL / GLES | 1.5 / 3.2 |
| wayland-protocols | `wp_tearing_control_v1` available (staging) |
| Display | eDP-1, 1920x1080@60, scale 1 |
| Tearing config | `allow_tearing = false` today — left off by user choice |
| Capture card | `/dev/video2` "USB3 Video", YUYV 1920x1080@60 (score 1000) |
| Card audio | ALSA card 0 "USB3 Video" UAC, S16 stereo 48 kHz (`hw:0,0`) |
| Fallback device | USB2.0 HD UVC WebCam, 720p MJPG@30 / 640x480 YUYV@30 |

Autodetect is verified on both the real card and the webcam, including the case
where the card re-enumerates to a different `/dev/videoN`. If the card disappears
during playback the viewer does not exit: it stops audio, shows a NO SIGNAL
overlay, and reconnects to the same card (matched by V4L2 `card` + `driver`,
never by device node) when it returns, re-running format selection so a card
that comes back on a USB2 port with a worse format matrix falls back to its best
presentable YUYV mode.

## Commands

```
Configure:  cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
Build:      cmake --build build -j
Test:       ctest --test-dir build --output-on-failure
Run:        ./build/capviewer
List:       ./build/capviewer --list
Version:    ./build/capviewer --version
Run+stats:  ./build/capviewer --stats
Windowed:   ./build/capviewer --windowed --seconds 5 --stats
No audio:   ./build/capviewer --no-audio
No config:  ./build/capviewer --no-config
Audio tune: ./build/capviewer --audio-offset 80 --audio-capture hw:0,0 \
                            --audio-playback default
```

In-app keys:

| Key | Action |
|---|---|
| `F1` | Toggle stats HUD |
| `F2` | Open/close the settings overlay |
| `Esc` | Close overlay if open, otherwise quit |
| `Up`/`Down` | Select a settings row |
| `Left`/`Right` | Adjust the selected value |
| `Enter` | Toggle (audio, theme) or activate `SAVE & CLOSE` |
| `R` | Reset all picture/audio settings (device routing kept) |
| `S` | Save settings to the config file now |

First configure downloads vendored deps, so it needs network once.

## Project Structure

```
src/
  main.cpp            → CLI parsing, config load, CLI overrides, wiring
  cli.cpp/.h          → argument parsing (pure, unit-tested)
  device.cpp/.h       → V4L2 enumeration, capability probing, scoring
  capture.cpp/.h      → mmap streaming, buffer lifecycle, frame timestamps
  viewer.cpp/.h       → GLFW/EGL window, shaders, present loop, key bridge
  tearing-control-v1-client-protocol.h → generated Wayland protocol
  settings.h          → Settings defaults + clamping
  config.cpp/.h       → XDG config path, parse/serialize, atomic save
  ui.h                → UiState, keys/commands, HudStats, ui_* API
  ui_state.cpp        → pure navigation/adjust/reset/key logic (unit-tested)
  ui_render.cpp       → retro HUD + settings panel, fonts, palettes, scanlines
  audio.cpp/.h        → ALSA capture/playback threads, offset delay, xruns
  spsc_ring.h         → header-only lock-free SPSC ring (unit-tested)
  embedded_font.h     → generated Press Start 2P bytes (OFL)
assets/fonts/         → PressStart2P-Regular.ttf + OFL.txt
third_party/          → deps fetched by CMake FetchContent (generated, ignored)
spec/
  SPEC.md             → this document
tasks/
  plan.md             → implementation plan
  todo.md             → ordered task list
tests/
  test_cli.cpp        → argument parsing
  test_scoring.cpp    → format/fps scoring rules
  test_v4l_util.cpp   → fourcc/format helpers
  test_config.cpp     → config round-trip, clamping, atomic save
  test_ui_state.cpp   → overlay navigation, adjustment, commands
  test_audio_ring.cpp → SPSC ordering, wrap, overflow, thread stress
docs/
  measurement.md      → latency/glass-to-glass measurement procedure
```

## Code Style

- C++20, 4-space indent, `snake_case` functions/variables, `PascalCase` types,
  `k` prefix for constants. RAII for all fds/buffers; no exceptions in the hot
  path; `std::optional` over sentinel values.
- Errors return a `Result`-style enum + message; startup failures print and
  exit non-zero.
- Hot-path functions are allocation-free after init.

```cpp
struct FormatChoice {
    uint32_t pixel_format;   // V4L2_PIX_FMT_*
    uint32_t width, height;
    double fps;
    int score;
    std::string reason;
};

std::optional<FormatChoice> choose_lowest_latency(
    const std::vector<FormatChoice>& candidates);
```

## Architecture

### 1. Device discovery & selection

- Enumerate `/dev/video*`; keep nodes with `V4L2_CAP_VIDEO_CAPTURE` +
  `V4L2_CAP_STREAMING`. Metadata nodes (`V4L2_CAP_META_CAPTURE`) are excluded.
- Resolve stable paths via `/dev/v4l/by-id/` when available.
- If several usable devices exist and `--device` is not given, score each
  device's best format; pick the highest. Print the full table and the winner,
  with reasons, so the choice is auditable.
- `--list` prints devices, formats, sizes, framerates, and each score, then
  exits.
### 2. Format selection (the autodetect)

For every `(pixel_format, width×height, fps)` the device advertises, compute:

```
score = 1000
      - fps_penalty        // dominates
      - compression_penalty
      - resolution_penalty
```

| Factor | Rule | Penalty |
|---|---|---|
| fps | `max(0, 60 - fps) * 20` (cap fps at 60) | 30fps → −600, 60fps → 0 |
| uncompressed YUV (YUYV/UYVY/NV12/NV16/YV12) | preferred | 0 |
| RGB/BGR | fine, shader path | −10 |
| MJPG | CPU decode before present | −40 |
| H.264/HEVC | needs buffering decoder; avoid | −250 |
| width < 1280 | too coarse for console text/UI | −300 |
| width > display width | downscale cost | −100 |

Tie-breaks in order: higher fps, uncompressed, larger resolution, pixel format
enumeration order. The winner is logged as e.g.:

```
selected /dev/video0 1920x1080 YUYV @60  score=1000  (fps 0, fmt 0, res 0)
```

Manual overrides: `--device`, `--format` (fourcc), `--size WxH`, `--fps N`.
Overrides are applied before scoring; an invalid override is a hard error with
the valid list printed.

### 3. Capture loop

- `VIDIOC_REQBUFS` with 2–3 mmap buffers (double/triple buffer; no deep queue).
- Non-blocking `poll()` on the device; on wake, drain `DQBUF` until empty and
  keep only the newest frame (drop stale frames rather than display them —
  dropping is latency, queueing is lag).
- Re-queue each buffer immediately after the GPU has consumed it (or after
  upload) to keep exactly one buffer in flight.
- Use `V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC` timestamps as the frame's origin for
  latency accounting.
- UVC controls are left untouched — never add device buffering.

### 4. Zero-copy attempt, CPU-upload fallback

- Try `VIDIOC_EXPBUF` → DMA-BUF → `EGL_EXT_image_dma_buf_import` as a texture.
  UVC devices commonly do **not** support export; this is opportunistic.
- Fallback (expected path): `glTexSubImage2D` upload of the packed YUV plane(s).
  At 1080p this is ~1–2ms on Iris Xe.
- Color conversion (BT.709 limited-range default, `--full-range` override) and
  aspect-fit letterboxing happen in the fragment shader — no CPU conversion.

### 5. MJPG decode (only when MJPG wins)

- Decode on a worker thread into a 2-slot drop-oldest queue.
- libjpeg-turbo raw YUV/RGB output; measure decode cost and include it in the
  reported latency. If decode can't keep up, report the dropped-frame rate
  rather than silently falling behind.

### 6. Presentation

- Window and input via GLFW (Wayland backend); fullscreen on the eDP-1 monitor.
  EGL/GLES context owned by the app.
- GLFW does not expose tearing-control. After window creation, bind
  `wp_tearing_control_manager_v1` from the registry and set the tearing hint on
  the `wl_surface` returned by `glfwGetWaylandWindow()`. Requires
  `general:allow_tearing = true` and the `immediate` window rule in Hyprland.
- `eglSwapInterval(0)`. This is the primary defence against the compositor
  adding a frame.
- Present as soon as a new frame is ready — no pacing timer, no vsync wait.
- If tearing-control is unavailable (X11 fallback or compositor refusal), log
  that an extra compositor frame may apply.
- If GLFW's present path is measured to cost a frame, the contingency is a
  minimal native Wayland backend (xdg-shell + tearing-control).

### 7. Latency measurement (first-class, not an afterthought)

- Per frame: `present_time − v4l2_buffer.timestamp` = pipeline latency.
  Report rolling p50/p95/p99 and dropped frames with `--stats`.
- Caveat: UVC drivers may stamp `v4l2_buffer.timestamp` at start-of-frame, so
  buffer→present overstates *added* latency by the frame's own transfer time.
  Treat it as an upper bound; the flash test is the ground truth.
- **Glass-to-glass (phone):** the console produces a full-white flash and a
  slow-motion phone films the console and the PC display together; frame
  counting in `docs/measurement.md` gives the true end-to-end number. An in-app
  keypress flash was considered but would only measure app input latency, not
  capture latency; it is not implemented.
- These numbers are the acceptance evidence; "feels fast" is not.

### 8. Stats HUD and retro settings overlay (V2)

- Dear ImGui rendered into the same GL context, after the video frame is
  composited; it never blocks capture and never waits on vsync.
- HUD (F1) shows FPS, p50/p95 pipeline latency, dropped frames, source
  mode/fourcc, tearing status, and audio state/offset/xruns.
- Overlay (F2) tunes saturation, brightness, contrast, gamma, theme, audio
  on/off, and A/V offset live. Presentation is deliberately retro: embedded
  Press Start 2P pixel font sampled nearest-neighbour, chunky phosphor/amber/
  famicom palettes, panel-local scanlines. The video itself is never filtered
  or stylised.
- New video frames present immediately. While the overlay is open the UI also
  redraws at ~60 Hz between frames, so settings stay responsive if the source
  stalls.
- When both are hidden the entire ImGui path is skipped; the overlay adds no
  latency to the video path (verified: HUD on/off p95 delta within 0.05 ms).

### 9. Audio bridge (V2)

- ALSA capture from the capture card's UAC node (`audio_capture = auto` finds
  the card by name `USB3 Video` / `Ultrasemi`, so a changing card index after
  USB re-enumeration does not break routing) and playback to `default`.
- Capture and playback each run on their own thread; they exchange interleaved
  S16 stereo 48 kHz through a lock-free SPSC ring. The present loop only reads
  atomic counters, so audio can never stall video.
- Latency is bounded: prefill two periods before the first write, drop the
  newest capture chunk if the ring overflows, and resync to ~4 periods when
  capture and playback clocks drift beyond 16 periods.
- A/V offset (0–250 ms, step 5 ms) is a playback-side delay line so audio can
  be pushed later to match display latency. Positive values delay audio.
- A missing/vanished audio device is non-fatal: the viewer logs the error,
  keeps presenting video, and only retries when the user toggles audio.

### 10. Settings persistence (V2)

- Optional plain-text config at `$XDG_CONFIG_HOME/capviewer/capviewer.conf`
  (fallback `~/.config/capviewer/capviewer.conf`), `key = value`, one per line.
- Loaded on start; `--no-config` ignores it entirely. CLI audio flags override
  loaded values (and then the merged result is clamped).
- Saved only on explicit `S` or `Enter` on `SAVE & CLOSE` — never implicitly on
  exit. Writes are atomic: temp file + flush + rename, parent directories
  created on demand.
- Unknown keys are ignored so an older binary tolerates a newer file; malformed
  values fall back to the previous/default value rather than aborting startup.

## Testing Strategy

- **Unit (ctest):** CLI parsing, scoring rules (table above), shader color math
  against a small CPU reference.
- **Integration:** run against a virtual V4L2 source (vivid/v4l2loopback) feeding
  known frames; assert frames arrive, timestamps are monotonic, stale-frame
  dropping works. Requires a kernel module — see Boundaries.
- **Manual/measured:** flash test on the real display; record numbers in
  `docs/measurement.md`.
- **HUD no-regression:** A/B the flash test with HUD on vs off; latency delta
  must be within noise (<1ms p95).
- Coverage target: the scoring and CLI paths must be fully covered; GPU paths
  are validated by integration + manual measurement.

## Boundaries

- **Always:** build clean with `-Wall -Wextra`; run tests before commit; log the
  chosen device/format and why; measure latency for any change to the hot path.
- **Ask first:** add any dependency; load a kernel module for testing; change
  the presentation protocol or drop a fallback; change the scoring weights.
- **Never:** add recording/encoding/streaming; add network calls or telemetry;
  add anything to the video hot path that costs a frame; commit secrets; leave a
  device/format choice unexplained. (Audio was explicitly approved for V2; it
  runs off the present loop and must never block it.)

## Success Criteria

1. `capviewer` opens the best available device and format automatically,
   choosing uncompressed 60fps over MJPG/30fps whenever both exist.
2. Fullscreen playback runs at the source framerate with no visible stutter on
   the target machine.
3. Pipeline latency (buffer timestamp → present) is **≤ 1 frame** at source fps:
   ≤16.7ms p95 in a 60fps pipeline, ≤33.3ms p95 at 30fps.
4. Flash-test glass-to-glass, measured with a phone, confirms ≤2 frames total
   including display scan-out on the Wayland + tearing path.
5. `--list` explains every device and format and why one was chosen.
6. The stats HUD (F1) shows FPS and p50/p95 latency and adds no measurable
   latency of its own.
7. Autodetect picks the real card's YUYV 1080p60 over the webcam; the same
   binary falls back to the webcam with no code change. Formats the presenter
   cannot display (e.g. MJPG) are excluded from the selection set, so the
   webcam falls back to its best YUYV mode; `--list` marks such formats
   `[not presentable]`. MJPG capture remains available in headless `--frames`
   mode.
8. The settings overlay (F2) changes saturation/brightness/contrast/gamma/theme
   live, is fully keyboard-driven, and leaves the video size/aspect untouched.
9. Audio is integrated in-app with ≤250 ms adjustable delay; enabling,
   disabling, and re-enabling it never stalls or drops video frames.
10. Settings load on start and save atomically only on explicit save;
    `--no-config` ignores persistence completely.

## Out of Scope (Deferred)

- Recording, streaming, encoding — viewer only.
- Scenes, layouts, multi-source compositing — one feed, fullscreen.
- Audio mixing/routing beyond one capture → one sink, surround, sample-rate
  conversion on the present side.
- MJPG/H.264 decode workers (real card is YUYV; the webcam fallback that needs
  MJPG is a convenience path, not the target).
- Windows/macOS — Linux only.
- HDR, tone mapping, color management.
- Scaling filters beyond aspect-fit; no deinterlacing.
- Preset files/profiles; the single config file is the whole persistence story.
- Hardware HDMI passthrough (zero-software-latency path) — a different product.

## Open Questions

1. **Real card specifics** — resolved: `/dev/video2` "USB3 Video", YUYV
   1920x1080@60 (score 1000), with a UAC audio node on card 0. `--list` prints
   the full table.
2. **Tearing consent** — still `allow_tearing = false` on this machine. The app
   requests async presentation and logs `async requested (no ack; needs
   allow_tearing = true)`; the user chose to leave it off for now, so the
   compositor may add a frame. Flash-test evidence remains pending.
3. **Presentation choice** — GLFW + manual Wayland tearing binding; the X11
   fallback inherited from GLFW has no tearing hint. Revisit only if measured
   present cost shows a compositor frame.

Resolved: language = C++20 + ImGui (approved); display = 1920x1080@60.
