#include "settings.h"
#include "transition_config.h"
#include "layer_config.h"
#include "effect_library.h"
#include <algorithm>
#include <fstream>
namespace ballpaper {
fs::path transitionConfigPath(TransitionUse use) {
  return settingsPath(use==TransitionUse::Library ? "library-transitions.toml" : "transitions.toml");
}
void validateTransitionConfig(const TransitionConfig& c) {
  if(c.selection!="fixed" && c.selection!="random" && c.selection!="set")throw std::runtime_error("Unknown transition selection");
  if(c.effects.size()>256 || (c.selection=="set" && c.effects.empty()))throw std::runtime_error("Choose at least one effect for the random set");
  std::vector<std::string> seen;
  for(const auto& id:c.effects) {
    if(id=="instant" || (!supportsEffect(id,Wallpaper) && !id.starts_with("custom-")) || id.size()>80 || std::ranges::find(seen,id)!=seen.end())
      throw std::runtime_error("Invalid or duplicate effect in random set");
    seen.push_back(id);
  }
  if (c.selection=="fixed" && !supportsEffect(c.effect,Wallpaper) && !(c.effect.starts_with("custom-") && loadEffectLibrary().find(c.effect))) throw std::runtime_error("Unknown transition effect");
  if (std::ranges::find(transitionDirections, c.direction) == transitionDirections.end()) throw std::runtime_error("Unknown transition direction");
  if (c.duration < 100 || c.duration > 5000) throw std::runtime_error("Transition duration must be 100–5000 ms");
  if (c.interval < 500 || c.interval > 30000) throw std::runtime_error("Preview interval must be 500–30000 ms");
  if (c.revealStart < 0 || c.revealStart > 100) throw std::runtime_error("Window reveal start must be 0–100%");
  if (c.revealDuration < 100 || c.revealDuration > 5000) throw std::runtime_error("Window reveal duration must be 100–5000 ms");
}
TransitionConfig resolveTransitionConfig(TransitionConfig c) {
  c.shader.clear();
  if(c.selection!="fixed")return c;
  if(c.effect.starts_with("custom-")) {
    const auto library=loadEffectLibrary();const auto* effect=library.find(c.effect);
    if(!effect)throw std::runtime_error("Imported effect is missing: "+c.effect);
    c.shader=effect->shader;
  }
  return c;
}
TransitionConfig loadTransitionConfig(TransitionUse use) {
  const auto path = transitionConfigPath(use);
  if (!fs::exists(path)) return {};
  if (fs::file_size(path) > 65536) throw std::runtime_error("Transition settings file is too large");
  const auto data = readSettings(path);
  if (data.value("version", 1) != 1) throw std::runtime_error("Unsupported transition settings version");
  TransitionConfig c{data.value("effect", "crossfade"), data.value("direction", std::string(defaultTransitionDirection(data.value("effect", "crossfade")))),
    data.value("duration_ms", 300), data.value("preview_interval_ms", 3000),
    data.value("window_reveal_start_percent", 70), data.value("window_reveal_duration_ms", 900)};
  c.effect=std::string(migratedEffect(c.effect));
  if(use==TransitionUse::Schedule){c.selection=data.value("selection","fixed");c.effects=data.value("effects",std::vector<std::string>{});}
  validateTransitionConfig(c);
  c.direction = effectiveTransitionDirection(c.effect, c.direction);
  return resolveTransitionConfig(std::move(c));
}
void saveTransitionConfig(const TransitionConfig& c, TransitionUse use) {
  validateTransitionConfig(c);
  if(use==TransitionUse::Library && c.selection!="fixed")throw std::runtime_error("Random effects belong to Schedule");
  Json data{{"version", 1}, {"effect", c.effect}, {"direction", effectiveTransitionDirection(c.effect, c.direction)},
    {"duration_ms", c.duration}, {"preview_interval_ms", c.interval},
    {"window_reveal_start_percent", c.revealStart}, {"window_reveal_duration_ms", c.revealDuration}};
  if(use==TransitionUse::Schedule){data["selection"]=c.selection;data["effects"]=c.effects;}
  writeSettings(transitionConfigPath(use),data);
}
TransitionConfig chooseScheduledTransition(const TransitionConfig& config,std::mt19937& random) {
  if(config.selection=="fixed")return resolveTransitionConfig(config);
  const auto library=loadEffectLibrary();
  std::vector<const EffectDefinition*> choices;
  for(const auto& e:library.effects)if(e.supports(Wallpaper) && e.id!="instant" &&
    (config.selection=="random"?e.enabled:std::ranges::find(config.effects,e.id)!=config.effects.end()))choices.push_back(&e);
  auto selected=config;selected.selection="fixed";selected.effects.clear();
  // A removed imported set must not stop wallpaper rotation.
  if(choices.empty()){selected.effect="crossfade";selected.duration=300;selected.direction="left";}
  else {
    const auto& e=*choices[std::uniform_int_distribution<std::size_t>(0,choices.size()-1)(random)];
    selected.effect=e.id;selected.duration=e.duration;selected.direction=defaultTransitionDirection(e.id);
  }
  return resolveTransitionConfig(std::move(selected));
}
}
