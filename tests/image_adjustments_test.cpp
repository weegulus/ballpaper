#include "image_adjustments.h"
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void require(bool value,const char* message) { if(!value)throw std::runtime_error(message); }
int main() {
  std::string directory=(fs::temp_directory_path()/"ballpaper-adjustments-XXXXXX").string();
  if(!mkdtemp(directory.data()))return 1;
  setenv("XDG_CONFIG_HOME",directory.c_str(),1);
  int result=0;
  try {
    const auto source=fs::path(directory)/"image.png";
    std::ofstream(source)<<"original";
    require(!loadImageAdjustments(source).enabled,"Unedited image changed");
    const ImageAdjustments edit{120,80,90,110};
    saveImageAdjustments(source,edit);
    require(loadImageAdjustments(source)==edit,"Adjustments did not persist");
    fs::create_symlink(source,fs::path(directory)/"alias.png");
    require(loadImageAdjustments(fs::path(directory)/"alias.png")==edit,"Symlink lost per-image settings");
    std::ifstream input(source);std::string original;input>>original;
    require(original=="original","Saving changed original bytes");
    bool rejected=false;
    try {saveImageAdjustments(source,{181});}catch(...){rejected=true;}
    require(rejected && loadImageAdjustments(source)==edit,"Invalid values overwrote settings");
    std::vector<std::uint8_t> pixels{255,0,0,128,0,255,0,255,128,128,128,0};
    const auto unchanged=pixels;
    auto disabled=edit; disabled.enabled=false;
    saveImageAdjustments(source,disabled);
    require(loadImageAdjustments(source)==disabled,"Disabled settings lost");
    adjustImagePixels(pixels,loadImageAdjustments(source));
    require(pixels==unchanged,"Disabled edits changed pixels");
    require(parseImageAdjustments(Json{{"hue",120}}).enabled,"Legacy edits disabled");
    adjustImagePixels(pixels,{});require(pixels==unchanged,"Identity changed pixels");
    adjustImagePixels(pixels,{120});
    require(pixels[0]==0 && pixels[1]==255 && pixels[2]==0,"Hue did not rotate red to green");
    require(pixels[3]==128 && pixels[7]==255 && pixels[11]==0,"Alpha changed");
    require(pixels[8]==128 && pixels[9]==128 && pixels[10]==128,"Neutral gained a tint");
    pixels=unchanged;adjustImagePixels(pixels,{0,0});
    require(pixels[0]==pixels[1] && pixels[1]==pixels[2],"Zero saturation kept colour");
    pixels=unchanged;adjustImagePixels(pixels,{0,100,0});
    require(pixels[0]==0 && pixels[1]==0 && pixels[2]==0,"Zero brightness did not blacken image");
    pixels={255,0,0,255};const auto match=matchImageColour(pixels,"#00ff00");adjustImagePixels(pixels,match);
    require(pixels[1]>245 && pixels[0]<30 && pixels[2]<30,"Automatic match missed target hue");
    require(imageAdjustmentPreview(source,edit)!=imageAdjustmentPreview(source,{}),"Drafts share a texture identity");
    saveImageAdjustments(source,{});require(loadImageAdjustments(source)==ImageAdjustments{},"Reset did not persist");
    std::cout<<"image adjustment persistence, transforms and matching passed\n";
  } catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(directory);return result;
}
