#include "palette_library.h"
#include "settings.h"
#include "theme_model.h"
#include <algorithm>
namespace ballpaper {
namespace {
std::string paletteSource(const fs::path& path){return fs::weakly_canonical(fs::absolute(path)).string();}
std::string hash(const std::string& value){std::uint64_t result=14695981039346656037ULL;for(unsigned char c:value){result^=c;result*=1099511628211ULL;}return std::to_string(result);}
fs::path named(const std::string& name) {
  if(name.empty() || name.size()>128 || std::ranges::any_of(name,[](unsigned char c){return c<32;}))throw std::runtime_error("Palette name must be 1–128 characters");
  return settingsPath(fs::path("palettes")/(hash(name)+".toml"));
}
}
void saveWallpaperPalette(const fs::path& wallpaper,const Json& palette) {
  validatePalette(palette);const auto path=paletteSource(wallpaper);
  writeSettings(settingsPath(fs::path("wallpaper-palettes")/(hash(path)+".toml")),{{"version",2},{"wallpaper",path},{"palette",upgradeTheme(palette)}});
}
std::optional<Json> loadWallpaperPalette(const fs::path& wallpaper) {
  const auto source=paletteSource(wallpaper),path=settingsPath(fs::path("wallpaper-palettes")/(hash(source)+".toml")).string();
  if(!fs::exists(path))return {};
  const auto value=readSettings(path);if((value.value("version",0)!=1 && value.value("version",0)!=2) || value.at("wallpaper")!=source)throw std::runtime_error("Invalid wallpaper palette profile");
  auto palette=upgradeTheme(value.at("palette"));palette["wallpaper"]=source;if(value.value("version",0)==1)saveWallpaperPalette(wallpaper,palette);return palette;
}
bool namedPaletteExists(const std::string& name) { return fs::exists(named(name)); }
void saveNamedPalette(const std::string& name,const Json& palette){validatePalette(palette);writeSettings(named(name),{{"version",2},{"name",name},{"palette",upgradeTheme(palette)}});}
Json loadNamedPalette(const std::string& name) {
  const auto value=readSettings(named(name));if((value.value("version",0)!=1 && value.value("version",0)!=2) || value.at("name")!=name)throw std::runtime_error("Palette not found: "+name);
  auto palette=upgradeTheme(value.at("palette"));if(value.value("version",0)==1)saveNamedPalette(name,palette);return palette;
}
Json listNamedPalettes() {
  const auto directory=configDirectory()/"palettes";Json names=Json::array();if(!fs::is_directory(directory))return names;
  for(const auto& entry:fs::directory_iterator(directory))if(entry.path().extension()==".toml") {
    const auto data=readSettings(entry.path());const auto name=data.at("name").get<std::string>();
    if(named(name)!=entry.path())continue;validatePalette(data.at("palette"));names.push_back(name);
  }
  std::sort(names.begin(),names.end());return names;
}
void removeNamedPalette(const std::string& name){fs::remove(named(name));}
}
