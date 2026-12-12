#include "background.h"
#include "layer_config.h"
#include "core/deferred_call.h"
#include "wlr-layer-shell-client-protocol.h"
#include <algorithm>
#include <stdexcept>
#include <iostream>
#include <wayland-client.h>

namespace ballpaper {
void BackgroundShell::onGlobal(wl_registry* registry, std::uint32_t name, std::string_view interface, std::uint32_t version) {
  if (interface == zwlr_layer_shell_v1_interface.name && !manager)
    manager = static_cast<zwlr_layer_shell_v1*>(wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, std::min(version, 4U)));
}
void BackgroundShell::releaseGlobals() {
  if (manager) {
    if (zwlr_layer_shell_v1_get_version(manager) >= 3) zwlr_layer_shell_v1_destroy(manager);
    else wl_proxy_destroy(reinterpret_cast<wl_proxy*>(manager));
    manager = nullptr;
  }
}
BackgroundSurface::BackgroundSurface(WaylandConnection& connection, wl_output* output, bool interactive, bool foreground)
    : Surface(connection), output(output), interactive(interactive), foreground(foreground) {}
BackgroundSurface::~BackgroundSurface() {
  if (layer) zwlr_layer_surface_v1_destroy(layer);
  destroySurface();
}
void BackgroundSurface::releaseInput() {
  interactive=false;
  if(layer)zwlr_layer_surface_v1_set_keyboard_interactivity(layer,ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
  setInputRegion({});
  wl_surface_commit(m_surface);
}
bool BackgroundSurface::initialize() {
  auto* shell = m_connection.extension<BackgroundShell>().manager;
  if (!shell || !createWlSurface()) return false;
  if (const auto* info = m_connection.findOutputByWl(output)) {
    setBufferScale(info->scale);
    setConfiguredScaleNumerator(info->configuredScaleNumerator);
  }
  if (output) m_connection.registerSurfaceOutput(m_surface, output);
  layer = zwlr_layer_shell_v1_get_layer_surface(shell, m_surface, output,
    (interactive || foreground) ? ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND,
    interactive ? "ballpaper-slices" : foreground ? "ballpaper-transition" : "ballpaper");
  if (!layer) return false;
  static const zwlr_layer_surface_v1_listener listener{
    .configure = [](void* data, zwlr_layer_surface_v1* layer, std::uint32_t serial, std::uint32_t w, std::uint32_t h) {
      auto& self = *static_cast<BackgroundSurface*>(data);
      zwlr_layer_surface_v1_ack_configure(layer, serial);
      if (w && h) {
        if (self.interactive) self.setInputRegion({{0, 0, static_cast<int>(w), static_cast<int>(h)}});
        self.onConfigure(w, h);
      }
    },
    .closed = [](void* data, zwlr_layer_surface_v1*) { static_cast<BackgroundSurface*>(data)->setRunning(false); }
  };
  zwlr_layer_surface_v1_add_listener(layer, &listener, this);
  zwlr_layer_surface_v1_set_anchor(layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
    | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
  zwlr_layer_surface_v1_set_size(layer, 0, 0);
  zwlr_layer_surface_v1_set_exclusive_zone(layer, -1);
  zwlr_layer_surface_v1_set_keyboard_interactivity(layer, interactive
    ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
  if (!interactive) setInputRegion({});
  setOpaque(!interactive && !foreground); setRunning(true);
  wl_surface_commit(m_surface);
  return true;
}
struct Background::Presentation {
  Node root;
  TransitionNode* image = nullptr;
  BackgroundSurface surface;
  float elapsed = 0;
  Presentation(Runtime& runtime, wl_output* output) : surface(runtime.connection, output, false, true) {
    auto node = std::make_unique<TransitionNode>(); image = node.get(); root.addChild(std::move(node));
    surface.setRenderContext(&runtime.renderer); surface.setSceneRoot(&root);
    surface.setConfigureCallback([this](auto, auto) { layout(); });
    surface.setScaleChangedCallback([this](float) { layout(); });
  }
  ~Presentation() { surface.setSceneRoot(nullptr); }
  void layout() {
    root.setSize(surface.width(), surface.height()); image->setSize(surface.width(), surface.height());
    surface.requestRedraw();
  }
};
Background::Background(Runtime& runtime, wl_output* output)
    : runtime(runtime), output(output), player(runtime.textures), surface(runtime.connection, output) {
  root.setStyle({.fill = rgbHex(0x101218)}); root.setClipChildren(true);
  auto node = std::make_unique<TransitionNode>(); image = node.get(); root.addChild(std::move(node));
  surface.setRenderContext(&runtime.renderer); surface.setSceneRoot(&root);
  surface.holdFirstFrameUntil([this] { return player.ready(); });
  surface.setConfigureCallback([this](auto, auto) { layout(); });
  surface.setScaleChangedCallback([this](float) { layout(); });
  player.changed = [this] { paint(); };
  surface.setFrameTickCallback([this](float dt) { if (!presentation && !handoffCompletion) player.advance(dt); });
  if (!surface.initialize()) throw std::runtime_error("Compositor does not provide a usable background layer surface");
}
Background::~Background() { handoffTimer.stop();lifetime.reset(); presentation.reset(); player.changed = {}; surface.setSceneRoot(nullptr); }
void Background::paint() {
  if (presentation) {
    // Install the final desktop immediately. Only the foreground copy animates,
    // so fading it reveals the same image beneath the user's windows.
    player.paint(*presentation->image);
    if (image->current.id != presentation->image->current.id || image->mode != presentation->image->mode || image->progress != 1) {
      player.paint(*image); image->progress = 1; image->previous = {}; image->config.effect = "instant";
      // An occluded background may have a suspended frame callback. Commit its
      // new image now, rather than waiting until the overlay reveals it.
      surface.requestRedraw(); surface.renderNow();
    }
    presentation->surface.requestRedraw(); presentation->surface.requestFrameTick();
  } else {
    player.paint(*image); surface.requestRedraw();
    if (player.animating()) surface.requestFrameTick();
  }
  if (!player.animating()) runtime.textures.trimUnused();
  if (!player.animating() && handoffCompletion) {
    handoffTimer.stop();
    surface.renderNow();
    auto completion=std::move(handoffCompletion);handoffCompletion={};completion(true);
  }
}
void Background::presentTransition() {
  ++presentationSerial;
  presentation = std::make_unique<Presentation>(runtime, output);
  player.paint(*presentation->image);
  presentation->image->opaqueStage = true;
  const auto settings = presentation->image->config;
  presentation->surface.setFrameTickCallback([this, settings](float dt) {
    auto& p = *presentation;
    p.elapsed += std::max(0.0F, dt);
    player.advance(dt);
    const float start = settings.duration * settings.revealStart / 100.0F;
    const float t = std::clamp((p.elapsed - start) / settings.revealDuration, 0.0F, 1.0F);
    p.root.setOpacity(1 - t * t * (3 - 2 * t));
    p.surface.requestRedraw();
    if (t < 1 || player.animating()) p.surface.requestFrameTick();
    else {
      const auto serial = presentationSerial;
      DeferredCall::callLater([this, alive = std::weak_ptr<int>(lifetime), serial] {
        if (alive.expired() || serial != presentationSerial) return;
        presentation.reset(); runtime.textures.trimUnused();
      });
    }
  });
  if (!presentation->surface.initialize()) presentation.reset();
}
void Background::apply(const std::string& path, const std::string& fit, std::function<void(bool)> completion, const std::string& picker, WallpaperPresentation mode, int workspaceDuration, const std::optional<TransitionConfig>& scheduled) {
  // Library/Wallhaven selections present the saved transition above the app.
  // CLI applies stay quiet; layer pickers submit their own immediate/handoff mode.
  if(mode==WallpaperPresentation::Foreground && picker.empty())mode=WallpaperPresentation::Immediate;
  handoffTimer.stop();handoffCompletion={};
  if(mode!=WallpaperPresentation::Foreground){++presentationSerial;presentation.reset();}
  TransitionConfig settings;
  try {
    settings = mode==WallpaperPresentation::Background && scheduled ? *scheduled : loadTransitionConfig(mode==WallpaperPresentation::Foreground ? TransitionUse::Library : TransitionUse::Schedule);

  }
  catch (const std::exception& e) { std::cerr << "ballpaper: " << e.what() << "; using default transition\n"; }
  // Workspace arrivals use their own quiet crossfade, independent of
  // the configured wallpaper effect used for timed rotation.
  if(mode==WallpaperPresentation::WorkspaceArrival || mode==WallpaperPresentation::PickerHandoff) {
    settings=TransitionConfig{};settings.duration=workspaceDuration;
    if(!workspaceDuration)settings.effect="instant";
  }
  // Restoring a saved assignment must not cover the user's windows at startup.
  if (mode==WallpaperPresentation::Immediate) settings.effect = "instant";
  player.load(path, fit, settings, 0, [this, mode, completion = std::move(completion)](bool success) {
    if (success) {
      if (mode==WallpaperPresentation::Foreground && player.animating()) presentTransition();
      else { ++presentationSerial; presentation.reset(); }
      if(mode==WallpaperPresentation::PickerHandoff && player.animating()) {
        handoffCompletion=std::move(completion);
        // Background frame callbacks can stop under an opaque window. Drive this
        // finite handoff by elapsed time and commit it even while occluded.
        handoffTimer.startRepeating(std::chrono::milliseconds(16),[this,last=std::chrono::steady_clock::now()]() mutable {
          const auto now=std::chrono::steady_clock::now();
          const float elapsed=std::chrono::duration<float,std::milli>(now-last).count();last=now;
          player.advance(elapsed);surface.renderNow();
        });
        paint();surface.renderNow();return;
      }
      if (mode==WallpaperPresentation::Immediate) {
        // A picker owns the foreground animation. Commit the settled desktop
        // before acknowledging it, even when its frame callback is occluded.
        paint(); surface.renderNow();
      }
    }
    completion(success);
  });
}
void Background::cancelPending() { handoffTimer.stop();handoffCompletion={};player.cancelPending(); }
void Background::layout() {
  root.setSize(surface.width(), surface.height()); image->setSize(surface.width(), surface.height());
  surface.requestRedraw();
}
}
