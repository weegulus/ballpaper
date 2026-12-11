#pragma once
#include "render/scene/custom_draw_node.h"
#include "render/core/color.h"
namespace ballpaper {
// Samples the application's framebuffer; desktop pixels remain compositor-owned.
class GlassNode final : public CustomDrawNode {
public:
  bool glass = true, selected = false, hovered = false, pressed = false, destructive = false;
  bool tintFallback = false;
  float frosting = 50;
  // Panels replace the underlying fill so nested surfaces keep one opacity.
  bool surface = false;
  float surfaceOpacity = 1, cornerRadius = 10;
  Color base=rgba(.145F,.165F,.188F), sheen=rgba(.72F,.78F,.85F);
  Color accent=rgba(.918F,.773F,.608F), error=rgba(.894F,.588F,.569F);
  void draw(RenderBackend&, const CustomDrawContext&) const override;
};
struct GlassControl {
  GlassNode* body;
  bool selected = false, hovered = false, pressed = false, destructive = false;
};
inline void styleGlass(GlassControl& c, bool glass, float frosting, bool tintFallback=false) {
  c.body->glass = glass; c.body->frosting = frosting;
  c.body->tintFallback = tintFallback;
  c.body->selected = c.selected; c.body->hovered = c.hovered;
  c.body->pressed = c.pressed; c.body->destructive = c.destructive; c.body->markPaintDirty();
}
}
