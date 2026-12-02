#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "settings.h"
#include "spsc_ring.h"

namespace capviewer {

// Low-latency audio bridge: capture the capture-card's UAC stream and play it
// on the default sink. Capture and playback each run on their own thread; the
// video present loop never blocks on audio.
class Audio {
public:
    Audio() = default;
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // Start capture+playback. Safe to call when already running (no-op).
    bool start(const Settings& settings, std::string& err);
    void stop();

    bool running() const { return running_.load(std::memory_order_acquire); }
    void set_offset_ms(int ms) { offset_ms_.store(ms, std::memory_order_relaxed); }

    unsigned long long underruns() const { return underruns_.load(std::memory_order_relaxed); }
    unsigned long long overruns() const { return overruns_.load(std::memory_order_relaxed); }
    const std::string& capture_device() const { return capture_name_; }
    const std::string& playback_device() const { return playback_name_; }
    const std::string& last_error() const { return last_error_; }

private:
    void capture_loop();
    void playback_loop();

    bool open_capture(const Settings& settings, std::string& err);
    bool open_playback(const Settings& settings, std::string& err);
    void close_all();

    // Opaque ALSA handles, kept as void* so this header stays ALSA-free.
    void* capture_pcm_ = nullptr;
    void* playback_pcm_ = nullptr;

    std::thread capture_thread_;
    std::thread playback_thread_;
    std::atomic<bool> running_{false};

    // Interleaved int16 samples flowing capture -> playback.
    SpscRing<std::int16_t> ring_;

    std::atomic<int> offset_ms_{0};
    std::atomic<unsigned long long> underruns_{0};
    std::atomic<unsigned long long> overruns_{0};

    unsigned sample_rate_ = 48000;
    unsigned channels_ = 2;
    unsigned period_frames_ = 256;
    std::string capture_name_;
    std::string playback_name_;
    std::string last_error_;
};

}  // namespace capviewer
