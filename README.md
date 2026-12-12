<div align="center">

<img src="assets/icons/capviewer-256.png" width="120" alt="capviewer icon"/>

# capviewer

**Low-latency Linux capture-card viewer.**

Play a console through a capture card on your PC with the feel of a real monitor.

![Platform](https://img.shields.io/badge/platform-Linux-4b7bec)
![Wayland](https://img.shields.io/badge/display-Wayland-4b7bec)
![C++](https://img.shields.io/badge/language-C%2B%2B20-2b332e)
![Version](https://img.shields.io/badge/version-0.1.0-7CFF6B)

</div>

---

`capviewer` captures from a V4L2 device and presents frames with a minimal
EGL/OpenGL ES path aimed at keeping added latency close to one frame. It is
built for playing a console through a capture card where input feel matters.

## Features

- **Low-latency presentation** - EGL + OpenGL ES 3, GLFW 3.4, Wayland
  tearing-control request when the compositor supports it.
- **YUYV/UYVY fast path** - packed formats uploaded directly as texture data
  and converted in the fragment shader (BT.709).
- **Autodetection that fits your link** - picks a mode the USB link can
  actually carry, and steps down automatically when frames arrive truncated.
- **Automatic reconnect** - the card can disappear, re-enumerate to another
  `/dev/videoN`, or come back on a different USB port; the viewer keeps the
  window alive, shows `NO SIGNAL` with a retry countdown, and resumes.
- **Remembers your card** - first launch shows a device picker; the choice is
  saved so later launches wait for *that* card instead of grabbing the webcam.
- **Retro settings overlay** - Dear ImGui with an embedded Press Start 2P
  font: picture grading, theme, audio toggle, A/V offset, forget-card, reset.
- **Optional ALSA audio bridge** - capture-card audio to a playback device
  with a tunable A/V offset and a lock-free SPSC ring.
- **Optional config persistence** - explicit save only; loaded on startup
  unless `--no-config`.

## Screenshots

<div align="center">

| Device picker | Settings |
| :---: | :---: |
| <img src="docs/images/device-picker.png" width="280" alt="Device picker"/> | <img src="docs/images/settings-overlay.png" width="280" alt="Settings overlay"/> |

<img src="docs/images/no-signal.png" width="280" alt="NO SIGNAL waiting screen"/>

</div>

## Install

The setup script installs per-user by default (no sudo) - binary, app icon and
a desktop launcher:

```sh
./scripts/setup.sh install             # build if needed, then install
./scripts/setup.sh install --rebuild   # force a fresh build first
sudo ./scripts/setup.sh install --system   # /usr/local + /usr/share
./scripts/setup.sh uninstall           # removes app + launcher, keeps config
./scripts/setup.sh uninstall --purge-config
```

It never installs system packages; if a build dependency is missing it lists
it and exits.

## Build from source

**Requirements:** CMake 3.20+, a C++20 compiler, `pkg-config`, EGL/GLESv2,
Wayland client + wayland-protocols + `wayland-scanner`, and ALSA (`libasound`)
development files. GLFW and Dear ImGui are vendored through CMake
`FetchContent` - no root installs for them.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Run the test suite:

```sh
ctest --test-dir build --output-on-failure
```

## Run

```sh
./build/capviewer
```

The first launch shows the device picker. Pick your capture card with
`UP/DOWN` + `Enter`; the choice is remembered. Later launches wait for that
card, even if it is unplugged.

| Option | Meaning |
| --- | --- |
| `--version` | print the version and exit |
| `--list` | list capture devices, formats and scores, then exit |
| `--device PATH` | use a specific V4L2 device |
| `--card NAME` | only use devices whose name contains NAME (per-run override) |
| `--format FOURCC` | force a pixel format, e.g. `YUYV` |
| `--size WxH` | force a capture size |
| `--fps N` | force a frame rate |
| `--frames N` | capture N frames headlessly, print stats, exit |
| `--seconds N` | present for N seconds, then exit |
| `--stats` | print latency/frame statistics |
| `--windowed` | windowed instead of fullscreen |
| `--full-range` | treat input as full-range video |
| `--no-config` | ignore the saved settings file (and do not save) |
| `--no-audio` | disable audio capture and playback |
| `--audio-offset MS` | delay audio to match display latency |
| `--audio-capture D` | ALSA capture device |
| `--audio-playback D` | ALSA playback device |

See `./build/capviewer --help` for the full list.

## Controls

| Key | Action |
| --- | --- |
| `F1` | toggle HUD |
| `F2` | open/close settings overlay |
| `Esc` | close settings overlay, or quit when it is closed |
| `R` | reset picture settings (keeps device routing) |
| `S` | save config |
| `Enter` | activate the selected action |
| `Up`/`Down` | navigate rows / picker entries |
| `Left`/`Right` | adjust values |

The mouse cursor auto-hides after inactivity and reappears on movement.

## Hotplug behavior

- Unplug the card: the picture stays on the last frame, then `NO SIGNAL` with
  a retry countdown appears. The app does not exit.
- Replug it - even as a different `/dev/videoN`: the viewer matches the V4L2
  card name + driver, re-runs format selection and resumes.
- USB2 link: if the chosen mode cannot be carried, it steps down to a mode
  that fits; if a session gets wedged, it reopens with exponential backoff.
- No card at startup: the same waiting screen, so you can launch the app
  before plugging anything in.

## Config

Settings live in `$XDG_CONFIG_HOME/capviewer/capviewer.conf` (usually
`~/.config/capviewer/capviewer.conf`) and are saved only on explicit save
(`S` or `SAVE & CLOSE`). Use `--no-config` to disable loading/saving.

The remembered capture card is stored there as `preferred_card`.
**FORGET CARD** in the settings overlay clears it and brings the picker back
without restarting.

## Notes

- Presentation handles **YUYV/UYVY**; MJPG decode is not implemented on the
  hot path. Autodetect skips formats it cannot present; `--list` marks those
  `[not presentable]`. Headless `--frames N` still exercises any advertised
  format.
- Wayland tearing-control is requested opportunistically; actual tearing
  depends on compositor support.
- The project is Linux-focused and uses raw V4L2/ALSA/Wayland APIs.
