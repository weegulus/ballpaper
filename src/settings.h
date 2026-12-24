#pragma once
#include "model.h"
namespace ballpaper {
// Converts a legacy JSON preference once, retaining it as .json.migrated.
// Existing TOML always wins. Call before existence/mtime checks as well as reads.
fs::path settingsPath(const fs::path& relative);
// TOML on disk; Json is the shared value type used by the app's model and IPC.
Json parseSettings(std::string_view text);
Json readSettings(const fs::path& path);
void writeSettings(const fs::path& path, const Json& settings);
}
