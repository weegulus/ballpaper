#include "transition_config.h"
#include "layer_config.h"
#include "effect_library.h"
#include <algorithm>
#include <fstream>
namespace ballpaper {
fs::path transitionConfigPath() { return layerConfigPath().parent_path() / "transitions.json"; }
void validateTransitionConfig(const TransitionConfig& c) {
  if (!supportsEffect(c.effect,Wallpaper) && !(c.effect.starts_with("custom-") && loadEffectLibrary().find(c.effect))) throw std::runtime_error("Unknown transition effect");
  if (std::ranges::find(transitionDirections, c.direction) == transitionDirections.end()) throw std::runtime_error("Unknown transition direction");
  if (c.duration < 100 || c.duration > 5000) throw std::runtime_error("Transition duration must be 100–5000 ms");
  if (c.interval < 500 || c.interval > 30000) throw std::runtime_error("Preview interval must be 500–30000 ms");
  if (c.revealStart < 0 || c.revealStart > 100) throw std::runtime_error("Window reveal start must be 0–100%");
  if (c.revealDuration < 100 || c.revealDuration > 5000) throw std::runtime_error("Window reveal duration must be 100–5000 ms");
}
TransitionConfig resolveTransitionConfig(TransitionConfig c) {
  c.shader.clear();
  if(c.effect.starts_with("custom-")) {
    const auto library=loadEffectLibrary();const auto* effect=library.find(c.effect);
    if(!effect)throw std::runtime_error("Imported effect is missing: "+c.effect);
    c.shader=effect->shader;
  }
  return c;
}
TransitionConfig loadTransitionConfig() {
  const auto path = transitionConfigPath();
  if (!fs::exists(path)) return {};
  if (fs::file_size(path) > 65536) throw std::runtime_error("Transition settings file is too large");
  std::ifstream input(path); const auto data = Json::parse(input);
  if (data.value("version", 1) != 1) throw std::runtime_error("Unsupported transition settings version");
  TransitionConfig c{data.value("effect", "crossfade"), data.value("direction", std::string(defaultTransitionDirection(data.value("effect", "crossfade")))),
    data.value("duration_ms", 300), data.value("preview_interval_ms", 3000),
    data.value("window_reveal_start_percent", 70), data.value("window_reveal_duration_ms", 900)};
  c.effect=std::string(migratedEffect(c.effect));
  validateTransitionConfig(c);
  c.direction = effectiveTransitionDirection(c.effect, c.direction);
  return resolveTransitionConfig(std::move(c));
}
void saveTransitionConfig(const TransitionConfig& c) {
  validateTransitionConfig(c);
  writeState(transitionConfigPath(), {{"version", 1}, {"effect", c.effect}, {"direction", effectiveTransitionDirection(c.effect, c.direction)},
    {"duration_ms", c.duration}, {"preview_interval_ms", c.interval},
    {"window_reveal_start_percent", c.revealStart}, {"window_reveal_duration_ms", c.revealDuration}});
}
}
