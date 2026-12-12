#include "settings.h"
#include "colour_picker.h"
#include "layer_config.h"
#include "theme_targets.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){
  auto temp=(fs::temp_directory_path()/"ballpaper-colour-test-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",temp.c_str(),1);setenv("XDG_STATE_HOME",temp.c_str(),1);int result=0;
  try{
    for(const auto* hex:{"#000000","#ffffff","#ff0000","#00ff00","#0000ff","#123456","#ead3a1"})
      require(hsvToHex(hsvFromHex(hex))==hex,"Colour picker changed a colour during conversion");
    require(hsvToHex({.5,1,1})=="#00ffff" && hsvToHex({0,1,1})=="#ff0000","Hue control has wrong endpoints");
    require(validHex(resolvedBorderColour("#123456","primary")),"Missing theme has no fallback");
    Json palette{{"generator","hellwal"},{"mode","dark"}};
    for(int i=0;i<16;++i)for(const auto* mode:{"dark","light"})
      palette["colors"]["color"+std::to_string(i)][mode]["color"]=hsvToHex({i/16.F,.6F,i==0?.1F:.85F});
    writeState(palettePath(),palette);require(refreshBorderTheme(),"Theme update was not detected");
    const auto primary=noctaliaPalette(palette)["dark"]["mPrimary"].get<std::string>();
    require(resolvedBorderColour("#123456","primary")==primary,"Theme link did not use the supplied theme role");
    require(resolvedBorderColour("#123456","")=="#123456","Custom border followed the theme");
    LayerConfig c;c.borderColor="#123456";c.borderThemeRole="outline";c.layouts[7].borderThemeRole="primary";
    saveLayerConfig(c);auto loaded=loadLayerConfig();
    require(loaded.borderColor=="#123456" && loaded.borderThemeRole=="outline" && loaded.layouts[7].borderThemeRole=="primary","Theme checkbox did not survive saving");
    palette["colors"]["color4"]["dark"]["color"]="#ff5588";writeState(palettePath(),palette);refreshBorderTheme();
    require(resolvedBorderColour(loaded.layouts[7].borderColor,loaded.layouts[7].borderThemeRole)!=primary,"Saved theme border became a fixed hex colour");
    require(resolvedBorderColour("#123456","")=="#123456","Palette change overwrote a custom border");
    auto legacy=readSettings(layerConfigPath());legacy.erase("border_theme_role");
    legacy["layouts"]["fan"].erase("border_theme_role");writeSettings(layerConfigPath(),legacy);loaded=loadLayerConfig();
    require(loaded.borderThemeRole.empty() && loaded.layouts[7].borderThemeRole.empty(),"Old custom borders became theme-linked");
    std::ofstream(palettePath())<<"invalid json";refreshBorderTheme();
    require(validHex(resolvedBorderColour("#123456","primary")),"Malformed palette broke border rendering");
    std::cout<<"HSV, theme-linked borders, migration and persistence passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
