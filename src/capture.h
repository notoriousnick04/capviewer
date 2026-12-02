#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace capviewer {

struct CaptureConfig {
    std::string device;
    std::string fourcc;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double fps = 0.0;
};

// A dequeued frame. `data` points into a kernel mmap buffer that stays valid
// until release() is called on the same frame.
struct Frame {
    std::size_t index = 0;
    const std::uint8_t* data = nullptr;
    std::size_t bytes = 0;
    double timestamp = 0.0;  // CLOCK_MONOTONIC seconds from V4L2
    std::uint32_t sequence = 0;
};

class Capture {
public:
    Capture() = default;
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    bool open(const CaptureConfig& cfg, std::string& err);
    bool start(std::string& err);

    // Polls for a frame. Returns false on timeout (err empty) or failure
    // (err set). On true, the caller must eventually call release().
    bool next_frame(int timeout_ms, Frame& out, std::string& err);

    bool release(const Frame& frame, std::string& err);
    void stop();

    const CaptureConfig& config() const { return cfg_; }
    std::uint64_t dropped() const { return dropped_; }

private:
    struct Buffer {
        void* start = nullptr;
        std::size_t length = 0;
    };

    bool setup_buffers(std::string& err);

    int fd_ = -1;
    bool streaming_ = false;
    CaptureConfig cfg_;
    std::vector<Buffer> buffers_;
    std::uint64_t dropped_ = 0;
    std::uint32_t last_sequence_ = 0;
    bool have_sequence_ = false;
};

}  // namespace capviewer
