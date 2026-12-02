#pragma once

#include <string>

#include "settings.h"

namespace capviewer {

// $XDG_CONFIG_HOME/capviewer/capviewer.conf, falling back to
// ~/.config/capviewer/capviewer.conf. Empty string if no home can be found.
std::string config_path();

// Parse a `key = value` document over the top of `settings`. Unknown keys and
// malformed values are ignored. Returns false only on structural problems.
bool parse_settings(const std::string& text, Settings& settings, std::string& err);

// Serialize settings as a stable, human-editable `key = value` document.
std::string serialize_settings(const Settings& settings);

// Load from disk. Returns true if a file was read. `err` is empty when the file
// simply does not exist.
bool load_settings(const std::string& path, Settings& settings, std::string& err);

// Atomically write (temp file + rename). Creates the parent directory.
bool save_settings(const std::string& path, const Settings& settings, std::string& err);

}  // namespace capviewer
