#include "settings.h"
#include "effect_library.h"
#include <set>
#include "transition_config.h"
#include "selection_timing.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace ballpaper;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main() {
  std::string path = (fs::temp_directory_path() / "ballpaper-transitions-XXXXXX").string();
  if (!mkdtemp(path.data())) return 1;
  setenv("XDG_CONFIG_HOME", path.c_str(), 1);
  int result = 0;
  try {
    for(const auto timing:{SelectionTiming{3000,1000,700,900},SelectionTiming{1000,3000,700,900}}) {
      require(timing.movingDuration()==3000 && timing.revealStart()==3700,"Hold did not wait for both motions");
      require(timing.revealProgress(1000)==0 && timing.revealProgress(3699)==0,"Windows returned during motion or hold");
      require(timing.revealProgress(4150)==.5F && timing.revealProgress(4600)==1,"Window reveal duration changed");
    }
    require(SelectionTiming{500,500,0,900}.revealProgress(500)==0,"Zero hold skipped the expansion");
    require(loadTransitionConfig() == TransitionConfig{}, "Missing config changed existing crossfade default");
    require(loadTransitionConfig(TransitionUse::Library)==TransitionConfig{},"Library default changed");
    const TransitionConfig library{"wipe","right",1900,3000,100,500};
    saveTransitionConfig(library,TransitionUse::Library);
    require(loadTransitionConfig()==TransitionConfig{},"Library save changed the schedule");
    for (auto effect : transitionEffects) for (auto direction : transitionDirections) {
      TransitionConfig c{std::string(effect), std::string(direction), 1500, 500, 40, 1800};
      saveTransitionConfig(c); c.direction = effectiveTransitionDirection(effect, direction); require(loadTransitionConfig() == c, "Effect configuration did not round-trip");
      require(loadTransitionConfig(TransitionUse::Library)==library,"Schedule save changed Library settings");
    }
    std::mt19937 random(12345);
    TransitionConfig randomConfig;randomConfig.selection="set";randomConfig.effects={"wipe","slide"};
    saveTransitionConfig(randomConfig);require(loadTransitionConfig()==randomConfig,"Random set did not persist");
    std::set<std::string> seen;
    for(int i=0;i<100;++i){auto selected=chooseScheduledTransition(randomConfig,random);require(selected.effect=="wipe" || selected.effect=="slide","Random escaped selected set");seen.insert(selected.effect);require(selected.selection=="fixed","Random reached renderer unresolved");}
    require(seen.size()==2,"Random did not choose both effects");
    auto effects=loadEffectLibrary();for(auto& e:effects.effects)e.enabled=e.id=="slide";saveEffectLibrary(effects);
    randomConfig.selection="random";
    for(int i=0;i<20;++i)require(chooseScheduledTransition(randomConfig,random).effect=="slide","Random chose hidden or ineligible effect");
    randomConfig.selection="set";randomConfig.effects={"wipe"};require(chooseScheduledTransition(randomConfig,random).effect=="wipe","Explicit set ignored hidden effect");
    randomConfig.effects={"custom-removed"};require(chooseScheduledTransition(randomConfig,random).effect=="crossfade","Deleted custom set stopped rotation");
    randomConfig.effect="custom-removed";saveTransitionConfig(randomConfig);
    require(chooseScheduledTransition(loadTransitionConfig(),random).effect=="crossfade","Removed former fixed effect broke random set loading");
    const auto custom=addEffect(effects,{"","Random custom","","vec4 transition(vec2 p) { return getToColor(p); }",1400});saveEffectLibrary(effects);
    randomConfig.effects={custom};const auto selected=chooseScheduledTransition(randomConfig,random);
    require(selected.effect==custom && !selected.shader.empty() && selected.duration==1400,"Imported random effect was not resolved");
    require(loadTransitionConfig(TransitionUse::Library)==library,"Random Schedule changed Library");
    bool libraryRejected=false;try{saveTransitionConfig(randomConfig,TransitionUse::Library);}catch(...){libraryRejected=true;}
    require(libraryRejected,"Library accepted random Schedule settings");
    for(auto invalid: {std::vector<std::string>{},std::vector<std::string>{"wipe","wipe"},std::vector<std::string>{"instant"},std::vector<std::string>{"scatter"}}){
      randomConfig.effects=invalid;bool rejected=false;try{saveTransitionConfig(randomConfig);}catch(...){rejected=true;}require(rejected,"Invalid effect set accepted");
    }
    // Old files used the shared horizontal default even for vertical-only effects.
    writeSettings(transitionConfigPath(),Json::parse(R"({"version":1,"effect":"vine-plait","direction":"left"})"));
    require(loadTransitionConfig().effect == "crossfade", "Retired effect did not migrate");
    writeSettings(transitionConfigPath(),Json::parse(R"({"version":1,"effect":"workspace-transporter"})"));
    require(loadTransitionConfig().direction == "up", "Transporter's native default was lost");
    require(loadTransitionConfig().revealStart == 70 && loadTransitionConfig().revealDuration == 900, "Legacy config lost gentle reveal defaults");
    require(effectiveTransitionDirection("workspace-melt", "down") == "down", "Vertical melt unavailable");
    require(effectiveTransitionDirection("workspace-tile-gravity", "up") == "down", "Gravity falsely advertises upward travel");
    for (auto direction : transitionDirections)
      require(effectiveTransitionDirection("workspace-transation-vhs-ripple", direction) == "down", "VHS still advertises scene sliding");
    writeSettings(transitionConfigPath(),Json::parse(R"({"version":1,"effect":"workspace-wipe","duration_ms":1400,"window_reveal_duration_ms":700})"));
    require(loadTransitionConfig().effect=="wipe" && loadTransitionConfig().duration==1400 && loadTransitionConfig().revealDuration==700,"Wipe migration lost timing");
    const auto saved = loadTransitionConfig();
    for (const auto& invalid : {TransitionConfig{"unknown"}, TransitionConfig{"scatter"}, TransitionConfig{"wipe", "diagonal"},
         TransitionConfig{"slide", "left", 0}, TransitionConfig{"slide", "left", 6000},
         TransitionConfig{"slide", "left", 300, 0}, TransitionConfig{"slide", "left", 300, 31000},
         TransitionConfig{"slide", "left", 300, 3000, -1, 900}, TransitionConfig{"slide", "left", 300, 3000, 101, 900},
         TransitionConfig{"slide", "left", 300, 3000, 70, 0}, TransitionConfig{"slide", "left", 300, 3000, 70, 5001}}) {
      bool rejected = false; try { saveTransitionConfig(invalid); } catch (...) { rejected = true; }
      require(rejected && loadTransitionConfig() == saved, "Invalid transition replaced saved settings");
    }
    writeSettings(transitionConfigPath(),Json::parse(R"({"version":2})"));
    bool rejected = false; try { loadTransitionConfig(); } catch (...) { rejected = true; }
    require(rejected, "Unknown version accepted");
    require(loadTransitionConfig(TransitionUse::Library)==library,"Broken schedule affected Library settings");
    fs::remove(transitionConfigPath(TransitionUse::Library));
    require(loadTransitionConfig(TransitionUse::Library)==TransitionConfig{},"Missing Library settings borrowed the schedule");
    std::cout << "Transition defaults, persistence and invalid settings passed\n";
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; result = 1; }
  fs::remove_all(path); return result;
}
