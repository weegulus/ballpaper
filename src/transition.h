#pragma once
#include "transition_config.h"
#include "render/scene/custom_draw_node.h"
#include "render/core/async_texture_cache.h"
#include <optional>
namespace ballpaper {
class TransitionNode final : public CustomDrawNode {
public:
  TextureHandle current, previous;
  std::string mode = "cover", previousMode = "cover";
  TransitionConfig config;
  float progress = 1;
  bool transparentTarget = false; // Selection effects reveal the live scene through alpha.
  bool selectionExpansion = false; // Studio geometry carries one image over the live scene.
  bool opaqueStage = false; // Flatten the effect over black before fading a desktop overlay.
  void draw(RenderBackend&, const CustomDrawContext&) const override;
};
// Shared by the desktop and library preview. A failed decode keeps the last image.
class TransitionPlayer {
public:
  explicit TransitionPlayer(AsyncTextureCache& cache) : cache(cache) {}
  ~TransitionPlayer() { clear(); }
  void load(const std::string& path, const std::string& fit, const TransitionConfig& settings,
            int decodeSize, std::function<void(bool)> completion);
  void cancelPending();
  void clear();
  void configure(const TransitionConfig& settings);
  void advance(float milliseconds);
  void paint(TransitionNode& node) const;
  bool animating() const { return progress < 1; }
  bool loading() const { return pending.has_value(); }
  bool ready() const { return current.valid(); }
  std::function<void()> changed;
private:
  void finish();
  AsyncTextureCache& cache;
  std::optional<ImageDecodeRequest> active, previousRequest, pending;
  AsyncTextureCache::ReadySubscription subscription;
  TextureHandle current, previous;
  std::string mode = "cover", previousMode = "cover";
  TransitionConfig config;
  float progress = 1;
};
}
