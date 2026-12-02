# Implementation Plan: capviewer V1 + V2

## Approach

Thin vertical slices. Each phase ends with something runnable and, where it
touches the hot path, something *measured*. No phase starts before the previous
checkpoint passes.

## Components & dependency direction

```
settings ──→ config (XDG parse/serialize)
   │              │
   ▼              ▼
 cli ──→ device (probe + scoring) ──→ capture (V4L2 mmap)
                                          │
                                   decode (MJPG worker, only if needed)
                                          │
                       shader (YUV→RGB, grading from UiState settings)
                                          │
                  present (GLFW + EGL + tearing) ──→ ui (HUD + settings overlay)
                                          │
                              latency (stats)      audio (ALSA, off-thread)
```

Dependencies point one way:

- `cli`, `device`/scoring are pure and testable headless.
- `capture` produces frames carrying V4L2 timestamps.
- `present` consumes frames; it never reads the device.
- `ui` and `latency` are read-only observers of the frame path.

## Order & checkpoints

| # | Phase | Done when |
|---|---|---|
| 1 | Skeleton: CMake, CLI, ctest | `cmake --build` clean, `ctest` green |
| 2 | Device probe + scoring | `--list` correct on webcam, scoring unit tests pass |
| 3 | Capture engine (mmap, poll, drop-stale) | Headless: frames flow, timestamps monotonic, no leaks — **Checkpoint A** |
| 4 | Present + tearing binding | Fullscreen video visible; present p95 ≤ 1 frame — **Checkpoint B** |
| 5 | Shader: YUV→RGB, aspect fit, neutral grading uniforms | Color reference tests pass; correct colors on screen |
| 6 | MJPG decode worker | Webcam 720p30 stable; decode cost in stats |
| 7 | ImGui HUD (FPS, p50/p95) | HUD over video; A/B latency delta < 1ms p95 — **Checkpoint C** |
| 8 | Measurement + flash test docs | Numbers recorded in `docs/measurement.md` |
| 9 | Retro settings overlay (V2) | F2 opens; arrows tune grading live; theme switch; F1/Esc semantics; UI redraws while source stalls |
| 10 | Audio bridge (V2) | Card UAC → default sink; no video stall; toggle on/off; offset 0–250 ms |
| 11 | Config persistence (V2) | Load on start; explicit save only; `--no-config`; atomic write; clamp |
| 12 | V2 tests/docs | `test_config`, `test_ui_state`, `test_audio_ring` green; SPEC + docs updated |

## Risks & mitigations

| Risk | Mitigation |
|---|---|
| Hyprland denies tearing (`allow_tearing=false`) | User enables it; app logs actual grant; measure either way |
| GLFW present path adds a compositor frame | Manual tearing bind on `wl_surface`; contingency = minimal native Wayland backend |
| UVC devices don't export DMA-BUF | CPU upload is the default path, not a fallback surprise |
| Only a 720p30 MJPG webcam is attached | Decode worker handles it; 60fps proof waits for the real card |
| 60Hz panel is the hard ceiling | Success criteria include scan-out; don't chase sub-frame numbers |
| `FetchContent` needs network on first configure | Vendor into `third_party/` manually if offline is required |
| No passwordless sudo | All third-party code vendored; system libs already present |
| Audio thread starves the present loop | Lock-free SPSC ring + atomics only; prefill/drift resync; A/B p95 with audio on/off |
| Card re-enumerates and changes ALSA index | Resolve capture audio by card long-name (`USB3 Video`), not index |
| Config save corrupts on crash | Temp file + flush + rename; parse drops unknown/malformed keys |
| Overlay redraw stops when source stalls | Force ~60 Hz UI redraw while overlay/HUD is open, reusing the last texture |

## Parallelizable

- Scoring unit tests can be written alongside the present skeleton.
- Decode worker can be built against synthetic JPEG frames while present is in progress.
- `docs/measurement.md` can be drafted before step 4 finishes.

## Dependency decision

Machine is CachyOS, `pacman` present, **no passwordless sudo**. Therefore GLFW
and Dear ImGui are pulled by CMake `FetchContent` (no root). Already present
system-side: EGL/GLES, wayland-client/wayland-egl, `wayland-scanner`,
libjpeg-turbo, libdrm.
