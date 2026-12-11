#pragma once
#include "model.h"
#include "effect_catalog.h"
#include <array>
#include <string_view>
namespace ballpaper {
inline bool isStudioTransition(std::string_view id) {
  const auto* e=builtinEffect(id);return e && e->renderer==EffectRenderer::Studio;
}
inline int studioDuration(std::string_view id) {const auto* e=builtinEffect(id);return e?e->duration:300;}
inline int communityDuration(std::string_view id) {return studioDuration(id);}
inline int communityTransitionIndex(std::string_view id) {
  int i=0;for(const auto& e:builtinEffects)if(e.renderer==EffectRenderer::Community){if(e.id==id)return i;++i;}return -1;
}
inline constexpr std::array<std::string_view,4> transitionDirections{"left","right","up","down"};
inline TransitionMotion transitionMotion(std::string_view id) {
  if(id.starts_with("custom-"))return TransitionMotion::Cardinal;
  const auto* e=builtinEffect(id);return e?e->motion:TransitionMotion::Fixed;
}
inline std::string_view defaultTransitionDirection(std::string_view effect) {
  if (effect == "workspace-transporter") return "up"; // Beams grow from the bottom in the original.
  return communityTransitionIndex(effect) >= 0 ? "down" : "left";
}
inline std::string_view effectiveTransitionDirection(std::string_view effect, std::string_view requested) {
  const auto motion = transitionMotion(effect);
  if (motion == TransitionMotion::Fixed || motion == TransitionMotion::Falling ||
      (motion == TransitionMotion::Vertical && requested != "up" && requested != "down"))
    return defaultTransitionDirection(effect);
  return requested;
}
struct TransitionConfig {
  std::string effect = "crossfade", direction = "left";
  int duration = 300, interval = 3000; // Milliseconds; interval is the settled preview dwell.
  int revealStart = 70, revealDuration = 900; // Percent of effect duration, then fade milliseconds.
  std::string shader; // Resolved at load/configure time; never stored in transitions.json.
  bool operator==(const TransitionConfig&) const = default;
};
fs::path transitionConfigPath();
void validateTransitionConfig(const TransitionConfig& config);
TransitionConfig resolveTransitionConfig(TransitionConfig);
TransitionConfig loadTransitionConfig();
void saveTransitionConfig(const TransitionConfig& config);
}
