# Tasks: capviewer V1 + V2

Ordered by dependency. Each task fits one focused session.

## 1. Skeleton: build system + CLI + tests  ✅

- [x] CMake project (C++20, `-Wall -Wextra -Wpedantic`), `capviewer_core` lib + `capviewer` binary.
- [x] `cli.h/.cpp`: parse `--help --list --device --format --size --fps --stats --windowed --full-range --frames`.
- [x] `tests/test_cli.cpp` with a minimal assert harness, wired into ctest.
- Verified: clean build, 0 warnings, `ctest` green; `--help` prints usage; bad args exit 2.

## 2. Device probe + format scoring  ✅

- [x] Enumerate `/dev/video*`, filter capture+streaming, exclude metadata nodes.
- [x] Walk formats/sizes/intervals; compute score per the spec table.
- [x] `--list` prints device table + scores + winner with reasons.
- [x] Overrides (`--device/--format/--size/--fps`) validated with helpful errors.
- Verified on webcam: MJPG 720p@30 scores 360 and wins over YUYV 720p@10 (0) and 640x480 YUYV@30 (100). `test_scoring` covers penalties + tie-breaks.

## 3. Capture engine (headless)  ✅

- [x] `VIDIOC_REQBUFS` 3x mmap, `STREAMON`, non-blocking `poll`, drain `DQBUF`, keep newest.
- [x] Monotonic timestamps captured; buffer re-queue after consume.
- [x] Headless mode (`--frames N`) counts frames, drops, non-monotonic timestamps.
- Verified: 300-frame / 30s run, `dropped=0 non_monotonic=0`, clean exit.
- Finding: the webcam halves to ~10fps in low light via `exposure_dynamic_framerate`;
  with fixed exposure both `v4l2-ctl` (28fps) and capviewer (29.1fps) run full rate, 0 drops.
  Engine is not the limiter — the device's auto-exposure is.

## 4. Present: GLFW + EGL + tearing  ✅

- [x] GLFW window (Wayland), fullscreen, EGL/GLES context, `glfwSwapInterval(0)`.
- [x] Bind `wp_tearing_control_manager_v1` on `glfwGetWaylandWindow()` surface; logs `async requested`/`unavailable`.
- [x] Upload YUYV frame to RGBA texture (`width/2 x height`, no CPU conversion); draw quad; present on new frame only.
- [x] Aspect-fit letterbox; Esc closes; `--seconds N` auto-quit for testing.
- Verified on real card: `--device /dev/video2 --windowed --seconds 3` →
  `presented=180 elapsed=3.00s fps=60.0 latency avg=17.43ms max=263ms tearing hint: async requested`, clean exit.
- Files: `src/viewer.cpp`, `src/viewer.h`, `CMakeLists.txt` (FetchContent GLFW 3.4 + wayland-scanner tearing protocol).
- Note: the protocol has no ack, so actual tearing grant still needs `general.allow_tearing = true` + visual flash check.

## 5. Shader: color + aspect + grading hooks  (mostly ✅)

- [x] YUYV + UYVY fragment shader, BT.709 limited default, `--full-range`.
- [x] Aspect-fit letterbox (no stretching).
- [x] Uniforms for saturation/brightness/contrast/gamma, neutral defaults (no UI yet).
- [ ] NV12/RGB shaders — deferred; not needed for this YUYV card.
- [ ] CPU reference color tests (`tests/test_shaders.cpp`) — not yet written; verified visually on live card.
- Files: shader inline in `src/viewer.cpp`.

## 6. MJPG decode worker

- [ ] libjpeg-turbo decode on worker thread, 2-slot drop-oldest queue.
- [ ] Decode cost folded into latency stats.
- Acceptance: webcam 720p30 holds source fps with no growing backlog.
- Verify: `--stats` dropped-frame count stays ~0 over 60s.
- Files: `src/decode.h`, `src/decode.cpp`, `CMakeLists.txt`.

## 7. ImGui HUD  ✅

- [x] Vendor ImGui v1.92.9 (FetchContent); GLFW + `imgui_impl_opengl3` (ES3) renderer.
- [x] HUD: FPS, p50/p95 latency, dropped frames, source mode, tearing status; F1 toggle; whole ImGui path skipped when hidden.
- [x] No ini/log files (`io.IniFilename = nullptr`).
- [x] Retro pixel font + palettes + panel-local scanlines; nearest-neighbour font sampling.
- Verified on the real card: HUD palette/readability checked from pixels; HUD on/off p95 delta < 0.05 ms.
- Files: `src/viewer.cpp`, `src/ui.h`, `src/ui_render.cpp`, `CMakeLists.txt`.

## 8. Measurement + docs  (partial)

- [ ] Flash-test mode (key triggers white frame + timestamp log) — not implemented.
- [x] `docs/measurement.md`: rig, phone slow-mo procedure, how to read p50/p95.
- Acceptance: documented procedure reproduces numbers within ~1 frame.
- Verified: buffer→present p50 = 16.01–16.03 ms, p95 = 16.10–16.14 ms at 1080p60
  (windowed and fullscreen); treated as an upper bound because UVC stamps
  start-of-frame.
- Pending: glass-to-glass phone measurement once tearing is enabled.
- Files: `docs/measurement.md`.

## 9. Retro settings overlay (V2)  ✅

- [x] `UiState` + pure key/navigation/adjust/reset logic in `ui_state.cpp` (tested without a display).
- [x] F2 opens/closes; Esc closes overlay or quits; F1 toggles HUD; arrows adjust; Enter toggles/activates; R resets; S saves.
- [x] Live saturation/brightness/contrast/gamma uniforms applied from `UiState` every presented frame.
- [x] Three chunky palettes (phosphor/amber/famicom), panel-local scanlines, blinking cursor, title dirty marker.
- [x] Centered panel at any window size; UI redraws ~60 Hz between frames while open.
- Verified on `/dev/video2` in fullscreen and windowed: F2/Esc state transitions,
  arrow-key value changes, palette switch on loaded config, panel centering from
  screenshot pixel analysis.
- Files: `src/ui.h`, `src/ui_state.cpp`, `src/ui_render.cpp`, `src/viewer.cpp`, `src/settings.h`.

## 10. Audio bridge (V2)  ✅

- [x] ALSA capture (card by long-name `USB3 Video`/`Ultrasemi`) + playback `default`.
- [x] Two threads, SPSC ring, 2-period prefill, newest-chunk drop on overflow, drift resync >16 periods.
- [x] Offset delay line 0–250 ms; underrun/overrun counters in HUD.
- [x] Graceful failure: bad device logs an error, video keeps running, retry only on toggle.
- Verified: `pcm0c` transitions RUNNING → closed → RUNNING as audio is toggled
  off/on in the overlay; `--audio-capture hw:99,0` keeps 60 fps with a clear error.
- Files: `src/audio.h`, `src/audio.cpp`, `src/spsc_ring.h`.

## 11. Config persistence (V2)  ✅

- [x] XDG path with `~/.config` fallback; `--no-config` bypasses everything.
- [x] `key = value` parse/serialize, clamping, unknown keys ignored.
- [x] Atomic save (temp + flush + rename), parent dirs created; save only on S or SAVE & CLOSE.
- [x] CLI overrides (`--no-audio`, `--audio-offset`, `--audio-capture`, `--audio-playback`) applied after load.
- Verified end-to-end: S wrote `saturation = 1.1500` to a temp XDG config; a
  hand-written `theme = 1` config loaded as the amber palette; `--no-config`
  ignored it.
- Files: `src/config.h`, `src/config.cpp`, `src/settings.h`, `src/main.cpp`.

## 12. V2 tests + docs  (docs done)

- [x] `test_config`: parse/clamp, malformed input, round-trip, atomic save, XDG path.
- [x] `test_ui_state`: visibility/keys, navigation wrap, grading/theme/audio/offset, reset, save commands.
- [x] `test_audio_ring`: capacity, FIFO wrap, overflow behaviour, discard, 2-thread stress.
- [x] `test_cli` extended for `--no-config`, `--no-audio`, audio overrides.
- [x] `SPEC.md`, `tasks/plan.md`, `tasks/todo.md` updated for V2.
- [x] `docs/measurement.md` written.
- Verified: 6/6 ctest green, warning-free release build.

## 13. Hotplug / reconnect  (restored)

- [x] Loss detection (V4L2 error or 2 s of silence) enters a NO SIGNAL waiting state instead of exiting.
- [x] Re-probe once per second; match the original card by V4L2 `card` + `driver`, never by `/dev/videoN` or `bus_info`.
- [x] On reconnect re-run format selection with the presentable-only filter and the original CLI overrides; rebuild texture/uniforms when the mode changes; restart audio.
- [x] NO SIGNAL overlay drawn while waiting; Esc/F1/F2 still work; `--seconds` stays anchored to original start.
- [x] Incomplete (short) UVC frames are dropped instead of displayed, and a sustained run of them steps down to the next-best presentable mode (`stream_health.h`, unit-tested) so a card that returns on USB2 cannot show torn frames forever.
- [x] USB link speed is shown in `--list`, the source line, and reconnect diagnostics (`480` = USB2 cannot carry 1080p60 uncompressed).
- Verified: `test_hotplug` and `test_stream_health` green; full suite green; warning-free build; live 5 s run at 1080p60, p95 16.10 ms.
- Pending: real unplug/replug (including USB2 port) on the target machine.
