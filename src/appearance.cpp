#include "settings.h"
#include "appearance.h"
#include "layer_config.h"
#include <cmath>
#include <fstream>
namespace ballpaper {
namespace {
void validate(const Appearance& a) {
  if(a.colourSource!="builtin" && a.colourSource!="noctalia")throw std::runtime_error("Unknown app colour source");
  if (a.sidebarLogo < 0 || a.sidebarLogo > Appearance::logoCount)
    throw std::runtime_error("Unknown sidebar logo");
  if (!std::isfinite(a.frosting) || a.frosting < 0 || a.frosting > 100)
    throw std::runtime_error("Frosting must be between 0 and 100 percent");
  if (!std::isfinite(a.opacity) || a.opacity < 0 || a.opacity > 100)
    throw std::runtime_error("Background opacity must be between 0 and 100 percent");
}
}
fs::path appearancePath() { return settingsPath("appearance.toml"); }
Appearance loadAppearance() {
  const auto path = appearancePath();
  if (!fs::exists(path)) return {};
  if (fs::file_size(path) > 65536) throw std::runtime_error("Appearance settings file is too large");
  const auto data = readSettings(path);
  if (data.value("version", 1) != 1) throw std::runtime_error("Unsupported appearance settings version");
  Appearance a{data.value("background_opacity", 75.0F), data.value("glass_buttons", true),
    data.value("frosting", 50.0F), data.value("colour_source",std::string("builtin")),
    data.value("sidebar_logo", Appearance::defaultLogo)};
  validate(a); return a;
}
void saveAppearance(const Appearance& a) {
  validate(a); writeSettings(appearancePath(), {{"version", 1}, {"background_opacity", a.opacity}, {"glass_buttons", a.glassButtons},
    {"frosting", a.frosting}, {"colour_source",a.colourSource}, {"sidebar_logo", a.sidebarLogo}});
}
}
