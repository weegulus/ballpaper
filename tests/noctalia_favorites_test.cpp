#include "settings.h"
#include "noctalia_favorites.h"
#include "theme_targets.h"
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
auto parse(const std::string& value,const fs::path& path) { return parseNoctaliaFavorite("[wallpaper]\nfavorite="+value,path); }
int main() {
  std::string directory=(fs::temp_directory_path()/"ballpaper-favourites-XXXXXX").string();
  if(!mkdtemp(directory.data()))return 1;
  setenv("XDG_CONFIG_HOME",directory.c_str(),1);setenv("BALLPAPER_FAV_TEST",directory.c_str(),1);
  int result=0;
  try {
    const auto path=fs::path(directory)/"TAKT 1.png";std::ofstream(path)<<"image";
    const auto preset=parse("[{path='${BALLPAPER_FAV_TEST}/TAKT 1.png', palette_source='community', community_palette='Jiva', theme_mode='dark'}]",path);
    require(preset && preset->source=="community" && preset->palette=="Jiva" && preset->mode=="dark","Community preset failed");
    require(!parse("[]",path),"Empty favourites applied a palette");
    require(!parse("[{path='/elsewhere/TAKT 1.png',palette_source='builtin',builtin_palette='Noctalia'}]",path),"Basename matched wrong wallpaper");
    require(!parse("[{path='$BALLPAPER_FAV_TEST/TAKT 1.png'}]",path),"Plain favourite changed colours");
    fs::create_symlink(path,fs::path(directory)/"alias.png");
    const auto custom=parse("[{path='$BALLPAPER_FAV_TEST/alias.png',palette_source='custom',custom_palette='a palette'}]",path);
    require(custom && custom->palette=="a palette" && custom->mode.empty(),"Custom preset/symlink or absent mode failed");
    bool rejected=false;try{parse("[broken",path);}catch(...){rejected=true;}
    require(rejected,"Malformed IPC accepted");
    writeSettings(themeSettingsPath(),{{"version",1},{"follow_wallpaper",true},{"targets",{"noctalia"}}});
    auto settings=loadThemeSettings();require(!settings.noctaliaSavedPalettes,"Old configuration opted in");
    settings.noctaliaSavedPalettes=true;saveThemeSettings(settings);require(loadThemeSettings()==settings,"Saved setting lost");
    std::cout<<"Noctalia favourite paths, presets and migration passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(directory);return result;
}
