#pragma once
#include <array>
#include <string_view>
namespace ballpaper {
enum EffectRole : unsigned { Wallpaper=1, Departure=2, Expansion=4 };
enum class EffectRenderer { Basic, Studio, Community, Motion };
enum class TransitionMotion { Fixed, Falling, Vertical, Cardinal };
struct BuiltinEffect {
  std::string_view id, name, description;
  int duration;
  unsigned roles;
  EffectRenderer renderer;
  TransitionMotion motion;
};
// The authoritative catalog for selection controls, library cards and render dispatch.
inline constexpr std::array builtinEffects{
  BuiltinEffect{"instant", "Instant", "Switch immediately, without animation.", 300, Wallpaper, EffectRenderer::Basic, TransitionMotion::Fixed},
  BuiltinEffect{"crossfade", "Crossfade", "Blend gently from one wallpaper to the next.", 300, Wallpaper | Departure, EffectRenderer::Basic, TransitionMotion::Fixed},
  BuiltinEffect{"slide", "Slide", "Push the old wallpaper off the display.", 300, Wallpaper, EffectRenderer::Basic, TransitionMotion::Cardinal},
  BuiltinEffect{"wipe", "Wipe", "Reveal the new wallpaper behind a moving edge.", 300, Wallpaper, EffectRenderer::Basic, TransitionMotion::Cardinal},
  BuiltinEffect{"dissolve", "Dissolve", "Reveal the new image through scattered pixels.", 300, Wallpaper, EffectRenderer::Basic, TransitionMotion::Fixed},
  BuiltinEffect{"sunlit-arcade", "Sunlit arcade", "Move through a sunlit, three-dimensional arcade.", 3100, Wallpaper, EffectRenderer::Studio, TransitionMotion::Fixed},
  BuiltinEffect{"slat-turn", "Spinning slats", "Rotate a set of slats to reveal the next image.", 3400, Wallpaper | Expansion, EffectRenderer::Studio, TransitionMotion::Fixed},
  BuiltinEffect{"photo-cutout", "Photo cutout", "Lift a scalloped photo cutout into colour.", 3400, Wallpaper, EffectRenderer::Studio, TransitionMotion::Fixed},
  BuiltinEffect{"arcane-anomaly", "The Anomaly", "Warp the image through an arcane distortion.", 1050, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"fractal-iris", "Fractal Iris", "Open a patterned, fractal iris.", 1100, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"ghostly-tear", "Ghostly Tear", "Tear through a ghostly, translucent veil.", 1200, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"rangoli-iris", "Rangoli Iris", "Reveal the image through a radial pattern.", 1200, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"witching-hour", "Witching Hour", "Transform the scene through a dark, shifting veil.", 1100, Wallpaper, EffectRenderer::Community, TransitionMotion::Cardinal},
  BuiltinEffect{"workspace-burn", "Burn", "Burn away the old wallpaper.", 1000, Wallpaper, EffectRenderer::Community, TransitionMotion::Cardinal},
  BuiltinEffect{"workspace-crt-scanline", "CRT Scanline", "Sweep across the scene with CRT scanlines.", 800, Wallpaper, EffectRenderer::Community, TransitionMotion::Vertical},
  BuiltinEffect{"workspace-dust-cloud", "Dust Cloud", "Disperse the wallpaper into a cloud of dust.", 1400, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"workspace-glitch-phase", "Glitch", "Break the scene into digital glitches.", 1100, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"workspace-iris", "Iris", "Open a circular aperture.", 1800, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"workspace-melt", "Melt", "Melt the old image away.", 1200, Wallpaper, EffectRenderer::Community, TransitionMotion::Cardinal},
  BuiltinEffect{"workspace-sand-collapse", "Sand Collapse", "Let the old image collapse like sand.", 1400, Wallpaper, EffectRenderer::Community, TransitionMotion::Falling},
  BuiltinEffect{"workspace-shatter", "Shatter", "Shatter the scene into falling fragments.", 1200, Wallpaper, EffectRenderer::Community, TransitionMotion::Falling},
  BuiltinEffect{"workspace-tile-gravity", "Tile Gravity", "Drop the wallpaper away as falling tiles.", 1400, Wallpaper, EffectRenderer::Community, TransitionMotion::Falling},
  BuiltinEffect{"workspace-transation-vhs-ripple", "VHS Ripple", "Distort the image in place with VHS tracking and colour separation.", 600, Wallpaper, EffectRenderer::Community, TransitionMotion::Fixed},
  BuiltinEffect{"workspace-transporter", "Transporter", "Beam the new wallpaper into view.", 1400, Wallpaper, EffectRenderer::Community, TransitionMotion::Vertical},
  BuiltinEffect{"workspace-venetian-blinds", "Venetian Blinds", "Open a set of horizontal blinds.", 1000, Wallpaper, EffectRenderer::Community, TransitionMotion::Vertical},
  BuiltinEffect{"unfold", "Unfold", "Open the selected shape into a full-size wallpaper.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"lift", "Lift", "Lift the selection out of the picker plane.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"drop", "Tile drop", "Drop surrounding pieces away.", 2200, Departure, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"spin", "Spin", "Rotate pieces as they move.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"scatter", "Scatter", "Scatter pieces outward from their original positions.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"fold", "Fold away", "Fold surrounding cards down and away.", 2200, Departure, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"slide-apart", "Slide apart", "Move surrounding pieces toward the screen edges.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
  BuiltinEffect{"peel", "Peel away", "Peel pieces away from the picker.", 2200, Departure | Expansion, EffectRenderer::Motion, TransitionMotion::Fixed},
};
inline constexpr const BuiltinEffect* builtinEffect(std::string_view id) {
  for(const auto& effect:builtinEffects)if(effect.id==id)return &effect;
  return nullptr;
}
inline constexpr bool supportsEffect(std::string_view id,EffectRole role) {
  const auto* effect=builtinEffect(id);return effect && (effect->roles & role);
}
inline constexpr std::string_view migratedEffect(std::string_view id) {
  if(id=="vine-plait" || id=="vampire-blood-wash" || id=="blood-sweep" || id=="workspace-noctalia-wave")return "crossfade";
  if(id=="workspace-wipe")return "wipe";
  return id;
}
inline constexpr auto transitionEffects=[] {
  constexpr auto count=[] {std::size_t n=0;for(const auto& e:builtinEffects)if(e.roles & Wallpaper)++n;return n;}();
  std::array<std::string_view,count> result{};std::size_t i=0;
  for(const auto& e:builtinEffects)if(e.roles & Wallpaper)result[i++]=e.id;
  return result;
}();
inline constexpr auto transitionLabels=[] {
  std::array<std::string_view,transitionEffects.size()> result{};
  for(std::size_t i=0;i<result.size();++i)result[i]=builtinEffect(transitionEffects[i])->name;
  return result;
}();
}
