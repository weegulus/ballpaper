#pragma once
#include "model.h"
#include <functional>
namespace ballpaper {
using ApplyWallpaper = std::function<void(const std::string&, const std::string&, const std::atomic_bool&, const std::string&, bool, int)>;
enum class SelectorExit { Closed, Settings, Appearance, Effects };
SelectorExit runSlices(const fs::path& directory, const std::string& output, ApplyWallpaper apply, const std::string& view = {}, std::string* activeView = nullptr);
}
