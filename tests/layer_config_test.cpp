#include "layer_config.h"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <unistd.h>
using namespace ballpaper;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  std::string pattern = (fs::temp_directory_path() / "ballpaper-layer-test-XXXXXX").string();
  if (!mkdtemp(pattern.data())) return 1;
  setenv("XDG_CONFIG_HOME", pattern.c_str(), 1);
  int result = 0;
  try {
    require(loadLayerConfig().height == 100, "Missing config must preserve fullscreen default");
    require(loadLayerConfig().view == "slices", "Old config must retain Slices");
    LayerConfig c{.height=55, .position=25, .gap=12, .angle=-16, .radius=24, .borderWidth=3,
      .borderColor="#12abcd", .directory="/wallpapers with spaces", .view="hand"};
    saveLayerConfig(c); const auto loaded = loadLayerConfig();
    require(loaded.height == 55 && loaded.position == 25 && loaded.angle == -16 && loaded.radius == 24
      && loaded.borderColor == c.borderColor && loaded.directory == c.directory && loaded.view == "hand", "Settings did not round trip");
    require(loaded.layouts[2].height==100 && loaded.layouts[3].height==100,"Grid layouts inherited the Slices band");
    c.layouts[1].cardWidth=64;c.layouts[1].radius=32;
    c.layouts[5].angle=110;c.layouts[5].edge="left";c.layouts[6].gap=100;
    saveLayerConfig(c);const auto profiles=loadLayerConfig();
    require(profiles.layouts[1].cardWidth==64 && profiles.layouts[1].radius==32
      && profiles.layouts[5].angle==110 && profiles.layouts[5].edge=="left" && profiles.layouts[6].gap==100,
      "Per-layout controls did not round trip");
    require(profiles.radius==24 && profiles.gap==12 && profiles.layouts[4].cardWidth==32,"Changing one profile altered another");
    require(!profiles.layouts[1].separatePreview,"Existing profiles changed selected card sizing");
    c.layouts[1].independentCardSize=true;c.layouts[1].separatePreview=true;c.layouts[1].previewWidth=72;c.layouts[1].previewHeight=84;c.layouts[1].previewAspect="display";
    saveLayerConfig(c);const auto preview=loadLayerConfig().layouts[1];
    require(preview.independentCardSize && preview.separatePreview && preview.previewWidth==72 && preview.previewHeight==84 && preview.previewAspect=="display"
      && preview.cardWidth==64,"Independent preview settings did not round trip");
    c.layouts[1].previewAspect="invalid";bool invalidAspect=false;
    try {saveLayerConfig(c);}catch(...){invalidAspect=true;}
    require(invalidAspect && loadLayerConfig().layouts[1].previewAspect=="display","Invalid preview aspect replaced saved settings");
    c.layouts[1].previewAspect="display";
    auto& fan=c.layouts[7];fan.fanSpread=270;fan.fanCount=9;fan.fanGap=6;
    fan.fanX=-20;fan.fanY=135;fan.fanOpening=15;fan.fanRotation=37;c.view="fan";
    saveLayerConfig(c);const auto fanConfig=loadLayerConfig();
    require(fanConfig.view=="fan" && fanConfig.layouts[7].fanSpread==270 && fanConfig.layouts[7].fanCount==9
      && fanConfig.layouts[7].fanGap==6 && fanConfig.layouts[7].fanX==-20
      && fanConfig.layouts[7].fanY==135 && fanConfig.layouts[7].fanOpening==15 && fanConfig.layouts[7].fanRotation==37,"Fan settings did not round trip");
    require(fanConfig.layouts[5].angle==110 && fanConfig.layouts[5].edge=="left","Fan settings changed Hand");
    auto legacy=Json::parse(std::ifstream(layerConfigPath()));
    legacy["layouts"]["fan"].erase("fan_spread_degrees");legacy["layouts"]["fan"].erase("fan_gap_px");
    legacy["layouts"]["fan"].erase("fan_opening_percent");
    legacy["layouts"]["fan"].erase("fan_rotation_degrees");legacy["layouts"]["fan"]["edge"]="right";
    legacy["layouts"]["fan"]["top_width_percent"]=0;legacy["layouts"]["fan"]["bottom_width_percent"]=0;
    legacy["layouts"]["fan"]["fan_radius_percent"]=100;legacy["layouts"]["fan"]["angle"]=0;
    writeState(layerConfigPath(),legacy);const auto migrated=loadLayerConfig().layouts[7];
    require(migrated.fanSpread==360 && migrated.fanGap==0 && migrated.fanOpening==0
      && migrated.fanX==-20 && migrated.fanY==135 && migrated.fanRotation==0 && fanDirectionDegrees(migrated)==270,"Legacy Fan did not retain its focus and orientation");
    fan.fanSpread=0;bool invalidSpread=false;
    try {saveLayerConfig(c);}catch(...){invalidSpread=true;}
    require(invalidSpread,"Invisible radial fan accepted");fan.fanSpread=270;c.view="hand";
    for(std::size_t i=0;i<c.layouts.size();++i) {
      auto& style=c.layouts[i];style.departureEffect=departureEffects[i+1];
      style.departureDuration=500+static_cast<int>(i)*300;style.fullscreenHold=static_cast<int>(i)*100;
    }
    c.layouts[0].departureEffect="scatter";c.layouts[0].expansionEffect="unfold";
    c.layouts[0].expansionDuration=1700;
    saveLayerConfig(c);const auto departures=loadLayerConfig();
    for(std::size_t i=0;i<c.layouts.size();++i)require(
      departures.layouts[i].departureEffect==c.layouts[i].departureEffect
      && departures.layouts[i].departureDuration==c.layouts[i].departureDuration
      && departures.layouts[i].fullscreenHold==c.layouts[i].fullscreenHold,"Departure settings did not round trip independently");
    require(departures.layouts[0].expansionEffect=="unfold"
      && departures.layouts[0].expansionDuration==1700,"Independent composition lost on save");
    auto old=Json::parse(std::ifstream(layerConfigPath()));
    old["layouts"]["slices"]["selection_effect"]="ghostly-tear";
    old["layouts"]["slices"]["selection_duration_ms"]=15000;
    for(const auto* view:{"depth","hand"})for(const auto* key:{"departure_effect","departure_duration_ms","fullscreen_hold_ms"})old["layouts"][view].erase(key);
    old["layouts"]["hand"]["transition"]="sunlit-arcade";old["layouts"]["hand"]["transition_duration_ms"]=3400;
    writeState(layerConfigPath().parent_path()/"transitions.json",{{"version",1},{"duration_ms",4500}});
    writeState(layerConfigPath(),old);const auto paced=loadLayerConfig();
    require(paced.layouts[1].departureDuration==4500 && paced.layouts[5].departureDuration==3400
      && paced.layouts[1].departureEffect=="default" && paced.layouts[5].fullscreenHold==300,"Legacy departure pacing lost");
    saveLayerConfig(paced);
    const auto cleaned=Json::parse(std::ifstream(layerConfigPath()));
    require(!cleaned["layouts"]["slices"].contains("selection_effect")
      && !cleaned["layouts"]["slices"].contains("selection_duration_ms")
      && paced.layouts[0].expansionEffect=="unfold" && paced.layouts[0].expansionDuration==1700,
      "Obsolete selection transition survived or changed expansion");
    require(!cleaned["layouts"]["hand"].contains("transition")
      && !cleaned["layouts"]["hand"].contains("transition_duration_ms"),"Obsolete app overrides were saved again");
    require(paced.layouts[0].departureDuration==500 && paced.layouts[0].fullscreenHold==0,"Explicit duration was clamped to an old effect");
    fs::remove(layerConfigPath().parent_path()/"transitions.json");
    auto rejectDeparture=[&](const LayerConfig& value){bool rejected=false;try{saveLayerConfig(value);}catch(...){rejected=true;}require(rejected,"Invalid departure accepted");};
    auto invalid=c;invalid.layouts[0].departureEffect="unknown";rejectDeparture(invalid);
    invalid=c;invalid.layouts[0].expansionEffect="ghostly-tear";rejectDeparture(invalid);
    invalid=c;invalid.layouts[0].expansionDuration=10001;rejectDeparture(invalid);
    for(int duration:{0,499,10001}){invalid=c;invalid.layouts[0].departureDuration=duration;rejectDeparture(invalid);}
    for(int hold:{-1,3001}){invalid=c;invalid.layouts[0].fullscreenHold=hold;rejectDeparture(invalid);}
    saveLayerConfig(c);
    bool badView = false; c.view="unknown";
    try { saveLayerConfig(c); } catch (...) { badView=true; }
    require(badView && loadLayerConfig().view=="hand", "Invalid layout replaced saved settings");
    c.view="hand";
    bool rejected = false; c.height = std::numeric_limits<float>::quiet_NaN();
    try { saveLayerConfig(c); } catch (...) { rejected = true; }
    require(rejected && loadLayerConfig().height == 55, "Invalid save replaced working settings");
    std::ofstream(layerConfigPath()) << "{broken";
    rejected = false; try { loadLayerConfig(); } catch (...) { rejected = true; }
    require(rejected, "Broken config silently accepted");
    require(sliceDistance(0, 0, 200, 100, .3F, 20) < 0, "Centre missed");
    require(sliceDistance(110, 49, 200, 100, .3F, 0) < 0, "Slanted edge missed");
    require(sliceDistance(110, -49, 200, 100, .3F, 0) > 0, "Outside slanted edge selected");
    require(sliceDistance(99, 49, 200, 100, 0, 20) > 0, "Rounded cutout selected");
    require(sliceDistance(99, 49, 200, 100, 0, 0) < 0, "Straight corner missed");
    std::cout << "Layer settings persistence, validation and shape hit-testing passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(pattern); return result;
}
