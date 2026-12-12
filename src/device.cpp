#include "device.h"

#include <fcntl.h>
#include <glob.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "v4l_util.h"

namespace capviewer {
namespace {

// USB link speed in Mbit/s from sysfs. 480 means USB2, which cannot carry
// 1080p60 uncompressed video no matter what the device advertises.
std::string usb_speed_for(const std::string& video_node) {
    std::error_code ec;
    const std::filesystem::path node =
        std::filesystem::path("/sys/class/video4linux") /
        std::filesystem::path(video_node).filename();
    const std::filesystem::path iface = std::filesystem::canonical(node / "device", ec);
    if (ec) {
        return {};
    }
    std::ifstream in(iface.parent_path() / "speed");
    std::string speed;
    std::getline(in, speed);
    return speed;
}

double interval_to_fps(const v4l2_fract& interval) {
    if (interval.numerator == 0) {
        return 0.0;
    }
    return static_cast<double>(interval.denominator) / interval.numerator;
}

void add_candidate(DeviceInfo& info, const std::string& fourcc, std::uint32_t w,
                   std::uint32_t h, double fps) {
    // Keep the table bounded on devices that advertise a huge matrix.
    if (info.formats.size() >= 512) {
        return;
    }
    info.formats.push_back(FormatCandidate{fourcc, w, h, fps});
}

std::optional<DeviceInfo> probe_one(const std::string& path) {
    const int fd = open(path.c_str(), O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        return std::nullopt;
    }

    v4l2_capability cap{};
    if (v4l2_ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
        close(fd);
        return std::nullopt;
    }

    const std::uint32_t caps = cap.device_caps != 0 ? cap.device_caps : cap.capabilities;
    if ((caps & V4L2_CAP_VIDEO_CAPTURE) == 0 || (caps & V4L2_CAP_STREAMING) == 0) {
        close(fd);
        return std::nullopt;
    }

    DeviceInfo info;
    info.path = path;
    info.card = fixed_string(reinterpret_cast<const char*>(cap.card), sizeof(cap.card));
    info.driver = fixed_string(reinterpret_cast<const char*>(cap.driver), sizeof(cap.driver));
    info.usb_speed = usb_speed_for(path);

    for (std::uint32_t fi = 0;; ++fi) {
        v4l2_fmtdesc fmt{};
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.index = fi;
        if (v4l2_ioctl(fd, VIDIOC_ENUM_FMT, &fmt) < 0) {
            break;
        }
        const std::string fourcc = fourcc_to_string(fmt.pixelformat);

        for (std::uint32_t si = 0;; ++si) {
            v4l2_frmsizeenum fs{};
            fs.pixel_format = fmt.pixelformat;
            fs.index = si;
            if (v4l2_ioctl(fd, VIDIOC_ENUM_FRAMESIZES, &fs) < 0) {
                break;
            }

            const bool discrete_size = fs.type == V4L2_FRMSIZE_TYPE_DISCRETE;
            const std::uint32_t w = discrete_size ? fs.discrete.width : fs.stepwise.max_width;
            const std::uint32_t h = discrete_size ? fs.discrete.height : fs.stepwise.max_height;

            bool got_fps = false;
            for (std::uint32_t ji = 0;; ++ji) {
                v4l2_frmivalenum iv{};
                iv.pixel_format = fmt.pixelformat;
                iv.width = w;
                iv.height = h;
                iv.index = ji;
                if (v4l2_ioctl(fd, VIDIOC_ENUM_FRAMEINTERVALS, &iv) < 0) {
                    break;
                }

                double fps = 0.0;
                if (iv.type == V4L2_FRMIVAL_TYPE_DISCRETE) {
                    fps = interval_to_fps(iv.discrete);
                } else {
                    fps = interval_to_fps(iv.stepwise.min);
                }
                add_candidate(info, fourcc, w, h, fps);
                got_fps = true;
            }
            if (!got_fps) {
                add_candidate(info, fourcc, w, h, 0.0);
            }

            // Non-discrete sizes only get one representative entry.
            if (!discrete_size) {
                break;
            }
        }
    }

    close(fd);
    return info;
}

bool matches(const FormatCandidate& c, const FormatFilter& f) {
    if (!f.fourcc.empty() && c.fourcc != f.fourcc) {
        return false;
    }
    if (f.width > 0 && c.width != static_cast<std::uint32_t>(f.width)) {
        return false;
    }
    if (f.height > 0 && c.height != static_cast<std::uint32_t>(f.height)) {
        return false;
    }
    if (f.fps > 0.0 && std::fabs(c.fps - f.fps) > 0.5) {
        return false;
    }
    return true;
}

}  // namespace

void keep_presentable_formats(std::vector<DeviceInfo>& devices) {
    for (DeviceInfo& d : devices) {
        std::erase_if(d.formats, [](const FormatCandidate& c) {
            return c.fourcc != "YUYV" && c.fourcc != "UYVY";
        });
    }
}

int usb_speed_mbps(const std::string& speed) {
    if (speed.empty()) {
        return 0;
    }
    char* end = nullptr;
    errno = 0;
    const long value = std::strtol(speed.c_str(), &end, 10);
    if (errno != 0 || end == speed.c_str() || value <= 0 || value > 1000000) {
        return 0;
    }
    return static_cast<int>(value);
}

bool matches_card_name(const std::string& card, const std::string& filter) {
    if (filter.empty()) {
        return true;
    }
    auto lower = [](char c) {
        const unsigned char u = static_cast<unsigned char>(c);
        return static_cast<char>(u >= 'A' && u <= 'Z' ? u - 'A' + 'a' : u);
    };
    std::string hay = card;
    std::string needle = filter;
    for (char& c : hay) {
        c = lower(c);
    }
    for (char& c : needle) {
        c = lower(c);
    }
    return hay.find(needle) != std::string::npos;
}

double estimated_mbps(const FormatCandidate& format) {
    if (format.width == 0 || format.height == 0 || format.fps <= 0.0) {
        return 0.0;
    }
    // YUYV/UYVY and most RGB formats are >= 2 bytes per pixel; assuming 2 is
    // conservative for bandwidth decisions.
    const double bytes_per_frame =
        2.0 * static_cast<double>(format.width) * static_cast<double>(format.height);
    return bytes_per_frame * format.fps * 8.0 / 1e6;
}

bool fits_link(const FormatCandidate& format, const std::string& usb_speed) {
    const int link = usb_speed_mbps(usb_speed);
    if (link <= 0) {
        return true;  // unknown link: never exclude
    }
    const double needed = estimated_mbps(format);
    // Keep 20% headroom for USB/UVC protocol overhead.
    return needed <= 0.8 * static_cast<double>(link);
}

void prefer_link_fitting_formats(DeviceInfo& device) {
    if (device.formats.empty()) {
        return;
    }
    std::vector<FormatCandidate> fitting;
    const FormatCandidate* smallest = &device.formats[0];
    for (const FormatCandidate& f : device.formats) {
        if (fits_link(f, device.usb_speed)) {
            fitting.push_back(f);
        }
        if (estimated_mbps(f) < estimated_mbps(*smallest)) {
            smallest = &f;
        }
    }
    if (!fitting.empty()) {
        device.formats = std::move(fitting);
    } else {
        device.formats = {*smallest};
    }
}

ProbeResult probe_devices() {
    ProbeResult result;

    glob_t g{};
    if (glob("/dev/video*", 0, nullptr, &g) != 0) {
        return result;
    }

    for (std::size_t i = 0; i < g.gl_pathc; ++i) {
        const std::string path = g.gl_pathv[i];
        auto info = probe_one(path);
        if (info) {
            result.devices.push_back(std::move(*info));
        } else {
            result.warnings.push_back(path + ": not a capture+streaming device");
        }
    }
    globfree(&g);

    std::sort(result.devices.begin(), result.devices.end(),
              [](const DeviceInfo& a, const DeviceInfo& b) { return a.path < b.path; });
    return result;
}

Selection select_device(const std::vector<DeviceInfo>& devices,
                        const FormatFilter& filter, int display_width) {
    Selection best;
    int best_score = INT_MIN;

    for (const DeviceInfo& device : devices) {
        std::vector<std::size_t> index_map;
        std::vector<FormatCandidate> candidates;
        for (std::size_t i = 0; i < device.formats.size(); ++i) {
            if (matches(device.formats[i], filter)) {
                index_map.push_back(i);
                candidates.push_back(device.formats[i]);
            }
        }
        if (candidates.empty()) {
            continue;
        }

        const std::size_t local = choose_best(candidates, display_width);
        if (local == kNoIndex) {
            continue;
        }
        const int score = score_format(candidates[local], display_width).score;
        if (score > best_score) {
            best_score = score;
            best.device = &device;
            best.format_index = index_map[local];
            best.score = score;
        }
    }

    return best;
}

}  // namespace capviewer
