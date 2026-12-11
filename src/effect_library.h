#pragma once
#include "model.h"
#include "effect_catalog.h"
namespace ballpaper {
struct EffectDefinition {
  std::string id, name, description, shader;
  int duration = 300;
  bool enabled = true;
  unsigned roles = Wallpaper;
  bool supports(EffectRole role) const {return roles & role;}
  bool custom() const { return !shader.empty(); }
};
struct EffectLibrary {
  std::vector<EffectDefinition> effects;
  const EffectDefinition* find(std::string_view id) const;
  EffectDefinition* find(std::string_view id);
};
fs::path effectLibraryPath();
EffectLibrary loadEffectLibrary();
void saveEffectLibrary(const EffectLibrary&);
EffectDefinition readEffectImport(const fs::path&);
std::string addEffect(EffectLibrary&, EffectDefinition);
std::string effectName(std::string_view id);
}
