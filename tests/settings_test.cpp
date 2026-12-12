#include "settings.h"
#include "appearance.h"
#include "buckets.h"
#include "effect_library.h"
#include "image_adjustments.h"
#include "layer_config.h"
#include "theme_targets.h"
#include "transition_config.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){
  std::string tmp=(fs::temp_directory_path()/"ballpaper-settings-XXXXXX").string();if(!mkdtemp(tmp.data()))return 1;
  setenv("XDG_CONFIG_HOME",tmp.c_str(),1);int result=0;
  try {
    auto layer=LayerConfig{};layer.directory="/Pictures/日本語 \\\" wallpapers";saveLayerConfig(layer);
    auto appearance=Appearance{};appearance.opacity=63;saveAppearance(appearance);
    saveThemeSettings(ThemeSettings{});
    TransitionConfig scheduled{"wipe","right",1900};saveTransitionConfig(scheduled);
    TransitionConfig manual{"slide","down",2200};saveTransitionConfig(manual,TransitionUse::Library);
    auto effects=loadEffectLibrary();addEffect(effects,{"","Test shader","Quotes \" and newlines\nsecond line","vec4 transition(vec2 p) {\n return getToColor(p);\n}",700});saveEffectLibrary(effects);
    auto buckets=defaultBuckets();buckets["workspaces"]["[\"name\",\"Workspace 1\"]"]={{"bucket","all"}};
    writeSettings(bucketsPath(),buckets);writeSettings(settingsPath("picker.toml"),{{"version",1},{"view","fan"}});
    const auto image=fs::path(tmp)/"photo.png";std::ofstream(image)<<"fixture";
    const ImageAdjustments adjustments{35,120,90,105};saveImageAdjustments(image,adjustments);
    std::vector<std::pair<fs::path,Json>> originals;
    for(const auto& file:fs::recursive_directory_iterator(configDirectory()))if(file.path().extension()==".toml")originals.emplace_back(file.path(),readSettings(file.path()));
    require(originals.size()==9,"Not all preferences covered");
    for(const auto& [path,data]:originals){auto legacy=path;legacy.replace_extension(".json");writeState(legacy,data);fs::remove(path);}
    require(loadLayerConfig().directory==layer.directory,"Layer migration lost a path");
    require(loadAppearance().opacity==63,"Appearance migration lost opacity");
    require(loadTransitionConfig()==scheduled && loadTransitionConfig(TransitionUse::Library)==manual,"Transition migration mixed Library and Schedule");
    require(loadBuckets()==buckets,"Bucket/workspace migration lost settings");
    require(loadEffectLibrary().effects.back().shader==effects.effects.back().shader,"Shader migration lost multiline text");
    require(loadImageAdjustments(image)==adjustments,"Image adjustments lost");
    loadThemeSettings();settingsPath("picker.toml");
    for(const auto& [path,data]:originals){
      require(readSettings(path)==data,"Migration changed values");auto legacy=path;legacy.replace_extension(".json");
      require(!fs::exists(legacy) && Json::parse(std::ifstream(legacy.string()+".migrated"))==data,"Original preference backup lost");
      require((fs::status(path).permissions()&(fs::perms::group_all|fs::perms::others_all))==fs::perms::none,"Preference permissions too broad");
    }
    const auto dir=configDirectory();
    writeState(dir/"picker.json",{{"view","wall"}});require(readSettings(settingsPath("picker.toml"))["view"]=="fan","Legacy overwrote TOML");
    fs::remove(dir/"picker.json");fs::remove(dir/"picker.toml");require(!fs::exists(settingsPath("picker.toml")),"Deleted preferences recreated from backup");
    std::ofstream(dir/"broken.json")<<"{invalid";
    bool rejected=false;try{settingsPath("broken.toml");}catch(...){rejected=true;}
    require(rejected && !fs::exists(dir/"broken.toml") && fs::exists(dir/"broken.json"),"Invalid JSON destroyed migration source");
    writeState(dir/"null.json",{{"unsupported",nullptr}});rejected=false;try{settingsPath("null.toml");}catch(...){rejected=true;}
    require(rejected && !fs::exists(dir/"null.toml"),"Unsupported JSON partially migrated");
    writeState(dir/"precedence.json",{{"value",1}});std::ofstream(dir/"precedence.toml")<<"broken = [";
    rejected=false;try{readSettings(settingsPath("precedence.toml"));}catch(...){rejected=true;}
    require(rejected,"Broken TOML silently fell back to stale JSON");
    // App and daemon can both encounter the same old configuration at startup.
    writeState(dir/"concurrent.json",{{"value",42}});
    std::vector<pid_t> children;
    for(int i=0;i<6;++i){auto child=fork();if(child==0){try{auto v=readSettings(settingsPath("concurrent.toml"));_exit(v["value"]==42?0:1);}catch(...){_exit(2);}}require(child>0,"fork failed");children.push_back(child);}
    for(auto child:children){int status;waitpid(child,&status,0);require(WIFEXITED(status) && WEXITSTATUS(status)==0,"Concurrent migration failed");}
    std::cout<<"All preference migrations, backups, precedence, malformed input and concurrent startup passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(tmp);return result;
}
