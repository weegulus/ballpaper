#include "desktop_launcher.h"
#include <filesystem>
#include <glib.h>
#include <stdexcept>

namespace ballpaper {
void setDesktopLauncherIcon(const std::string& icon) {
  namespace fs = std::filesystem;
  const auto relative = fs::path("applications") / "ballpaper.desktop";
  const auto userEntry = fs::path(g_get_user_data_dir()) / relative;
  auto source = userEntry;
  if (!fs::exists(source)) {
    for (auto dirs = g_get_system_data_dirs(); *dirs; ++dirs) {
      source = fs::path(*dirs) / relative;
      if (fs::exists(source)) break;
    }
    if (!fs::exists(source)) return;
  }

  g_autoptr(GKeyFile) entry = g_key_file_new();
  g_autoptr(GError) error = nullptr;
  const auto flags = static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS);
  if (!g_key_file_load_from_file(entry, source.c_str(), flags, &error))
    throw std::runtime_error(error->message);
  if (!g_key_file_has_group(entry, G_KEY_FILE_DESKTOP_GROUP))
    throw std::runtime_error("Missing Desktop Entry in " + source.string());

  g_autofree char* current = g_key_file_get_string(entry, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_ICON, nullptr);
  if (current && icon == current) return;
  g_key_file_set_string(entry, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_ICON, icon.c_str());

  fs::create_directories(userEntry.parent_path());
  gsize length = 0;
  g_autofree char* contents = g_key_file_to_data(entry, &length, nullptr);
  if (!g_file_set_contents_full(userEntry.c_str(), contents, length, G_FILE_SET_CONTENTS_CONSISTENT, 0644, &error))
    throw std::runtime_error(error->message);
}
}
