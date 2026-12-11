#include "slices.h"
#include "buckets.h"
#include "slice_node.h"
#include "selection_timing.h"
#include "carousel.h"
#include "gallery.h"
#include "background.h"
#include "process.h"
#include "core/deferred_call.h"
#include "core/timer_manager.h"
#include "colour_picker.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <iostream>
#include <numeric>
#include <linux/input-event-codes.h>
#include <wayland-client-protocol.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ballpaper {
namespace {
// A selection is a wallpaper identity, shared by keyboard and pointer input.
// Animation never changes selection; only explicit input advances the carousel.
class Slices {
public:
  Slices(std::vector<Item> library, std::string output, LayerConfig config, ApplyWallpaper apply, std::string bucket)
      : items(std::move(library)), display(output), bucket(std::move(bucket)), target(output.empty()?"*":std::move(output)), config(std::move(config)), applyWallpaper(std::move(apply)),
        surface(runtime.connection, findOutput(), true) {
    gallery.layer = true;
    gallery.allowOverflow = true;
    gallery.setView(static_cast<GalleryView>(std::ranges::find(galleryIds, this->config.view)-galleryIds.begin()));
    gallery.changed = [this] {
      if(galleryNode)galleryNode->markPaintDirty();
      surface.requestRedraw();
      if(gallery.moving())surface.requestFrameTick();
    };
    if(!sliceView())gallery.setItems(items);
    order.resize(items.size()); std::iota(order.begin(), order.end(), 0);
    root.setStyle({.fill = {0, 0, 0, 0}, .border = {0, 0, 0, 0}, .fillMode = FillMode::None}); root.setClipChildren(true);
    surface.setRenderContext(&runtime.renderer); surface.setSceneRoot(&root);
    surface.holdFirstFrameUntil([this] {
      return sliceView() ? !panels.empty() && readyAt(motion.position) : gallery.ready();
    });
    surface.setConfigureCallback([this](auto, auto) { rebuild(); });
    surface.setScaleChangedCallback([this](float) { rebuild(); });
    surface.setOutputChangedCallback([this](wl_output* output) {
      if (const auto* info = runtime.connection.findOutputByWl(output)) display = info->connectorName;
    });
    surface.setFrameTickCallback([this](float elapsed) { animate(elapsed); });
    surface.setPrepareFrameCallback([this](bool,bool) {
      if(!sliceView() && departure==Departure::Idle)updateGalleryInput();
    });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    if (!surface.initialize()) throw std::runtime_error("This compositor cannot create a wallpaper selection layer");
    refreshBorderTheme();themeColourTimer.startRepeating(std::chrono::seconds(1),[this]{if(refreshBorderTheme())rebuild();});
  }
  ~Slices() {
    themeColourTimer.stop();
    gallery.changed = {};
    alive = false;
    departurePlayer.clear();
    if (worker.valid()) worker.wait();
    runtime.connection.setKeyboardEventCallback({}); runtime.connection.setPointerEventCallback({});
    surface.setSceneRoot(nullptr); releasePanels();
  }
  SelectorExit run() { runtime.run([this] { return running && surface.isRunning(); }); return exit; }
  std::string viewId() const {return std::string(galleryIds[static_cast<int>(gallery.view)]);}
private:
  struct Panel {
    std::size_t item;
    SliceNode* node = nullptr;
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    bool loaded = false;
    float width = 0, center = 0;
    long long index = 0;
  };
  Runtime runtime;
  Timer themeColourTimer;
  std::vector<Item> items;
  std::vector<std::size_t> order;
  std::string display, bucket;
  // Surface placement must not narrow an all-display wallpaper assignment.
  const std::string target;
  LayerConfig config;
  ApplyWallpaper applyWallpaper;
  BackgroundSurface surface;
  RectNode root;
  Gallery gallery{runtime.textures};
  GalleryNode* galleryNode = nullptr;
  float pointerX=0,pointerY=0,hoverX=-1000,hoverY=-1000;
  bool sliceView() const { return gallery.view==GalleryView::Slices; }
  void switchView(GalleryView view) {
    if(busy || gallery.view==view)return;
    releasePanels();galleryNode=nullptr;
    gallery.style=config.layouts[static_cast<int>(view)];gallery.setView(view);gallery.setItems(sliceView()?std::vector<Item>{}:items);
    gallery.select(selected,false);
    config.view=std::string(galleryIds[static_cast<int>(view)]);
    // Remember this choice for the bucket actually shown, including workspace overrides.
    try {changeBuckets({{"action","picker"},{"bucket",bucket},{"view",config.view}});}
    catch(const std::exception& e){std::cerr<<"ballpaper: "<<e.what()<<'\n';}
    const auto found=std::find(order.begin(),order.end(),selected);
    selection=found==order.end()?0:found-order.begin();motion={static_cast<double>(selection),0};
    if(sliceView() && !order.empty())selected=itemAt(selection);
    heldArrow=0;repeatingArrow=false;hoverZone=99;pointerOnSlice=false;
    hoverX=hoverY=-1000;rebuild();
  }
  std::vector<std::unique_ptr<Panel>> panels;
  std::size_t selected = 0;
  long long selection = 0;
  CarouselMotion motion;
  float small = 0, gap = 0;
  int half = 2, decodeSize = 1024;
  std::uint32_t heldArrow = 0;
  bool repeatingArrow = false;
  std::atomic_bool alive = true;
  bool running = true, busy = false;
  SelectorExit exit = SelectorExit::Closed;
  std::future<void> worker;
  std::uint32_t pointerSerial = 0;
  ScrollInput browseWheel;
  ScrollInput gridWheel;
  float bandHeight = 0, bandTop = 0, slope = 0;
  int hoverZone = 99;
  bool pointerOnSlice = false;
  enum class Departure { Idle, Loading, Moving, Installing, Revealing };
  Departure departure=Departure::Idle;
  TransitionPlayer departurePlayer{runtime.textures};
  TransitionNode* settledNode=nullptr;
  SliceNode* departingSlice=nullptr;
  std::chrono::steady_clock::time_point departureStarted;
  float departureElapsed=0,departureDuration=2200,revealDuration=900;
  int fullscreenHold=300;
  float expansionDuration=2200;
  std::string expansionEffect;
  bool wallpaperInstalled=false;

  void restorePicker() {
    departure=Departure::Idle;busy=false;departureElapsed=0;wallpaperInstalled=false;
    settledNode=nullptr;departingSlice=nullptr;root.setOpacity(1);gallery.cancelDeparture();
    // Rebuild from the retained thumbnail cache, including any unreadable
    // neighbours whose removal was deferred while the selection was departing.
    releasePanels();
    departurePlayer.clear();rebuild();
  }

  wl_output* findOutput() {
    if (display.empty()) return nullptr; // Compositor chooses the active output.
    for (const auto& output : runtime.connection.outputs()) if (output.connectorName == display) return output.output;
    throw std::runtime_error("Output not found: " + display);
  }
  void releasePanels() {
    galleryNode = nullptr;
    for (auto& panel : panels) { panel->subscription.disconnect(); runtime.textures.release(panel->request); }
    panels.clear();
    while (!root.children().empty()) root.removeChild(root.children().back().get());
  }
  std::size_t itemAt(long long index) const {
    const auto count = static_cast<long long>(order.size());
    return order[(index % count + count) % count];
  }
  void updateGalleryInput() {
    const auto [top,bottom]=gallery.verticalBounds();
    const int start=std::max(0,static_cast<int>(std::floor(bandTop+top)));
    const int end=std::min(static_cast<int>(surface.height()),static_cast<int>(std::ceil(bandTop+bottom)));
    surface.setInputRegion({{0,start,static_cast<int>(surface.width()),std::max(0,end-start)}});
  }
  void rebuild() {
    if(departure==Departure::Moving){restorePicker();return;}
    if(departure==Departure::Installing || departure==Departure::Revealing) {
      root.setSize(surface.width(),surface.height());
      if(settledNode)settledNode->setSize(surface.width(),surface.height());
      // Releasing keyboard focus may produce another configure. Keep the live
      // selection scene: unlike the legacy handoff it has no settledNode.
      surface.requestRedraw();return;
    }
    if (order.empty()) { running = false; std::cerr << "ballpaper: No decodable wallpapers in this folder\n"; return; }
    root.setSize(surface.width(), surface.height());
    const auto& style=config.layouts[static_cast<int>(gallery.view)];
    gallery.style=style;
    gallery.displayAspect=static_cast<float>(surface.width())/surface.height();
    bandHeight = surface.height() * (sliceView()?config.height:style.height) / 100;
    bandTop = (surface.height() - bandHeight) * (sliceView()?config.position:style.position) / 100;
    surface.setInputRegion({{0, static_cast<int>(std::floor(bandTop)), static_cast<int>(surface.width()),
      static_cast<int>(std::ceil(bandTop+bandHeight)-std::floor(bandTop))}});
    if(!sliceView()) {
      gallery.setSize(surface.width(),bandHeight,config.angle,surface.effectiveBufferScale());
      if(!galleryNode){auto node=std::make_unique<GalleryNode>(gallery);galleryNode=node.get();root.addChild(std::move(node));}
      galleryNode->setPosition(0,bandTop);galleryNode->setSize(surface.width(),bandHeight);
      updateGalleryInput();
      galleryNode->markPaintDirty();surface.requestRedraw();
      if(gallery.moving())surface.requestFrameTick();
      return;
    }
    slope = std::tan(config.angle * 3.14159265F / 180);
    gap = config.gap * std::sqrt(1 + slope * slope);
    half = static_cast<int>(std::min<std::size_t>(5, order.size()) / 2);
    const int visible = half * 2 + 1;
    small = std::max(1.0F, (surface.width() + std::abs(slope) * bandHeight - gap * (visible - 1)) / (visible + 1.4F));
    const int size = static_cast<int>(std::clamp(std::max(bandHeight * 2,
      small * 2.4F + std::abs(slope) * bandHeight) * surface.effectiveBufferScale(), 512.0F, 4096.0F));
    if (size != decodeSize) { releasePanels(); decodeSize = size; }
    ensurePanels(motion.position);
    place();
    if (motion.moving(selection)) surface.requestFrameTick();
  }
  Panel* findPanel(long long index) const {
    for (const auto& panel : panels) if (panel->index == index) return panel.get();
    return nullptr;
  }
  void ensurePanels(double next) {
    // Decode further ahead of travel and prioritise nearby images. Preserve the
    // trailing cache so reversing direction does not immediately reload the same files.
    const auto first = static_cast<long long>(std::floor(std::min(next, motion.position))) - half - (selection < motion.position ? 6 : 2);
    const auto last = static_cast<long long>(std::ceil(std::max(next, motion.position))) + half + (selection > motion.position ? 6 : 2);
    std::vector<long long> missing;
    for (auto index = first; index <= last; ++index) if (!findPanel(index)) missing.push_back(index);
    std::sort(missing.begin(), missing.end(), [next](auto a, auto b) { return std::abs(a - next) < std::abs(b - next); });
    for (auto index : missing) {
      auto panel = std::make_unique<Panel>(); panel->index = index; panel->item = itemAt(index);
      auto node = std::make_unique<SliceNode>(); panel->node = node.get(); node->style = config;
      root.addChild(std::move(node));
      panel->request = ImageDecodeRequest{.path = items[panel->item].path, .targetSize = decodeSize, .mipmap = true};
      panel->request.generation = runtime.textures.generation(panel->request.path);
      runtime.textures.acquire(panel->request);
      auto* stable = panel.get();
      panel->subscription = runtime.textures.subscribeReady(panel->request, [this, stable](TextureHandle texture) {
        stable->loaded = texture.valid();
        if (texture.valid()) {
          stable->node->texture = texture; stable->node->markPaintDirty(); surface.requestRedraw();
          if (motion.moving(selection)) surface.requestFrameTick();
        } else {
          const auto failed = stable->item;
          DeferredCall::callLater([this, failed] {
            if (!alive || busy || !sliceView() || std::find(order.begin(), order.end(), failed) == order.end()) return;
            std::cerr << "ballpaper: Skipping unreadable wallpaper: " << items[failed].path << '\n';
            std::erase(order, failed);
            releasePanels();
            if (!order.empty()) {
              auto found = std::find(order.begin(), order.end(), selected);
              selection = found == order.end() ? 0 : found - order.begin();
              selected = itemAt(selection); motion = {static_cast<double>(selection), 0};
            }
            rebuild();
          });
        }
      });
      panels.push_back(std::move(panel));
    }
    std::erase_if(panels, [&](auto& panel) {
      if (panel->index >= first && panel->index <= last) return false;
      panel->subscription.disconnect(); runtime.textures.release(panel->request); root.removeChild(panel->node);
      return true;
    });
    // Keep reversals warm without retaining hundreds of megabytes at large scales.
    const auto spare = std::clamp<std::size_t>((64 * 1024 * 1024) / (std::size_t(decodeSize) * decodeSize * 4), 2, 24);
    runtime.textures.trimUnused(spare);
  }
  bool readyAt(double position) const {
    const auto base = static_cast<long long>(std::floor(position));
    for (auto index = base - half - 1; index <= base + half + 2; ++index) {
      const auto geometry = carouselSlice(index, position, surface.width() / 2, small, gap);
      const float extent = geometry.width + std::abs(slope) * bandHeight;
      if (geometry.center + extent / 2 <= 0 || geometry.center - extent / 2 >= surface.width()) continue;
      const auto* panel = findPanel(index);
      if (!panel || !panel->loaded) return false;
    }
    return true;
  }
  void place() {
    for (auto& panel : panels) {
      const auto geometry = carouselSlice(panel->index, motion.position, surface.width() / 2, small, gap);
      panel->center = geometry.center; panel->width = geometry.width;
      const float extent = panel->width + std::abs(slope) * bandHeight;
      panel->node->setPosition(panel->center - extent / 2, bandTop);
      panel->node->setSize(extent, bandHeight);
      panel->node->sliceWidth = panel->width; panel->node->slope = slope; panel->node->markPaintDirty();
    }
    surface.requestRedraw();
  }
  void paintDeparture(float elapsed) {
    const float departureProgress=std::min(1.F,elapsed/departureDuration);
    const float expansionProgress=std::min(1.F,elapsed/expansionDuration);
    if(sliceView()) {
      const auto expansion=departureMotion(expansionEffect,GalleryView::Slices);
      for(auto& panel:panels) {
        const bool chosen=panel->node==departingSlice;
        GalleryCard source;source.index=panel->item;source.x=panel->center;source.y=bandTop+bandHeight/2;
        source.width=panel->width+std::abs(slope)*bandHeight;source.height=bandHeight;
        source.shape=1;source.slope=slope;source.sliceWidth=panel->width;source.radius=config.radius;
        const auto card=chosen?departingCard(source,expansion,true,expansionProgress,surface.width(),surface.height()):
          departingEffectCard(source,config.layouts[0].departureEffect,GalleryView::Slices,departureProgress,surface.width(),surface.height());
        auto& node=*panel->node;
        node.setPosition(card.x-card.width/2,card.y-card.height/2);node.setSize(card.width,card.height);
        node.setRotation(card.rotation);node.setOpacity(card.alpha);node.yaw=card.yaw;node.depth=card.depth;
        node.slope=card.slope;node.sliceWidth=card.sliceWidth;node.style.radius=card.radius;
        node.style.borderWidth=config.borderWidth*(1-card.unfold);node.flatten=card.unfold;
        node.expansionEffect=chosen?expansionEffect:"";node.expansionProgress=expansionProgress;
        node.markPaintDirty();
      }
    } else gallery.setDepartureProgress(departureProgress,expansionProgress);
  }
  void animate(float elapsed) {
    if(departure!=Departure::Idle) {
      if(departure==Departure::Moving) {
        // Surface deltas can include the time spent idle before the click.
        // Anchor this one-shot animation to activation, not the last picker frame.
        departureElapsed=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-departureStarted).count();
        const float t=std::min(1.F,departureElapsed/SelectionTiming{departureDuration,expansionDuration,float(fullscreenHold),revealDuration}.movingDuration());
        paintDeparture(departureElapsed);
        if(t>=1) {
          // Keep the full selected image over the desktop while installing it.
          for(auto& panel:panels)panel->node->setVisible(false);
          if(galleryNode)galleryNode->setVisible(false);
          auto node=std::make_unique<TransitionNode>();settledNode=node.get();
          departurePlayer.paint(*node);node->opaqueStage=true;node->setSize(surface.width(),surface.height());root.addChild(std::move(node));
          departure=Departure::Installing;departureStarted=std::chrono::steady_clock::now();wallpaperInstalled=false;submitWallpaper(false);
        }
        surface.requestRedraw();surface.requestFrameTick();
      } else if(departure==Departure::Installing) {
        if(!wallpaperInstalled)return;
        // Let the fullscreen image register before bringing the windows back.
        if(std::chrono::steady_clock::now()-departureStarted>=std::chrono::milliseconds(fullscreenHold)) {
          departure=Departure::Revealing;departureStarted=std::chrono::steady_clock::now();surface.releaseInput();
        }
        surface.requestRedraw();surface.requestFrameTick();
      } else if(departure==Departure::Revealing) {
        departureElapsed=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-departureStarted).count();
        const float t=std::min(1.F,departureElapsed/revealDuration);
        root.setOpacity(1-t*t*(3-2*t));
        surface.requestRedraw();
        if(t>=1)running=false;else surface.requestFrameTick();
      }
      return;
    }
    if(!sliceView()) {
      if(gallery.advance(elapsed)) {galleryNode->markPaintDirty();surface.requestRedraw();}
      if(gallery.moving())surface.requestFrameTick();
      return;
    }
    if (!motion.moving(selection)) return;
    ensurePanels(motion.position);
    // Move only toward a fully loaded resting position. This gives the spring room
    // to decelerate before missing content reaches the edge, rather than freezing there.
    long long available = selection;
    if (!readyAt(selection)) {
      const int direction = selection > motion.position ? 1 : -1;
      available = direction > 0 ? static_cast<long long>(std::floor(motion.position))
                                : static_cast<long long>(std::ceil(motion.position));
      for (auto candidate = available + direction; direction > 0 ? candidate <= selection : candidate >= selection; candidate += direction) {
        if (!readyAt(candidate)) break;
        available = candidate;
      }
    }
    auto next = motion; next.advance(available, elapsed);
    if (!readyAt(next.position)) {
      motion.velocity = 0;
      // A reversal can still be carrying velocity toward an unloaded edge. Retry
      // with the velocity cleared; later texture callbacks wake a genuinely blocked move.
      if (readyAt(available) && motion.position != available) surface.requestFrameTick();
      return;
    }
    motion = next; place();
    if (motion.moving(available)) surface.requestFrameTick();
  }
  void select(long long index) {
    if (busy || index == selection || order.size() < 2) return;
    selection = index; selected = itemAt(index);
    surface.requestFrameTick();
  }
  void gallerySelect(std::size_t index) {
    if(busy || items.empty())return;
    if(gallery.view==GalleryView::Fan)gallery.setHover({});
    if(index==selected && gallery.view!=GalleryView::Fan)return;
    selected=index;gallery.select(selected);surface.requestFrameTick();
  }
  void focusFromPointer(std::size_t index) {
    if(gallery.view!=GalleryView::Fan){gallerySelect(index);return;}
    if(busy || index>=items.size())return;
    selected=index;gallery.focus(index);
  }
  void step(int direction) {
    if(!sliceView()) {
      if(!items.empty())gallerySelect(gallery.navigationTarget(direction));
    } else if (!order.empty()) select(selection + direction);
  }
  void scrollBrowse(const PointerEvent& event) {
    if(event.axis!=0)return;
    const bool smooth=event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS;
    const double lines=event.axisLines?event.axisLines:event.axisValue/(smooth?40.0:15.0);
    const int steps=browseWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
    if(!steps)return;
    const int direction=steps>0?1:-1;
    if(sliceView()) {
      if(motion.velocity*direction<0)motion.velocity=0;
      select(carouselRepeatTarget(motion.position,direction));
    } else selected=gallery.browseWheel(direction);
    surface.requestFrameTick();
  }
  void activate() {
    if (busy || order.empty()) return;
    if (display.empty()) { std::cerr << "ballpaper: Waiting for the layer's display to be identified\n"; return; }
    busy = true;
    if(isVideo(items[selected].path)){submitWallpaper(true);return;}
    departure=Departure::Loading;
    TransitionConfig settings;
    try {settings=loadTransitionConfig();}catch(const std::exception& e){std::cerr<<"ballpaper: "<<e.what()<<'\n';}
    const auto& style=config.layouts[static_cast<int>(gallery.view)];
    departureDuration=style.departureDuration;fullscreenHold=style.fullscreenHold;
    expansionDuration=style.expansionDuration;
    expansionEffect=style.expansionEffect=="default"?std::string(defaultMotion(gallery.view)):style.expansionEffect;
    revealDuration=settings.revealDuration;
    settings.effect="instant";
    departurePlayer.load(items[selected].path,"cover",settings,0,[this](bool success) {
      if(!success){std::cerr<<"ballpaper: Could not decode selected wallpaper\n";restorePicker();return;}
      TransitionNode full;departurePlayer.paint(full);
      if(sliceView()) {
        // Capture the visible instance nearest the focus, including an in-flight carousel.
        Panel* chosen=nullptr;
        for(auto& panel:panels)if(panel->item==selected && panel->loaded &&
          (!chosen || std::abs(panel->center-surface.width()/2.F)<std::abs(chosen->center-surface.width()/2.F)))chosen=panel.get();
        if(!chosen){restorePicker();return;}
        departingSlice=chosen->node;
        departingSlice->texture=full.current;
        auto node=root.removeChild(departingSlice);root.addChild(std::move(node));
      } else {
        if(!gallery.beginDeparture(bandTop,surface.height(),full.current)){restorePicker();return;}
        galleryNode->setPosition(0,0);galleryNode->setSize(surface.width(),surface.height());
      }
      departureElapsed=0;departureStarted=std::chrono::steady_clock::now();departure=Departure::Moving;surface.requestFrameTick();surface.requestRedraw();
    });
  }
  void submitWallpaper(bool present) {
    const auto path=items[selected].path;
    const auto output=target;
    // Install beneath the opaque fullscreen selection before revealing windows.
    const int handoffDuration=0;
    worker = std::async(std::launch::async, [this, path, output, picker=config.view, present, handoffDuration] {
      std::string error;
      try { applyWallpaper(path, output, alive,picker,present,handoffDuration); }
      catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, error, present] {
        if (!alive) return;
        if (error.empty()) {
          if(present){busy=false;running=false;}
          else {wallpaperInstalled=true;surface.requestFrameTick();}
        } else {std::cerr << "ballpaper: " << error << '\n';restorePicker();}
      });
    });
  }
  void keyboard(const KeyboardEvent& event) {
    if (event.preedit) return;
    if (!event.pressed) {
      if (heldArrow && event.key == heldArrow) {
        heldArrow = 0;
        if (repeatingArrow && !busy) {
          if(sliceView())select(motion.stopRepeating());
          else selected=gallery.stopRepeating();
          surface.requestFrameTick();
        }
        repeatingArrow = false;
      }
      return;
    }
    if (event.sym == XKB_KEY_F2 || event.sym == XKB_KEY_F3 || event.sym == XKB_KEY_F4) {
      if (!busy) {
        exit = event.sym == XKB_KEY_F4 ? SelectorExit::Effects : event.sym == XKB_KEY_F3 ? SelectorExit::Appearance : SelectorExit::Settings;
        running = false;
      }
      return;
    }
    if (event.sym == XKB_KEY_Escape) {
      if(departure==Departure::Loading || departure==Departure::Moving){restorePicker();return;}
      if(!busy)running=false;
      return;
    }
    if(busy)return;
    if (event.sym == XKB_KEY_Return || event.sym == XKB_KEY_KP_Enter) { activate(); return; }
    if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8){switchView(static_cast<GalleryView>(event.sym-XKB_KEY_1));return;}
    if(event.sym==XKB_KEY_g || event.sym==XKB_KEY_Tab){switchView(static_cast<GalleryView>((static_cast<int>(gallery.view)+1)%galleryIds.size()));return;}
    int direction = event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Up || event.sym == XKB_KEY_z || event.sym == XKB_KEY_Z ? -1
      : event.sym == XKB_KEY_Right || event.sym == XKB_KEY_Down || event.sym == XKB_KEY_x || event.sym == XKB_KEY_X ? 1 : 0;
    if(!sliceView()) {
      if((gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex) && (event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down))direction*=gallery.columns();
      if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Page_Down)direction=(event.sym==XKB_KEY_Page_Up?-1:1)*gallery.capacity();
    }
    if (direction) {
      if (event.repeat) {
        if (heldArrow == event.key) {
          repeatingArrow = true;
          if(sliceView())select(carouselRepeatTarget(motion.position, direction));
          else gallerySelect(gallery.repeatTarget(direction));
        }
      } else {
        // Changing held direction also discards auto-repeat's short look-ahead.
        if (repeatingArrow) {
          if(sliceView())selection = static_cast<long long>(std::round(motion.position));
          else selected=gallery.stopRepeating();
        }
        heldArrow = event.key; repeatingArrow = false; step(direction);
      }
    }
    hoverZone = 99;
    if (pointerSerial) runtime.connection.hideCursor(pointerSerial);
  }
  void pointer(const PointerEvent& event) {
    if (event.surface != surface.wlSurface()) return;
    if(busy)return;
    if(!sliceView()) {
      if(event.type==PointerEvent::Type::Enter)pointerSerial=event.serial;
      if(event.type==PointerEvent::Type::Leave){hoverX=hoverY=-1000;gallery.setHover({});return;}
      if(event.type==PointerEvent::Type::Enter || event.type==PointerEvent::Type::Motion) {
        pointerX=event.sx;pointerY=event.sy;
        if(pointerSerial)runtime.connection.setCursorShape(pointerSerial,1);
        // Mapping a layer under a stationary pointer is not a browse gesture.
        // In particular Niri delivers Enter immediately when the layer maps.
        if(event.type==PointerEvent::Type::Enter){hoverX=pointerX;hoverY=pointerY;return;}
        if(gallery.view==GalleryView::Fan) {
          if(!busy) {
            const auto hit=gallery.hit(pointerX,pointerY-bandTop);gallery.setHover(hit);
            if(hit)focusFromPointer(*hit);
          }
          hoverX=pointerX;hoverY=pointerY;
        } else if(!gallery.moving() && std::hypot(pointerX-hoverX,pointerY-hoverY)>8) {
          hoverX=pointerX;hoverY=pointerY;
          if(auto hit=gallery.hit(pointerX,pointerY-bandTop))gallerySelect(*hit);
        }
      }
      if(event.type==PointerEvent::Type::Button && event.pressed && event.button==BTN_LEFT) {
        if(auto hit=gallery.hit(pointerX,pointerY-bandTop)){focusFromPointer(*hit);activate();}
      }
      if(event.type==PointerEvent::Type::Axis && gallery.grid()) {
        if(event.axis!=0 || busy)return;
        hoverX=pointerX;hoverY=pointerY;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);surface.requestFrameTick();}
        return;
      }
      if(event.type==PointerEvent::Type::Axis)scrollBrowse(event);
      return;
    }
    if (event.type == PointerEvent::Type::Leave) { pointerOnSlice = false; hoverZone = 99; }
    if (event.type == PointerEvent::Type::Enter) pointerSerial = event.serial;
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      if (pointerSerial) runtime.connection.setCursorShape(pointerSerial, 1);
      pointerOnSlice = false;
      // Latch a physical hover zone so animated slices cannot select themselves
      // repeatedly underneath a stationary (or slightly jittering) pointer.
      int zone = 99;
      const float atBandCenter = event.sx - slope * (event.sy - bandTop - bandHeight / 2);
      for (int slot = -half - 1; slot <= half + 1; ++slot) {
        const auto geometry = carouselSlice(slot, 0, surface.width() / 2, small, gap);
        if (std::abs(atBandCenter - geometry.center) <= (geometry.width + gap) / 2) { zone = slot; break; }
      }
      for (const auto& panel : panels) {
        if (!panel->loaded || sliceDistance(event.sx - panel->center, event.sy - bandTop - bandHeight / 2,
              panel->width, bandHeight, slope, config.radius) > 0) continue;
        pointerOnSlice = true;
        if (zone != hoverZone) { hoverZone = zone; select(panel->index); }
        break;
      }
      if (event.sy < bandTop || event.sy >= bandTop + bandHeight) hoverZone = 99;
    }
    if (event.type == PointerEvent::Type::Button && event.pressed && event.button == BTN_LEFT && pointerOnSlice) activate();
    if (event.type == PointerEvent::Type::Axis) {
      scrollBrowse(event);
    }
  }
};
}
SelectorExit runSlices(const fs::path& directory, const std::string& output, ApplyWallpaper apply, const std::string& view, std::string* activeView) {
  SessionLock lock(socketPath().string() + ".layer.lock");
  if (!lock.acquired()) {
    std::cerr << "ballpaper: Layer picker is already open in this session\n";
    return SelectorExit::Closed;
  }
  auto config = loadLayerConfig();
  const auto buckets=loadBuckets();
  const auto folder = !directory.empty()?directory:buckets.contains("directory")?fs::path(buckets["directory"].get<std::string>()):config.directory.empty()?defaultLibrary():fs::path(config.directory);
  const auto active=layerBucket(buckets,output);
  config.view=view.empty()?bucketPickerView(buckets,active,config.view):view;
  validateLayerConfig(config);
  auto items = bucketItems(buckets,active,folder);
  if (items.empty()) throw std::runtime_error("No available wallpapers in bucket: " + buckets["buckets"][active]["name"].get<std::string>());
  Slices slices(std::move(items), output, std::move(config), std::move(apply), active);
  const auto result=slices.run();if(activeView)*activeView=slices.viewId();return result;
}
}
