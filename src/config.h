#pragma once

#include <string>

#include "settings.h"

namespace phosphor {

// $XDG_CONFIG_HOME/phosphor/phosphor.conf, falling back to
// ~/.config/phosphor/phosphor.conf. Empty string if no home can be found.
std::string config_path();

// Pre-rename config location ($XDG_CONFIG_HOME/capviewer/capviewer.conf).
// Kept so settings saved before the rename still load.
std::string legacy_config_path();

// Path to read settings from: config_path() when it exists, else the legacy
// path when that exists, else config_path().
std::string config_path_for_load();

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

}  // namespace phosphor
