#pragma once
#include "layer_config.h"
#include "transition_config.h"
#include "render/scene/custom_draw_node.h"
#include "render/core/texture_handle.h"
namespace ballpaper {
class SliceNode final : public CustomDrawNode {
public:
  TextureHandle texture;
  LayerConfig style;
  float sliceWidth = 0, slope = 0;
  float flatten = 0;
  float yaw = 0, depth = 0;
  std::string expansionEffect;
  float expansionProgress=0;
  void draw(RenderBackend& backend, const CustomDrawContext& context) const override;
};
}
