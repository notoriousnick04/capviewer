#include "capture.h"

#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include "v4l_util.h"

namespace capviewer {
namespace {

std::string errno_string(const char* what) {
    return std::string(what) + ": " + std::strerror(errno);
}

}  // namespace

Capture::~Capture() { stop(); }

bool Capture::open(const CaptureConfig& cfg, std::string& err) {
    if (fd_ >= 0) {
        err = "device already open";
        return false;
    }
    cfg_ = cfg;

    fd_ = ::open(cfg.device.c_str(), O_RDWR | O_NONBLOCK);
    if (fd_ < 0) {
        err = errno_string(("open " + cfg.device).c_str());
        return false;
    }

    v4l2_format fmt{};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;

    if (!cfg.fourcc.empty()) {
        fmt.fmt.pix.width = cfg.width;
        fmt.fmt.pix.height = cfg.height;
        fmt.fmt.pix.pixelformat = fourcc_from_string(cfg.fourcc);
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
        if (v4l2_ioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
            err = errno_string("VIDIOC_S_FMT");
            stop();
            return false;
        }
    } else if (v4l2_ioctl(fd_, VIDIOC_G_FMT, &fmt) < 0) {
        err = errno_string("VIDIOC_G_FMT");
        stop();
        return false;
    }

    // The driver may adjust what we asked for; trust the result.
    cfg_.width = fmt.fmt.pix.width;
    cfg_.height = fmt.fmt.pix.height;
    cfg_.fourcc = fourcc_to_string(fmt.fmt.pix.pixelformat);

    if (cfg.fps > 0.0) {
        v4l2_streamparm parm{};
        parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        parm.parm.capture.timeperframe.numerator = 1;
        parm.parm.capture.timeperframe.denominator =
            static_cast<std::uint32_t>(std::lround(cfg.fps));
        // Non-fatal: fixed-rate devices reject this.
        v4l2_ioctl(fd_, VIDIOC_S_PARM, &parm);
    }

    if (!setup_buffers(err)) {
        stop();
        return false;
    }
    return true;
}

bool Capture::setup_buffers(std::string& err) {
    v4l2_requestbuffers req{};
    req.count = 3;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;

    if (v4l2_ioctl(fd_, VIDIOC_REQBUFS, &req) < 0) {
        err = errno_string("VIDIOC_REQBUFS");
        return false;
    }
    if (req.count < 2) {
        err = "device provided fewer than 2 mmap buffers";
        return false;
    }

    buffers_.resize(req.count);
    for (std::uint32_t i = 0; i < req.count; ++i) {
        v4l2_buffer buf{};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (v4l2_ioctl(fd_, VIDIOC_QUERYBUF, &buf) < 0) {
            err = errno_string("VIDIOC_QUERYBUF");
            return false;
        }

        void* start = mmap(nullptr, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd_,
                           buf.m.offset);
        if (start == MAP_FAILED) {
            err = errno_string("mmap");
            return false;
        }
        buffers_[i].start = start;
        buffers_[i].length = buf.length;

        if (v4l2_ioctl(fd_, VIDIOC_QBUF, &buf) < 0) {
            err = errno_string("VIDIOC_QBUF");
            return false;
        }
    }
    return true;
}

bool Capture::start(std::string& err) {
    if (fd_ < 0) {
        err = "device not open";
        return false;
    }
    v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (v4l2_ioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
        err = errno_string("VIDIOC_STREAMON");
        return false;
    }
    streaming_ = true;
    return true;
}

bool Capture::next_frame(int timeout_ms, Frame& out, std::string& err) {
    if (!streaming_) {
        err = "not streaming";
        return false;
    }

    pollfd pfd{};
    pfd.fd = fd_;
    pfd.events = POLLIN;

    int ready;
    do {
        ready = poll(&pfd, 1, timeout_ms);
    } while (ready == -1 && errno == EINTR);

    if (ready < 0) {
        err = errno_string("poll");
        return false;
    }
    if (ready == 0) {
        return false;  // timeout, not an error
    }
    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
        err = "device reported a poll error";
        return false;
    }

    // Drain everything that is queued and keep only the newest. Queued frames
    // are stale frames: displaying them adds latency for no benefit.
    Frame newest;
    bool have = false;
    for (;;) {
        v4l2_buffer buf{};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        if (v4l2_ioctl(fd_, VIDIOC_DQBUF, &buf) < 0) {
            if (errno == EAGAIN) {
                break;
            }
            err = errno_string("VIDIOC_DQBUF");
            return false;
        }
        if (buf.index >= buffers_.size()) {
            err = "driver returned an out-of-range buffer index";
            return false;
        }

        Frame frame;
        frame.index = buf.index;
        frame.data = static_cast<const std::uint8_t*>(buffers_[buf.index].start);
        frame.bytes = buf.bytesused != 0 ? buf.bytesused : buffers_[buf.index].length;
        frame.timestamp = static_cast<double>(buf.timestamp.tv_sec) +
                          static_cast<double>(buf.timestamp.tv_usec) / 1e6;
        frame.sequence = buf.sequence;

        if (have) {
            std::string ignored;
            release(newest, ignored);  // give the older buffer straight back
        }
        newest = frame;
        have = true;
    }

    if (!have) {
        return false;  // spurious wakeup
    }

    if (have_sequence_ && newest.sequence > last_sequence_ + 1) {
        dropped_ += newest.sequence - last_sequence_ - 1;
    }
    last_sequence_ = newest.sequence;
    have_sequence_ = true;

    out = newest;
    return true;
}

bool Capture::release(const Frame& frame, std::string& err) {
    if (fd_ < 0) {
        err = "device not open";
        return false;
    }
    v4l2_buffer buf{};
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.index = static_cast<std::uint32_t>(frame.index);
    if (v4l2_ioctl(fd_, VIDIOC_QBUF, &buf) < 0) {
        err = errno_string("VIDIOC_QBUF");
        return false;
    }
    return true;
}

void Capture::stop() {
    if (fd_ >= 0 && streaming_) {
        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        v4l2_ioctl(fd_, VIDIOC_STREAMOFF, &type);
        streaming_ = false;
    }
    for (Buffer& b : buffers_) {
        if (b.start != nullptr && b.start != MAP_FAILED) {
            munmap(b.start, b.length);
        }
    }
    buffers_.clear();
    if (fd_ >= 0) {
        v4l2_requestbuffers req{};
        req.count = 0;
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        req.memory = V4L2_MEMORY_MMAP;
        v4l2_ioctl(fd_, VIDIOC_REQBUFS, &req);
        ::close(fd_);
        fd_ = -1;
    }
    have_sequence_ = false;
    last_sequence_ = 0;
}

}  // namespace capviewer
