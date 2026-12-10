#include "appearance.h"
#include "desktop_launcher.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
using namespace ballpaper;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

void checkDesktopLauncher(const fs::path& root) {
  const auto userData = root / "user-data";
  const auto systemData = root / "system-data";
  setenv("XDG_DATA_HOME", userData.c_str(), 1);
  setenv("XDG_DATA_DIRS", systemData.c_str(), 1);
  const auto userEntry = userData / "applications/ballpaper.desktop";
  const auto systemEntry = systemData / "applications/ballpaper.desktop";
  const auto read = [](const fs::path& path) {
    std::ifstream input(path);
    return std::string(std::istreambuf_iterator<char>(input), {});
  };
  const std::string logo = "/path with spaces/ballpaper-logo-2.png";
  setDesktopLauncherIcon(logo);
  require(!fs::exists(userEntry), "Created a launcher for an uninstalled app");

  const std::string entry = "[Desktop Entry]\nType=Application\nName=Ballpaper\nName[fr]=Ballpaper FR\n"
    "Exec=ballpaper\nIcon=ballpaper\nActions=Layer;\n\n[Desktop Action Layer]\n"
    "Name=Wallpaper picker\nExec=ballpaper --layer\n";
  fs::create_directories(systemEntry.parent_path());
  std::ofstream(systemEntry) << entry;
  setDesktopLauncherIcon("ballpaper");
  require(!fs::exists(userEntry), "Created an unnecessary default launcher override");
  setDesktopLauncherIcon(logo);
  const auto updated = read(userEntry);
  require(updated.find("Icon=" + logo + "\n") != std::string::npos, "Launcher logo was not set");
  require(updated.find("Exec=ballpaper --layer\n") != std::string::npos, "Launcher action was lost");
  require(updated.find("Name[fr]=Ballpaper FR\n") != std::string::npos, "Launcher translation was lost");

  std::ofstream(userEntry, std::ios::app) << "Icon=layer-icon\n";
  setDesktopLauncherIcon("ballpaper");
  const auto restored = read(userEntry);
  require(restored.find("Icon=ballpaper\n") != std::string::npos, "Original launcher icon did not return");
  require(restored.find("Icon=layer-icon\n") != std::string::npos, "Existing action icon was overwritten");
  require(read(systemEntry) == entry, "System launcher was modified");
}

int main() {
  std::string path = (fs::temp_directory_path() / "ballpaper-appearance-XXXXXX").string();
  if (!mkdtemp(path.data())) return 1;
  setenv("XDG_CONFIG_HOME", path.c_str(), 1);
  int result = 0;
  try {
    require(loadAppearance() == Appearance{}, "Missing settings must use glass defaults");
    saveAppearance({0, false}); require(loadAppearance() == Appearance{0, false}, "Transparent/flat settings lost");
    saveAppearance({100, true}); require(loadAppearance() == Appearance{100, true}, "Opaque/glass settings lost");
    for (const float opacity : {-1.0F, 101.0F, std::numeric_limits<float>::quiet_NaN()}) {
      bool rejected = false; try { saveAppearance({opacity, true}); } catch (...) { rejected = true; }
      require(rejected && loadAppearance().opacity == 100, "Invalid opacity replaced valid settings");
    }
    saveAppearance({75, true, 100});
    require(loadAppearance() == Appearance{75, true, 100}, "Frosting settings lost");
    for (const float frost : {-1.0F, 101.0F, std::numeric_limits<float>::quiet_NaN()}) {
      bool rejected = false; try { saveAppearance({75, true, frost}); } catch (...) { rejected = true; }
      require(rejected && loadAppearance().frosting == 100, "Invalid frosting replaced valid settings");
    }
    std::ofstream(appearancePath()) << "{}";
    require(loadAppearance() == Appearance{}, "Old settings must gain default frosting");
    require(loadAppearance().sidebarLogo == Appearance::defaultLogo, "Old settings must gain the default logo");
    for (int logo = 0; logo <= Appearance::logoCount; ++logo) {
      Appearance appearance;
      appearance.sidebarLogo = logo;
      saveAppearance(appearance);
      require(loadAppearance() == appearance, "Sidebar logo choice did not persist");
    }
    auto invalidLogo = loadAppearance();
    invalidLogo.sidebarLogo = Appearance::logoCount + 1;
    bool rejectedLogo = false;
    try { saveAppearance(invalidLogo); } catch (...) { rejectedLogo = true; }
    require(rejectedLogo && loadAppearance().sidebarLogo == Appearance::logoCount,
      "Invalid sidebar logo replaced the saved choice");
    std::ofstream(appearancePath()) << "{\"background_opacity\":\"50\"}";
    bool rejected = false; try { loadAppearance(); } catch (...) { rejected = true; }
    require(rejected, "Wrong opacity type accepted");
    for(const auto* source:{"none","desktop","custom"}) {
      writeState(appearancePath(),{{"background_opacity",80},{"glass_buttons",false},{"frosting",35},
        {"backdrop",source},{"backdrop_path","/custom image.png"},{"colour_source","noctalia"},{"wallpaper_backdrop",true}});
      const Appearance migrated{80,false,35,"noctalia"};
      require(loadAppearance()==migrated,"Removed backdrop settings changed retained appearance settings");
      saveAppearance(loadAppearance());
      require(loadAppearance()==migrated,"Migrated settings did not persist");
      std::ifstream input(appearancePath());const auto saved=Json::parse(input);
      require(!saved.contains("backdrop") && !saved.contains("backdrop_path") && !saved.contains("wallpaper_backdrop"),
        "Save retained obsolete backdrop settings");
    }
    std::ofstream(appearancePath()) << R"({"wallpaper_backdrop":true})";
    require(loadAppearance()==Appearance{},"Legacy backdrop settings changed defaults");
    checkDesktopLauncher(path);
    std::cout << "Appearance persistence and opacity validation passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(path); return result;
}
