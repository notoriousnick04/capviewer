# Design: automatic capture-card reconnect (hotplug)

Date: 2026-12-11

## Intent and why

The user's capture card occasionally re-enumerates: the `/dev/videoN` node changes,
and it can come back negotiating a USB2 link that advertises a different, worse
format matrix. Today any loss of the capture stream is fatal — the viewer logs the
error and exits — so the user has to relaunch and re-run `--list`. The goal is to
keep the window alive, show that the card is gone, and resume automatically when
the same card returns, with no user action and without losing picture settings.

## Goals

- Detect stream loss: a V4L2 poll/DQBUF error, or no frame for ~2 s while playing.
- On loss: stop audio, show a `NO SIGNAL — WAITING` overlay, keep the window open.
- Re-probe about once per second and match the **original card** by its V4L2
  `card` + `driver` strings, not by its device node.
- Re-run format selection on the reconnected card, restricted to formats the
  viewer can present (YUYV/UYVY), applying the same CLI overrides.
- Reopen capture, recreate the texture/uniform state if width/height/fourcc
  changed, and restart audio.
- Preserve `UiState` (picture/audio settings); do not reload config.
- Leave `--help`, `--list`, `--frames`, and `--seconds` behavior intact.

## Non-goals

- No startup wait for a device (startup still requires a match).
- No manual F5 reconnect key.
- No MJPG decoder or new third-party dependency.
- No reconnect to a *different* physical card; identity must match.
- No change to the scoring weights.

## Constraints

- C++20, existing `-Wall -Wextra -Wpedantic`; all logic covered by ctest where
  testable without a display or device.
- Re-probe happens off the present path; no allocation added to frame handling.
- `v4l2_capability` exposes `card`, `driver`, and `bus_info`. It has **no**
  `serial` field, and this capture card has no sysfs serial either, so identity
  is `card` + `driver` only. `bus_info` is deliberately ignored because it
  changes with the USB port — the exact case this feature must survive.

## Approaches

- **A — in-app state machine (chosen):** viewer owns `Playing`/`Waiting` states,
  re-probes and reopens internally. Only option that auto-recovers and
  re-selects formats after a port change without losing in-app state.
- **B — manual F5:** smaller, but requires the user to notice and press a key;
  does not meet the stated need.
- **C — external process watcher:** relaunches the app, losing UI state and
  reopening the window; worse for input feel.

## Design

### 1. Card identity (new `src/hotplug.h/.cpp`, unit-tested)

```
struct CardIdentity { std::string card, driver; };
CardIdentity identity_of(const DeviceInfo&);          // from V4L2 capability
bool matches_identity(const DeviceInfo&, const CardIdentity&);
const DeviceInfo* find_matching(const std::vector<DeviceInfo>&,
                                const CardIdentity&);
```

`matches_identity` requires exact `card` and `driver` equality. Both are read
with the bounded fixed-string helper because V4L2's fixed-size fields are not
guaranteed to be NUL-terminated.

### 2. Viewer state machine (`src/viewer.cpp`)

- New `enum class StreamState { Playing, Waiting }`, initialized to `Playing`
  after the initial successful `open`/`start`.
- `ViewerOptions` gains `FormatFilter filter` and `int display_width` (set by
  `main.cpp` from the existing CLI overrides and `kDisplayWidth`), so reconnect
  can repeat the original selection exactly.
- **Detection:** `next_frame(2 ms, ...)` with a non-empty error ⇒ loss. Also a
  ~2 s no-frame watchdog while `Playing` ⇒ loss (covers silent node removal).
- **On loss:** `capture.stop()`, `audio.stop()`, clear `audio_start_failed`,
  `have_frame = false`, `state = Waiting`, reset the HUD/interval stat windows,
  and arm an immediate probe.
- **While `Waiting`:** keep polling events so Esc/F1/F2 still work; skip
  `sync_audio()` (it would otherwise restart audio with no card); probe every
  ~1 s; redraw the overlay at ~30–60 Hz for the blink.
- **On re-probe:** `find_matching()` → copy that device's formats →
  `keep_presentable_formats()` → `select_device()` with the saved filter and
  display width → `capture.open()`/`start()`. On success: re-apply
  `u_width`/`u_height`/`u_uyvy`/`u_full_range`, set a
  `texture_needs_realloc` flag so the next frame calls `glTexImage2D` with the
  new dimensions, reset the loss watchdog, `state = Playing`, print the new
  device/format, and set the `CARD RECONNECTED` status. If no match or open
  fails, stay in `Waiting` and retry — never exit.
- **`--seconds`** stays anchored to the original start time; it is not reset by
  a reconnect.

### 3. NO SIGNAL overlay (`src/ui.h`, `src/ui_render.cpp`)

`ui_draw_no_signal(double now)` renders a centered retro panel using the current
palette: `NO SIGNAL`, `WAITING FOR CAPTURE CARD`, and the existing blinking
cursor. It is drawn even when HUD and settings are hidden, and only while
`Waiting`, so the video path carries no extra UI cost.

### 4. Tests (`tests/test_hotplug.cpp`)

Hand-built `DeviceInfo` fixtures with literal expectations:
- identity still matches when the device path changes;
- different card name or driver does not match;
- serial mismatch is rejected when both serials are present;
- empty serial falls back to card + driver;
- `find_matching` picks the card among several devices.

### 5. Builder's calls (made here, not decided by the user)

- 2 s loss timeout / 1 s probe interval — comfortably above a normal frame gap,
  fast enough to feel immediate after a replug.
- Identity = card + driver only; `bus_info` ignored since the whole point is to
  survive a port change. V4L2 has no serial field, so no serial is used.
- Two physically identical cards with the same card/driver strings are treated
  as the same card; first match wins. Acceptable for the single-card setup.
- Reconnect reuses the original CLI filter, so a forced `--format`/`--size`
  still applies; otherwise the best presentable mode is chosen.
- `dropped_` remains cumulative across reconnects (it is a session diagnostic).

## Verification plan

- `cmake --build build -j` warning-free; `ctest --output-on-failure` green,
  including the new hotplug tests.
- Smoke: existing `--list`, `--version`, and headless `--frames` still work.
- Real unplug/replug cannot be simulated in this environment (no v4l2loopback
  module / no passwordless sudo). The user should test: unplug the card, confirm
  the NO SIGNAL overlay appears instead of an exit, replug it (including on a
  USB2 port), and confirm playback resumes with the best YUYV mode and audio.
