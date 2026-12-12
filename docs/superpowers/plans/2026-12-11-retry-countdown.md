# Retry Countdown Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let the viewer start whenever the capture card becomes available and retry automatically with a visible 3 s countdown after a disconnect, instead of exiting or requiring an app restart.

**Architecture:** `run_viewer` accepts an optional selection and starts in a waiting state when none exists. A single retry block probes devices every 3 s, selects a presentable mode, and reopens the card. The countdown is rendered into the existing NO SIGNAL overlay. Card identity (`card` + `driver`) is still used once a card has connected; an empty identity matches the first suitable card.

**Tech Stack:** C++20, V4L2, GLFW/OpenGL ES 3, Dear ImGui, ALSA, CMake/CTest. No new dependencies.

**Spec:** `docs/superpowers/specs/2026-12-11-retry-countdown-design.md`

## Global Constraints

- C++20, `-Wall -Wextra -Wpedantic`: the build must stay warning-free.
- No new third-party dependencies.
- Retry delay is exactly `3.0` seconds (`kRetryDelay`).
- Card identity stays `card` + `driver`; `/dev/videoN` is never an identity.
- Presentation still handles only packed YUYV/UYVY; selection keeps using `keep_presentable_formats()` and `prefer_link_fitting_formats()`.
- Headless `--frames` and `--list` keep their current exit behavior when no device exists.
- Tests follow the existing harness style: a `CHECK` macro, a `main()` that returns the failure count, no test framework.
- Verify with `cmake --build build -j4` and `ctest --test-dir build --output-on-failure`.

## Review Focus

- Launching with no card plugged: the window must open and keep running with `NO SIGNAL / RETRYING IN N`, and plugging the card in later must start playback.
- Unplugging mid-play: after `kLossTimeout` the countdown restarts after every failed retry; the app never exits or crashes.
- Countdown display: shows 3, 2, 1 and then retries; never 0 for a whole second while waiting, never negative.
- Audio: must not start while waiting, and must start only after video returns.
- `--device`: preferred node for the first connection, but a card that re-enumerates under another node must still connect.
- `--seconds`: still quits on time while waiting (anchored to app start).
- `--list` and `--frames` with no device: unchanged exit codes.

---

### Task 1: Countdown helper

**Files:**
- Create: `src/retry_countdown.h`
- Create: `tests/test_retry_countdown.cpp`
- Modify: `tests/CMakeLists.txt` (append after the `stream_health` target)

**Interfaces:**
- Produces: `int capviewer::retry_seconds_left(double now, double retry_at)` in `src/retry_countdown.h` (header-only, like `src/stream_health.h`).

- [ ] **Step 1: Write the failing test**

`tests/test_retry_countdown.cpp`:

```cpp
#include "retry_countdown.h"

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

// The overlay shows whole seconds, rounded up, and never a negative value.
void test_counts_down_whole_seconds() {
    CHECK(capviewer::retry_seconds_left(0.0, 3.0) == 3);
    CHECK(capviewer::retry_seconds_left(0.5, 3.0) == 3);
    CHECK(capviewer::retry_seconds_left(1.0, 3.0) == 2);
    CHECK(capviewer::retry_seconds_left(2.0, 3.0) == 1);
    CHECK(capviewer::retry_seconds_left(2.9, 3.0) == 1);
    CHECK(capviewer::retry_seconds_left(3.0, 3.0) == 0);
    CHECK(capviewer::retry_seconds_left(9.0, 3.0) == 0);
}

}  // namespace

int main() {
    test_counts_down_whole_seconds();

    if (g_failures == 0) {
        std::puts("test_retry_countdown: all checks passed");
        return 0;
    }
    std::fprintf(stderr, "test_retry_countdown: %d failure(s)\n", g_failures);
    return 1;
}
```

- [ ] **Step 2: Register the test target**

Append to `tests/CMakeLists.txt`, matching the `stream_health` block:

```cmake
add_executable(test_retry_countdown test_retry_countdown.cpp)
target_link_libraries(test_retry_countdown PRIVATE capviewer_core)
target_compile_options(test_retry_countdown PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME retry_countdown COMMAND test_retry_countdown)
```

- [ ] **Step 3: Run the test to verify it fails**

Run: `cmake --build build --target test_retry_countdown -j4`
Expected: FAIL to compile with `retry_countdown.h: No such file or directory`.

- [ ] **Step 4: Implement the helper**

`src/retry_countdown.h`:

```cpp
#pragma once

#include <cmath>

namespace capviewer {

// Whole seconds left on a retry countdown, rounded up, never negative.
inline int retry_seconds_left(double now, double retry_at) {
    const double left = retry_at - now;
    if (!(left > 0.0)) {
        return 0;
    }
    return static_cast<int>(std::ceil(left));
}

}  // namespace capviewer
```

- [ ] **Step 5: Run the test to verify it passes**

Run: `cmake --build build --target test_retry_countdown -j4 && ./build/tests/test_retry_countdown`
Expected: `test_retry_countdown: all checks passed`.

- [ ] **Step 6: Commit**

```bash
git add src/retry_countdown.h tests/test_retry_countdown.cpp tests/CMakeLists.txt
git commit -m "feat: add retry countdown helper"
```

---

### Task 2: Empty identity matches the first card

**Files:**
- Modify: `src/hotplug.cpp`
- Test: `tests/test_hotplug.cpp`

**Interfaces:**
- Consumes: `CardIdentity`, `DeviceInfo`.
- Produces: `bool matches_identity(const DeviceInfo&, const CardIdentity&)` returns `true` when both wanted fields are empty (no card has connected yet); `find_matching` then returns the first device.

- [ ] **Step 1: Write the failing test**

Add to `tests/test_hotplug.cpp` before the closing `}  // namespace`:

```cpp
// Before the first connection there is no identity to match: any card may
// start the player, and find_matching picks the first device offered.
void test_empty_identity_matches_first_card() {
    const capviewer::CardIdentity none;
    const capviewer::DeviceInfo webcam =
        dev("/dev/video0", "USB2.0 HD UVC WebCam: USB2.0 HD", kDriver, {});
    const capviewer::DeviceInfo card = dev("/dev/video2", kCard, kDriver, {});
    CHECK(capviewer::matches_identity(webcam, none));

    const std::vector<capviewer::DeviceInfo> devices{webcam, card};
    CHECK(capviewer::find_matching(devices, none) == &devices[0]);
}
```

Register it in `main()`:

```cpp
    test_empty_identity_matches_first_card();
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `cmake --build build --target test_hotplug -j4 && ./build/tests/test_hotplug`
Expected: FAIL at `matches_identity(webcam, none)`.

- [ ] **Step 3: Implement the wildcard**

In `src/hotplug.cpp`, replace `matches_identity` with:

```cpp
bool matches_identity(const DeviceInfo& candidate, const CardIdentity& wanted) {
    // No identity yet (first connection): accept the first card offered.
    if (wanted.card.empty() && wanted.driver.empty()) {
        return true;
    }
    return candidate.card == wanted.card && candidate.driver == wanted.driver;
}
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `cmake --build build --target test_hotplug -j4 && ./build/tests/test_hotplug`
Expected: `test_hotplug: all checks passed`.

- [ ] **Step 5: Commit**

```bash
git add src/hotplug.cpp tests/test_hotplug.cpp
git commit -m "feat: match any card before the first connection"
```

---

### Task 3: Wait-and-retry lifecycle in the viewer

**Files:**
- Modify: `src/viewer.h`
- Modify: `src/viewer.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `retry_seconds_left()` (Task 1), wildcard `matches_identity`/`find_matching` (Task 2), `probe_devices`, `keep_presentable_formats`, `prefer_link_fitting_formats`, `select_device`, `Capture`.
- Produces: `int run_viewer(const Selection* selection, const ViewerOptions& options)`; `ViewerOptions::device_path` (`std::string`, the `--device` value, empty when unset).

- [ ] **Step 1: Change the viewer entry point and options**

In `src/viewer.h`:
- Change the declaration to `int run_viewer(const Selection* selection, const ViewerOptions& options);` and document that `nullptr` means start in the waiting state.
- Add to `ViewerOptions`:

```cpp
    // Requested /dev/videoN (--device). Only a preference for the first
    // connection: a card may re-enumerate under another node.
    std::string device_path;
```

In `src/main.cpp`, set `vo.device_path = o.device;` and change the final call to:

```cpp
    return capviewer::run_viewer(sel.device != nullptr ? &sel : nullptr, vo);
```

Build: `cmake --build build -j4`. Expected: passes; behavior unchanged because `main` still exits when no selection exists.

- [ ] **Step 2: Make the initial open optional**

At the top of `run_viewer` in `src/viewer.cpp`:
- Keep `if (selection != nullptr && selection->device == nullptr) { ... return 1; }`.
- Move `Capture capture;` and `std::string err;` above validation.
- Wrap the format validation (`YUYV`/`UYVY`, even width) and `capture.open(...)`/`capture.start(...)` in `if (selection != nullptr) { ... }`.
- Keep `const CaptureConfig& actual = capture.config();` after the block; a never-opened capture returns a default-constructed config.

Build. Expected: warning-free.

- [ ] **Step 3: Replace the probe interval with the retry deadline**

In `src/viewer.cpp`:
- Replace `constexpr double kProbeInterval = 1.0;` with `constexpr double kRetryDelay = 3.0;` (keep `kLossTimeout = 2.0`) and update the comment to say the viewer retries every 3 s.
- Change `const CardIdentity wanted = ...` to `CardIdentity wanted = selection != nullptr ? identity_of(*selection->device) : CardIdentity{};`.
- Change `StreamState state = StreamState::Playing;` to `StreamState state = selection != nullptr ? StreamState::Playing : StreamState::Waiting;`.
- Replace `double last_probe_time = 0.0;` with `double retry_at = state == StreamState::Waiting ? mono_now() + kRetryDelay : 0.0;`.
- In `on_stream_loss`, replace `last_probe_time = 0.0;` with `retry_at = mono_now() + kRetryDelay;`.
- In the step-down failure branch, replace `last_probe_time = 0.0;` with `retry_at = now + kRetryDelay;`.

- [ ] **Step 4: Guard mode-dependent output**

In `src/viewer.cpp`:
- Compute `speed_note` and print the `source:` line only when `selection != nullptr`.
- Call the initial `sync_audio()` only when `state == StreamState::Playing`.

Build. Expected: warning-free.

- [ ] **Step 5: Replace the waiting block with the retry block**

Replace the `if (state == StreamState::Waiting && now - last_probe_time >= kProbeInterval)` block with:

```cpp
        if (state == StreamState::Waiting && now >= retry_at) {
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
            } else if (!options.device_path.empty()) {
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
            }
        }
```

Add `#include "retry_countdown.h"` to the includes.

- [ ] **Step 6: Show the countdown in the overlay**

Where `wait_detail` is built, replace the current assignment with:

```cpp
        std::string wait_detail;
        if (state == StreamState::Waiting) {
            wait_detail = "RETRYING IN " +
                          std::to_string(retry_seconds_left(now, retry_at)) + "S";
        } else {
            wait_detail = "USB LINK TOO SLOW";
        }
        if (!current_usb_speed.empty()) {
            wait_detail += "  USB " + current_usb_speed + " MBIT/S";
        }
```

Keep the existing `show_waiting` logic (`state == StreamState::Waiting || no_picture`).

- [ ] **Step 7: Allow a windowed launch with no card**

In `src/main.cpp`:
- Change the early no-device exit to `if (probe.devices.empty() && (o.list || o.frames > 0)) { ... return 1; }`.
- After `select_device`, replace the unconditional null check with:

```cpp
    if (sel.device == nullptr && o.frames > 0) {
        std::fprintf(stderr, "capviewer: no format matches%s. Try --list.\n",
                     describe_filter(filter).c_str());
        return 1;
    }
```

- Guard the `selected ...` print (and the `f` reference it uses) with `if (sel.device != nullptr) { ... }`.

Windowed mode now falls through to `run_viewer` with `nullptr`.

- [ ] **Step 8: Build warning-free**

Run: `cmake --build build -j4 2>&1 | tee /tmp/opencode/retry-build.log; grep -iE "warning|error" /tmp/opencode/retry-build.log`
Expected: no matches.

- [ ] **Step 9: Run the full suite**

Run: `ctest --test-dir build --output-on-failure`
Expected: 11/11 tests pass (the 10 existing plus `retry_countdown`).

- [ ] **Step 10: Smoke-test the waiting path**

Run: `timeout 5 ./build/capviewer --windowed --device /dev/video99 --no-audio --no-config`
Expected: the window opens showing `NO SIGNAL / RETRYING IN N`; the process is killed by `timeout` (exit code 124), it does not exit on its own.

- [ ] **Step 11: Smoke-test unchanged exits and `--seconds`**

Run: `./build/capviewer --device /dev/video99 --frames 5; echo "exit=$?"`
Expected: `capviewer: no format matches...` and `exit=1` (headless still exits).

Run: `timeout 20 ./build/capviewer --windowed --device /dev/video99 --seconds 2 --no-audio --no-config; echo "exit=$?"`
Expected: the app quits by itself after ~2 s while still waiting, `exit=0` (the `--seconds` deadline stays anchored to app start).

- [ ] **Step 12: Smoke-test normal playback**

Run: `timeout 20 ./build/capviewer --windowed --seconds 5 --stats --no-config --no-audio`
Expected with a card connected: `source:` line, ~60 fps, p95 latency around 16 ms, exit 0. Real unplug/replug verification is left to the user (no way to force it from software).

- [ ] **Step 13: Commit**

```bash
git add src/viewer.h src/viewer.cpp src/main.cpp
git commit -m "feat: wait for the card and retry with a countdown"
```
