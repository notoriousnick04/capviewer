# Hotplug Reconnect Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Keep the viewer alive when the capture card disconnects and automatically resume presentation when the same card reappears on a new device node, possibly with a different format matrix.

**Architecture:** `viewer.cpp` gains a Playing/Waiting state machine: loss is detected from a V4L2 error or a 2 s no-frame watchdog; while Waiting it stops audio, shows a NO SIGNAL overlay, and probes once per second. A new pure `hotplug` module matches the original card by V4L2 identity (card + driver + serial), ignoring `/dev/videoN`, and reconnect reuses the existing presentable-format selection path so a USB2-mode card falls back to its best YUYV mode.

**Tech Stack:** C++20, CMake 3.20+, raw V4L2, GLFW/EGL/GLES3, Dear ImGui, ALSA, ctest. No new dependencies.

**Spec:** `docs/superpowers/specs/2026-12-11-hotplug-reconnect-design.md`

## Global Constraints

- C++20; 4-space indent; `snake_case` functions/variables; `PascalCase` types; `k` prefix for constants.
- Build clean with `-Wall -Wextra -Wpedantic`; all tests green before commit.
- No new third-party dependency. No recording/streaming/encoding. No network calls.
- Linux/Wayland/V4L2/ALSA only; hot path stays allocation-free after init (the 1 s re-probe runs off the frame path).
- Card identity is `card` + `driver` + (when present) `serial`; never `/dev/videoN` or `bus_info`.
- Formats the presenter cannot display are excluded before selection (YUYV/UYVY only).

## Review Focus

1. **Same card, new `/dev/videoN`** — must be recognized as the same card. Pinned by `test_identity_survives_path_change` (Task 2).
2. **Card returns on USB2 advertising only MJPG at high fps** — must select its best YUYV mode, not exit. Pinned by `test_reconnected_usb2_card_selects_presentable_mode` (Task 2).
3. **Two similar cards / stale serial** — must not reconnect to the wrong card. Pinned by `test_serial_mismatch_rejected_when_both_present` (Task 2).
4. **Device vanishes silently (no poll error, frames just stop)** — must enter Waiting after 2 s, not hang forever. No headless seam; manual verification step in Task 4.
5. **Audio restart during the gap** — must stay off until video is back. No headless seam; manual verification step in Task 4.

---

### Task 1: Bounded V4L2 strings and `DeviceInfo::serial`

**Files:**
- Modify: `src/v4l_util.h`
- Modify: `src/device.h` (`DeviceInfo`)
- Modify: `src/device.cpp` (`probe_one`)
- Test: `tests/test_v4l_util.cpp`

**Interfaces:**
- Consumes: nothing from earlier tasks.
- Produces: `capviewer::fixed_string(const char* buf, std::size_t n) -> std::string` in `v4l_util.h`; `DeviceInfo::serial` (string). Later tasks read `serial`.

- [ ] **Step 1: Write the failing tests** in `tests/test_v4l_util.cpp`

```cpp
void test_fixed_string_unterminated() {
    const char buf[4] = {'Y', 'U', 'Y', 'V'};
    CHECK(capviewer::fixed_string(buf, sizeof(buf)) == "YUYV");
}
void test_fixed_string_stops_at_nul() {
    const char buf[6] = {'Y', 'U', 'Y', 'V', '\0', 'X'};
    CHECK(capviewer::fixed_string(buf, sizeof(buf)) == "YUYV");
}
```

- [ ] **Step 2: Run them to verify they fail**

Run: `cmake --build build --target test_v4l_util -j4 && ./build/tests/test_v4l_util`
Expected: compile failure — `fixed_string` is not a member of `capviewer`.

- [ ] **Step 3: Implement `fixed_string` and wire it into `probe_one`**

In `v4l_util.h`, return at most `n` bytes, stopping at the first `'\0'`; return empty for null. In `device.h`, add `std::string serial;` to `DeviceInfo`. In `device.cpp::probe_one`, use `fixed_string` for `card`, `driver`, and `serial` (`cap.serial`, `sizeof(cap.serial)`) instead of raw `reinterpret_cast<const char*>`.

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build build --target test_v4l_util -j4 && ./build/tests/test_v4l_util`
Expected: `test_v4l_util: all checks passed`.

- [ ] **Step 5: Commit**

```bash
git add src/v4l_util.h src/device.h src/device.cpp tests/test_v4l_util.cpp
git commit -m "feat: expose V4L2 card serial with bounded strings"
```

### Task 2: Card identity module

**Files:**
- Create: `src/hotplug.h`, `src/hotplug.cpp`
- Create: `tests/test_hotplug.cpp`
- Modify: `CMakeLists.txt` (add `src/hotplug.cpp` to `capviewer_core`)
- Modify: `tests/CMakeLists.txt` (add `test_hotplug` target + test)

**Interfaces:**
- Consumes: `DeviceInfo` (with `serial`), `FormatCandidate`, `FormatFilter`, `keep_presentable_formats`, `select_device` from `device.h`; `kNoIndex` from `scoring.h`.
- Produces:

```cpp
namespace capviewer {
struct CardIdentity { std::string card, driver, serial; };
CardIdentity identity_of(const DeviceInfo& device);
bool matches_identity(const DeviceInfo& candidate, const CardIdentity& wanted);
const DeviceInfo* find_matching(const std::vector<DeviceInfo>& devices,
                                const CardIdentity& wanted);  // nullptr if none
}
```

- [ ] **Step 1: Write the failing tests** in `tests/test_hotplug.cpp`

Use a literal fixture helper `dev(path, card, driver, serial, formats)` and `fmt(fourcc, w, h, fps)`. Assert:
- `test_identity_survives_path_change`: identity of `("/dev/video2", "USB3 Video: USB3 Video", "uvcvideo", "ABC")`; candidate `("/dev/video5", same card/driver/serial)` → `matches_identity` true.
- `test_different_card_or_driver_rejected`: differing card → false; differing driver → false.
- `test_serial_mismatch_rejected_when_both_present`: serial `"XYZ"` vs `"ABC"` → false.
- `test_empty_serial_falls_back_to_name`: both serials empty, card/driver equal → true.
- `test_find_matching_picks_card_among_devices`: vector `{webcam, card on /dev/video5}` → returned pointer is the card.
- `test_reconnected_usb2_card_selects_presentable_mode`: match a card whose formats are `MJPG 1280x720@30` and `YUYV 640x480@30`; copy that device, call `keep_presentable_formats`, then `select_device(..., FormatFilter{}, 1920)`; assert chosen fourcc is `"YUYV"`.

- [ ] **Step 2: Run to verify they fail**

Run: `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build --target test_hotplug -j4`
Expected: compile failure — `hotplug.h` not found.

- [ ] **Step 3: Implement the module**

`matches_identity`: require exact `card` and `driver`; if both `wanted.serial` and `candidate.serial` are non-empty, also require equality. `find_matching`: first match by `matches_identity`, else `nullptr`. `identity_of`: copy the three fields from `DeviceInfo`. Register `src/hotplug.cpp` in `capviewer_core` and the test in `tests/CMakeLists.txt`.

- [ ] **Step 4: Run tests to verify they pass**

Run: `cmake --build build -j4 && ctest --test-dir build --output-on-failure`
Expected: all tests pass, including `hotplug`.

- [ ] **Step 5: Commit**

```bash
git add src/hotplug.h src/hotplug.cpp tests/test_hotplug.cpp CMakeLists.txt tests/CMakeLists.txt
git commit -m "feat: add V4L2 card identity matching for reconnect"
```

### Task 3: NO SIGNAL overlay

**Files:**
- Modify: `src/ui.h` (declaration)
- Modify: `src/ui_render.cpp` (implementation)

**Interfaces:**
- Consumes: `UiState`, `HudStats` from `ui.h`; `palette_for`, `draw_panel`, `push_nearest_sampling`, `pop_nearest_sampling`, `draw_text` (existing private helpers in `ui_render.cpp`).
- Produces: `void ui_draw_no_signal(const UiState& state, double now);` — draws a centered retro panel using `palette_for(state.settings.theme)` with literal text `NO SIGNAL` and `WAITING FOR CAPTURE CARD` and a blinking block on `std::fmod(now, 1.0) < 0.5`. Safe to call inside `ImGui::NewFrame()`/`ImGui::Render()`.

- [ ] **Step 1: Add the declaration and implementation**

Reuse the existing panel/font helpers; do not add widgets or new fonts. The panel must render even when `hud_visible` and `settings_open` are both false.

- [ ] **Step 2: Verify build and suite stay green**

Run: `cmake --build build -j4 2>&1 | tee /tmp/opencode/hotplug-build.log && grep -iE 'warning|error' /tmp/opencode/hotplug-build.log || echo '(none)'; ctest --test-dir build --output-on-failure`
Expected: no warnings; all tests pass. There is no headless test seam for ImGui drawing (manual verification was approved earlier), so compile + suite is the gate for this task.

- [ ] **Step 3: Commit**

```bash
git add src/ui.h src/ui_render.cpp
git commit -m "feat: add NO SIGNAL overlay for lost capture card"
```

### Task 4: Viewer reconnect state machine and docs

**Files:**
- Modify: `src/viewer.h` (`ViewerOptions`)
- Modify: `src/viewer.cpp` (state machine, reconnect, texture realloc, overlay call)
- Modify: `src/main.cpp` (populate new `ViewerOptions` fields)
- Modify: `README.md`, `spec/SPEC.md`, `docs/measurement.md`, `tasks/todo.md`

**Interfaces:**
- Consumes: `identity_of`, `find_matching` (Task 2); `ui_draw_no_signal` (Task 3); `keep_presentable_formats`, `select_device`, `FormatFilter` from `device.h`; `Capture::open/start/stop/config`.
- Produces: unchanged `run_viewer(const Selection&, const ViewerOptions&)`; new fields `ViewerOptions::FormatFilter filter` and `ViewerOptions::int display_width = 1920`.

- [ ] **Step 1: Add options and populate them in `main.cpp`**

In `viewer.h`, include `device.h` is already present via `viewer.h`; add `FormatFilter filter;` and `int display_width = 1920;` to `ViewerOptions`. In `main.cpp`, set `vo.filter = filter;` and `vo.display_width = kDisplayWidth;` before `run_viewer`.

- [ ] **Step 2: Add state and identity capture in `viewer.cpp`**

In the anonymous namespace add `enum class StreamState { Playing, Waiting };` and constants `constexpr double kLossTimeout = 2.0;` and `constexpr double kProbeInterval = 1.0;`. Include `hotplug.h`. After the initial `capture.open()/start()` succeeds, capture `const CardIdentity wanted = identity_of(*selection.device);`, set `StreamState state = StreamState::Playing;`, and initialize `double last_frame_time = mono_now(); double last_probe_time = 0.0; bool texture_needs_realloc = false;`. Make `tex_w`/`tex_h` non-const and set `texture_needs_realloc = true` in the initial texture setup path.

- [ ] **Step 3: Implement loss detection and the Waiting branch**

In the present loop, after `capture.next_frame(2, frame, frame_err)`:
- `got_frame == true` ⇒ `last_frame_time = now`.
- `got_frame == false && !frame_err.empty()` ⇒ loss.
- `state == Playing && now - last_frame_time >= kLossTimeout` ⇒ loss (silent removal).

On loss: `capture.stop(); audio.stop(); audio_start_failed = false; have_frame = false; state = Waiting; last_probe_time = 0.0;` and clear `hud_latencies` / `interval_latencies`. Log `capture lost — waiting for card`. While `Waiting`, skip `sync_audio()` entirely so audio cannot restart with no card.

- [ ] **Step 4: Implement the re-probe and reopen**

While `Waiting` and `now - last_probe_time >= kProbeInterval`: `probe_devices()`, `find_matching(probe.devices, wanted)`. On a match, copy that one device into a local `std::vector<DeviceInfo> candidates`, call `keep_presentable_formats(candidates)`, then `select_device(candidates, options.filter, options.display_width)`. If a selection exists, build `CaptureConfig cfg{match->path, chosen.fourcc, chosen.width, chosen.height, chosen.fps}` and call `capture.open(cfg, err) && capture.start(err)`. On success: re-apply `u_width`, `u_height`, `u_uyvy`, `u_full_range`; set `tex_w/tex_h` from the new config; set `texture_needs_realloc = true`; set `state = Playing`, `last_frame_time = now`; set status `CARD RECONNECTED`; print the new device/format. If anything fails, stay in `Waiting` and retry next interval — never break the loop. Keep the `candidates` vector alive until `cfg` is built (`Selection` holds a pointer into it).

- [ ] **Step 5: Render the overlay while waiting**

Make `ui_on` true when `state == Waiting`; inside the ImGui block call `ui_draw(ui, stats, now)` as before and additionally `ui_draw_no_signal(ui, now)` when `state == Waiting`. The existing `redraw` condition already redraws at ~60 Hz whenever `ui_on`, which covers the blink. Clear to black as today; do not draw a stale video frame (`have_frame = false` was set on loss).

- [ ] **Step 6: Apply texture realloc on the next frame**

Change the upload branch from `if (texture == 0)` to `if (texture == 0 || texture_needs_realloc)`; call `glTexImage2D` with the current `tex_w/tex_h` in that branch and clear `texture_needs_realloc` after the upload.

- [ ] **Step 7: Update docs**

README: add a note that the card is reconnected automatically and a NO SIGNAL overlay is shown while waiting. SPEC: update the "target environment" note about re-enumeration to point at the new behavior. `docs/measurement.md`: replace the "Re-run `--list` after replugging" caveat with the automatic reconnect behavior. `tasks/todo.md`: add a short "Hotplug / reconnect (restored)" section listing the behavior.

- [ ] **Step 8: Verify**

Run: `cmake --build build -j4 2>&1 | tee /tmp/opencode/hotplug-final.log && grep -iE 'warning|error' /tmp/opencode/hotplug-final.log || echo '(none)'; ctest --test-dir build --output-on-failure; ./build/capviewer --version; ./build/capviewer --list | head -5; ./build/capviewer --device /dev/video0 --frames 2`
Expected: no warnings; all tests pass; version prints `capviewer 0.1.0`; `--list` and headless capture still work. Then **manual**: unplug the card, confirm the NO SIGNAL overlay appears instead of an exit, replug it (including on a USB2 port), and confirm playback + audio resume. This environment cannot simulate a physical replug (no v4l2loopback module / no passwordless sudo), so this manual check is required before claiming the feature works end-to-end.

- [ ] **Step 9: Commit**

```bash
git add src/viewer.h src/viewer.cpp src/main.cpp README.md spec/SPEC.md docs/measurement.md tasks/todo.md
git commit -m "feat: automatically reconnect a re-enumerated capture card"
```
