#include "audio.h"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace capviewer {
namespace {

std::string alsa_error(const char* what, int rc) {
    return std::string(what) + ": " + snd_strerror(rc);
}

bool open_pcm(snd_pcm_t** out, const std::string& device, snd_pcm_stream_t stream,
              std::string& err) {
    int rc = snd_pcm_open(out, device.c_str(), stream, 0);
    if (rc >= 0) {
        return true;
    }
    // "hw:" can reject formats the card would happily convert; retry via plug.
    if (device.rfind("hw:", 0) == 0) {
        const std::string plugged = "plug" + device;
        rc = snd_pcm_open(out, plugged.c_str(), stream, 0);
        if (rc >= 0) {
            return true;
        }
    }
    err = alsa_error(("open " + device).c_str(), rc);
    return false;
}

bool configure_pcm(snd_pcm_t* pcm, unsigned requested_rate, unsigned channels,
                   unsigned period_frames, unsigned periods, unsigned& actual_rate,
                   std::string& err) {
    snd_pcm_hw_params_t* hw = nullptr;
    snd_pcm_hw_params_alloca(&hw);

    int rc = snd_pcm_hw_params_any(pcm, hw);
    if (rc < 0) {
        err = alsa_error("hw_params_any", rc);
        return false;
    }
    if ((rc = snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED)) < 0) {
        err = alsa_error("set_access", rc);
        return false;
    }
    if ((rc = snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE)) < 0) {
        err = alsa_error("set_format", rc);
        return false;
    }

    unsigned rate = requested_rate;
    int dir = 0;
    if ((rc = snd_pcm_hw_params_set_rate_near(pcm, hw, &rate, &dir)) < 0) {
        err = alsa_error("set_rate_near", rc);
        return false;
    }
    if ((rc = snd_pcm_hw_params_set_channels(pcm, hw, channels)) < 0) {
        err = alsa_error("set_channels", rc);
        return false;
    }

    snd_pcm_uframes_t period = period_frames;
    snd_pcm_hw_params_set_period_size_near(pcm, hw, &period, &dir);
    snd_pcm_uframes_t buffer = period * periods;
    snd_pcm_hw_params_set_buffer_size_near(pcm, hw, &buffer);

    if ((rc = snd_pcm_hw_params(pcm, hw)) < 0) {
        err = alsa_error("hw_params", rc);
        return false;
    }
    if ((rc = snd_pcm_prepare(pcm)) < 0) {
        err = alsa_error("prepare", rc);
        return false;
    }

    actual_rate = rate;
    return true;
}

// Find the capture card's UAC node by name so a changing card index doesn't
// break audio. Returns an empty string when nothing matches.
std::string find_usb_capture() {
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0) {
        char* longname = nullptr;
        if (snd_card_get_longname(card, &longname) == 0 && longname != nullptr) {
            std::string name(longname);
            std::free(longname);
            for (char& c : name) {
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            }
            if (name.find("usb3 video") != std::string::npos ||
                name.find("ultrasemi") != std::string::npos) {
                return "hw:" + std::to_string(card) + ",0";
            }
        }
    }
    return {};
}

}  // namespace

Audio::~Audio() { stop(); }

bool Audio::open_capture(const Settings& settings, std::string& err) {
    std::string device = settings.audio_capture;
    if (device == "auto") {
        device = find_usb_capture();
        if (device.empty()) {
            err = "no USB capture-card audio found (tried 'auto')";
            return false;
        }
    }

    snd_pcm_t* pcm = nullptr;
    if (!open_pcm(&pcm, device, SND_PCM_STREAM_CAPTURE, err)) {
        return false;
    }
    unsigned rate = sample_rate_;
    if (!configure_pcm(pcm, sample_rate_, channels_, period_frames_, 4, rate, err)) {
        snd_pcm_close(pcm);
        return false;
    }
    capture_pcm_ = pcm;
    capture_name_ = device;
    sample_rate_ = rate;
    return true;
}

bool Audio::open_playback(const Settings& settings, std::string& err) {
    snd_pcm_t* pcm = nullptr;
    if (!open_pcm(&pcm, settings.audio_playback, SND_PCM_STREAM_PLAYBACK, err)) {
        return false;
    }
    unsigned rate = sample_rate_;
    if (!configure_pcm(pcm, sample_rate_, channels_, period_frames_, 4, rate, err)) {
        snd_pcm_close(pcm);
        return false;
    }
    if (rate != sample_rate_) {
        // The playback clock must match capture or pitch/sync drift is immediate
        // and unbounded; reject the device instead of hiding it.
        err = "playback device " + settings.audio_playback + " does not support " +
              std::to_string(sample_rate_) + " Hz (offered " + std::to_string(rate) + ")";
        snd_pcm_close(pcm);
        return false;
    }
    playback_pcm_ = pcm;
    playback_name_ = settings.audio_playback;
    return true;
}

bool Audio::start(const Settings& settings, std::string& err) {
    err.clear();
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }
    stop();

    sample_rate_ = 48000;
    channels_ = 2;
    period_frames_ = 256;

    if (!open_capture(settings, err)) {
        last_error_ = err;
        close_all();
        return false;
    }

    // ~2 seconds of headroom; the target fill stays far below this.
    ring_.reset(static_cast<std::size_t>(sample_rate_) * channels_ * 2);
    underruns_.store(0, std::memory_order_relaxed);
    overruns_.store(0, std::memory_order_relaxed);
    offset_ms_.store(settings.audio_offset_ms, std::memory_order_relaxed);

    if (!open_playback(settings, err)) {
        last_error_ = err;
        close_all();
        return false;
    }

    last_error_.clear();
    running_.store(true, std::memory_order_release);
    capture_thread_ = std::thread(&Audio::capture_loop, this);
    playback_thread_ = std::thread(&Audio::playback_loop, this);
    return true;
}

void Audio::stop() {
    running_.store(false, std::memory_order_release);

    if (capture_pcm_ != nullptr) {
        snd_pcm_drop(static_cast<snd_pcm_t*>(capture_pcm_));
    }
    if (playback_pcm_ != nullptr) {
        snd_pcm_drop(static_cast<snd_pcm_t*>(playback_pcm_));
    }
    if (capture_thread_.joinable()) {
        capture_thread_.join();
    }
    if (playback_thread_.joinable()) {
        playback_thread_.join();
    }
    close_all();
}

void Audio::close_all() {
    if (capture_pcm_ != nullptr) {
        snd_pcm_close(static_cast<snd_pcm_t*>(capture_pcm_));
        capture_pcm_ = nullptr;
    }
    if (playback_pcm_ != nullptr) {
        snd_pcm_close(static_cast<snd_pcm_t*>(playback_pcm_));
        playback_pcm_ = nullptr;
    }
}

void Audio::capture_loop() {
    auto* pcm = static_cast<snd_pcm_t*>(capture_pcm_);
    std::vector<std::int16_t> buffer(period_frames_ * channels_);

    while (running_.load(std::memory_order_acquire)) {
        const snd_pcm_sframes_t got = snd_pcm_readi(pcm, buffer.data(), period_frames_);
        if (got == -EPIPE) {
            snd_pcm_prepare(pcm);
            continue;
        }
        if (got < 0) {
            if (!running_.load(std::memory_order_acquire)) {
                break;
            }
            // A vanished/re-enumerating device returns an error immediately;
            // back off so the capture thread cannot spin at 100% CPU.
            snd_pcm_prepare(pcm);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        const std::size_t samples = static_cast<std::size_t>(got) * channels_;
        if (ring_.push(buffer.data(), samples) != samples) {
            // The consumer fell behind badly (or capture stalled). Dropping the
            // newest chunk keeps latency bounded instead of accumulating.
            overruns_.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void Audio::playback_loop() {
    auto* pcm = static_cast<snd_pcm_t*>(playback_pcm_);
    const std::size_t period_samples = static_cast<std::size_t>(period_frames_) * channels_;
    std::vector<std::int16_t> input(period_samples);
    std::vector<std::int16_t> output(period_samples);

    // Offset implemented as a circular delay line owned by this thread.
    std::vector<std::int16_t> delay;
    std::size_t delay_pos = 0;
    int delay_frames = -1;

    // Prime a couple of periods before the first write so the sink does not
    // start with silence while capture is still filling the ring.
    const std::size_t prime_samples = period_samples * 2;
    bool primed = false;

    while (running_.load(std::memory_order_acquire)) {
        if (!primed) {
            if (ring_.available() < prime_samples) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            primed = true;
        }

        // Capture and playback run on independent clocks. If the ring fills far
        // beyond the prime target, resync to a small buffer instead of letting
        // A/V latency grow without bound.
        const std::size_t resync_above = period_samples * 16;
        if (ring_.available() > resync_above) {
            ring_.discard(ring_.available() - period_samples * 4);
            overruns_.fetch_add(1, std::memory_order_relaxed);
        }

        const int wanted_ms = offset_ms_.load(std::memory_order_relaxed);
        const int wanted_frames =
            static_cast<int>(static_cast<long long>(sample_rate_) * wanted_ms / 1000);
        if (wanted_frames != delay_frames) {
            delay.assign(static_cast<std::size_t>(wanted_frames) * channels_, 0);
            delay_pos = 0;
            delay_frames = wanted_frames;
        }

        const std::size_t got = ring_.pop(input.data(), period_samples);
        if (got < period_samples) {
            std::memset(input.data() + got, 0,
                        (period_samples - got) * sizeof(std::int16_t));
            underruns_.fetch_add(1, std::memory_order_relaxed);
        }

        if (delay.empty()) {
            std::copy(input.begin(), input.end(), output.begin());
        } else {
            for (std::size_t i = 0; i < period_samples; ++i) {
                output[i] = delay[delay_pos];
                delay[delay_pos] = input[i];
                delay_pos = (delay_pos + 1) % delay.size();
            }
        }

        // snd_pcm_writei() may accept fewer frames than requested.
        std::size_t frames_left = period_frames_;
        std::size_t frame_offset = 0;
        while (frames_left > 0) {
            const snd_pcm_sframes_t written = snd_pcm_writei(
                pcm, output.data() + frame_offset * channels_, frames_left);
            if (written == -EPIPE) {
                snd_pcm_prepare(pcm);
                primed = false;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                break;
            }
            if (written < 0) {
                if (running_.load(std::memory_order_acquire)) {
                    snd_pcm_prepare(pcm);
                    primed = false;
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                break;
            }
            if (written == 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                break;
            }
            frame_offset += static_cast<std::size_t>(written);
            frames_left -= static_cast<std::size_t>(written);
        }
    }
}

}  // namespace capviewer
