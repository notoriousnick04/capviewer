# Retry countdown: start the player whenever the card is available

## Intent

The player lifecycle should follow the capture card, not the app process. Today a
mid-session disconnect is handled by a silent 1 s probe loop, and launching with
no card exits immediately, so the user has to restart the app. The user wants a
visible 3 s retry countdown and an automatic retry.

## Goals

- Launch with no card: open the window, show the waiting overlay with a
  countdown, and start the player when a card appears.
- Disconnect mid-session: same countdown-then-retry loop; never exit.
- Keep headless `--frames` behavior unchanged (still exits on no device).
- No new dependencies.

## Non-goals

- Changing card identity matching (`card` + `driver` stays).
- MJPG decoding or other USB2 bandwidth work.

## Approaches

- **A. Countdown only**: keep the silent 1 s probe, add a countdown to the
  overlay. Launch without a card still exits.
- **B. Full retry lifecycle** (chosen): the viewer can start with no card and
  shares one retry path for launch and hotplug.

## Design

1. `run_viewer` accepts an optional selection. When absent, no capture is opened
   initially; the viewer starts in the waiting state.
2. `main.cpp`: in windowed playback (`--frames` not set), a missing device or a
   missing matching format enters the viewer in waiting mode instead of
   returning 1. `--list` and headless keep exiting.
3. Retry loop: `kRetryDelay = 3.0`. Entering waiting sets
   `retry_at = now + kRetryDelay`. The overlay shows `RETRYING IN N…`. When the
   countdown expires, probe; if a matching card is present, run the existing
   selection/reopen path; on success go to Playing, otherwise restart the
   countdown.
4. The countdown always runs its full 3 s, even if the card re-enumerates
   earlier (simple and matches the request).
5. Identity: when launched with no card there is no previous identity, so any
   card that passes the CLI filter is accepted for the first connection. Once
   connected, the existing `card` + `driver` identity is used again.
6. Mode-dependent state (uniforms, texture size, expected frame size, USB speed)
   is set only by a successful open, never from a stale initial value.
7. Audio still starts only after video is playing.

## Left to the builder

- Exact overlay wording and layout of the countdown line.
- Whether to reconnect immediately when the card reappears before the countdown
  ends (default: no).
- Extracting the countdown/identity helpers so they can be unit-tested.
