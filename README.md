# capviewer

Low-latency Linux capture-card viewer written in C++20.

`capviewer` captures from a V4L2 device and presents frames with a minimal EGL/OpenGL ES path aimed at keeping added latency close to one frame. It is intended for playing a console through a capture card on a PC where input feel matters.

## Features

- **V4L2 capture** with `mmap` streaming and automatic device/format selection.
- **Low-latency presentation** via EGL + OpenGL ES 3, GLFW 3.4, Wayland tearing-control request when available.
- **YUYV/UYVY fast path**: packed YUYV/UYVY uploaded as texture data and converted in the fragment shader (BT.709).
- **Retro settings overlay** (Dear ImGui, embedded Press Start 2P font): picture grading, theme, audio toggle, A/V offset, reset/save.
- **Optional ALSA audio bridge**: capture-card audio to playback device, with tunable A/V offset and lock-free SPSC ring.
- **Optional config persistence**: explicit save only; loads on startup unless `--no-config`.
- **Automatic reconnect**: if the card disappears, the viewer shows a NO SIGNAL overlay and resumes when the same card returns — even if it re-enumerates to a different `/dev/videoN` or USB port.

## Requirements

Linux/Wayland development environment with:

- CMake 3.20+
- C++20 compiler (`g++`/`clang++`)
- `pkg-config`
- EGL / GLESv2 development libraries
- Wayland client + wayland-protocols + `wayland-scanner`
- ALSA development libraries (`libasound`)

GUI dependencies (GLFW, Dear ImGui) are vendored via CMake `FetchContent`; no root installs are required for them.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Install

```sh
./scripts/setup.sh install             # per-user, no sudo
./scripts/setup.sh install --rebuild   # force a fresh build first
sudo ./scripts/setup.sh install --system   # /usr/local + /usr/share
./scripts/setup.sh uninstall           # keeps your config
./scripts/setup.sh uninstall --purge-config
```

The default install is per-user: the binary goes to `~/.local/bin/capviewer`,
the app icon to `~/.local/share/icons/hicolor/`, and a launcher to
`~/.local/share/applications/capviewer.desktop`, so `capviewer` works from a
terminal and shows up in your app menu. The script never installs system
packages; if a build dependency is missing it lists it and exits.

## Test

```sh
ctest --test-dir build --output-on-failure
```

## Run

```sh
./build/capviewer
```

Useful options:

```sh
./build/capviewer --version
./build/capviewer --list
./build/capviewer --device /dev/video2
./build/capviewer --stats
./build/capviewer --windowed --seconds 5 --stats
./build/capviewer --no-audio
./build/capviewer --no-config
./build/capviewer --audio-offset 80 --audio-capture hw:0,0 --audio-playback default
```

CLI highlights (see `./build/capviewer --help` for full list):

- `--version` - print the version and exit
- `--device PATH` - use a specific V4L2 device
- `--format FOURCC` - force format (e.g. `YUYV`)
- `--size WxH` - force size
- `--fps N` - force framerate
- `--full-range` - treat YUV as full range
- `--windowed` - start windowed instead of fullscreen
- `--stats` - print periodic latency/FPS stats
- `--seconds N` - auto-exit after N seconds
- `--frames N` - headless capture smoke test

## Controls

- `F1` - toggle HUD
- `F2` - open/close settings overlay
- `Esc` - close settings overlay, or quit when overlay is closed
- `R` - reset picture settings (keeps device routing)
- `S` - save config
- `Enter` - activate selected menu action

Mouse cursor auto-hides after inactivity and reappears on movement.

## Config

When enabled, settings are loaded from:

- `$XDG_CONFIG_HOME/capviewer/capviewer.conf`, or
- `~/.config/capviewer/capviewer.conf`

Config is saved only explicitly (`S` or `SAVE & CLOSE` in settings). Use `--no-config` to disable loading/saving.

## Notes

- Presentation currently handles **YUYV/UYVY**. MJPG decode is not implemented on the hot path. Autodetect skips formats it cannot present, so a webcam that advertises only MJPG at its fastest mode falls back to its best YUYV mode; `--list` marks such modes `[not presentable]`. Headless `--frames N` still exercises any advertised format.
- Wayland tearing-control is requested opportunistically; actual tearing depends on compositor support/configuration.
- The project is Linux-focused and uses raw V4L2/ALSA/Wayland APIs.
