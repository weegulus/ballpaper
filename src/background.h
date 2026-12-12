#pragma once
#include "runtime.h"
#include "transition.h"
#include "render/scene/image_node.h"
#include "render/scene/rect_node.h"
#include "wayland/surface.h"
#include "core/timer_manager.h"
#include <optional>

struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;
namespace ballpaper {
class BackgroundShell final : public WaylandExtension {
public:
  explicit BackgroundShell(WaylandConnection&) {}
  void onGlobal(wl_registry*, std::uint32_t, std::string_view, std::uint32_t) override;
  void releaseGlobals() override;
  zwlr_layer_shell_v1* manager = nullptr;
};
class BackgroundSurface final : public Surface {
public:
  BackgroundSurface(WaylandConnection& connection, wl_output* output, bool interactive = false, bool foreground = false);
  ~BackgroundSurface() override;
  bool initialize() override;
  void releaseInput();
private:
  wl_output* output;
  bool interactive;
  bool foreground;
  zwlr_layer_surface_v1* layer = nullptr;
};
enum class WallpaperPresentation { Immediate, WorkspaceArrival, Background, Foreground, PickerHandoff };
class Background {
public:
  Background(Runtime& runtime, wl_output* output);
  ~Background();
  void apply(const std::string& path, const std::string& mode, std::function<void(bool)> completion, const std::string& picker = {}, WallpaperPresentation presentation = WallpaperPresentation::Foreground, int workspaceDuration = 300, const std::optional<TransitionConfig>& scheduled = {});
  void cancelPending();
  bool running() const { return surface.isRunning(); }
private:
  void layout();
  void presentTransition();
  void paint();
  struct Presentation;
  Runtime& runtime;
  wl_output* output;
  RectNode root;
  TransitionNode* image = nullptr;
  TransitionPlayer player;
  BackgroundSurface surface;
  std::unique_ptr<Presentation> presentation;
  // Deferred surface teardown must not outlive an output or a replaced background.
  std::shared_ptr<int> lifetime = std::make_shared<int>(0);
  unsigned presentationSerial = 0;
  Timer handoffTimer;
  std::function<void(bool)> handoffCompletion;
};
}
