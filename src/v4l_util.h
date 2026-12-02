#pragma once

#include <cerrno>
#include <cstdint>
#include <string>
#include <sys/ioctl.h>

namespace capviewer {

// ioctl that retries on EINTR, like every V4L2 sample ever written.
inline int v4l2_ioctl(int fd, unsigned long request, void* arg) {
    int r;
    do {
        r = ioctl(fd, request, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

inline std::string fourcc_to_string(std::uint32_t pixel_format) {
    char s[5] = {static_cast<char>(pixel_format & 0xff),
                 static_cast<char>((pixel_format >> 8) & 0xff),
                 static_cast<char>((pixel_format >> 16) & 0xff),
                 static_cast<char>((pixel_format >> 24) & 0xff), '\0'};
    return std::string(s);
}

inline std::uint32_t fourcc_from_string(const std::string& s) {
    if (s.size() != 4) {
        return 0;
    }
    return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(s[3])) << 24);
}

}  // namespace capviewer
