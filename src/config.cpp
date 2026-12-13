#include "config.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace phosphor {
namespace {

std::string trim(const std::string& s) {
    const std::size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) {
        return {};
    }
    const std::size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

bool parse_float(const std::string& s, float& out) {
    if (s.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &end);
    if (errno != 0 || end == nullptr || *end != '\0' || !std::isfinite(v)) {
        return false;
    }
    out = static_cast<float>(v);
    return true;
}

bool parse_int(const std::string& s, int& out) {
    if (s.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0' || v < -1000000 || v > 1000000) {
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool parse_bool(const std::string& s, bool& out) {
    if (s == "1" || s == "true" || s == "on" || s == "yes") {
        out = true;
        return true;
    }
    if (s == "0" || s == "false" || s == "off" || s == "no") {
        out = false;
        return true;
    }
    return false;
}

}  // namespace

namespace {

std::string config_base() {
    // XDG_CONFIG_HOME and HOME are required to be absolute; a relative value
    // would make the config path depend on the current working directory.
    const char* const xdg = std::getenv("XDG_CONFIG_HOME");
    const char* const home = std::getenv("HOME");
    const bool xdg_ok = xdg != nullptr && xdg[0] == '/' && xdg[1] != '\0';
    const bool home_ok = home != nullptr && home[0] == '/' && home[1] != '\0';
    if (xdg_ok) {
        return xdg;
    }
    if (home_ok) {
        return std::string(home) + "/.config";
    }
    return {};
}

}  // namespace

std::string config_path() {
    const std::string base = config_base();
    return base.empty() ? std::string() : base + "/phosphor/phosphor.conf";
}

std::string legacy_config_path() {
    const std::string base = config_base();
    return base.empty() ? std::string() : base + "/capviewer/capviewer.conf";
}

std::string config_path_for_load() {
    const std::string path = config_path();
    if (path.empty() || std::filesystem::exists(path)) {
        return path;
    }
    const std::string legacy = legacy_config_path();
    if (!legacy.empty() && std::filesystem::exists(legacy)) {
        return legacy;
    }
    return path;
}

bool parse_settings(const std::string& text, Settings& settings, std::string& err) {
    Settings parsed = settings;
    std::istringstream in(text);
    std::string line;
    int line_no = 0;
    while (std::getline(in, line)) {
        ++line_no;
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        const std::size_t eq = t.find('=');
        if (eq == std::string::npos) {
            err = "line " + std::to_string(line_no) + ": missing '='";
            return false;
        }
        const std::string key = trim(t.substr(0, eq));
        const std::string value = trim(t.substr(eq + 1));
        if (key.empty()) {
            err = "line " + std::to_string(line_no) + ": empty key";
            return false;
        }

        float f = 0.0f;
        int i = 0;
        bool b = false;
        if (key == "saturation" && parse_float(value, f)) {
            parsed.saturation = f;
        } else if (key == "brightness" && parse_float(value, f)) {
            parsed.brightness = f;
        } else if (key == "contrast" && parse_float(value, f)) {
            parsed.contrast = f;
        } else if (key == "gamma" && parse_float(value, f)) {
            parsed.gamma = f;
        } else if (key == "theme" && parse_int(value, i)) {
            parsed.theme = i;
        } else if (key == "audio_enabled" && parse_bool(value, b)) {
            parsed.audio_enabled = b;
        } else if (key == "audio_offset_ms" && parse_int(value, i)) {
            parsed.audio_offset_ms = i;
        } else if (key == "audio_capture") {
            parsed.audio_capture = value;
        } else if (key == "audio_playback") {
            parsed.audio_playback = value;
        } else if (key == "preferred_card") {
            parsed.preferred_card = value;
        }
        // Unknown or malformed keys are ignored: forward compatibility.
    }

    clamp_settings(parsed);
    settings = parsed;
    err.clear();
    return true;
}

std::string serialize_settings(const Settings& s) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(4);
    out << "# phosphor settings\n";
    out << "saturation = " << s.saturation << '\n';
    out << "brightness = " << s.brightness << '\n';
    out << "contrast = " << s.contrast << '\n';
    out << "gamma = " << s.gamma << '\n';
    out << "theme = " << s.theme << '\n';
    out << "audio_enabled = " << (s.audio_enabled ? 1 : 0) << '\n';
    out << "audio_offset_ms = " << s.audio_offset_ms << '\n';
    out << "audio_capture = " << s.audio_capture << '\n';
    out << "audio_playback = " << s.audio_playback << '\n';
    out << "preferred_card = " << s.preferred_card << '\n';
    return out.str();
}

bool load_settings(const std::string& path, Settings& settings, std::string& err) {
    err.clear();
    if (path.empty()) {
        return false;
    }
    std::filesystem::path p(path);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec) || ec) {
        return false;  // absent is not an error
    }

    std::ifstream in(path);
    if (!in) {
        err = "cannot open " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    if (!parse_settings(ss.str(), settings, err)) {
        err = path + ": " + err;
        return false;
    }
    return true;
}

bool save_settings(const std::string& path, const Settings& settings, std::string& err) {
    err.clear();
    if (path.empty()) {
        err = "no config path";
        return false;
    }

    Settings clamped = settings;
    clamp_settings(clamped);

    std::error_code ec;
    const std::filesystem::path target(path);
    if (target.has_parent_path()) {
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            err = "cannot create " + target.parent_path().string() + ": " + ec.message();
            return false;
        }
    }

    const std::filesystem::path tmp = target.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) {
            err = "cannot write " + tmp.string();
            return false;
        }
        out << serialize_settings(clamped);
        out.flush();
        if (!out) {
            err = "write failed: " + tmp.string();
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }

    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        err = "rename failed: " + ec.message();
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace phosphor
