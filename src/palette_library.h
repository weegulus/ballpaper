#pragma once
#include "theme.h"
namespace ballpaper {
void saveWallpaperPalette(const fs::path& wallpaper,const Json& palette);
std::optional<Json> loadWallpaperPalette(const fs::path& wallpaper);
bool namedPaletteExists(const std::string& name);
void saveNamedPalette(const std::string& name,const Json& palette);
Json listNamedPalettes();
Json loadNamedPalette(const std::string& name);
void removeNamedPalette(const std::string& name);
}
