#include "settings.h"
#include "runtime.h"
#include "ipc.h"
#include "buckets.h"
#include "workspaces.h"
#include "file_chooser.h"
#include "render/scene/glyph_node.h"
#include "render/scene/image_node.h"
#include "render/text/glyph_registry.h"
#include "theme.h"
#include "colour_picker.h"
#include "theme_targets.h"
#include "online.h"
#include "wallhaven_keyring.h"
#include "wallhaven_sync.h"
#include "slices.h"
#include "slice_node.h"
#include "selection_timing.h"
#include "layer_config.h"
#include "appearance.h"
#include "desktop_launcher.h"
#include "app_palette.h"
#include "decoder.h"
#include "image_adjustments.h"
#include "glass.h"
#include "compositor_blur.h"
#include "transition.h"
#include "gallery.h"
#include "layout_editor.h"
#include "effect_library.h"
#include "custom_transition.h"
#include "transition_shaders.h"
#include "render/core/shader_program.h"
#include "core/timer_manager.h"
#include <fstream>
#include <future>
#include "core/deferred_call.h"
#include "core/input/key_modifiers.h"
#include "render/scene/rect_node.h"
#include "render/scene/text_node.h"
#include "ui/controls/image.h"
#include "wayland/toplevel_surface.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <set>
#include <linux/input-event-codes.h>
#include <spawn.h>
#include <sys/wait.h>
#include <wayland-client-protocol.h>
#include <thread>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

extern char** environ;
namespace ballpaper {
namespace {
struct Hit { float x, y, w, h; std::function<void()> action; };
int spawn(const std::vector<std::string>& args, bool detached = false) {
  std::vector<char*> argv;
  for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  sigset_t empty; sigemptyset(&empty);
  posix_spawnattr_setsigmask(&attr, &empty);
  posix_spawnattr_setpgroup(&attr, 0);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | (detached ? POSIX_SPAWN_SETSID : POSIX_SPAWN_SETPGROUP));
  pid_t pid = -1;
  const int error = posix_spawnp(&pid, argv.front(), &actions, &attr, argv.data(), environ);
  posix_spawnattr_destroy(&attr); posix_spawn_file_actions_destroy(&actions);
  if (error) throw std::runtime_error("Cannot start " + args.front() + ": " + std::strerror(error));
  return pid;
}
void ensureDaemon(const std::atomic_bool& alive) {
  try { request({{"command", "status"}}); }
  catch (...) {
    auto daemon = fs::read_symlink("/proc/self/exe").parent_path() / "ballpaperd";
    spawn({daemon.string()}, true);
    bool ready = false;
    for (int attempt = 0; attempt < 40; ++attempt) {
      if (!alive) throw std::runtime_error("Cancelled");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      try { request({{"command", "status"}}); ready = true; break; } catch (...) {}
    }
    if (!ready) throw std::runtime_error("Could not start ballpaperd; run it in a terminal for diagnostics");
  }
}
Json applyWallpaper(const std::string& path, const std::string& output, const std::string& mode,
                    const std::atomic_bool& alive, const std::string& picker = {}, bool present = true, int handoffDuration = 0) {
  ensureDaemon(alive);
  const auto queued = request({{"command", "apply"}, {"path", path}, {"output", output}, {"mode", mode}, {"picker",picker}, {"present",present}, {"handoff_ms",handoffDuration}});
  if (!queued.value("ok", false)) throw std::runtime_error(queued.value("error", "Apply failed"));
  for (int i = 0; i < 300; ++i) {
    if (!alive) throw std::runtime_error("Cancelled");
    const auto status = request({{"command", "status"}});
    bool waiting = false, matched = false;
    for (const auto& entry : status.at("outputs")) {
      if (output != "*" && entry.at("name") != output) continue;
      matched = true;
      if (!entry.value("error", "").empty()) throw std::runtime_error(entry["error"].get<std::string>());
      if (!entry.at("pending").is_null()) waiting = true;
      else if (entry.at("current").is_null() || entry["current"].value("path", "") != path
          || entry["current"].value("mode", "") != mode) throw std::runtime_error("Wallpaper assignment was superseded");
    }
    if (!matched) throw std::runtime_error("The selected display disconnected");
    if (!waiting) return status;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  throw std::runtime_error("Image is still loading; check ballpaperctl status");
}
}

class Picker : public PollSource {
public:
  explicit Picker(fs::path directory, bool settings = false, bool appearanceSettings = false, bool effectSettings = false, std::string initialView = {}) : directory(std::move(directory)), window(runtime.connection), instance([this](const Json& message){return activate(message);}, socketPath().string()+".app") {
    try { bucketConfig=loadBuckets();selectedBucket=bucketConfig.at("active_bucket"); } catch(const std::exception& e){bucketStatus=e.what();}
    try { layerConfig = loadLayerConfig(); } catch (const std::exception& e) { settingsStatus = e.what(); }
    layerSettings = settings || appearanceSettings || effectSettings; appearanceTab = appearanceSettings; effectsTab = effectSettings;
    if(layerSettings && !initialView.empty()){layerConfig.view=initialView;selectorLibrary=false;}
    savedLayerView=layerConfig.view;
    effectMenu=effectSettings;
    try{effectLibrary=loadEffectLibrary();}catch(const std::exception& e){effectsStatus=e.what();}
    try { appearance = savedAppearance = loadAppearance(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    try { transition = savedTransition = loadTransitionConfig(); } catch (const std::exception& e) { effectsStatus = e.what(); }
    try { whSettings=loadWallhavenSettings();whFilters=whSettings.value("filters",defaultWallhavenSearch()); } catch(const std::exception& e){status=e.what();}
    try { libraryTransition = loadTransitionConfig(TransitionUse::Library); } catch (const std::exception& e) { status = e.what(); }
    sampleA.changed = sampleB.changed = [this]{invalidate();};
    preview.changed = [this] {
      if (previewNode) preview.paint(*previewNode);
      window.requestRedraw();
      if (effectsActive() && preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
      if (!preview.animating()) { previewStepping = false; runtime.textures.trimUnused(4); schedulePreview(); }
    };
    runtime.connection.extension<CompositorBlur>().changed = [this] { invalidate(); };
    window.setRenderContext(&runtime.renderer);
    window.setConfigureCallback([this](auto, auto) { invalidate(); });
    window.setScaleChangedCallback([this](float) { invalidate(); });
    window.setOutputChangedCallback([this](wl_output*) { invalidate(); });
    window.setClosedCallback([this] { running = false; });
    window.setPrepareFrameCallback([this](bool, bool) {
      if (dirty) rebuild();
      if (root) root->layout(window.renderTarget().renderer());
      updateCompositorBlur();
    });
    window.setFrameTickCallback([this](float dt) {
      if (galleryActive() && gallery.advance(dt)) {
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(gallery.moving())window.requestFrameTick();
      }
      if(layerSettings && !effectsTab && selectionPreviewPage)advanceSelectionPreview(dt);
      if (effectsActive() && (previewPlaying || previewStepping)) {
        const bool resumed=std::exchange(skipPreviewDelta,false);
        preview.advance(resumed?0.F:dt);
      }
      if (layerSettings && effectsTab && effectMenu && !importingEffect && !hoveredEffect.empty()) {
        effectPhase=std::fmod(effectPhase+dt/1600.F,1.4F);
        for(auto& [id,node]:effectTileNodes)if(id==hoveredEffect){node->progress=std::min(effectPhase,1.F);node->markPaintDirty();}
        for(auto& [id,update]:motionTileFrames)if(id==hoveredEffect)update(std::min(effectPhase,1.F));
        window.requestRedraw();window.requestFrameTick();
      }

    });
    runtime.connection.setPointerEventCallback([this](const PointerEvent& event) { pointer(event); });
    runtime.connection.setKeyboardEventCallback([this](const KeyboardEvent& event) { keyboard(event); });
    runtime.connection.setOutputChangeCallback([this] { invalidate(); });
    if (!window.initialize(nullptr, {.width = 1160, .height = 760, .minWidth = 720, .minHeight = 540,
        .title = "Ballpaper", .appId = "ballpaper"})) throw std::runtime_error("Cannot create Ballpaper window");
    if(const char* token=std::getenv("XDG_ACTIVATION_TOKEN");token && *token)
      runtime.connection.activateSurface(window.wlSurface(),token);
    selectionPreview.changed=[this]{if(selectionPreviewNode)selectionPreviewNode->markPaintDirty();window.requestRedraw();};
    gallery.changed = [this] { if(galleryNode)galleryNode->markPaintDirty(); window.requestRedraw(); };
    try {
      auto path=settingsPath("picker.toml");
      auto value = initialView;
      if (value.empty()) {
        value="wall";
        if(fs::exists(path)) {
          if(fs::file_size(path)>65536)throw std::runtime_error("Picker settings file is too large");
          const auto settings=readSettings(path);
          if(settings.value("version",1)!=1)throw std::runtime_error("Unsupported picker settings version");
          value=settings.value("view","wall");
        }
      }
      auto it=std::ranges::find(galleryIds,value);
      if(it!=galleryIds.end())gallery.setView(static_cast<GalleryView>(it-galleryIds.begin()));
    } catch(const std::exception& e) { std::cerr<<"ballpaper: "<<e.what()<<'\n'; }
    refreshAppColours();refreshBorderTheme();themeColourTimer.startRepeating(std::chrono::seconds(1),[this]{refreshAppColours();if(bucketsPage && !workspacePage && !schedulePage)invalidate();if(refreshBorderTheme()){if(galleryNode)galleryNode->markPaintDirty();invalidate();}});
    prepareEffectSamples(); rescan(); invalidate();
  }
  ~Picker() {
    themeColourTimer.stop();
    sampleA.changed=sampleB.changed={};sampleA.clear();sampleB.clear();
    selectionPreview.changed={};selectionPreviewNode=nullptr;
    gallery.changed = {}; galleryNode = nullptr;
    previewTimer.stop(); preview.changed = {}; preview.clear();
    runtime.connection.extension<CompositorBlur>().changed = {};
    runtime.connection.extension<CompositorBlur>().detach();
    for(auto& [path,thumb]:thumbnails){thumb->subscription.disconnect();runtime.textures.release(thumb->request);}
    thumbnails.clear();
    alive = false;
    for (auto& worker : workers) if (worker.valid()) worker.wait();
    runtime.connection.setPointerEventCallback({}); runtime.connection.setKeyboardEventCallback({});
    runtime.connection.setOutputChangeCallback({});
    window.setSceneRoot(nullptr); root.reset();
  }
  void run() { runtime.run([this] { return running; },this); }
  int pollTimeoutMs() const override {return bucketsPage&&workspacePage?250:instance.timeout();}
  void dispatch(const std::vector<pollfd>& fds,std::size_t index) override {
    const auto rows=compositorWorkspaces.rows;const auto error=compositorWorkspaces.error;const bool connected=compositorWorkspaces.connected;
    compositorWorkspaces.dispatch(fds,index);
    if(bucketsPage&&workspacePage)compositorWorkspaces.tick();
    workspaceRows=compositorWorkspaces.rows;
    if(bucketsPage&&workspacePage && (rows!=workspaceRows || error!=compositorWorkspaces.error || connected!=compositorWorkspaces.connected))invalidate();
    instance.dispatch(fds,instancePollIndex);
  }
protected:
  void doAddPollFds(std::vector<pollfd>& fds) override {
    if(bucketsPage&&workspacePage)compositorWorkspaces.tick();
    compositorWorkspaces.addFds(fds);
    instancePollIndex=fds.size();instance.addFds(fds);
  }
private:
  Runtime runtime;
  Workspaces compositorWorkspaces;
  fs::path directory;
  ToplevelSurface window;
  Server instance;
  std::size_t instancePollIndex=0;
  Json activate(const Json& message) {
    if(message.value("command","")!="activate")return failure("Unknown app command");
    const auto requestedView=message.value("view","");
    const auto view=std::ranges::find(galleryIds,requestedView);
    if(!requestedView.empty() && view==galleryIds.end())return failure("Unknown picker view");
    const auto page=message.value("page","");
    if(!page.empty() && page!="settings" && page!="appearance" && page!="effects")return failure("Unknown app page");
    const auto folder=message.value("directory","");
    if(!folder.empty()){directory=folder;localLibrary();}
    if(!page.empty()) {
      if(page=="effects")openEffects();else openLayerSettings();
      appearanceTab=page=="appearance";
      if(!requestedView.empty()){layerConfig.view=requestedView;selectorLibrary=false;}
    } else if(!requestedView.empty()) {
      localLibrary();setGalleryView(static_cast<GalleryView>(view-galleryIds.begin()));
    }
    runtime.connection.activateSurface(window.wlSurface(),message.value("activation_token",""));
    invalidate();return {{"ok",true}};
  }
  std::unique_ptr<RectNode> root;
  std::vector<Item> items;
  std::vector<std::size_t> filtered;
  std::vector<Hit> hits;
  std::vector<GlassControl> controls;
  std::vector<Hit> controlBounds;
  Node* scrollContent = nullptr;
  float pageScroll = 0, scrollTop = 0, scrollBottom = 0, scrollLimit = 0;
  bool draggingScroll = false, viewMenu = false;
  float scrollGrab = 0;
  std::string scrollPage;
  std::function<void(float)> sliderDrag;
  struct Dropdown { Hit anchor; std::vector<std::string> options; std::function<void(int)> choose; int selected=0, first=0; };
  std::optional<Dropdown> dropdown;
  Hit dropdownBounds;

  Json bucketConfig=defaultBuckets(), workspaceRows=Json::array();
  std::set<std::string> marked;
  std::string libraryBucketTarget;
  bool addingToBucket = false;
  bool serviceWorkspaceReady=false,restartingService=false;
  std::string workspaceServiceError;
  bool bucketsPage=false,workspacePage=false,schedulePage=false,fetchingWorkspaces=false,bucketMenu=false,choosingFiles=false,selectionMode=false;
  GalleryView selectionView=GalleryView::Wall;
  bool randomInterval=false;
  int intervalField=0;
  std::array<std::string,6> intervalDraft;
  std::string workspaceTarget;
  std::string selectedBucket="all",bucketStatus="Changes are saved immediately.",bucketEdit,bucketDraft;
  struct Thumbnail {
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    TextureHandle texture;
  };
  using ThumbnailKey = std::pair<std::string, int>;
  std::map<ThumbnailKey, std::unique_ptr<Thumbnail>> thumbnails;
  std::set<ThumbnailKey> visibleThumbnails;
  EffectLibrary effectLibrary;
  bool addingEffects=false, importingEffect=false, editingEffectSearch=false;
  std::string importDraft, importError, hoveredEffect, effectQuery;
  float effectPhase=0;
  unsigned effectRoleFilter=0;
  std::optional<EffectRole> effectAssignment;
  Gallery selectionPreview{runtime.textures};
  GalleryNode* selectionPreviewNode=nullptr;
  TransitionNode* selectionPreviewDesktop=nullptr;
  bool selectionPreviewPage=false,selectionPreviewStarted=false;
  float selectionPreviewElapsed=0;
  struct EffectCardHit { Hit bounds; std::string id; };
  std::vector<EffectCardHit> effectCards;
  std::vector<std::pair<std::string,TransitionNode*>> effectTileNodes;
  std::vector<std::pair<std::string,std::function<void(float)>>> motionTileFrames;
  TransitionPlayer sampleA{runtime.textures},sampleB{runtime.textures};
  bool selectorLibrary=true, selectorAdvanced=false, draggingPlacement=false;
  std::string savedLayerView;
  PlacementTool placementTool=PlacementTool::Move;
  Hit placementBounds{}, placementCanvas{};
  Appearance appearance, savedAppearance;
  AppPaletteFollower appColours;
  Color ink=rgbHex(0xf3f0e8), muted=rgbHex(0x999fa6), accent=rgbHex(0xeac59b);
  bool connectingNoctalia=false;
  std::string noctaliaConnectionStatus;
  TransitionConfig transition, savedTransition;
  TransitionConfig libraryTransition;
  bool scheduleEffectSetOpen=false;
  Gallery gallery{runtime.textures};
  GalleryNode* galleryNode=nullptr;
  bool galleryRepeating=false;
  std::uint32_t galleryHeldKey=0;
  float hoverAnchorX=-1000,hoverAnchorY=-1000;
  TransitionPlayer preview{runtime.textures};
  TransitionNode* previewNode = nullptr;
  Timer previewTimer;
  std::vector<Item> previewItems;
  std::size_t previewIndex = 0;
  int previewDirection = 1;
  bool effectsTab = false, previewPlaying = true, previewStepping = false, effectMenu = false;
  bool skipPreviewDelta=false;
  bool libraryReveal = false;
  std::string effectsStatus = "Preview only · Save sets the effect for future wallpaper changes.", previewCaption;
  bool appearanceTab = false, pointerInside = false, pointerDown = false;
  std::string appearanceStatus = "Preview changes immediately. Save to keep them.";
  std::vector<std::future<void>> workers;
  bool running = true, dirty = true, busy = false, scanning = false, about = false;
  std::atomic_bool alive = true;
  std::size_t selected = 0;
  std::string query, pathDraft, status = "Choose an image to make it yours.", output = "*", mode = "cover";
  bool editingPath = false, editingSearch = false, colors = false, remote = false, replaceInput = false;
  int remotePage = 1, remoteLastPage = 1;
  Json whSettings=Json::object(),whFilters=defaultWallhavenSearch(),whCollections=Json::array(),whCollection=Json::object(),whDetails=Json::object();
  Json whPendingSource=Json::object();std::optional<Item> whPendingItem,whDetailItem;
  std::string whPage="discover",whEdit,whDraft,whUsername,whKey,whPublic,whSavedName,whCollectionUser,whBucketTarget;
  int whTotal=0,whLimit=120;std::uint64_t whGeneration=0;

  Json palette = Json::object(), generated = Json::object();
  bool paletteDraft = false;
  std::string colorMode = "dark", scheme = "comfort", editingRole, hexDraft;
  ThemeSettings themeSettings;
  bool themeTargetsPage = false;
  bool imageAdjustmentsPage = false, imageOriginal = false;
  fs::path adjustmentSource;
  ImageAdjustments imageDraft, imageSaved;
  bool replaceHex = false;
  LayerConfig layerConfig;
  bool layerSettings = false, editingBorder = false;
  Timer themeColourTimer;
  HsvColour borderHsv;
  std::string borderRoleDraft;
  float borderReturnScroll=0;
  int draggingColour=0;
  Hit colourPlane{}, hueStrip{};
  int settingsRow = 0;
  ScrollInput gridWheel, browseWheel;
  std::string settingsStatus = "Save your style, then try the selector. Escape returns here.";
  bool paused = false, mutedAudio = true;
  int volume = 50;
  float px = 0, py = 0;
  std::uint64_t scanGeneration = 0;

  #include "picker_wallhaven.inc"

  void invalidate() { dirty = true; window.requestUpdate(); }
  void refreshAppColours() {
    if(!appColours.refresh(appearance.colourSource))return;
    ink=rgbHex(appColours.palette.onSurface);muted=rgbHex(appColours.palette.muted);accent=rgbHex(appColours.palette.primary);
    invalidate();
  }
  void connectNoctalia() {
    if(connectingNoctalia)return;
    connectingNoctalia=true;noctaliaConnectionStatus="Connecting to Noctalia…";invalidate();
    launch([this]{
      std::string result="Connected. Save to keep Noctalia as the app's colour source.";
      try{connectNoctaliaAppPalette(&alive);}catch(const std::exception& e){result=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,result]{if(!alive)return;connectingNoctalia=false;noctaliaConnectionStatus=result;refreshAppColours();invalidate();});
    });
  }
  void chooseColourSource(const std::string& source) {
    appearance.colourSource=source;refreshAppColours();previewAppearance();
    if(source=="noctalia")connectNoctalia();
  }
  void launch(std::function<void()> task) {
    std::erase_if(workers, [](auto& worker) {
      if (worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
      worker.get(); return true;
    });
    workers.push_back(std::async(std::launch::async, std::move(task)));
  }
  void rescan() {
    if (remote) { searchRemote(remotePage); return; }
    try {bucketConfig=loadBuckets();}catch(const std::exception& e){status=e.what();invalidate();return;}
    auto buckets=bucketConfig;
    if(selectionMode)buckets["active_bucket"]="all";
    scanning = true;
    const auto generation = ++scanGeneration;
    const auto path = directory;
    launch([this, path, generation, buckets] {
      std::string error;
      std::vector<Item> result;
      try {
        if (buckets.at("active_bucket")=="all" && !fs::is_directory(path)) error = "Folder not found. Use Folder or Ctrl+L to choose another.";
        else result = bucketItems(buckets,buckets.at("active_bucket"),path, &alive);
      } catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, generation, result = std::move(result), error] mutable {
        if (!alive || generation != scanGeneration || remote) return;
        items = std::move(result); scanning = false; selected = 0;
        status = error.empty() ? "Choose an image to make it yours." : error;
        filter(); if (layerSettings && effectsTab) resetPreview(); invalidate();
      });
    });
    invalidate();
  }
  void filter() {
    filtered.clear();
    const auto needle = lower(query);
    for (std::size_t i = 0; i < items.size(); ++i)
      if (remote || needle.empty() || lower(items[i].name).find(needle) != std::string::npos) filtered.push_back(i);
    selected = std::min(selected, filtered.empty() ? 0UL : filtered.size() - 1);
    std::vector<Item> visible;visible.reserve(filtered.size());
    for(auto i:filtered)visible.push_back(items[i]);
    gallery.setItems(std::move(visible));gallery.select(selected,false);
  }
  void localLibrary() {
    ++whGeneration;whEdit.clear();
    bucketsPage=false;
    layerSettings = editingBorder = false;
    remote = colors = about = false; query.clear(); editingSearch = false; rescan();
  }
  void searchRemote(int number = 1) {
    if(busy)return;
    bucketsPage=layerSettings=editingBorder=colors=about=editingSearch=editingPath=false;
    remote=true;whPage="results";whEdit.clear();++scanGeneration;scanning=false;
    if(whCollection.empty())whFilters["q"]=query;
    if(number==1)whFilters["seed"]="";
    const auto filters=whFilters,source=whCollection;const auto library=directory;const auto generation=++whGeneration;
    try{whSettings["filters"]=filters;saveWallhavenSettings(whSettings);}catch(const std::exception& e){status=e.what();}
    work([this,filters,source,library,number,generation]{
      WallhavenClient client(wallhavenApiKey(&alive),&alive);
      auto results=source.empty()?client.search(filters,number,library):client.collection(source,number,library);
      DeferredCall::callLater([this,results=std::move(results),generation]() mutable {
        if(!alive || !remote || generation!=whGeneration)return;
        items=std::move(results.items);remotePage=results.page;remoteLastPage=results.lastPage;whTotal=results.total;
        if(!results.seed.empty())whFilters["seed"]=results.seed;
        selected=0;filter();invalidate();
      });
      return std::string("Choose a wallpaper, or open Details to explore tags and related images.");
    });
  }
  void select(std::size_t index) {
    if (index >= filtered.size()) return;
    if(index==selected && gallery.view!=GalleryView::Fan)return;
    selected = index; gallery.select(index); invalidate(); window.requestFrameTick();
  }
  void selectFromPointer(std::size_t index) {
    if(gallery.view!=GalleryView::Fan){select(index);return;}
    if(index>=filtered.size() || index==selected)return;
    selected=index;gallery.focus(index);invalidate();
  }
  void work(std::function<std::string()> task) {
    if (busy) return;
    busy = true; status = "Working…"; invalidate();
    launch([this, task = std::move(task)] {
      std::string message;
      try { message = task(); } catch (const std::exception& e) { message = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, message] {
        if (!alive) return;
        busy = false; status = message; invalidate();
      });
    });
  }
  void apply() {
    if (filtered.empty()) return;
    const auto item = items[filtered[selected]];
    const auto target = output, fit = mode;
    paused = false; mutedAudio = true; volume = 50;
    work([this, item, target, fit, picker=std::string(galleryIds[static_cast<int>(gallery.view)])] { const auto path = downloadWallhaven(item, &alive); applyWallpaper(path.string(), target, fit, alive,picker); return "Wallpaper applied. You can close the picker."; });
  }
  void theme() {
    bucketsPage=false;
    layerSettings = editingBorder = false;
    about = false; colors = true; editingSearch = editingPath = false;
    themeTargetsPage = imageAdjustmentsPage = false;
    try { themeSettings = loadThemeSettings(); scheme = themeSettings.style; }
    catch (const std::exception& e) { status = e.what(); }
    if (!paletteDraft) {
      try {
        std::ifstream file(palettePath());
        if (file) { palette = Json::parse(file); validatePalette(palette); generated = palette; colorMode = palette.value("mode", "dark"); status = "Saved palette loaded. Select a role to edit its hex colour."; }
      } catch (...) { palette = Json::object(); }
      if (palette.empty()) generateColors(false);
    }
    invalidate();
  }
  void generateColors(bool draft = true) {
    if (filtered.empty() || busy) return;
    const auto item = items[filtered[selected]];
    const auto selectedScheme = scheme;
    work([this, item, selectedScheme, draft] {
      auto result = generatePalette(downloadWallhaven(item, &alive), selectedScheme, &alive);
      DeferredCall::callLater([this, draft, result = std::move(result)] mutable {
        if (!alive) return;
        palette = std::move(result); generated = palette; paletteDraft = draft; pageScroll = 0; editingRole.clear();
        selectPaletteMode(palette, colorMode); invalidate();
      });
      return "Palette ready. Select a role to edit its hex colour.";
    });
  }
  void saveColors(bool applyTemplates) {
    if (palette.empty() || busy) return;
    try { selectPaletteMode(palette, colorMode); }
    catch (const std::exception& e) { status = e.what(); invalidate(); return; }
    const auto data = palette;
    const auto targets = themeSettings.targets;
    const auto draft = paletteDraft;
    const auto mode = colorMode;
    work([this, data, targets, applyTemplates, draft, mode] {
      auto current = data;
      if (!draft) {
        // The daemon may have published a newer wallpaper palette while this window
        // stayed open. Only an explicit preview/edit should override that shared state.
        std::ifstream file(palettePath());
        if (file) { current = Json::parse(file); validatePalette(current); selectPaletteMode(current, mode); }
      }
      writeState(palettePath(), current);
      if (applyTemplates) applyThemeTargets(current, targets, &alive);
      DeferredCall::callLater([this, draft, current = std::move(current)] mutable {
        if (!alive) return;
        palette = std::move(current); if (!draft) generated = palette;
        paletteDraft = false; editingRole.clear(); invalidate();
      });
      return std::string(applyTemplates ? "Current palette applied to the selected theme targets." : "Palette saved in Ballpaper, including your edits.");
    });
  }
  void persistThemeSettings() {
    try {
      saveThemeSettings(themeSettings);
      status = themeSettings.noctaliaSavedPalettes || (themeSettings.followWallpaper && !themeSettings.targets.empty())
        ? "Saved. The next applied wallpaper will update your theme." : "Saved. Automatic theme updates are off.";
    }
    catch (const std::exception& e) { status = e.what(); }
    invalidate();
  }
  void openImageAdjustments() {
    if (busy || filtered.empty() || (colors && imageAdjustmentsPage)) return;
    const auto item = items[filtered[selected]];
    if (isVideo(item.path)) { status = "Image adjustments support still images only."; invalidate(); return; }
    work([this,item] {
      const auto source = downloadWallhaven(item,&alive);
      const auto saved = loadImageAdjustments(source);
      DeferredCall::callLater([this,source,saved] {
        if (!alive) return;
        adjustmentSource=source; imageDraft=imageSaved=saved; imageOriginal=false;
        bucketsPage=layerSettings=about=themeTargetsPage=editingSearch=editingPath=false;
        colors=imageAdjustmentsPage=true; editingRole.clear(); pageScroll=0; invalidate();
      });
      return "Preview changes here. Save keeps adjustments for this image; the original file stays intact.";
    });
  }
  void matchImage(const std::string& colour) {
    if (busy || adjustmentSource.empty()) return;
    const auto source=adjustmentSource;
    work([this,source,colour] {
      RasterDecoder decoder;
      const auto original=decoder.loadFile(imageAdjustmentPreview(source,{}),256,false);
      if (!original) throw std::runtime_error(original.error());
      const auto matched=matchImageColour(original->rgba,colour);
      DeferredCall::callLater([this,source,matched] {
        if (!alive || source!=adjustmentSource) return;
        imageDraft=matched;imageOriginal=false;invalidate();
      });
      return "Matched the dominant colour. Fine-tune the sliders before saving.";
    });
  }
  void saveImage(bool applyNow) {
    if (busy || adjustmentSource.empty()) return;
    const auto source=adjustmentSource; const auto settings=imageDraft;
    const auto target=output,fit=mode;
    work([this,source,settings,applyNow,target,fit] {
      saveImageAdjustments(source,settings);
      DeferredCall::callLater([this,source,settings] {
        if (!alive) return;
        imageSaved=settings;
        runtime.textures.invalidatePath(source.string());
        std::erase_if(thumbnails,[this,&source](auto& entry) {
          if (entry.second->request.path!=source.string()) return false;
          entry.second->subscription.disconnect();runtime.textures.release(entry.second->request);return true;
        });
        filter();invalidate();
      });
      if (applyNow) applyWallpaper(source.string(),target,fit,alive);
      return std::string(applyNow ? "Image adjustments saved and wallpaper queued." : "Image adjustments saved. They will be used next time this wallpaper is applied.");
    });
  }
  void playback(const std::string& property, const Json& value) {
    const auto target = output;
    work([target, property, value] {
      auto result = request({{"command", "playback"}, {"output", target}, {"property", property}, {"value", value}});
      if (!result.value("ok", false)) throw std::runtime_error(result.value("error", "Playback control failed"));
      return std::string("Playback updated on the selected display(s).");
    });
  }
  void nextOutput() {
    std::vector<std::string> names{"*"};
    for (const auto& entry : runtime.connection.outputs()) names.push_back(entry.connectorName);
    auto it = std::find(names.begin(), names.end(), output);
    output = it == names.end() || ++it == names.end() ? "*" : *it;
    invalidate();
  }
  void nextMode() {
    const std::vector<std::string> modes{"cover", "contain", "stretch", "center"};
    auto it = std::find(modes.begin(), modes.end(), mode);
    mode = ++it == modes.end() ? modes.front() : *it; invalidate();
  }
  void beginPath() { bucketsPage=false; colors = about = layerSettings = editingBorder = importingEffect = editingEffectSearch = false; editingRole.clear(); editingPath = true; editingSearch = false; replaceInput = true; pathDraft = directory.string(); invalidate(); }
  void openFolder() {
    std::error_code error;
    auto expanded = pathDraft;
    if (expanded == "~" || expanded.starts_with("~/")) {
      if (const auto* home = std::getenv("HOME")) expanded.replace(0, 1, home);
    }
    const auto path = fs::absolute(expanded, error).lexically_normal();
    if (pathDraft.empty() || error || !fs::is_directory(path, error)) {
      status = "Choose an existing, readable folder."; invalidate(); return;
    }
    try {
      // Save only the library, without committing unsaved layout edits.
      auto saved = loadLayerConfig();
      saved.directory = path.string();
      saveLayerConfig(saved);
      layerConfig.directory = saved.directory;
      bucketConfig=changeBuckets({{"action","directory"},{"directory",path.string()}});
    } catch (const std::exception& e) {
      status = "Could not save default folder: " + std::string(e.what()); invalidate(); return;
    }
    directory = path; editingPath = false; remote = false; query.clear(); rescan();
  }
  void paste() {
    const auto field = !whEdit.empty() ? "wallhaven" : !bucketEdit.empty() ? "bucket" : importingEffect ? "effect-import" : editingEffectSearch ? "effect-search" : editingBorder ? "border" : !editingRole.empty() ? "role" : editingPath ? "path" : "search";
    const auto role = editingRole;
    work([this, field = std::string(field), role] {
      const auto result = runTool({"wl-paste", "--no-newline", "--type", "text"}, std::chrono::seconds(3), &alive);
      if (result.code) throw std::runtime_error("No text is available on the clipboard");
      auto value = result.output.substr(0, 4096);
      std::erase(value, '\n'); std::erase(value, '\r');
      DeferredCall::callLater([this, value, field, role] {
        if (!alive) return;
        if(field=="wallhaven" && !whEdit.empty()){whDraft=value;replaceInput=false;}
        else if(field=="bucket" && !bucketEdit.empty()){bucketInput()=value;replaceInput=false;}
        else if(field=="effect-search" && editingEffectSearch){effectQuery=value;pageScroll=0;replaceInput=false;}
        else if(field=="effect-import" && importingEffect){importDraft=value;replaceInput=false;}
        else if (field == "border" && editingBorder) { hexDraft = value; borderRoleDraft.clear();if(validHex(hexDraft))borderHsv=hsvFromHex(hexDraft);replaceHex = false; }
        else if (field == "role" && editingRole == role) { hexDraft = value; replaceHex = false; }
        else if ((field == "path" && editingPath) || (field == "search" && editingSearch)) {
          auto& text = editingPath ? pathDraft : query;
          if (replaceInput) text.clear();
          text += value; replaceInput = false;
          if (editingSearch && !remote) filter();
        }
        invalidate();
      });
      return std::string("Pasted clipboard text.");
    });
  }
  void pointer(const PointerEvent& event) {
    if (event.surface != window.wlSurface()) return;
    if (event.type == PointerEvent::Type::Leave) { sliderDrag={};draggingColour=0;gallery.setHover({});if(galleryNode)galleryNode->markPaintDirty();window.requestRedraw(); pointerInside = pointerDown = draggingScroll = draggingPlacement = false; hoveredEffect.clear(); updateControls(); invalidate(); }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) pointerInside = true;
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT) {
      pointerDown = event.pressed;
      if (!event.pressed) {sliderDrag={};draggingColour=0;draggingScroll = draggingPlacement = false;}
      updateControls();
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      const bool wasInSidebar = px < 188;
      px = event.sx; py = event.sy; updateControls();
      if (px < 188 || wasInSidebar) invalidate();
      if(galleryActive() && !viewMenu && !libraryReveal) {
        auto hit=gallery.hit(px-216,py-224);
        if(gallery.view==GalleryView::Fan && event.type==PointerEvent::Type::Enter)hit.reset();
        gallery.setHover(hit);
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(hit && *hit!=selected && !editingPath && !editingSearch &&
            (gallery.view==GalleryView::Fan || (!gallery.moving() && std::hypot(px-hoverAnchorX,py-hoverAnchorY)>8))) {
          hoverAnchorX=px;hoverAnchorY=py;selectFromPointer(*hit);
        }
      }
      if (draggingScroll && scrollLimit > 0) {
        const float track = scrollBottom - scrollTop;
        const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
        pageScroll = std::clamp((py - scrollTop - scrollGrab) / (track - thumb) * scrollLimit, 0.0F, scrollLimit);
        invalidate();
      }
      if(sliderDrag)sliderDrag(px);
      if (draggingPlacement) updatePlacement();
      if(draggingColour)updateBorderColour();
      std::string hovered;
      for(const auto& card:effectCards)if(inside(card.bounds,px,py)){hovered=card.id;break;}
      if(hovered!=hoveredEffect){hoveredEffect=hovered;effectPhase=0; if(!hovered.empty())window.requestFrameTick();}
      if (event.type == PointerEvent::Type::Enter) runtime.connection.setCursorShape(event.serial, 1);
    }
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT && event.pressed) {
      if(dropdown){
        if(!inside(dropdownBounds,px,py)){dropdown.reset();invalidate();return;}
        for(const auto& target:hits)if(inside(target,px,py)){auto action=target.action;action();return;}
        return;
      }
      if(editingBorder && borderRoleDraft.empty() && py>=scrollTop && py<scrollBottom){
        const float cy=py+pageScroll;
        if(inside(colourPlane,px,cy))draggingColour=1;
        else if(inside(hueStrip,px,cy))draggingColour=2;
        if(draggingColour){updateBorderColour();return;}
      }
      if (scrollLimit > 0 && px >= window.width() - 22 && py >= scrollTop && py < scrollBottom) {
        const float track = scrollBottom - scrollTop;
        const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
        const float start = scrollTop + (track - thumb) * pageScroll / scrollLimit;
        if (py >= start && py < start + thumb) { draggingScroll = true; scrollGrab = py - start; }
        else scrollBy(py < start ? -track * .8F : track * .8F);
        return;
      }
      if(placementBounds.h>0 && inside(placementBounds,px,py)){
        draggingPlacement=true;updatePlacement();return;
      }
      if (py < 58 && px > 188 && px < window.width() - 130) { window.beginMove(event.serial); return; }
      for (const auto& hit : hits) if (px >= hit.x && px < hit.x + hit.w && py >= hit.y && py < hit.y + hit.h) {
        auto action = hit.action; action(); return;
      }
      if (viewMenu || libraryReveal) { viewMenu = libraryReveal = false; invalidate(); return; }
      if(galleryActive()) {
        auto hit=gallery.hit(px-216,py-224);
        if(hit){editingPath=editingSearch=false;selectFromPointer(*hit);if(selectionMode)markWallpaper();else apply();return;}
      }
      editingPath = editingSearch = false;
    }
    if(dropdown && event.type==PointerEvent::Type::Axis){
      dropdown->first=std::clamp(dropdown->first+(event.axisValue>0?1:-1),0,std::max(0,static_cast<int>(dropdown->options.size())-6));invalidate();return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axis == 0 && event.axisValue != 0
        && (!galleryActive() || libraryReveal) && !draggingPlacement && px >= 188 && py >= scrollTop && py < scrollBottom) {
      const bool smooth = event.axisSource == WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource == WL_POINTER_AXIS_SOURCE_CONTINUOUS;
      scrollBy(smooth ? event.axisValue : (event.axisLines ? event.axisLines * 42 : event.axisValue * 2.8F));
      return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && galleryActive() && !viewMenu && !libraryReveal && !filtered.empty() && px >= 216 && py >= 224 && py < window.height() - 152) {
      if(gallery.grid()) {
        if(event.axis!=0)return;
        hoverAnchorX=px;hoverAnchorY=py;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);invalidate();window.requestFrameTick();}
      } else if(event.axis==0) {
        const bool smooth=event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS;
        const double lines=event.axisLines?event.axisLines:event.axisValue/(smooth?40.0:15.0);
        const int steps=browseWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(steps){selected=gallery.browseWheel(steps);invalidate();window.requestFrameTick();}
      }
    }
  }

  void keyboard(const KeyboardEvent& event) {
    if(!event.pressed) {
      if(event.key==galleryHeldKey && galleryRepeating && galleryActive()) {
        selected=gallery.stopRepeating();invalidate();window.requestFrameTick();
      }
      galleryRepeating=false;galleryHeldKey=0;return;
    }
    if (event.preedit) return;
    if(dropdown) {
      if(event.sym==XKB_KEY_Escape)dropdown.reset();
      else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_space){auto menu=*dropdown;dropdown.reset();menu.choose(menu.selected);}
      else if(event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down || event.sym==XKB_KEY_Home || event.sym==XKB_KEY_End) {
        auto& menu=*dropdown;menu.selected=event.sym==XKB_KEY_Home?0:event.sym==XKB_KEY_End?menu.options.size()-1:std::clamp(menu.selected+(event.sym==XKB_KEY_Down?1:-1),0,static_cast<int>(menu.options.size())-1);
        menu.first=std::clamp(menu.selected-3,0,std::max(0,static_cast<int>(menu.options.size())-6));
      }
      invalidate();return;
    }
    if(!whEdit.empty()){wallhavenKeyboard(event);return;}
    if(bucketsPage && !bucketEdit.empty()) {
      auto& draft=bucketInput();
      if(event.sym==XKB_KEY_Escape){bucketEdit.clear();invalidate();return;}
      if(bucketEdit=="interval" && (event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Page_Up)) {
        scrollBy((event.sym==XKB_KEY_Page_Down?1:-1)*(scrollBottom-scrollTop)*.8F);return;
      }
      if(bucketEdit=="interval" && event.sym==XKB_KEY_Tab) {
        intervalField=(intervalField+((event.modifiers&KeyMod::Shift)?(randomInterval?5:2):1))%(randomInterval?6:3);
        replaceInput=true;invalidate();return;
      }
      if(event.modifiers & KeyMod::Ctrl) {
        if(event.sym==XKB_KEY_a)replaceInput=true;
        if(event.sym==XKB_KEY_v)paste();
      } else if(event.sym==XKB_KEY_Return)commitBucketEdit();
      else if(event.sym==XKB_KEY_BackSpace) {
        if(replaceInput)draft.clear();
        else if(!draft.empty()){auto n=draft.size()-1;while(n && (static_cast<unsigned char>(draft[n])&0xc0)==0x80)--n;draft.erase(n);}
        replaceInput=false;
      } else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Alt|KeyMod::Super))) {
        if(replaceInput){draft.clear();replaceInput=false;}
        char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && draft.size()<128)draft.append(encoded,n-1);
      }
      invalidate();return;
    }
    if(event.sym==XKB_KEY_F11){window.toggleFullscreen();return;}
    if (event.sym == XKB_KEY_F2) { openLayerSettings(); return; }
    if (event.sym == XKB_KEY_F3) { openLayerSettings(); appearanceTab = true; invalidate(); return; }
    if (event.sym == XKB_KEY_F4) { openEffects(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_l || event.sym == XKB_KEY_L)) { beginPath(); return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
      if(layerSettings && effectsTab && effectMenu){importingEffect=false;editingEffectSearch=true;replaceInput=true;invalidate();return;}
      colors = about = layerSettings = editingBorder = importingEffect = editingEffectSearch = false; editingRole.clear();
      editingSearch = true; editingPath = false; replaceInput = true; invalidate(); return;
    }
    if ((importingEffect || editingEffectSearch || editingPath || editingSearch || !editingRole.empty() || editingBorder) && (event.modifiers & KeyMod::Ctrl)) {
      if (event.sym == XKB_KEY_a || event.sym == XKB_KEY_A) { replaceInput = replaceHex = true; invalidate(); return; }
      if (event.sym == XKB_KEY_v || event.sym == XKB_KEY_V) { paste(); return; }
    }
    if (event.sym == XKB_KEY_Escape) {
      if(bucketsPage && bucketMenu){bucketMenu=false;addingToBucket=false;}
      else if(bucketsPage){bucketsPage=false;bucketEdit.clear();rescan();}
      else if(selectionMode)toggleSelection();
      else if(editingEffectSearch)editingEffectSearch=false;
      else if (viewMenu) viewMenu = false;
      else if (libraryReveal) libraryReveal = false;
      else if(remote && !bucketsPage && !layerSettings && !colors && !about && whPage!="results"){openWallhaven("discover");return;}
      else if (galleryActive() && gallery.preview) gallery.preview=false;
      else if (importingEffect) {importingEffect=false;effectMenu=true;}
      else if(effectAssignment){effectAssignment.reset();effectRoleFilter=0;effectsTab=effectMenu=false;}
      else if(selectionPreviewPage){selectionPreviewPage=false;selectionPreview.cancelDeparture();}
      else if (layerSettings && effectsTab && !effectMenu) effectMenu=true;
      else if (layerSettings && effectMenu) {effectMenu=false;layerSettings=false;}
      else if (editingBorder) closeBorderPicker();
      else if (layerSettings && !appearanceTab && !effectsTab && !selectorLibrary) selectorLibrary=true;
      else if (layerSettings) layerSettings = false;
      else if (!editingRole.empty()) editingRole.clear();
      else if (colors && imageAdjustmentsPage) { imageAdjustmentsPage=false;colors=false; }
      else if (colors && themeTargetsPage) themeTargetsPage = false;
      else if (colors) colors = false;
      else if (about) about = false;
      else if (editingPath || editingSearch) { editingPath = editingSearch = false; }
      else running = false;
      invalidate(); return;
    }
    if(importingEffect || editingEffectSearch){
      auto& input=importingEffect?importDraft:effectQuery;
      if(event.sym==XKB_KEY_Return){if(importingEffect)importEffect();else editingEffectSearch=false;}
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Page_Up)scrollBy(event.sym==XKB_KEY_Page_Down?200:-200);
      else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)input.clear();else if(!input.empty()){auto n=input.size()-1;while(n && (static_cast<unsigned char>(input[n])&0xc0)==0x80)--n;input.erase(n);}replaceInput=false;}
      else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Ctrl|KeyMod::Alt|KeyMod::Super))){
        if(replaceInput){input.clear();replaceInput=false;}char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && input.size()<4096)input.append(encoded,n-1);
      }
      if(editingEffectSearch)pageScroll=0;
      invalidate();return;
    }
    if (!galleryActive() && editingRole.empty()
        && (event.sym == XKB_KEY_Page_Down || event.sym == XKB_KEY_Page_Up)) {
      scrollBy((event.sym == XKB_KEY_Page_Down ? 1 : -1) * (scrollBottom - scrollTop) * .8F);
      return;
    }
    if(remote && !galleryActive() && !bucketsPage && !layerSettings && !colors && !about) {
      if(event.sym==XKB_KEY_Return && whPage=="discover")wallhavenDiscover("toplist");
      return;
    }
    if(bucketsPage) {
      if(event.sym==XKB_KEY_n && !workspacePage && !schedulePage)beginBucketEdit("create");
      if(event.sym==XKB_KEY_r && workspacePage)refreshWorkspaces();
      return;
    }
    if (layerSettings) {
      if(selectionPreviewPage && !effectsTab) {
        if(event.sym==XKB_KEY_space || event.sym==XKB_KEY_Return)restartSelectionPreview();
        return;
      }
      if (effectsTab) {
        if(effectAssignment && effectMenu && event.sym==XKB_KEY_Return) {
          for(const auto& e:effectLibrary.effects)if(e.enabled && e.supports(*effectAssignment) && (effectQuery.empty() || lower(e.name+" "+e.description+" "+effectTags(e)).find(lower(effectQuery))!=std::string::npos)){chooseEffectId(e.id);break;}
          return;
        }
        if(effectMenu){if(event.sym==XKB_KEY_Return){effectMenu=false;closeEffectMenu();}return;}
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveEffects();
        else if (event.sym == XKB_KEY_space) togglePreview();
        else if (event.sym == XKB_KEY_Left) stepPreview(-1);
        else if (event.sym == XKB_KEY_Right) stepPreview(1);
        else if (event.sym == XKB_KEY_e) cycleEffect();
        else if (event.sym == XKB_KEY_d) cycleDirection();
        else if (event.sym == XKB_KEY_Up) adjustDuration(100);
        else if (event.sym == XKB_KEY_Down) adjustDuration(-100);
        return;
      }
      if (appearanceTab) {
        if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveAppAppearance();
        else if (event.sym == XKB_KEY_Return) saveAppAppearance();
        else if (event.sym == XKB_KEY_Left) changeOpacity(-5);
        else if (event.sym == XKB_KEY_Right) changeOpacity(5);
        else if (event.sym == XKB_KEY_Up) changeFrosting(5);
        else if (event.sym == XKB_KEY_Down) changeFrosting(-5);
        else if (event.sym == XKB_KEY_c)chooseColourSource(appearance.colourSource=="builtin"?"noctalia":"builtin");
        else if (event.sym == XKB_KEY_Home) { appearance.opacity = 0; previewAppearance(); }
        else if (event.sym == XKB_KEY_End) { appearance.opacity = 100; previewAppearance(); }
        else if (event.sym == XKB_KEY_g) { appearance.glassButtons = !appearance.glassButtons; previewAppearance(); }
        invalidate(); return;
      }
      if(selectorLibrary){
        if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8)chooseSelectorLayout(event.sym-XKB_KEY_1);
        else if(event.sym==XKB_KEY_Return)chooseSelectorLayout(selectorIndex());
        return;
      }
      if (editingBorder) {
        if (event.sym == XKB_KEY_Return) {
          commitBorderColour();
        } else if((event.modifiers & KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S)) {
          if(commitBorderColour())saveLayerSettings(false);
        } else if (event.sym == XKB_KEY_BackSpace) {
          borderRoleDraft.clear();
          if (replaceHex) hexDraft.clear(); else if (!hexDraft.empty()) hexDraft.pop_back();
          replaceHex = false;
        } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
          borderRoleDraft.clear();
          if (replaceHex) { hexDraft.clear(); replaceHex = false; }
          if (hexDraft.size() < 7) hexDraft += static_cast<char>(event.utf32);
        }
        if(validHex(hexDraft))borderHsv=hsvFromHex(hexDraft);
      } else if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveLayerSettings(false);
      else if (event.sym == XKB_KEY_Return) saveLayerSettings(true);
      else if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8) chooseSelectorLayout(event.sym-XKB_KEY_1);
      else if(event.sym==XKB_KEY_g) cycleSelectorLayout(1);
      else if (event.sym == XKB_KEY_Up) settingsRow = (settingsRow + selectorRows().size()-1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab) settingsRow = (settingsRow + 1) % selectorRows().size();
      else if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Right) adjustLayerSetting(settingsRow, event.sym == XKB_KEY_Right ? 1 : -1);
      if (!editingBorder && (event.sym == XKB_KEY_Up || event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab)) {
        if(!selectorAdvanced){selectorAdvanced=true;scrollPage="selector-fine";}
        const float y = selectorRowY(settingsRow);
        if (y < scrollTop + pageScroll) pageScroll = y - scrollTop;
        else if (y + 38 > scrollBottom + pageScroll) pageScroll = y + 38 - scrollBottom;
      }
      invalidate(); return;
    }
    if (colors && imageAdjustmentsPage) {
      if ((event.modifiers & KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S)) saveImage(false);
      else if (event.sym==XKB_KEY_Return) saveImage(true);
      else if (event.sym==XKB_KEY_o) { imageOriginal=!imageOriginal;invalidate(); }
      else if (event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down) scrollBy(160);
      else if (event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up) scrollBy(-160);
      return;
    }
    if (colors && themeTargetsPage) {
      if (event.sym == XKB_KEY_Return) saveColors(true);
      return;
    }
    if (colors && (event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) { saveColors(false); return; }
    if (colors && !editingRole.empty()) {
      if (event.sym == XKB_KEY_Return) {
        try { setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; status = "Colour updated. Save or apply the palette to keep it."; editingRole.clear(); }
        catch (const std::exception& e) { status = e.what(); }
      } else if (event.sym == XKB_KEY_BackSpace) {
        if (replaceHex) hexDraft.clear();
        else if (!hexDraft.empty()) hexDraft.pop_back();
        replaceHex = false;
      } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
        if (replaceHex) { hexDraft.clear(); replaceHex = false; }
        if (hexDraft.size() < 7) hexDraft += static_cast<char>(event.utf32);
      }
      invalidate(); return;
    }
    if (colors) {
      if (event.sym == XKB_KEY_g) generateColors();
      if (event.sym == XKB_KEY_l) {
        colorMode = colorMode == "dark" ? "light" : "dark";
        if (!palette.empty()) selectPaletteMode(palette, colorMode);
      }
      if (!palette.empty()) {
        if (event.sym == XKB_KEY_Return) {
          const auto roles = colorRoles();
          const auto first = static_cast<std::size_t>(std::max(0.0F, std::ceil((scrollTop + pageScroll - 210) / 52))) * 2;
          editingRole = roles[std::min(first, roles.size() - 1)]; pageScroll = scrollLimit;
          hexDraft = palette["colors"][editingRole][colorMode]["color"].get<std::string>(); replaceHex = true;
        }
      }
      invalidate(); return;
    }
    if (about) return;
    if (libraryReveal) {
      if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(140);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-140);
      return;
    }
    if (event.sym == XKB_KEY_Return) {
      if (editingPath) openFolder();
      else if (editingSearch) { editingSearch = false; if (remote) {whCollection=Json::object();searchRemote();} else invalidate(); }
      else if(selectionMode)markWallpaper();
      else apply();
      return;
    }
    if (editingPath || editingSearch) {
      auto& text = editingPath ? pathDraft : query;
      if (event.sym == XKB_KEY_BackSpace && replaceInput) { text.clear(); replaceInput = false; }
      else if (event.sym == XKB_KEY_BackSpace && !text.empty()) {
        auto start = text.size() - 1;
        while (start && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) --start;
        text.erase(start);
      } else if (event.utf32 >= 32 && event.utf32 != 127 && !(event.modifiers & (KeyMod::Ctrl | KeyMod::Alt | KeyMod::Super))) {
        if (replaceInput) { text.clear(); replaceInput = false; }
        char encoded[5]{};
        const int count = xkb_keysym_to_utf8(event.sym, encoded, sizeof(encoded));
        if (count > 1) text.append(encoded, static_cast<std::size_t>(count - 1));
      }
      if (editingSearch && !remote) filter();
      invalidate(); return;
    }
    if(selectionMode && event.sym==XKB_KEY_space){markWallpaper();return;}
    if(!remote && (event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_a){if(!selectionMode)toggleSelection();for(auto i:filtered)marked.insert(items[i].path);invalidate();return;}
    if(!remote && event.sym==XKB_KEY_b){openBuckets();return;}
    if (event.sym == XKB_KEY_i) { openImageAdjustments(); return; }
    if (event.sym == XKB_KEY_c) { theme(); return; }
    if (event.sym == XKB_KEY_w) { openWallhaven("discover"); return; }
    if(selectionMode)return;
    if(event.sym==XKB_KEY_space){gallery.preview=!gallery.preview;invalidate();return;}
    if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_8){setGalleryView(static_cast<GalleryView>(event.sym-XKB_KEY_1));return;}
    if(event.sym==XKB_KEY_g || event.sym==XKB_KEY_Tab){setGalleryView(static_cast<GalleryView>((static_cast<int>(gallery.view)+1)%galleryIds.size()));return;}
    int step=0;
    const int columns=gallery.columns();
    if(event.sym==XKB_KEY_Left || event.sym==XKB_KEY_z || event.sym==XKB_KEY_Z)step=-1;
    if(event.sym==XKB_KEY_Right || event.sym==XKB_KEY_x || event.sym==XKB_KEY_X)step=1;
    if(event.sym==XKB_KEY_Up)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?-columns:-1;
    if(event.sym==XKB_KEY_Down)step=(gallery.view==GalleryView::Wall || gallery.view==GalleryView::Hex)?columns:1;
    if(event.sym==XKB_KEY_Page_Up)step=-gallery.capacity();
    if(event.sym==XKB_KEY_Page_Down)step=gallery.capacity();
    if(step){galleryHeldKey=event.key;galleryRepeating=event.repeat;navigateGallery(step,event.repeat);}
  }

  std::string pageId() const {
    if(bucketsPage)return workspacePage?"workspaces":schedulePage?"schedule":"buckets";
    if(layerSettings && editingBorder)return "border-colour";
    if (layerSettings) return appearanceTab ? "appearance" : effectsTab ? (importingEffect ? "import" : effectMenu ? (addingEffects?"add-effects":"effect-list") : "effects") : selectorLibrary?"picker-library":selectorAdvanced?"selector-fine":"selector";
    if (remote && !galleryActive() && !bucketsPage && !layerSettings && !colors && !about)return "wallhaven-"+whPage;
    if (galleryActive() && (libraryReveal)) return "library-reveal";
    if (colors && imageAdjustmentsPage) return "image-adjustments";
    if (colors) return themeTargetsPage ? "theme-targets" : "palette";
    return about ? "about" : remote ? "wallhaven" : "library";
  }
  void scrollBy(float delta) {
    pageScroll = std::clamp(pageScroll + delta, 0.0F, scrollLimit);
    invalidate();
  }
  // Page renderers use window coordinates; the clipped subtree translates them
  // together. Hit and blur bounds use the same scroll offset in surface space.
  void beginScroll(float top, float bottom, float contentBottom) {
    scrollTop = top; scrollBottom = bottom;
    scrollLimit = std::max(0.0F, contentBottom - bottom);
    pageScroll = std::clamp(pageScroll, 0.0F, scrollLimit);
    auto viewport = std::make_unique<RectNode>();
    viewport->setPosition(188, top); viewport->setSize(window.width() - 188, bottom - top);
    viewport->setStyle({.fillMode = FillMode::None}); viewport->setClipChildren(true);
    auto content = std::make_unique<Node>();
    content->setPosition(-188, -top - pageScroll); content->setSize(window.width(), contentBottom);
    scrollContent = content.get(); viewport->addChild(std::move(content)); root->addChild(std::move(viewport));
  }
  void endScroll() {
    scrollContent = nullptr;
    if (scrollLimit <= 0) return;
    const float track = scrollBottom - scrollTop;
    const float thumb = std::max(28.0F, track * track / (track + scrollLimit));
    rect(*root, window.width() - 15, scrollTop, 5, track, rgbHex(appColours.palette.outline), 2);
    rect(*root, window.width() - 15, scrollTop + (track - thumb) * pageScroll / scrollLimit, 5, thumb, accent, 2);
  }
  Hit visibleBounds(float x, float y, float w, float h) const {
    if (!scrollContent) return {x, y, w, h, {}};
    const float top = std::max(scrollTop, y - pageScroll);
    return {x, top, w, std::max(0.0F, std::min(scrollBottom, y - pageScroll + h) - top), {}};
  }
  void hit(float x, float y, float w, float h, std::function<void()> action) {
    auto bounds = visibleBounds(x, y, w, h);
    if (bounds.h <= 0) return;
    bounds.action = std::move(action); hits.push_back(std::move(bounds));
  }
  Node& contentParent() { return scrollContent ? *scrollContent : *root; }
  void surface(Node& parent, float x, float y, float w, float h, Color fill, float radius = 0) {
    auto node = std::make_unique<GlassNode>();
    node->surface = true; node->surfaceOpacity = fill.a * appearance.opacity / 100;
    node->base = fill; node->cornerRadius = radius;
    node->setPosition(x, y); node->setSize(w, h);
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node));
  }
  RectNode* rect(Node& parent, float x, float y, float w, float h, Color fill, float radius = 0) {
    auto node = std::make_unique<RectNode>(); auto* ptr = node.get();
    node->setPosition(x, y); node->setSize(w, h); node->setStyle({.fill = fill, .radius = radius});
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node)); return ptr;
  }
  void text(Node& parent, float x, float y, const std::string& value, float size, Color color, float width = 0, TextEllipsize ellipsize = TextEllipsize::End) {
    auto node = std::make_unique<TextNode>();
    node->setPosition(x, y + size); node->setSize(width ? width : 600, size + 8);
    node->setText(value); node->setFontSize(size); node->setColor(color);
    node->setMaxWidth(width); node->setMaxLines(1); node->setEllipsize(ellipsize);
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node));
  }
  void button(float x, float y, float w, const std::string& label, std::function<void()> action, bool strong = false, float height = 38) {
    auto node = std::make_unique<GlassNode>();
    if(appearance.colourSource=="noctalia") {
      node->base=rgbHex(appColours.palette.container);node->sheen=rgbHex(appColours.palette.onSurface);
      node->accent=accent;node->error=rgbHex(appColours.palette.error);
    }
    node->setPosition(x, y); node->setSize(w, height);
    auto* body = node.get(); contentParent().addChild(std::move(node));
    const auto bounds = visibleBounds(x, y, w, height);
    controlBounds.push_back(bounds);
    const bool hovered = pointerInside && px >= bounds.x && px < bounds.x + bounds.w && py >= bounds.y && py < bounds.y + bounds.h;
    controls.push_back({body, strong, hovered, hovered && pointerDown, label == "×"});
    styleGlass(controls.back(), appearance.glassButtons, appearance.frosting, tintGlassFallback);
    const float padding = std::min(14.0F, w * 0.1F);
    const float labelWidth = w - padding * 2;
    const auto metrics = window.renderTarget().renderer().measureText(label, 13, {}, labelWidth, 1);
    auto caption = std::make_unique<TextNode>();
    // TextNode's position is a baseline, not the top-left of its visible glyphs.
    caption->setPosition(x + (w - metrics.inkRight - metrics.inkLeft) / 2,
                         y + (height - metrics.inkTop - metrics.inkBottom) / 2);
    caption->setSize(labelWidth, 21); caption->setText(label); caption->setFontSize(13);
    caption->setMaxWidth(labelWidth); caption->setMaxLines(1);
    caption->setColor(strong && !appearance.glassButtons ? rgbHex(appColours.palette.onPrimary) : ink);
    contentParent().addChild(std::move(caption));
    hit(x, y, w, height, std::move(action));
  }
  void slider(float x,float y,float width,float value,float low,float high,float step,std::function<void(float)> set) {
    const float fraction=std::clamp((value-low)/(high-low),0.F,1.F);
    rect(*root,x,y+12,width,4,rgbHex(appColours.palette.outline),2);
    rect(*root,x,y+12,width*fraction,4,accent,2);
    rect(*root,x+(width-16)*fraction,y+6,16,16,ink,8);
    hit(x-4,y-2,width+8,32,[this,x,width,low,high,step,set]{
      sliderDrag=[this,x,width,low,high,step,set](float pointer){
        const auto value=std::clamp(low+std::round(std::clamp((pointer-x)/width,0.F,1.F)*(high-low)/step)*step,low,high);
        set(value);invalidate();
      };sliderDrag(px);
    });
  }
  void dropdownButton(float x,float y,float width,const std::vector<std::string>& options,int selected,std::function<void(int)> choose) {
    const auto anchor=visibleBounds(x,y,width,38);
    iconButton(x,y,width,"chevron-down",options.at(selected),[this,anchor,options,selected,choose]{
      dropdown=Dropdown{anchor,options,choose,selected,std::clamp(selected-3,0,std::max(0,static_cast<int>(options.size())-6))};invalidate();
    });
  }
  void finishScene() {
    std::erase_if(thumbnails, [this](auto& entry) {
      if (visibleThumbnails.contains(entry.first)) return false;
      entry.second->subscription.disconnect();
      runtime.textures.release(entry.second->request);
      return true;
    });
    if (colors && imageAdjustmentsPage) runtime.textures.trimUnused(8);
    if(dropdown) {
      auto& menu=*dropdown;
      const float width=std::max(220.F,menu.anchor.w),height=std::min(6,static_cast<int>(menu.options.size()))*40+12;
      const float x=std::clamp(menu.anchor.x,196.F,window.width()-width-18);
      const float y=menu.anchor.y+menu.anchor.h+height<window.height()-12?menu.anchor.y+menu.anchor.h+4:std::max(68.F,menu.anchor.y-height-4);
      dropdownBounds={x,y,width,height,{}};
      surface(*root,x-2,y-2,width+4,height+4,rgbHex(appColours.palette.outline),10);
      surface(*root,x,y,width,height,rgbHex(appColours.palette.elevated),9);
      const auto firstHit=hits.size();
      for(int row=0;row<6 && menu.first+row<static_cast<int>(menu.options.size());++row) {
        const int at=menu.first+row;const float yy=y+6+row*40;
        if(at==menu.selected || (pointerInside && inside({x,yy,width,40,{}},px,py)))surface(*root,x+4,yy,width-8,38,rgbHex(appColours.palette.hover),6);
        if(at==menu.selected)icon(x+12,yy+10,"check",18,accent);
        text(*root,x+40,yy+11,menu.options[at],13,ink,width-52);
        hit(x,yy,width,40,[this,at]{auto choose=dropdown->choose;dropdown.reset();choose(at);invalidate();});
      }
      std::rotate(hits.begin(),hits.begin()+firstHit,hits.end());
    }
    window.setSceneRoot(root.get());
  }
  bool thumbnail(const std::string& path, float x, float y, float width, float height, float radius = 6, int targetSize = 256, bool contain = false) {
    const ThumbnailKey key{path, targetSize};
    visibleThumbnails.insert(key);
    if(!thumbnails.contains(key)) {
      auto thumb=std::make_unique<Thumbnail>();auto* stable=thumb.get();
      thumb->request.path=path;thumb->request.targetSize=targetSize;
      thumb->request.generation=runtime.textures.generation(path);
      runtime.textures.acquire(thumb->request);
      thumb->subscription=runtime.textures.subscribeReady(thumb->request,[this,stable](TextureHandle texture){stable->texture=texture;invalidate();});
      thumbnails.emplace(key,std::move(thumb));
    }
    const auto& texture=thumbnails.at(key)->texture;
    if (!texture.valid()) return false;
    auto node=std::make_unique<ImageNode>();node->setPosition(x,y);node->setSize(width,height);
    node->setTextureId(texture.id);node->setTextureSize(texture.width,texture.height);node->setFitMode(contain?ImageFitMode::Contain:ImageFitMode::Cover);node->setRadius(radius);
    contentParent().addChild(std::move(node));
    return true;
  }
  void sidebarLogo(int choice, float x, float y, int size) {
    if (choice != 0) {
      const auto path = sidebarLogoAsset(choice);
      // Resample once to the output's buffer pixels, including at fractional scales.
      const int targetSize = static_cast<int>(window.bufferWidthFor(size));
      if (thumbnail(path.string(), x, y, size, size, 0, targetSize)) return;
    }
    const float scale = size / 32.0F;
    rect(*root, x, y, size, size, accent, 10 * scale);
    text(*root, x + 10 * scale, y + 3 * scale, "B", 21 * scale, rgbHex(appColours.palette.onPrimary));
  }
  void icon(float x,float y,const std::string& name,float size,Color color) {
    auto node=std::make_unique<GlyphNode>();node->setCodepoint(GlyphRegistry::lookup(name));
    node->setPosition(x,y+size);node->setSize(size,size);node->setFontSize(size);node->setColor(color);
    contentParent().addChild(std::move(node));
  }
  void iconButton(float x,float y,float width,const std::string& symbol,const std::string& label,std::function<void()> action,bool strong=false) {
    button(x,y,width,"",std::move(action),strong);
    const auto color=strong&&!appearance.glassButtons?rgbHex(appColours.palette.onPrimary):ink;
    icon(x+12,y+10,symbol,18,color);text(*root,x+38,y+10,label,13,color,width-48);
  }
  void choose(const std::string& title,bool folder,bool multiple,std::function<void(const std::vector<fs::path>&)> accept) {
    if(choosingFiles)return;
    choosingFiles=true;invalidate();const auto initial=directory;
    launch([this,title,folder,multiple,initial,accept=std::move(accept)]{
      std::vector<fs::path> paths;std::string error;
      try{paths=chooseFiles(title,folder,multiple,initial,alive);}catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,paths,error,accept]{if(!alive)return;choosingFiles=false;
        if(!error.empty())status=bucketStatus=error;else if(!paths.empty())accept(paths);invalidate();});
    });
  }
  void chooseFolder() {
    choose("Choose wallpaper folder",true,false,[this](const auto& paths){pathDraft=paths.front().string();openFolder();});
  }
  void addBucketFiles() {
    const auto id=selectedBucket;
    choose("Add wallpapers to "+bucketConfig["buckets"][id]["name"].get<std::string>(),false,true,[this,id](const auto& paths){
      Json files=Json::array();for(const auto& path:paths)files.push_back(path.string());
      addBucketPaths(id,files);
    });
  }
  void addBucketFolders() {
    const auto id=selectedBucket;
    choose("Add folders to "+bucketConfig["buckets"][id]["name"].get<std::string>(),true,true,[this,id](const auto& paths){
      Json folders=Json::array();for(const auto& path:paths)folders.push_back(path.string());
      if(bucketOperation({{"action","add-folder"},{"bucket",id},{"paths",folders}})) {
        selectedBucket=id;
        bucketStatus="Folders linked. Includes wallpapers in subfolders.";
      }
    });
  }
  void toggleSelection() {
    selectionMode=!selectionMode;gallery.preview=false;
    if(selectionMode){selectionView=gallery.view;gallery.setView(GalleryView::Wall);}
    else {gallery.setView(selectionView);marked.clear();libraryBucketTarget.clear();}
    rescan();invalidate();
  }
  void updateCompositorBlur() {
    std::vector<BlurBox> boxes;
    // Frost the entire translucent background, independently of button finish.
    if (appearance.frosting > 0)
      boxes.push_back({0, 0, static_cast<int>(window.width()), static_cast<int>(window.height())});
    runtime.connection.extension<CompositorBlur>().apply(window.wlSurface(), boxes);
  }
  void updateControls() {
    bool changed = false;
    for (std::size_t i = 0; i < controls.size(); ++i) {
      auto& control = controls[i];
      const auto& bounds = controlBounds[i];
      const bool hovered = pointerInside && px >= bounds.x && px < bounds.x + bounds.w
        && py >= bounds.y && py < bounds.y + bounds.h;
      const bool pressed = hovered && pointerDown;
      if (hovered == control.hovered && pressed == control.pressed) continue;
      control.hovered = hovered; control.pressed = pressed; styleGlass(control, appearance.glassButtons, appearance.frosting, tintGlassFallback); changed = true;
    }
    if (changed) window.requestRedraw();
  }
  void previewAppearance() {
    refreshAppColours();
    appearanceStatus = "Preview changes immediately. Save to keep them.";
    invalidate();
  }
  void changeOpacity(float delta) { appearance.opacity = std::clamp(appearance.opacity + delta, 0.0F, 100.0F); previewAppearance(); }
  void changeFrosting(float delta) { appearance.frosting = std::clamp(appearance.frosting + delta, 0.0F, 100.0F); previewAppearance(); }
  void saveAppAppearance() {
    try {
      saveAppearance(appearance);
      savedAppearance = appearance;
      appearanceStatus = "Appearance saved.";
    } catch (const std::exception& e) {
      appearanceStatus = e.what();
      invalidate();
      return;
    }
    try {
      std::string icon = "ballpaper";
      if (savedAppearance.sidebarLogo != 0) {
        const auto path = sidebarLogoAsset(savedAppearance.sidebarLogo);
        if (!fs::is_regular_file(path)) throw std::runtime_error("Logo file is missing");
        icon = path.string();
      }
      setDesktopLauncherIcon(icon);
    } catch (const std::exception& e) {
      appearanceStatus = "Appearance saved. Launcher icon update failed: " + std::string(e.what());
    }
    invalidate();
  }
  bool effectsActive() const { return layerSettings && effectsTab && !effectMenu && !importingEffect; }
  void schedulePreview() {
    if (!effectsActive() || !previewPlaying || preview.animating() || preview.loading() || previewItems.size() < 2 || previewTimer.active()) return;
    previewTimer.start(std::chrono::milliseconds(transition.interval), [this] { if (effectsActive() && previewPlaying) stepPreview(1); });
  }
  void loadPreview() {
    previewTimer.stop();
    if (previewItems.empty()) { previewCaption = "Choose a folder containing images to preview transitions."; invalidate(); return; }
    const auto item = previewItems[previewIndex];
    previewCaption = "Loading " + item.name + "…";
    preview.load(item.path, "cover", transition, 1280, [this, item](bool ok) {
      if (ok) {
        previewCaption = std::to_string(previewIndex + 1) + " / " + std::to_string(previewItems.size()) + " · " + item.name;
      } else {
        effectsStatus = "Skipped unreadable image: " + item.name;
        previewItems.erase(previewItems.begin() + previewIndex);
        if (!previewItems.empty()) previewIndex = (previewIndex + previewItems.size() - (previewDirection < 0 ? 1 : 0)) % previewItems.size();
        else previewIndex = 0;
        previewCaption = previewItems.empty() ? "No readable images in this folder." : "Loading next image…";
        // Cached failures can complete synchronously; continue on the next event turn.
        DeferredCall::callLater([this] { if (alive && effectsActive() && !previewItems.empty()) loadPreview(); });
      }
      invalidate();
    });
    invalidate();
  }
  void resetPreview() {
    previewTimer.stop(); preview.clear(); previewItems.clear(); previewIndex = 0; previewDirection = 1;
    const auto chosen = selected < filtered.size() ? items[filtered[selected]].path : std::string{};
    for (auto index : filtered) {
      const auto& item = items[index];
      if (!isVideo(item.path) && item.url.empty()) {
        if (item.path == chosen) previewIndex = previewItems.size();
        previewItems.push_back(item);
      }
    }
    if(previewItems.empty()){
      for(const auto* name:{"previews/warm.png","previews/cool.png"}){const auto path=pickerAsset(name);if(fs::exists(path)){Item item;item.path=path.string();item.name="Example wallpaper";previewItems.push_back(item);}}
    }
    loadPreview();
  }
  void openEffects() {
    bucketsPage=false;
    effectAssignment.reset();effectRoleFilter=0;
    openLayerSettings(); effectsTab = true; effectMenu=true; addingEffects=false; importingEffect=false; prepareEffectSamples();
    if (remote) { remote = false; query.clear(); rescan(); }
    else if (!scanning) resetPreview();
    invalidate();
  }
  void stepPreview(int direction) {
    if (previewItems.size() < 2) return;
    previewStepping = true; previewDirection = direction;
    previewIndex = (previewIndex + previewItems.size() + direction) % previewItems.size();
    loadPreview();
  }
  void togglePreview() {
    previewPlaying = !previewPlaying; previewStepping = false;skipPreviewDelta=previewPlaying;
    if (!previewPlaying) previewTimer.stop();
    else if (preview.animating()) { window.requestRedraw(); window.requestFrameTick(); }
    else schedulePreview();
    invalidate();
  }
  void changeEffectSettings(bool demonstrate = false) {
    effectsStatus = "Preview updated · Save to use these settings on the desktop.";
    previewTimer.stop(); preview.configure(transition);
    if (demonstrate && previewPlaying && !preview.animating() && !preview.loading()) stepPreview(1);
    else schedulePreview();
    invalidate();
  }
  void chooseEffectId(const std::string& id) {
    const auto* effect=effectLibrary.find(id);if(!effect)return;
    if(effectAssignment && !effect->supports(*effectAssignment)){effectsStatus="This effect does not support the selected role.";invalidate();return;}
    if(effectAssignment) {
      auto& style=layerConfig.layouts[selectorIndex()];
      if(*effectAssignment==Departure)style.departureEffect=id;
      else if(*effectAssignment==Expansion)style.expansionEffect=id;
      effectAssignment.reset();effectRoleFilter=0;effectsTab=false;effectMenu=false;pageScroll=0;
      settingsStatus="Unsaved animation changes. Preview the combination, then Save.";invalidate();return;
    }
    if(!effect->supports(Wallpaper) || (effectRoleFilter && effectRoleFilter!=Wallpaper)) {
      auto& style=layerConfig.layouts[selectorIndex()];
      if(effectRoleFilter==Departure)style.departureEffect=id;
      else if(effect->supports(Expansion))style.expansionEffect=id;
      else style.departureEffect=id;
      effectsTab=false;selectorLibrary=false;selectionPreviewPage=true;restartSelectionPreview();invalidate();return;
    }
    if(transition.effect!=id){transition.duration=effect->duration;transition.direction=std::string(defaultTransitionDirection(id));}
    transition.effect=id;transition.selection="fixed";transition.shader=effect->shader;effectMenu=importingEffect=editingEffectSearch=false;
    changeEffectSettings(true);
    if(!preview.ready())resetPreview();
  }
  void cycleEffect(int direction=1) {
    std::vector<std::string> ids;for(const auto& e:effectLibrary.effects)if(e.enabled && e.supports(Wallpaper))ids.push_back(e.id);
    if(ids.empty())return;
    const auto found=std::ranges::find(ids,transition.effect);
    int index=found==ids.end()?0:found-ids.begin();
    chooseEffectId(ids[(index+direction+ids.size())%ids.size()]);
  }
  void cycleDirection() {
    const auto motion = transitionMotion(transition.effect);
    if (motion == TransitionMotion::Fixed || motion == TransitionMotion::Falling) return;
    if (motion == TransitionMotion::Vertical) {
      transition.direction = transition.direction == "up" ? "down" : "up";
      changeEffectSettings(true); return;
    }
    auto i = std::ranges::find(transitionDirections, transition.direction) - transitionDirections.begin();
    transition.direction = transitionDirections[(i + 1) % transitionDirections.size()]; changeEffectSettings(true);
  }
  void adjustDuration(int delta) { transition.duration = std::clamp(transition.duration + delta, 100, 5000); changeEffectSettings(); }
  void adjustInterval(int delta) { transition.interval = std::clamp(transition.interval + delta, 500, 30000); changeEffectSettings(); }
  void closeEffectMenu() {
    effectMenu = false; schedulePreview();
    if (preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
    invalidate();
  }
  void saveEffects() {
    transition.direction = effectiveTransitionDirection(transition.effect, transition.direction);
    try { saveTransitionConfig(transition); savedTransition = transition; effectsStatus = "Saved · Used for automatic wallpaper rotation."; }
    catch (const std::exception& e) { effectsStatus = e.what(); }
    invalidate();
  }
  static bool inside(const Hit& b,float x,float y){return x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h;}
  void paragraph(float x,float y,const std::string& value,float width,float size=12,int lines=3){
    auto node=std::make_unique<TextNode>();node->setPosition(x,y+size);node->setSize(width,(size+6)*lines);
    node->setText(value);node->setFontSize(size);node->setColor(muted);node->setMaxWidth(width);node->setMaxLines(lines);
    contentParent().addChild(std::move(node));
  }
  std::pair<float,float> editorDisplay() const {
    for(const auto& display:runtime.connection.outputs())if(output=="*" || output==display.connectorName){
      const auto w=display.logicalWidth>0?display.logicalWidth:display.width;
      const auto h=display.logicalHeight>0?display.logicalHeight:display.height;
      if(w>0 && h>0)return {static_cast<float>(w),static_cast<float>(h)};
    }
    return {1920,1080};
  }
  void diagram(float x,float y,float width,float height,int index,bool guides=false){
    auto box=std::make_unique<RectNode>();box->setPosition(x,y);box->setSize(width,height);
    box->setStyle({.fill=rgbHex(appColours.palette.sidebar),.radius=6});box->setClipChildren(true);
    auto node=std::make_unique<LayoutDiagramNode>();node->setSize(width,height);node->config=layerConfig;node->index=index;
    const auto [dw,dh]=editorDisplay();node->displayWidth=dw;node->displayHeight=dh;node->guides=guides;node->tool=placementTool;
    box->addChild(std::move(node));contentParent().addChild(std::move(box));
  }
  void renderPickerLibrary(float left,float area,float /*w*/,float h){
    const int columns=area>=760?3:2;const float cell=(area-(columns-1)*16)/columns;
    beginScroll(126,h-88,126+((8+columns-1)/columns)*210);
    for(int i=0;i<8;++i){
      const float x=left+(i%columns)*(cell+16),y=126+(i/columns)*210;
      surface(*root,x,y,cell,194,rgbHex(appColours.palette.elevated),10);
      diagram(x+10,y+10,cell-20,108,i);
      text(*root,x+12,y+128,std::string(galleryNames[i]),16,ink,cell-24);
      paragraph(x+12,y+153,std::string(layoutDescription(i)),cell-24,11,2);
      if(savedLayerView==galleryIds[i])text(*root,x+cell-100,y+12,"Saved picker",10,accent,90);
      hit(x,y,cell,194,[this,i]{chooseSelectorLayout(i);});
    }
    endScroll();text(*root,left,h-61,"Choose a card to edit · 1–8 opens a layout · Changes apply when saved",11,muted,area);
  }
  float placementHeight(float area) const {
    const auto [dw,dh]=editorDisplay();return std::min(std::clamp(window.height()-390.F,130.F,260.F),area*dh/dw);
  }
  void renderPlacement(float left,float area){
    const int index=selectorIndex();
    std::vector<std::pair<PlacementTool,std::string>> modes{{PlacementTool::Move,index==7?"Place focus":"Position"},{PlacementTool::Height,"Band height"}};
    if(index==7)modes.insert(modes.begin()+1,{PlacementTool::Aim,"Aim fan"});
    if(index==1 || index==4 || index==5 || index==6)modes.push_back({PlacementTool::Cards,"Card size"});
    if(index!=2 && index!=3)modes.push_back({PlacementTool::Angle,index==7?"Fan opening":"Angle"});
    if(index==4)modes.push_back({PlacementTool::Ring,"Ring size"});
    const float cell=(area-(modes.size()-1)*6)/modes.size();
    for(std::size_t i=0;i<modes.size();++i){const auto [tool,label]=modes[i];
      button(left+i*(cell+6),182,cell,label,[this,tool]{placementTool=tool;invalidate();},placementTool==tool,34);
    }
    paragraph(left,232,std::string(placementHelp(index,placementTool)),area,12,2);
    const auto [dw,dh]=editorDisplay();const float height=placementHeight(area),width=height*dw/dh;
    const float x=left+(area-width)/2,y=278;
    diagram(x,y,width,height,index,true);
    placementBounds=visibleBounds(x,y,width,height);
    // Keep the original canvas dimensions for pointer mapping even when partly clipped.
    placementCanvas={x,y,width,height,{}};
    if(placementTool==PlacementTool::Angle || placementTool==PlacementTool::Aim){
      const auto style=editorStyle(layerConfig,index);const float degrees=placementTool==PlacementTool::Aim?fanDirectionDegrees(style):index==7?style.fanSpread:style.angle;
      text(*root,left,y+height+10,std::to_string(static_cast<int>(std::round(degrees)))+(placementTool==PlacementTool::Aim?"° · 0° up · 90° right · 180° down · 270° left":"° · drag left / right to adjust"),12,accent,area);
    }else text(*root,left,y+height+10,"Screen preview · "+std::to_string(static_cast<int>(dw))+" × "+std::to_string(static_cast<int>(dh)),11,muted,area);
  }
  void updatePlacement(){
    if(placementCanvas.w<=0 || placementCanvas.h<=0)return;
    const float x=(px-placementCanvas.x)/placementCanvas.w,y=(py+pageScroll-placementCanvas.y)/placementCanvas.h;
    const auto [dw,dh]=editorDisplay();placeLayout(layerConfig,selectorIndex(),placementTool,x,y,dw,dh);
    settingsStatus="Placement updated. Save to use it with your hotkey.";invalidate();
  }
  fs::path pickerAsset(const fs::path& name) const {
    const auto base = fs::read_symlink("/proc/self/exe").parent_path().parent_path();
    for (const auto& directory : {base / "data", base / "share/ballpaper"}) {
      if (fs::exists(directory / name)) return directory / name;
    }
    return fs::path(BALLPAPER_INSTALL_ASSETS).parent_path() / name;
  }
  fs::path sidebarLogoAsset(int choice) const {
    return pickerAsset("logos/ballpaper-logo-" + std::to_string(choice) + ".png");
  }
  void prepareEffectSamples(){
    if(sampleA.ready() && sampleB.ready())return;
    const auto a=pickerAsset("previews/warm.png"),b=pickerAsset("previews/cool.png");
    if(fs::exists(a) && !sampleA.loading())sampleA.load(a.string(),"cover",{},320,[](bool){});
    if(fs::exists(b) && !sampleB.loading())sampleB.load(b.string(),"cover",{},320,[](bool){});
  }
  void changeEffectMembership(const std::string& id,bool enabled){
    try{
      auto next=effectLibrary;auto* e=next.find(id);if(!e)return;e->enabled=enabled;
      saveEffectLibrary(next);effectLibrary=std::move(next);
      effectsStatus=enabled?"Added to My effects.":"Hidden from the library. Saved assignments are unchanged.";
      hoveredEffect.clear();invalidate();
    }catch(const std::exception& e){effectsStatus=e.what();invalidate();}
  }
  void renderEffectLibrary(float left,float area,float w,float h){
    if(effectAssignment)button(left,80,area,"← Back to picker · choosing "+roleName(*effectAssignment),[this]{effectAssignment.reset();effectRoleFilter=0;effectsTab=false;effectMenu=false;invalidate();});
    button(left,126,140,addingEffects?"← My effects":"Add effects",[this]{addingEffects=!addingEffects;effectQuery.clear();editingEffectSearch=false;invalidate();});
    if(!effectAssignment)button(w-192,126,162,"Import effect…",[this]{importingEffect=true;editingEffectSearch=false;importError.clear();replaceInput=true;invalidate();},true);
    surface(*root,left,174,area-190,28,rgbHex(appColours.palette.elevated),6);
    text(*root,left+10,182,effectQuery.empty()&&!editingEffectSearch?"Find effects…  ·  Ctrl+F":effectQuery+(editingEffectSearch?"│":""),12,muted,area-210);
    hit(left,174,area-190,28,[this]{editingEffectSearch=true;replaceInput=true;invalidate();});
    const std::vector<unsigned> roleValues=effectAssignment?std::vector<unsigned>{Departure,Expansion}:std::vector<unsigned>{0,Wallpaper,Departure,Expansion};
    const std::vector<std::string> roleLabels=effectAssignment?std::vector<std::string>{"Departure","Expansion"}:std::vector<std::string>{"All roles","Automatic swap","Departure","Expansion"};
    dropdownButton(w-210,174,180,roleLabels,std::ranges::find(roleValues,effectRoleFilter)-roleValues.begin(),[this,roleValues](int at){
      effectRoleFilter=roleValues[at];if(effectAssignment)effectAssignment=static_cast<EffectRole>(effectRoleFilter);
      pageScroll=0;hoveredEffect.clear();invalidate();
    });
    std::vector<const EffectDefinition*> entries;for(const auto& e:effectLibrary.effects)if(e.enabled!=addingEffects && (!effectRoleFilter || (e.roles & effectRoleFilter)) && (effectQuery.empty() || lower(e.name+" "+e.description+" "+effectTags(e)).find(lower(effectQuery))!=std::string::npos))entries.push_back(&e);
    const int columns=area>=760?3:2;const float cell=(area-(columns-1)*14)/columns;
    beginScroll(208,h-112,208+((entries.size()+columns-1)/columns)*206);
    TransitionNode from,to;sampleA.paint(from);sampleB.paint(to);
    for(std::size_t i=0;i<entries.size();++i){
      const auto& e=*entries[i];const float x=left+(i%columns)*(cell+14),y=208+(i/columns)*206;
      if(y+194-pageScroll<scrollTop || y-pageScroll>scrollBottom)continue;
      surface(*root,x,y,cell,194,rgbHex(appColours.palette.elevated),10);
      if(!e.supports(Wallpaper) || effectRoleFilter==Expansion || effectRoleFilter==Departure) {
        auto clip=std::make_unique<Node>();clip->setPosition(x+8,y+8);clip->setSize(cell-16,88);clip->setClipChildren(true);
        auto node=std::make_unique<SliceNode>();auto* tile=node.get();node->texture=to.current;node->style.radius=5;
        const bool expanding=effectRoleFilter!=Departure && e.supports(Expansion);
        auto update=[tile,id=e.id,width=cell-16,expanding](float t){
          GalleryCard source;source.x=width/2;source.y=44;source.width=width*.52F;source.height=62;
          const auto card=expanding?departingCard(source,departureMotion(id,GalleryView::Slices),true,t,width,88):
            departingEffectCard(source,id,GalleryView::Slices,t,width,88);
          tile->setPosition(card.x-card.width/2,card.y-card.height/2);tile->setSize(card.width,card.height);
          tile->sliceWidth=card.width;tile->setOpacity(card.alpha);tile->setRotation(card.rotation);tile->yaw=card.yaw;tile->depth=card.depth;
          tile->expansionEffect=expanding?id:"";tile->expansionProgress=t;tile->markPaintDirty();
        };
        update(hoveredEffect==e.id?std::min(effectPhase,1.F):.42F);
        motionTileFrames.push_back({e.id,std::move(update)});clip->addChild(std::move(node));contentParent().addChild(std::move(clip));
      } else {
        auto node=std::make_unique<TransitionNode>();node->setPosition(x+8,y+8);node->setSize(cell-16,88);
        node->current=to.current;node->previous=from.current;node->config.effect=e.id;node->config.shader=e.shader;
        node->config.direction=std::string(defaultTransitionDirection(e.id));node->config.duration=e.duration;
        node->progress=hoveredEffect==e.id?std::min(effectPhase,1.F):.42F;
        effectTileNodes.push_back({e.id,node.get()});contentParent().addChild(std::move(node));
      }
      text(*root,x+10,y+105,e.name,14,ink,cell-20);
      paragraph(x+10,y+129,e.description,cell-20,11,2);
      text(*root,x+10,y+161,effectTags(e),10,accent,cell-94);
      text(*root,x+10,y+180,e.supports(Expansion)||e.supports(Departure)?"All picker shapes":e.custom()?"Imported":"Wallpaper change",10,muted,cell-94);
      button(x+cell-82,y+162,72,addingEffects?"Show":"Hide",[this,id=e.id]{changeEffectMembership(id,addingEffects);},false,26);
      effectCards.push_back({visibleBounds(x,y,cell,158),e.id});
      hit(x,y,cell,158,[this,id=e.id]{chooseEffectId(id);});
    }
    if(entries.empty())paragraph(left,228,!effectQuery.empty()?"No matching effects. Try a different name or clear the search.":addingEffects?"All available effects are already in My effects. Import a JSON package or GLSL transition to add more.":"Your effect library is empty. Choose Add effects to restore effects or import your own.",area,15,4);
    endScroll();paragraph(left,h-96,effectsStatus,area,11,3);
  }
  void importEffect(){
    try{
      auto definition=readEffectImport(importDraft);
      if(!runtime.renderer.makeCurrent(window.renderTarget()))throw std::runtime_error("Could not prepare the effect preview.");
      ShaderProgram validation;validation.create(transitionVertex,customTransitionFragment(definition.shader).c_str());
      auto next=effectLibrary;const auto id=addEffect(next,std::move(definition));saveEffectLibrary(next);effectLibrary=std::move(next);
      importError.clear();chooseEffectId(id);effectsStatus="Imported into My effects. Preview it, then Save to use it on your desktop.";
    }catch(const std::exception& e){importError=e.what();invalidate();}
  }
  void renderEffectImport(float left,float area,float w,float h){
    beginScroll(126,h-112,480);
    text(*root,left,128,"Import a custom effect",21,ink,area);
    paragraph(left,164,"Choose a Ballpaper effect JSON package or a GLSL transition file. The app copies it into your library after checking that it compiles.",area,13,3);
    surface(*root,left,232,area,38,rgbHex(appColours.palette.elevated),8);
    text(*root,left+12,243,importDraft.empty()?"Paste the file path here…":importDraft+"│",13,ink,area-24,TextEllipsize::Start);
    hit(left,232,area,38,[this]{replaceInput=true;invalidate();});
    paragraph(left,292,"GLSL effects use transition(vec2 uv), progress, getFromColor(uv) and getToColor(uv). See docs/custom-effects.md for the format and a working example.",area,12,4);
    if(!importError.empty())paragraph(left,378,importError,area,12,5);
    endScroll();
    button(left,h-60,110,"Cancel",[this]{importingEffect=false;effectMenu=true;invalidate();});
    button(w-192,h-60,162,"Import & preview",[this]{importEffect();},true);
  }
  void renderEffects(float left, float area, float w, float h) {
    if(importingEffect){renderEffectImport(left,area,w,h);return;}
    if(effectMenu){renderEffectLibrary(left,area,w,h);return;}
    const float contentHeight = std::max(h, 700.0F);
    beginScroll(116, h - 112, contentHeight - 106);
    text(*root, left, 123, "Preview only · Save makes this your default", 12, muted, area);
    button(left, 150, area - 88, effectName(transition.effect), [this] { effectMenu = !effectMenu; invalidate(); }, true);
    button(w - 110, 150, 36, "←", [this] { cycleEffect(-1); });
    button(w - 66, 150, 36, "→", [this] { cycleEffect(1); });
    const auto motion=transitionMotion(transition.effect);
    if(motion==TransitionMotion::Cardinal || motion==TransitionMotion::Vertical) {
      const std::vector<std::string> directions=motion==TransitionMotion::Vertical?std::vector<std::string>{"up","down"}:std::vector<std::string>{"left","right","up","down"};
      const auto at=std::ranges::find(directions,transition.direction)-directions.begin();
      dropdownButton(left,196,128,directions,std::min(static_cast<int>(at),static_cast<int>(directions.size())-1),[this,directions](int at){transition.direction=directions[at];changeEffectSettings();});
    } else text(*root,left,207,motion==TransitionMotion::Falling?"Falls down":"Fixed motion",13,muted,128);
    text(*root,left+148,196,"Duration",13,ink,area-300);
    text(*root,w-140,196,std::to_string(transition.duration)+" ms",13,ink,110);
    slider(left+148,214,area-148,transition.duration,100,5000,100,[this](float v){transition.duration=v;changeEffectSettings();});
    text(*root,left,250,"Preview pause",13,ink,area-120);
    text(*root,w-140,250,std::to_string(transition.interval/1000.F).substr(0,4)+" s",13,ink,110);
    slider(left+148,260,area-148,transition.interval,500,30000,500,[this](float v){transition.interval=v;changeEffectSettings();});
    const float previewHeight = contentHeight - 472;
    rect(*root, left, 288, area, previewHeight, rgbHex(appColours.palette.sidebar));
    auto node = std::make_unique<TransitionNode>(); previewNode = node.get();
    node->setPosition(left, 288); node->setSize(area, previewHeight); preview.paint(*node); contentParent().addChild(std::move(node));
    text(*root, left, contentHeight - 178, previewCaption, 12, muted, area);
    button(left, contentHeight - 148, 90, "Previous", [this] { stepPreview(-1); });
    button(left + 98, contentHeight - 148, 100, previewPlaying ? "Pause" : "Play", [this] { togglePreview(); }, previewPlaying);
    button(left + 206, contentHeight - 148, 90, "Next", [this] { stepPreview(1); });
    text(*root, left + 310, contentHeight - 137, "← → browse · Space pause", 10, muted, area - 310);
    endScroll();
    text(*root, left, h - 96, effectsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { const auto start=transition.revealStart,duration=transition.revealDuration; transition = {}; transition.revealStart=start;transition.revealDuration=duration;changeEffectSettings(); });
    button(w - 278, h - 60, 100, "Revert", [this] { transition = savedTransition; changeEffectSettings(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveEffects(); }, true);
  }
  void markWallpaper() {
    if(remote || filtered.empty())return;
    const auto path=items[filtered[selected]].path;
    if(!marked.erase(path))marked.insert(path);
    invalidate();
  }
  void openBuckets() {

    bucketsPage=true;layerSettings=colors=about=editingPath=editingSearch=false;
    bucketEdit.clear();workspacePage=schedulePage=bucketMenu=false;workspaceTarget.clear();
    addingToBucket=false;
    try {bucketConfig=loadBuckets();if(!bucketConfig["buckets"].contains(selectedBucket))selectedBucket="all";}
    catch(const std::exception& e){bucketStatus=e.what();}
    invalidate();
  }
  bool bucketOperation(const Json& operation) {
    try {
      const bool presentationOnly=operation.at("action")=="picker" || operation.at("action")=="workspace-transition";
      bucketConfig=changeBuckets(operation);
      if(!bucketConfig["buckets"].contains(selectedBucket))selectedBucket="all";
      bucketStatus="Changes saved.";
      if(!remote && !presentationOnly)rescan();
      invalidate();return true;
    }catch(const std::exception& e){bucketStatus=e.what();invalidate();return false;}
  }
  bool addBucketPaths(const std::string& id,const Json& paths) {
    if(paths.empty()){bucketStatus="Select wallpapers to add.";invalidate();return false;}
    const auto before=bucketConfig["buckets"].at(id)["members"].size();
    if(!bucketOperation({{"action","add"},{"bucket",id},{"paths",paths}}))return false;
    selectedBucket=id;
    const auto added=bucketConfig["buckets"].at(id)["members"].size()-before;
    bucketStatus=added?"Added "+std::to_string(added)+(added==1?" wallpaper to ":" wallpapers to ")+bucketConfig["buckets"][id]["name"].get<std::string>()+".":"These wallpapers are already in this bucket.";
    pageScroll=0;invalidate();return true;
  }
  bool addMarkedToBucket(const std::string& id) {
    if(!addBucketPaths(id,marked))return false;
    if(selectionMode)toggleSelection();else marked.clear();
    addingToBucket=false;bucketMenu=false;
    return true;
  }
  std::string& bucketInput() {return bucketEdit=="interval"?intervalDraft[intervalField]:bucketDraft;}
  void beginBucketEdit(const std::string& field) {
    bucketMenu=false;bucketEdit=field;replaceInput=true;
    bucketDraft=field=="rename"?bucketConfig["buckets"][selectedBucket]["name"].get<std::string>():"";
    if(field=="interval") {
      const auto& bucket=bucketConfig["buckets"][selectedBucket];
      const int minimum=bucket["interval_seconds"],maximum=bucket.value("interval_max_seconds",minimum);
      randomInterval=maximum>minimum;intervalField=1;
      for(int row=0;row<2;++row) {
        const int seconds=row?maximum:minimum;
        intervalDraft[row*3]=std::to_string(seconds/3600);
        intervalDraft[row*3+1]=std::to_string(seconds/60%60);
        intervalDraft[row*3+2]=std::to_string(seconds%60);
      }
    }
    if(field!="interval")pageScroll=0;
    bucketStatus.clear();invalidate();
  }
  void startAutomation() {
    const bool linked=std::ranges::any_of(bucketConfig["buckets"],[](const auto& b){return !b.value("wallhaven",Json::array()).empty();});
    launch([this,linked]{
      std::string error;try{ensureDaemon(alive);if(!request({{"command","workspaces"}}).value("ok",false))throw std::runtime_error("Restart the older wallpaper service from Workspaces to apply assignments and timers.");
        if(linked && !request({{"command","wallhaven"}}).value("ok",false))throw std::runtime_error("Restart the older wallpaper service from Workspaces to refresh Wallhaven sources.");
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,error]{if(!alive)return;if(!error.empty())bucketStatus="Saved, but automation could not start: "+error;invalidate();});
    });
  }
  void commitBucketEdit() {
    try {
      Json op{{"action",bucketEdit},{"bucket",selectedBucket}};
      const auto field=bucketEdit,draft=bucketDraft;
      if(field=="interval") {
        auto duration=[&](int row) {
          long long seconds=0;
          for(int column=0;column<3;++column) {
            const auto& input=intervalDraft[row*3+column];std::size_t used=0;
            const auto value=input.empty()?0:std::stoll(input,&used);
            if(used!=input.size() || value<0 || value>(column?59:8760))
              throw std::runtime_error("Use whole hours (0–8760), minutes (0–59), and seconds (0–59).");
            seconds+=value*std::array{3600,60,1}[column];
          }
          if(seconds>31536000)throw std::runtime_error("Choose a duration up to 365 days.");
          return seconds;
        };
        const auto minimum=duration(0),maximum=randomInterval?duration(1):minimum;
        if(randomInterval && (!minimum || maximum<minimum))throw std::runtime_error("Random range needs a nonzero minimum and a maximum at least as long.");
        op["action"]="rotation";op["seconds"]=minimum;op["max_seconds"]=maximum;
      }else op["name"]=draft;
      if(bucketOperation(op)) {
        bucketEdit.clear();if(field=="create") {
          selectedBucket=bucketId(bucketConfig,draft);
          if(!whPendingSource.empty() || whPendingItem)finishWallhavenBucket(selectedBucket);
          else if(addingToBucket)addMarkedToBucket(selectedBucket);
        }
        if(field=="interval")startAutomation();
      }
    }catch(const std::exception& e){bucketStatus=e.what();}
    invalidate();
  }
  void refreshWorkspaces() {
    workspacePage=true;bucketMenu=false;bucketEdit.clear();
    compositorWorkspaces.tick();workspaceRows=compositorWorkspaces.rows;
    if(fetchingWorkspaces)return;
    fetchingWorkspaces=true;invalidate();
    launch([this]{
      bool supported=false;std::string error;
      try {
        ensureDaemon(alive);
        const auto result=request({{"command","workspaces"}});
        supported=result.value("ok",false) && result.contains("workspaces");
        if(!supported)error="The running wallpaper service is an older version. Restart it to apply workspace assignments.";
        else if(!result.value("connected",false))error=result.value("error","");
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,supported,error]{if(!alive)return;fetchingWorkspaces=false;serviceWorkspaceReady=supported;
        workspaceServiceError=error;invalidate();});
    });
  }
  void restartWorkspaceService() {
    if(restartingService)return;
    restartingService=true;invalidate();
    launch([this]{
      std::string error;
      try {
        stopServiceForRestart();ensureDaemon(alive);
        if(!request({{"command","workspaces"}}).value("ok",false))throw std::runtime_error("An older service restarted automatically. Update its startup command to use this build's ballpaperd.");
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,error]{if(!alive)return;restartingService=false;workspaceServiceError=error;
        if(error.empty()){bucketStatus="Wallpaper service restarted. Saved assignments are active.";refreshWorkspaces();}else invalidate();});
    });
  }
  void rotationControl(const std::string& action) {
    launch([this,action]{
      std::string message;
      try {
        ensureDaemon(alive);const auto result=request({{"command","rotation"},{"action",action},{"output","*"}});
        if(!result.value("ok",false))throw std::runtime_error(result.value("error","Rotation failed"));
        message=action=="pause"?"Automatic rotation paused on all displays.":action=="resume"?"Automatic rotation resumed on all displays.":"Next wallpaper requested on all displays.";
      }catch(const std::exception& e){message=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,message]{if(!alive)return;bucketStatus=message;invalidate();});
    });
  }
  std::vector<std::string> bucketIds() const {
    std::vector<std::string> ids;for(const auto& [id,value]:bucketConfig["buckets"].items())ids.push_back(id);
    std::sort(ids.begin(),ids.end(),[this](const auto& a,const auto& b){if(a=="all" || b=="all")return a=="all" && b!="all";return lower(bucketConfig["buckets"][a]["name"])<lower(bucketConfig["buckets"][b]["name"]);});
    return ids;
  }
  void renderBucketEditor(float left,float area,float h) {
    text(*root,left,132,bucketEdit=="create"?"Create a bucket":"Rename bucket",20,ink,area);
    text(*root,left,170,"Give this collection a name.",13,muted,area);
    button(left,210,area,bucketDraft+"│",[this]{replaceInput=true;});
    iconButton(left,266,120,"check","Save",[this]{commitBucketEdit();},true);
    iconButton(left+128,266,120,"x","Cancel",[this]{bucketEdit.clear();invalidate();});
    text(*root,left,h-26,bucketStatus,12,muted,area);
  }
  void renderBucketMenu(float left,float area,float h) {
    text(*root,left,130,!whPendingSource.empty()?"Link Wallhaven source to…":whPendingItem?"Add Wallhaven wallpaper to…":addingToBucket?"Add "+std::to_string(marked.size())+" selected to…":workspaceTarget.empty()?"Choose a bucket":"Assign a bucket",20,ink,area);
    auto ids=bucketIds();if(addingToBucket || !whPendingSource.empty() || whPendingItem)std::erase(ids,"all");
    beginScroll(174,h-76,184+ids.size()*52);
    for(std::size_t i=0;i<ids.size();++i) {
      const auto id=ids[i];
      iconButton(left,184+i*52,area,"folder",bucketConfig["buckets"][id]["name"],[this,id]{
        if(!whPendingSource.empty() || whPendingItem){finishWallhavenBucket(id);return;}
        if(!workspaceTarget.empty()) {
          if(bucketOperation({{"action","assign"},{"workspace",workspaceTarget},{"bucket",id}}))startAutomation();
          workspaceTarget.clear();
        } else if(addingToBucket) {
          if(!addMarkedToBucket(id))return;
        } else selectedBucket=id;
        bucketMenu=false;pageScroll=0;invalidate();
      },id==selectedBucket && workspaceTarget.empty());
    }
    endScroll();
    iconButton(left,h-60,130,"arrow-left","Back",[this]{bucketMenu=false;addingToBucket=false;workspaceTarget.clear();whPendingSource=Json::object();whPendingItem.reset();invalidate();});
    if(!workspacePage&&!schedulePage)iconButton(left+138,h-60,170,"plus","New bucket",[this]{beginBucketEdit("create");});
  }
  void renderWorkspaces(float left,float area,float h) {
    const bool enabled=workspaceWallpapersEnabled(bucketConfig);
    text(*root,left,84,"Per-workspace wallpapers",14,ink,area-112);
    iconButton(left+area-96,72,96,enabled?"toggle-right":"toggle-left",enabled?"On":"Off",[this,enabled]{
      if(bucketOperation({{"action","workspace-enabled"},{"enabled",!enabled}}))startAutomation();
    },enabled);
    if(!enabled) {
      paragraph(left,138,"Use the same wallpaper across workspaces on each display. Your normal schedule still runs.",area,14,3);
      paragraph(left,216,"Turn this on to choose wallpapers or buckets per workspace. Saved assignments are kept while it is off.",area,13,3);
      text(*root,left,h-38,bucketStatus,12,muted,area);
      return;
    }
    const bool connected=compositorWorkspaces.connected;
    auto rows=workspaceRows;
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){
      const auto ao=a.value("output",Json{}),bo=b.value("output",Json{});
      if(ao!=bo)return ao.dump()<bo.dump();
      return a.value("index",0)<b.value("index",0);
    });
    std::set<std::string> present;
    for(const auto& row:rows){present.insert(workspaceKey(row));present.insert(workspaceIdentity(row));}
    for(const auto& [key,binding]:bucketConfig["workspaces"].items())if(!present.contains(key)) {
      const auto selector=Json::parse(key);
      rows.push_back({{"saved_key",key},{"name",selector[0]=="name"?selector[1].get<std::string>():"Unnamed workspace (previous session)"},{"offline",true}});
    }
    const bool serviceIssue=!workspaceServiceError.empty();
    text(*root,left,138,connected?std::to_string(workspaceRows.size())+" workspaces · Umbriel":workspaceRows.empty()?"Connecting to Umbriel…":"Umbriel disconnected · showing last known workspaces",14,ink,area-(serviceIssue?154:312));
    iconButton(left+area-(serviceIssue?142:300),126,136,"refresh",fetchingWorkspaces?"Checking…":"Refresh",[this]{refreshWorkspaces();});
    if(!serviceIssue)iconButton(left+area-156,126,156,"refresh",restartingService?"Restarting…":"Restart service",[this]{restartWorkspaceService();});
    float top=182;
    if(serviceIssue) {
      surface(*root,left,182,area,100,rgbHex(appColours.palette.container),10);
      icon(left+14,198,"alert-circle",22,accent);
      paragraph(left+48,196,workspaceServiceError,area-220,12,4);
      iconButton(left+area-166,212,152,"refresh",restartingService?"Restarting…":"Restart service",[this]{restartWorkspaceService();});
      top=298;
    }
    const float bottom=h-66;
    beginScroll(top,bottom,top+106+std::max<std::size_t>(1,rows.size())*138);
    const int duration=bucketConfig.value("workspace_transition_ms",300);
    icon(left,top+6,"clock",20,muted);
    text(*root,left+30,top+8,"Workspace fade",14,ink,area-160);
    text(*root,left+area-116,top+8,duration?std::to_string(duration)+" ms":"Instant",14,ink,116);
    slider(left,top+34,area,duration,0,5000,50,[this](float v){bucketOperation({{"action","workspace-transition"},{"milliseconds",static_cast<int>(v)}});});
    text(*root,left,top+70,"Fades the assigned wallpaper behind your windows on arrival.",12,muted,area);
    top+=98;
    if(rows.empty()) {
      icon(left+16,top+26,connected?"layout-grid":"plug-connected",30,muted);
      text(*root,left+64,top+26,connected?"No workspaces in this session":compositorWorkspaces.error.empty()?"Reading your workspaces…":"Could not read Umbriel workspaces",18,ink,area-80);
      const auto detail=connected?"Umbriel is connected but reported an empty workspace list.":compositorWorkspaces.error.empty()?"Named and unnamed workspaces will appear here automatically.":compositorWorkspaces.error+" The page will reconnect automatically.";
      paragraph(left+16,top+76,detail,area-32,13,3);
    }
    for(std::size_t i=0;i<rows.size();++i) {
      const auto& row=rows[i];const auto key=row.contains("saved_key")?row["saved_key"].get<std::string>():workspaceBindingKey(bucketConfig,row);
      if(key.empty())continue;
      const float y=top+8+i*138;if(y+126<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
      const bool offline=row.value("offline",false),named=row.value("named",true);
      const auto title=offline||named?row.value("name",""):"Workspace "+std::to_string(row.value("index",static_cast<int>(i+1)));
      surface(*root,left,y,area,126,rgbHex(appColours.palette.container),12);
      icon(left+16,y+16,"layout-grid",24,accent);
      text(*root,left+54,y+14,title,17,ink,area-180);
      const auto output=row.contains("output") && row["output"].is_string()?row["output"].get<std::string>():"No display";
      const int windows=row.value("window_count",0);
      const auto subtitle=offline?"Saved assignment · workspace unavailable":output+" · "+std::to_string(windows)+(windows==1?" window":" windows")+(!named?" · Unnamed":"");
      text(*root,left+54,y+42,subtitle,12,muted,area-72);
      if(offline) {
        iconButton(left+area-124,y+10,108,"trash","Remove",[this,key]{
          bucketOperation({{"action","unassign"},{"workspace",key}});
        });
      } else if(row.value("active",false) && connected) {
        icon(left+area-108,y+16,"circle-check",18,accent);text(*root,left+area-82,y+18,"Current",12,ink,68);
      }
      const auto binding=bucketConfig["workspaces"].value(key,Json::object());
      const auto ids=bucketIds();std::vector<std::string> names{"Default · active bucket"};int chosen=0;
      for(const auto& id:ids){names.push_back(bucketConfig["buckets"][id]["name"]);if(binding.value("bucket",std::string{})==id)chosen=names.size()-1;}
      if(binding.contains("path")){names.push_back("Image · "+fs::path(binding["path"].get<std::string>()).filename().string());chosen=names.size()-1;}
      dropdownButton(left+16,y+76,area-180,names,chosen,[this,key,ids](int at){
        if(at==0)bucketOperation({{"action","unassign"},{"workspace",key}});
        else if(at<=static_cast<int>(ids.size()) && bucketOperation({{"action","assign"},{"workspace",key},{"bucket",ids[at-1]}}))startAutomation();
      });
      iconButton(left+area-156,y+76,140,"photo-plus","Image…",[this,key]{
        choose("Choose workspace wallpaper",false,false,[this,key](const auto& paths){if(bucketOperation({{"action","assign"},{"workspace",key},{"path",paths.front().string()}}))startAutomation();});
      });
    }
    endScroll();
    text(*root,left,h-38,"Assignments follow workspaces between displays, including unnamed workspaces.",12,muted,area);
  }
  void renderScheduleTransition(float left,float area,float y,TransitionUse use=TransitionUse::Schedule) {
    const bool library=use==TransitionUse::Library;
    const auto& settings=library?libraryTransition:savedTransition;
    surface(*root,left,y,area,140,rgbHex(appColours.palette.container),12);
    text(*root,left+16,y+16,library?"Library transition":"Swap transition",16,ink,area-148);
    if(!library)button(left+area-116,y+8,100,"Preview…",[this]{openEffects();effectRoleFilter=Wallpaper;invalidate();});
    std::vector<std::string> ids,names;
    for(const auto& effect:effectLibrary.effects)if(effect.supports(Wallpaper) && (library || effect.enabled || effect.id==settings.effect)) {
      ids.push_back(effect.id);names.push_back(effect.name);
    }
    const auto found=std::ranges::find(ids,settings.effect);
    dropdownButton(left+16,y+48,area-200,names,found==ids.end()?0:found-ids.begin(),[this,ids,use](int at){
      saveTransitionSettings([this,id=ids[at]](auto& c){
        if(c.effect!=id){c.duration=effectLibrary.find(id)->duration;c.direction=defaultTransitionDirection(id);}c.effect=id;
      },use);
    });
    text(*root,left+16,y+108,"Duration",12,muted,72);
    text(*root,left+area-108,y+108,std::to_string(settings.duration)+" ms",12,ink,92);
    slider(left+92,y+94,area-216,settings.duration,100,5000,100,[this,use](float v){saveTransitionSettings([v](auto& c){c.duration=v;},use);});
    const auto motion=transitionMotion(settings.effect);
    if(motion==TransitionMotion::Cardinal || motion==TransitionMotion::Vertical) {
      const std::vector<std::string> directions=motion==TransitionMotion::Vertical?std::vector<std::string>{"up","down"}:std::vector<std::string>{"left","right","up","down"};
      std::vector<std::string> names;for(const auto& direction:directions)names.push_back("Direction: "+direction);
      const auto at=std::ranges::find(directions,settings.direction);
      dropdownButton(left+area-176,y+48,160,names,at==directions.end()?0:at-directions.begin(),[this,directions,use](int at){saveTransitionSettings([direction=directions[at]](auto& c){c.direction=direction;},use);});
    } else text(*root,left+area-176,y+60,motion==TransitionMotion::Falling?"Falls down":"Fixed motion",12,muted,160);
  }
  void renderSchedule(float left,float area,float h) {
    const bool shared=sameWallpaperOnOutputs(bucketConfig);
    text(*root,left,78,"Same wallpaper on all displays",14,ink,area-112);
    text(*root,left,104,shared?"Active bucket: "+bucketConfig["buckets"][bucketConfig.at("active_bucket").get<std::string>()]["name"].get<std::string>():"Each display rotates independently",11,muted,area-112);
    iconButton(left+area-96,72,96,shared?"toggle-right":"toggle-left",shared?"On":"Off",[this,shared]{
      if(bucketOperation({{"action","same-wallpaper"},{"enabled",!shared}})) {
        bucketStatus=shared?"Each display rotates independently.":"Workspace assignments are suspended while sharing; saved assignments are kept.";
        if(!shared)startAutomation();
      }
    },shared);
    const std::array<std::string,5> orders{"shuffle","name","name-desc","newest","oldest"},labels{"Shuffle without repeats","Name A–Z","Name Z–A","Newest first","Oldest first"};
    const float third=(area-16)/3;
    iconButton(left,126,third,"player-pause","Pause all",[this]{rotationControl("pause");});
    iconButton(left+third+8,126,third,"player-play","Resume all",[this]{rotationControl("resume");});
    iconButton(left+2*(third+8),126,third,"player-skip-forward","Next now",[this]{rotationControl("next");});
    const auto ids=bucketIds();
    auto ranged=[&](const std::string& id) {
      if(bucketEdit=="interval" && selectedBucket==id)return randomInterval;
      const auto& b=bucketConfig["buckets"][id];return b.value("interval_max_seconds",b["interval_seconds"].get<int>())>b["interval_seconds"].get<int>();
    };
    const bool fixed=savedTransition.selection=="fixed", custom=savedTransition.selection=="set";
    std::vector<EffectDefinition> choices;
    for(const auto& e:effectLibrary.effects)if(e.supports(Wallpaper) && e.id!="instant")choices.push_back(e);
    const float bucketTop=fixed?412:custom?364+(scheduleEffectSetOpen?44*choices.size():0):320;
    float contentBottom=bucketTop;for(const auto& id:ids)contentBottom+=ranged(id)?200:160;
    beginScroll(184,h-66,contentBottom);
    dropdownButton(left,192,area,{"Fixed effect","Random effect · all enabled","Random effect · my set"},fixed?0:custom?2:1,[this](int at){
      saveTransitionSettings([this,at](auto& c){
        c.selection=at==0?"fixed":at==1?"random":"set";
        if(at==0 && !effectLibrary.find(c.effect)){c.effect="crossfade";c.duration=300;c.direction="left";}
        if(at==2 && c.effects.empty())c.effects={c.effect=="instant"?"crossfade":c.effect};
      });
      scheduleEffectSetOpen=at==2;
    });
    if(fixed)renderScheduleTransition(left,area,256);
    else {
      text(*root,left,252,"A new effect each swap, using its default duration and direction.",12,muted,area);
      if(custom) {
        button(left,284,area,std::to_string(savedTransition.effects.size())+" selected · Choose effects…",[this]{scheduleEffectSetOpen=!scheduleEffectSetOpen;invalidate();},scheduleEffectSetOpen);
        if(scheduleEffectSetOpen)for(std::size_t i=0;i<choices.size();++i) {
          const auto& e=choices[i];const bool selected=std::ranges::find(savedTransition.effects,e.id)!=savedTransition.effects.end();
          const float top=340+44*i;
          if(top+38<scrollTop+pageScroll || top>scrollBottom+pageScroll)continue;
          iconButton(left,top,area,selected?"checkbox":"square",e.name, [this,id=e.id,selected]{
            saveTransitionSettings([id,selected](auto& c){
              if(selected) {if(c.effects.size()==1)throw std::runtime_error("Keep at least one effect in the set");std::erase(c.effects,id);}
              else c.effects.push_back(id);
            });
          },selected);
        }
      } else text(*root,left,282,"Uses enabled wallpaper effects from Effects; Instant is excluded.",12,muted,area);
    }
    float y=bucketTop;
    for(const auto& id:ids) {
      const auto& b=bucketConfig["buckets"][id];
      const int seconds=b["interval_seconds"],maximum=b.value("interval_max_seconds",seconds);
      const bool enabled=rotationEnabled(b),editing=bucketEdit=="interval" && selectedBucket==id,random=ranged(id);
      const float height=random?184:144;
      if(y+height<scrollTop+pageScroll || y>scrollBottom+pageScroll){y+=height+16;continue;}
      surface(*root,left,y,area,height,rgbHex(appColours.palette.container),12);
      icon(left+16,y+18,"folder",22,accent);text(*root,left+50,y+18,b["name"],16,ink,area-200);
      if(editing)button(left+area-150,y+10,30,"×",[this]{bucketEdit.clear();bucketStatus.clear();invalidate();});
      iconButton(left+area-112,y+10,96,enabled?"toggle-right":"toggle-left",enabled?"On":"Off",[this,id,seconds,enabled]{
        if(bucketEdit=="interval" && selectedBucket==id)bucketEdit.clear();
        Json op{{"action","rotation"},{"bucket",id},{"enabled",!enabled}};
        if(!seconds){op["seconds"]=1800;op["max_seconds"]=1800;}
        if(bucketOperation(op) && !enabled)startAutomation();
      },enabled);
      dropdownButton(left+16,y+52,112,{"Every","Random"},random?1:0,[this,id](int at){
        if(bucketEdit!="interval" || selectedBucket!=id){selectedBucket=id;beginBucketEdit("interval");}
        randomInterval=at==1;if(!randomInterval)intervalField%=3;invalidate();
      });
      for(int row=0;row<(random?2:1);++row) {
        const float top=y+52+row*40;
        if(random)text(*root,left+134,top+12,row?"Max":"Min",11,muted,28);
        const int duration=row?maximum:seconds;
        const std::array<int,3> values{duration/3600,duration/60%60,duration%60};
        for(int column=0;column<3;++column) {
          const int field=row*3+column;
          const auto value=editing?intervalDraft[field]:std::to_string(values[column]);
          const auto label=value+(editing && intervalField==field?"│":"")+std::array{" h"," m"," s"}[column];
          button(left+164+column*70,top,64,label,[this,id,field]{
            if(bucketEdit!="interval" || selectedBucket!=id){selectedBucket=id;beginBucketEdit("interval");}
            intervalField=field;replaceInput=true;invalidate();
          },editing && intervalField==field);
        }
      }
      if(editing)button(left+area-76,y+52,60,"Save",[this]{commitBucketEdit();},true);
      const auto at=std::ranges::find(orders,b["order"].get<std::string>())-orders.begin();
      dropdownButton(left+16,y+(random?136:96),area-32,std::vector<std::string>(labels.begin(),labels.end()),at,[this,id,orders](int at){
        bucketOperation({{"action","rotation"},{"bucket",id},{"order",orders[at]}});
      });
      y+=height+16;
    }
    endScroll();text(*root,left,h-38,bucketStatus,12,muted,area);
  }
  void renderBuckets(float left,float area,float w,float h) {
    if(!workspacePage&&!schedulePage)text(*root,left,84,"Organise wallpapers into collections. An image can belong to several.",13,muted,area);
    if(!bucketEdit.empty() && bucketEdit!="interval"){renderBucketEditor(left,area,h);return;}
    if(bucketMenu){renderBucketMenu(left,area,h);return;}
    if(workspacePage){renderWorkspaces(left,area,h);return;}
    if(schedulePage){renderSchedule(left,area,h);return;}
    const auto& b=bucketConfig["buckets"][selectedBucket];const auto& members=b["members"];
    const auto folders=b.value("folders",Json::array());
    const auto sources=b.value("wallhaven",Json::array());
    const auto ids=bucketIds();std::vector<std::string> names;for(const auto& id:ids)names.push_back(bucketConfig["buckets"][id]["name"]);
    dropdownButton(left,126,area-150,names,std::ranges::find(ids,selectedBucket)-ids.begin(),[this,ids](int at){selectedBucket=ids[at];pageScroll=0;invalidate();});
    iconButton(w-172,126,142,"plus","New bucket",[this]{beginBucketEdit("create");});
    const bool active=bucketConfig["active_bucket"]==selectedBucket;
    beginScroll(182,h-76,selectedBucket=="all"?394:std::max(550.0,506.0+(folders.size()+members.size())*66+sources.size()*124));
    iconButton(left,190,area,active?"circle-check":"circle",active?"Active in Library and layer picker":"Use in Library and layer picker",[this]{bucketOperation({{"action","activate"},{"bucket",selectedBucket}});},active);
    text(*root,left,256,"Layer picker style",14,ink,area-238);
    std::vector<std::string> styles{"Use default"};for(const auto name:galleryNames)styles.emplace_back(name);
    const auto view=b.value("picker_view",std::string("default"));
    const int chosen=view=="default"?0:1+std::distance(galleryIds.begin(),std::ranges::find(galleryIds,view));
    dropdownButton(left+area-220,244,220,styles,chosen,[this](int at){
      bucketOperation({{"action","picker"},{"bucket",selectedBucket},{"view",at?std::string(galleryIds[at-1]):"default"}});
    });
    if(selectedBucket=="all") {
      icon(left,320,"photo",32,muted);
      paragraph(left+48,318,"All wallpapers follows your Library. Create a bucket to group selected wallpapers.",area-48,14,3);
    } else {
      const float half=(area-8)/2;
      iconButton(left,296,half,"photo-plus",choosingFiles?"Choosing…":"Add files…",[this]{addBucketFiles();});
      iconButton(left+half+8,296,half,"checks",marked.empty()?"Select from Library":"Add "+std::to_string(marked.size())+" selected",[this]{
        if(marked.empty()){libraryBucketTarget=selectedBucket;localLibrary();if(!selectionMode)toggleSelection();}
        else addMarkedToBucket(selectedBucket);
      });
      iconButton(left,344,half,"folder-plus",choosingFiles?"Choosing…":"Add folders…",[this]{addBucketFolders();});
      iconButton(left+half+8,344,half,"world","Link Wallhaven…",[this]{whBucketTarget=selectedBucket;openWallhaven("collections");});
      text(*root,left,414,std::to_string(members.size())+" files · "+std::to_string(folders.size())+" folders · "+std::to_string(sources.size())+" sources",14,ink,area-246);
      iconButton(w-272,402,120,"pencil","Rename",[this]{beginBucketEdit("rename");});
      iconButton(w-144,402,114,"trash","Delete",[this]{bucketOperation({{"action","delete"},{"bucket",selectedBucket}});});
      if(members.empty() && folders.empty() && sources.empty())paragraph(left,470,"This bucket is empty. Add folders or files from your computer, or select wallpapers from your Library.",area,14,3);
      for(std::size_t i=0;i<folders.size()+members.size();++i) {
        const float y=466+i*66;if(y+60<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
        const bool folder=i<folders.size();
        const auto path=(folder?folders[i]:members[i-folders.size()]).get<std::string>();
        surface(*root,left,y,area,58,rgbHex(appColours.palette.container),8);
        if(folder)icon(left+30,y+18,"folder",22,muted);
        else if (!thumbnail(path, left+6, y+5, 72, 48)) icon(left+30, y+18, "photo", 22, muted);
        text(*root,left+90,y+9,fs::path(path).filename().string(),13,ink,area-206);
        text(*root,left+90,y+30,folder?path:fs::path(path).parent_path().string(),10,muted,area-206);
        iconButton(w-150,y+10,114,"minus","Remove",[this,path,folder]{bucketOperation({{"action",folder?"remove-folder":"remove"},{"bucket",selectedBucket},{"paths",Json::array({path})}});});
      }
      for(std::size_t i=0;i<sources.size();++i) {
        const auto source=sources[i];const float y=466+(folders.size()+members.size())*66+i*124;
        if(y+118<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
        surface(*root,left,y,area,116,rgbHex(appColours.palette.container),8);
        text(*root,left+12,y+10,"Wallhaven · "+source.value("label","Source"),14,ink,area-24);
        std::string message="Waiting for first sync";
        try {const auto state=wallhavenSourceStatus(source);const auto count=wallhavenSourceItems(source).size();
          message=std::to_string(count)+" cached · "+(state.value("syncing",false)?"Syncing "+std::to_string(state.value("progress",0)):state.value("error","").empty()?"Refreshes hourly":state.value("error",""));
        }catch(const std::exception& e){message=e.what();}
        text(*root,left+12,y+36,message,11,muted,area-24);
        iconButton(left+12,y+66,(area-32)/2,"refresh","Refresh",[this,source]{refreshWallhavenSource(source);startAutomation();bucketStatus="Refresh requested. Cached wallpapers remain available.";invalidate();});
        iconButton(left+20+(area-32)/2,y+66,(area-32)/2,"minus","Unlink",[this,source]{bucketOperation({{"action","unlink-wallhaven"},{"bucket",selectedBucket},{"source",source}});});
      }
    }
    endScroll();text(*root,left,h-38,bucketStatus,12,muted,area);
  }
  void renderAppearance(float left, float area, float w, float h) {
    const float logoY = 407;
    constexpr int logoColumns = 3;
    constexpr int logoChoices = Appearance::logoCount + 1;
    constexpr int logoRows = (logoChoices + logoColumns - 1) / logoColumns;
    constexpr float tileHeight = 100, tileGap = 10;
    constexpr int previewSize = 60;
    const float tileWidth = std::min(120.0F, (area - (logoColumns - 1) * tileGap) / logoColumns);
    const float gridY = logoY + 26;
    const float coloursY = gridY + logoRows * (tileHeight + tileGap) + 8;
    beginScroll(116, h - 112, coloursY+(appearance.colourSource=="noctalia"?240:140));
    text(*root, left, 123, tintGlassFallback ? "Desktop blur unavailable · tinted glass keeps controls readable" : "Background blur available · strength follows compositor settings", 12, muted, area);
    text(*root, left, 161, "Background opacity", 14, ink, area - 230);
    text(*root,w-130,161,std::to_string(static_cast<int>(std::round(appearance.opacity)))+"%",14,ink,100);
    slider(left,194,area,appearance.opacity,0,100,1,[this](float v){appearance.opacity=v;previewAppearance();});
    text(*root, left, 237, "0% transparent", 11, muted, area / 2);
    text(*root, w - 136, 237, "100% opaque", 11, muted, 106);
    text(*root, left, 281, "Button finish", 14, ink, area - 230);
    dropdownButton(w-230,270,200,{"Glass","Flat"},appearance.glassButtons?0:1,[this](int at){appearance.glassButtons=at==0;previewAppearance();});
    text(*root, left, 327, "Frosting", 14, ink, area - 230);
    text(*root,w-130,327,std::to_string(static_cast<int>(std::round(appearance.frosting)))+"%",14,ink,100);
    slider(left,358,area,appearance.frosting,0,100,1,[this](float v){appearance.frosting=v;previewAppearance();});
    text(*root, left, logoY, "Sidebar logo", 14, ink, area);
    for (int index = 0; index < logoChoices; ++index) {
      const int choice = index == Appearance::logoCount ? 0 : index + 1;
      const float x = left + (index % logoColumns) * (tileWidth + tileGap);
      const float y = gridY + (index / logoColumns) * (tileHeight + tileGap);
      const bool selected = appearance.sidebarLogo == choice;
      button(x, y, tileWidth, "", [this, choice] {
        appearance.sidebarLogo = choice;
        appearanceStatus = choice == savedAppearance.sidebarLogo ? "Sidebar logo is already applied." : "Save to apply the sidebar logo.";
        invalidate();
      }, selected, tileHeight);
      sidebarLogo(choice, x + (tileWidth - previewSize) / 2, y + 9, previewSize);
      const auto labelColour = selected && !appearance.glassButtons ? rgbHex(appColours.palette.onPrimary) : ink;
      text(*root, x + 12, y + 75, choice == 0 ? "Letter B" : "Logo " + std::to_string(choice), 12, labelColour, tileWidth - 24);
      if (selected) icon(x + tileWidth - 23, y + 8, "check", 15, labelColour);
    }
    text(*root,left,coloursY,"Colour source",14,ink,area);
    button(left,coloursY+30,(area-8)/2,"Built-in",[this]{chooseColourSource("builtin");},appearance.colourSource=="builtin");
    button(left+(area+8)/2,coloursY+30,(area-8)/2,"Noctalia",[this]{chooseColourSource("noctalia");},appearance.colourSource=="noctalia");
    paragraph(left,coloursY+78,appColours.status,area,12,2);
    if(appearance.colourSource=="noctalia") {
      button(left,coloursY+124,area,connectingNoctalia?"Connecting…":"Connect / refresh Noctalia",[this]{connectNoctalia();});
      paragraph(left,coloursY+172,noctaliaConnectionStatus.empty()?"Uses Noctalia's application colours and light/dark mode. Your wallpaper stays independent.":noctaliaConnectionStatus,area,12,3);
    }
    endScroll();
    text(*root, left, h - 96, appearanceStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { appearance = {}; previewAppearance(); });
    button(w - 278, h - 60, 100, "Revert", [this] { appearance = savedAppearance; refreshAppColours();appearanceStatus = "Saved appearance restored."; invalidate(); });
    button(w - 168, h - 60, 138, "Save", [this] { saveAppAppearance(); }, true);
  }
  void openLayerSettings() {
    dropdown.reset();selectionPreviewPage=false;selectionPreview.cancelDeparture();effectAssignment.reset();effectRoleFilter=0;
    bucketsPage=false;
    libraryReveal = viewMenu = false;
    appearanceTab = effectsTab = effectMenu = importingEffect = editingEffectSearch = false; selectorLibrary=true; selectorAdvanced=false;
    layerSettings = true; colors = about = editingPath = editingSearch = editingBorder = false;
    editingRole.clear(); invalidate();
  }
  int selectorIndex() const {return std::ranges::find(galleryIds,layerConfig.view)-galleryIds.begin();}
  std::string& selectorBorderColor() {return selectorIndex()==0?layerConfig.borderColor:layerConfig.layouts[selectorIndex()].borderColor;}
  std::string& selectorBorderRole() {return selectorIndex()==0?layerConfig.borderThemeRole:layerConfig.layouts[selectorIndex()].borderThemeRole;}
  void openBorderPicker(){
    refreshBorderTheme();borderReturnScroll=pageScroll;editingBorder=true;
    hexDraft=selectorBorderColor();borderRoleDraft=selectorBorderRole();borderHsv=hsvFromHex(hexDraft);replaceHex=true;invalidate();
  }
  void closeBorderPicker(){
    editingBorder=false;draggingColour=0;pageScroll=borderReturnScroll;scrollPage=pageId();invalidate();
  }
  bool commitBorderColour(){
    if(!borderRoleDraft.empty() && !validHex(hexDraft))hexDraft=selectorBorderColor();
    if(!validHex(hexDraft)){settingsStatus="Choose a colour or enter a complete #RRGGBB value.";invalidate();return false;}
    selectorBorderColor()=lower(hexDraft);selectorBorderRole()=borderRoleDraft;
    closeBorderPicker();settingsStatus="Border colour updated. Save to keep it.";return true;
  }
  void updateBorderColour(){
    if(draggingColour==1){borderHsv.saturation=std::clamp((px-colourPlane.x)/colourPlane.w,0.F,1.F);borderHsv.value=1-std::clamp((py+pageScroll-colourPlane.y)/colourPlane.h,0.F,1.F);}
    else if(draggingColour==2)borderHsv.hue=std::clamp((py+pageScroll-hueStrip.y)/hueStrip.h,0.F,.99999F);
    hexDraft=hsvToHex(borderHsv);replaceHex=true;invalidate();
  }
  void colourGradient(float x,float y,float w,float h,Color a,Color b,bool vertical=false){
    auto node=std::make_unique<RectNode>();node->setPosition(x,y);node->setSize(w,h);
    node->setStyle({.fillMode=FillMode::LinearGradient,.gradientDirection=vertical?GradientDirection::Vertical:GradientDirection::Horizontal,
      .gradientStops={{{0,a},{1,b},{1,b},{1,b}}}});contentParent().addChild(std::move(node));
  }
  void renderBorderPicker(float left,float area,float w,float h){
    button(left,126,area,"← Back to "+std::string(galleryNames[selectorIndex()])+" settings",[this]{closeBorderPicker();});
    beginScroll(174,h-112,570);
    const bool themed=!borderRoleDraft.empty();
    rect(*root,left,186,24,24,themed?accent:rgbHex(appColours.palette.outline),4);
    if(themed)text(*root,left+5,187,"✓",16,rgbHex(appColours.palette.onPrimary),20);
    text(*root,left+36,188,"Use theme colour",16,ink,area-36);
    hit(left,178,area,40,[this]{borderRoleDraft=borderRoleDraft.empty()?"primary":"";invalidate();});
    paragraph(left,232,themed?"Choose a theme role. The border follows that colour when your theme changes.":"Drag in the colour square for shade and saturation; use the rainbow strip for hue.",area,12,2);
    if(themed){
      const auto& theme=borderTheme();const float cell=(area-16)/3;
      for(std::size_t i=0;i<theme.colours.size();++i){const auto& swatch=theme.colours[i];const float x=left+(i%3)*(cell+8),y=278+(i/3)*64;
        surface(*root,x,y,cell,56,swatch.role==borderRoleDraft?rgbHex(appColours.palette.hover):rgbHex(appColours.palette.container),6);
        rect(*root,x+8,y+8,24,24,rgbHex(std::stoul(swatch.hex.substr(1),nullptr,16)),4);
        text(*root,x+40,y+10,swatch.label,12,ink,cell-44);text(*root,x+8,y+38,swatch.hex,10,muted,cell-16);
        hit(x,y,cell,56,[this,role=swatch.role]{borderRoleDraft=role;invalidate();});
      }
      paragraph(left,420,theme.source,area,12,2);
    }else{
      colourPlane={left,278,area-52,170,{}};hueStrip={w-62,278,32,170,{}};
      const auto full=hsvToHex({borderHsv.hue,1,1});
      colourGradient(left,278,area-52,170,rgbHex(0xffffff),rgbHex(std::stoul(full.substr(1),nullptr,16)));
      colourGradient(left,278,area-52,170,rgba(0,0,0,0),rgba(0,0,0,1),true);
      for(int i=0;i<6;++i){const auto a=hsvToHex({i/6.F,1,1}),b=hsvToHex({(i+1)/6.F,1,1});
        colourGradient(w-62,278+i*170.F/6,32,170.F/6+.2F,rgbHex(std::stoul(a.substr(1),nullptr,16)),rgbHex(std::stoul(b.substr(1),nullptr,16)),true);
      }
      const float cx=left+borderHsv.saturation*(area-52),cy=278+(1-borderHsv.value)*170;
      rect(*root,cx-5,cy-5,10,10,rgbHex(0xffffff),5);rect(*root,cx-3,cy-3,6,6,rgbHex(appColours.palette.sidebar),3);
      rect(*root,w-65,278+borderHsv.hue*170-2,38,4,rgbHex(0xffffff),1);
      button(left,462,area,"Hex (optional): "+hexDraft,[this]{replaceHex=true;invalidate();});
    }
    const auto sample=resolvedBorderColour(validHex(hexDraft)?hexDraft:selectorBorderColor(),borderRoleDraft);
    rect(*root,left,514,area,44,rgbHex(std::stoul(sample.substr(1),nullptr,16)),8);
    surface(*root,left+3,517,area-6,38,rgbHex(appColours.palette.container),6);text(*root,left+14,527,"Border preview",13,ink,area-28);
    endScroll();
    text(*root,left,h-96,validHex(hexDraft)?"Preview only · Use colour, then Save the layout":"Choose a colour or enter a complete #RRGGBB value.",11,muted,area);
    button(left,h-60,110,"Cancel",[this]{closeBorderPicker();});
    button(w-192,h-60,162,"Use colour",[this]{commitBorderColour();},true);
  }
  void chooseSelectorLayout(int index) {
    layerConfig.view=galleryIds[index];settingsRow=0;pageScroll=0;editingBorder=false;selectorLibrary=false;selectorAdvanced=false;placementTool=PlacementTool::Move;
    settingsStatus=index==7?"Widths and reach are automatic. Gap 0 joins the slices.":"Editing "+std::string(galleryNames[index])+" only. Save to keep changes.";invalidate();
  }
  void cycleSelectorLayout(int direction) {chooseSelectorLayout((selectorIndex()+direction+static_cast<int>(galleryIds.size()))%galleryIds.size());}
  static std::string roleName(EffectRole role) {
    return role==Departure?"Departure":role==Expansion?"Expansion":"Automatic swap";
  }
  static std::string effectTags(const EffectDefinition& e) {
    std::string tags;
    for(const auto role:{Departure,Expansion,Wallpaper})if(e.supports(role)){if(!tags.empty())tags+=" · ";tags+=roleName(role);}
    return tags;
  }
  void browsePickerEffects(EffectRole role) {
    prepareEffectSamples();effectAssignment=role;effectRoleFilter=role;effectsTab=effectMenu=true;
    effectsStatus="Choose an effect for this picker. Save on the picker page to keep it.";
    importingEffect=addingEffects=editingEffectSearch=false;effectQuery.clear();pageScroll=0;invalidate();
  }
  struct SelectorRow {std::string label,value;bool color=false;std::function<void(int)> adjust;float number=0,low=0,high=0,step=1;std::function<void(float)> set;std::vector<std::string> options;int choice=0;std::function<void(int)> choose;std::optional<EffectRole> role;};
  std::string selectorSection(const SelectorRow& row, int index) const {
    if (index == 0) return "Layout & geometry";
    if (row.label == "Border width") return "Borders";
    if (row.label == "Departure effect") return "Selection animation · departure and expansion run together";
    if (row.label == "Card preview") return "Selected card (orange)";
    return {};
  }
  bool visualSetting(const std::string& label) const {
    return label=="Card size" || label=="Card sizing" || label=="Band height" || label=="Band position" || label=="Card width" || label=="Card height" || label=="Aim angle"
      || label=="Ring width" || label=="Ring height" || label=="Spread" || label.starts_with("Distance from")
      || label=="Slice angle" || label=="Perspective angle" || label=="Curve angle" || label=="Card tilt";
  }
  float selectorRowY(int index) {
    const auto rows=selectorRows();float y=selectorAdvanced?182:332+placementHeight(window.width()-246);
    for(int i=0;i<=index && i<static_cast<int>(rows.size());++i){
      if(!selectorAdvanced && visualSetting(rows[i].label))continue;
      if(!selectorSection(rows[i],i).empty())y+=32;
      if(i==index)return y;
      y+=100;
    }
    return y;
  }
  std::vector<SelectorRow> selectorRows() {
    std::vector<SelectorRow> rows;
    auto add=[&](std::string label,auto& value,float low,float high,float step,std::string unit) {
      auto set=[p=&value,low,high](float n){*p=std::clamp(n,low,high);};
      SelectorRow row{label,std::to_string(static_cast<int>(std::round(value)))+unit,false,[p=&value,set,step](int d){set(*p+d*step);}};
      row.number=value;row.low=low;row.high=high;row.step=step;row.set=set;rows.push_back(std::move(row));
    };
    auto choice=[&](const std::string& label,std::vector<std::string> options,int selected,std::function<void(int)> set){
      SelectorRow row{label,options.at(selected),false,[selected,set,count=static_cast<int>(options.size())](int d){set((selected+d+count)%count);}};
      row.options=std::move(options);row.choice=selected;row.choose=set;rows.push_back(std::move(row));
    };
    const int index=selectorIndex();auto& s=layerConfig.layouts[index];
    if(index==0) {
      add("Band height",layerConfig.height,10,100,5,"%");add("Band position",layerConfig.position,0,100,5,"% from top");
      add("Gap between slices",layerConfig.gap,0,80,2," px");add("Slice angle",layerConfig.angle,-35,35,2," degrees");
      add("Corner radius",layerConfig.radius,0,80,4," px");add("Border width",layerConfig.borderWidth,0,12,1," px");
    } else {
      add("Band height",s.height,10,100,5,"%");add("Band position",s.position,0,100,5,"% from top");
      if(index==7) {
        add("Spread",s.fanSpread,30,360,15," degrees");
        const float base=fanBaseDegrees(s);
        SelectorRow aim{"Aim angle",std::to_string(static_cast<int>(fanDirectionDegrees(s)))+"°",false,[p=&s](int d){p->fanRotation=std::fmod(p->fanRotation+d*5+360.F,360.F);}};
        aim.number=fanDirectionDegrees(s);aim.low=0;aim.high=360;aim.step=1;aim.set=[p=&s,base](float v){p->fanRotation=std::fmod(v-base+360.F,360.F);};rows.push_back(aim);
        add("Wallpaper count",s.fanCount,3,24,1,"");add("Gap",s.fanGap,0,80,1," px");
        const std::vector<std::string> edges{"bottom","left","top","right"};
        choice("Screen edge",{"Bottom","Left","Top","Right"},std::ranges::find(edges,s.edge)-edges.begin(),[p=&s,edges](int at){
          int turns=(at-(std::ranges::find(edges,p->edge)-edges.begin())+4)%4;
          while(turns--){const auto x=p->fanX;p->fanX=100-p->fanY;p->fanY=x;}p->edge=edges[at];
        });
        add("Horizontal position",s.fanX,-100,200,1,"%");add("Vertical position",s.fanY,-100,200,1,"%");
        add("Centre opening",s.fanOpening,0,50,2,"%");
      } else if(index==2 || index==3) {
        add("Columns",s.columns,2,10,1,"");
        add("Rows",s.rows,2,8,1,"");
        add("Cell gap",s.gap,0,160,2," px");
      } else {
        choice("Card sizing",{"Locked proportions","Independent width & height"},s.independentCardSize?1:0,[p=&s](int at){p->independentCardSize=at==1;});
        if(s.independentCardSize){add("Card width",s.cardWidth,10,90,1,"%");add("Card height",s.cardHeight,10,100,1,"%");}
        else {
          const float ratio=s.cardHeight/s.cardWidth;
          const float maxWidth=std::min(90.F,100.F/ratio),minSize=std::max(10.F,10.F/ratio)/maxWidth*100;
          add("Card size",s.cardWidth,minSize,100,1,"%");
          auto& size=rows.back();size.number=s.cardWidth/maxWidth*100;size.value=std::to_string(static_cast<int>(std::round(size.number)))+"%";
          size.set=[p=&s,ratio,maxWidth](float size){p->cardWidth=std::clamp(maxWidth*size/100,10.F,90.F);p->cardHeight=std::clamp(p->cardWidth*ratio,10.F,100.F);};
          size.adjust=[set=size.set,value=size.number,minSize](int d){set(std::clamp(value+d,minSize,100.F));};
        }
        if(index!=4)add("Card spacing",s.gap,0,160,4," px");
        if(index==1) {
          add("Perspective angle",s.angle,0,75,2," degrees");add("Depth falloff",s.falloff,0,800,20," px");
        } else if(index==4) {
          add("Ring width",s.ringWidth,10,90,2,"%");add("Ring height",s.ringHeight,10,90,2,"%");
          add("Card tilt",s.angle,0,45,2," degrees");
        } else if(index==5) {
          add("Curve angle",s.angle,0,160,5," degrees");
          const std::vector<std::string> edges{"bottom","left","top","right"};
          choice("Screen edge",{"Bottom","Left","Top","Right"},std::ranges::find(edges,s.edge)-edges.begin(),[p=&s,edges](int at){p->edge=edges[at];});
        } else add("Card tilt",s.angle,0,45,2," degrees");
      }
      if(index!=3 && index!=7)add("Corner radius",s.radius,0,80,4," px");
      add("Border width",s.borderWidth,0,12,1," px");
    }
    rows.push_back({"Border colour",selectorBorderRole().empty()?"Choose colour…":"Theme · "+selectorBorderRole(),true,[this](int){openBorderPicker();}});
    auto effectChoice=[&](const std::string& label,std::string& value,EffectRole role,const std::string& fallback,const std::string& fallbackLabel) {
      std::vector<std::string> ids{fallback},names{fallbackLabel};
      for(const auto& e:effectLibrary.effects)if(e.supports(role) && (e.enabled || e.id==value)){ids.push_back(e.id);names.push_back(e.name);}
      // The legacy Slide departure is now unambiguously named Slide apart.
      if(role==Departure && value=="slide")value="slide-apart";
      const auto found=std::ranges::find(ids,value);
      choice(label,names,found==ids.end()?0:found-ids.begin(),[p=&value,ids](int at){*p=ids[at];});rows.back().role=role;
    };
    effectChoice("Departure effect",s.departureEffect,Departure,"default","Picker default");
    add("Departure duration",s.departureDuration,500,10000,100," ms");
    effectChoice("Expansion",s.expansionEffect,Expansion,"default","Picker default");
    add("Expansion duration",s.expansionDuration,500,10000,100," ms");
    add("Fullscreen hold",s.fullscreenHold,0,3000,100," ms");
    if(hasPreviewCard(static_cast<GalleryView>(index))) {
      choice("Card preview",{"Match cards","Free size","Fixed aspect ratio"},!s.separatePreview?0:s.previewAspect=="free"?1:2,[p=&s](int at){
        p->separatePreview=at!=0;if(at==1)p->previewAspect="free";else if(at==2 && p->previewAspect=="free")p->previewAspect="display";
      });
      if(s.separatePreview) {
        if(s.previewAspect=="free") {
          add("Preview width",s.previewWidth,10,90,1,"%");add("Preview height",s.previewHeight,10,100,1,"%");
        } else {
          const std::vector<std::string> aspects{"display","16:9","16:10","21:9","4:3","3:2","1:1","9:16"};
          choice("Aspect ratio",{"Match display","16:9","16:10","21:9","4:3","3:2","1:1","9:16"},std::ranges::find(aspects,s.previewAspect)-aspects.begin(),[p=&s,aspects](int at){p->previewAspect=aspects[at];});
          // Both limits scale together; the chosen aspect stays locked inside them.
          const float ratio=s.previewHeight/s.previewWidth;
          const float maxWidth=std::min(90.F,100.F/ratio),minSize=std::max(10.F,10.F/ratio)/maxWidth*100;
          add("Preview size",s.previewWidth,minSize,100,1,"%");
          auto& size=rows.back();size.number=s.previewWidth/maxWidth*100;size.value=std::to_string(static_cast<int>(std::round(size.number)))+"%";
          size.set=[p=&s,ratio,maxWidth](float size){p->previewWidth=std::clamp(maxWidth*size/100,10.F,90.F);p->previewHeight=std::clamp(p->previewWidth*ratio,10.F,100.F);};
          size.adjust=[set=size.set,value=size.number,minSize](int d){set(std::clamp(value+d,minSize,100.F));};
        }
      }
    }
    return rows;
  }
  void adjustLayerSetting(int row,int direction) {
    auto rows=selectorRows();if(row<0 || row>=static_cast<int>(rows.size()))return;
    settingsRow=row;rows[row].adjust(direction);
    settingsStatus="Unsaved "+std::string(galleryNames[selectorIndex()])+" settings. Save or try the layer.";invalidate();
  }
  void resetSelector() {
    if(selectorIndex()==0) {
      LayerConfig defaults;layerConfig.layouts[0]=defaults.layouts[0];
      layerConfig.height=defaults.height;layerConfig.position=defaults.position;layerConfig.gap=defaults.gap;
      layerConfig.angle=defaults.angle;layerConfig.radius=defaults.radius;layerConfig.borderWidth=defaults.borderWidth;layerConfig.borderColor=defaults.borderColor;
      layerConfig.borderThemeRole=defaults.borderThemeRole;
    } else layerConfig.layouts[selectorIndex()]=defaultLayoutStyle(static_cast<GalleryView>(selectorIndex()));
    editingBorder=false;settingsRow=0;pageScroll=0;settingsStatus="This layout's defaults restored. Save to keep them.";invalidate();
  }
  void saveLayerSettings(bool preview) {
    if (busy) return;
    try {
      if (editingBorder && !commitBorderColour())return;
      layerConfig.directory = directory.string(); saveLayerConfig(layerConfig); savedLayerView=layerConfig.view;
      settingsStatus = "Saved. Buckets set to Use default will use this style.";
      if (preview) {
        const auto executable = fs::read_symlink("/proc/self/exe").string();
        work([this, executable, view=layerConfig.view] {
          const auto result = runTool({executable, "--layer", "--view", view}, std::chrono::hours(24), &alive);
          const auto message = result.code ? "Layer failed: " + result.error.substr(0, 180) : "Selector closed. Settings are saved.";
          DeferredCall::callLater([this, message] { if (alive) { settingsStatus = message; invalidate(); } });
          return message;
        });
      }
    } catch (const std::exception& e) { settingsStatus = e.what(); }
    invalidate();
  }
  void restartSelectionPreview() {
    selectionPreview.cancelDeparture();selectionPreviewStarted=false;selectionPreviewElapsed=0;
    const int index=selectorIndex();selectionPreview.layer=true;
    selectionPreview.setView(static_cast<GalleryView>(index));selectionPreview.style=editorStyle(layerConfig,index);
    std::vector<Item> samples;for(int i=0;i<12;++i){auto path=pickerAsset(i==5?"previews/cool.png":"previews/warm.png").string();samples.push_back({path,"Sample",path});}
    selectionPreview.setItems(std::move(samples));selectionPreview.select(5,false);
    prepareEffectSamples();window.requestFrameTick();
  }
  void advanceSelectionPreview(float dt) {
    const auto& style=layerConfig.layouts[selectorIndex()];
    if(!selectionPreviewStarted) {
      TransitionNode sample;sampleB.paint(sample);
      if(!selectionPreview.ready() || !sample.current.valid()){window.requestFrameTick();return;}
      selectionPreviewStarted=selectionPreview.beginDeparture(0,selectionPreviewHeight,sample.current);
      selectionPreviewElapsed=0;
    } else selectionPreviewElapsed+=std::min(dt,50.F);
    const SelectionTiming timing{float(style.departureDuration),float(style.expansionDuration),float(style.fullscreenHold),float(savedTransition.revealDuration)};
    const float finish=timing.revealProgress(selectionPreviewElapsed);
    selectionPreview.setDepartureProgress(std::min(1.F,selectionPreviewElapsed/style.departureDuration),std::min(1.F,selectionPreviewElapsed/style.expansionDuration));
    if(selectionPreviewNode)selectionPreviewNode->setOpacity(1-finish*finish*(3-2*finish));
    if(selectionPreviewDesktop) {
      selectionPreviewDesktop->progress=float(selectionPreviewElapsed>=std::max(style.departureDuration,style.expansionDuration));
      selectionPreviewDesktop->markPaintDirty();
    }
    if(selectionPreviewElapsed<timing.revealStart()+timing.reveal+500)window.requestFrameTick();
    window.requestRedraw();
  }
  float selectionPreviewHeight=300;
  void renderSelectionPreview(float left,float area,float w,float h) {
    button(left,126,140,"← Picker settings",[this]{selectionPreviewPage=false;selectionPreview.cancelDeparture();invalidate();});
    button(w-170,126,140,"Replay selection",[this]{restartSelectionPreview();invalidate();},true);
    const auto& style=layerConfig.layouts[selectorIndex()];
    paragraph(left,180,"Departure: "+effectName(style.departureEffect)+" · Expansion: "+effectName(style.expansionEffect),area,13,2);
    selectionPreviewHeight=std::max(180.F,h-340);
    rect(*root,left,232,area,selectionPreviewHeight,rgbHex(appColours.palette.sidebar),8);
    // A mock desktop under the animation makes actual transparency visible.
    auto desktop=std::make_unique<TransitionNode>();TransitionNode oldDesktop;sampleA.paint(oldDesktop);sampleB.paint(*desktop);
    desktop->previous=oldDesktop.current;desktop->config.effect="crossfade";
    desktop->progress=float(selectionPreviewElapsed>=std::max(style.departureDuration,style.expansionDuration));
    selectionPreviewDesktop=desktop.get();desktop->setPosition(left,232);desktop->setSize(area,selectionPreviewHeight);root->addChild(std::move(desktop));
    rect(*root,left+area*.12F,232+selectionPreviewHeight*.2F,area*.48F,selectionPreviewHeight*.5F,rgbHex(appColours.palette.container),8);
    text(*root,left+area*.12F+16,248+selectionPreviewHeight*.2F,"Desktop window",15,ink,area*.4F);
    selectionPreview.setSize(area,selectionPreviewHeight,layerConfig.angle,window.effectiveBufferScale());
    auto node=std::make_unique<GalleryNode>(selectionPreview);selectionPreviewNode=node.get();node->setPosition(left,232);node->setSize(area,selectionPreviewHeight);root->addChild(std::move(node));
    paragraph(left,h-88,"Preview the complete animation before saving. Your desktop is not changed.",area,12,2);
    window.requestFrameTick();
  }
  void renderLayerSettings(float left,float area,float w,float h) {
    if(selectionPreviewPage){renderSelectionPreview(left,area,w,h);return;}
    if(editingBorder){renderBorderPicker(left,area,w,h);return;}
    if(selectorLibrary){renderPickerLibrary(left,area,w,h);return;}
    button(left,126,140,"← Picker library",[this]{selectorLibrary=true;invalidate();});
    button(left+150,126,area-300,"Preview mix",[this]{selectionPreviewPage=true;restartSelectionPreview();invalidate();});
    button(w-170,126,140,selectorAdvanced?"Placement":"Fine controls",[this]{selectorAdvanced=!selectorAdvanced;invalidate();},false);
    auto rows=selectorRows();settingsRow=std::clamp(settingsRow,0,static_cast<int>(rows.size())-1);
    beginScroll(174,h-112,selectorRowY(rows.size()-1)+92);
    if(!selectorAdvanced)renderPlacement(left,area);
    for(int i=0;i<static_cast<int>(rows.size());++i){
      const auto& row=rows[i];if(!selectorAdvanced && visualSetting(row.label))continue;
      const float y=selectorRowY(i);const auto section=selectorSection(row,i);
      if(!section.empty())text(*root,left,y-26,section,12,accent,area);
      text(*root,left,y+10,row.label,13,settingsRow==i?accent:ink,area-260);
      if(row.color){
        rect(*root,w-246,y+7,24,24,rgbHex(std::stoul(resolvedBorderColour(selectorBorderColor(),selectorBorderRole()).substr(1),nullptr,16)),4);
        button(w-212,y,182,row.value,[this,i]{adjustLayerSetting(i,1);},editingBorder);
      }else if(!row.options.empty()) {
        if(row.role)button(w-112,y,82,"Browse",[this,role=*row.role]{browsePickerEffects(role);});
        dropdownButton(w-270,y,row.role?150:240,row.options,row.choice,[this,set=row.choose,i](int at){set(at);settingsRow=i;settingsStatus="Unsaved layout changes.";invalidate();});
      }else {
        text(*root,w-164,y+10,row.value,13,ink,134);
        slider(left,y+32,area,row.number,row.low,row.high,row.step,[this,set=row.set,i](float v){set(v);settingsRow=i;settingsStatus="Unsaved layout changes.";});
      }
      auto help=std::string(settingHelp(row.label));
      paragraph(left,y+64,help,area,12,2);
    }
    endScroll();
    text(*root,left,h-82,settingsStatus,12,muted,area);
    button(left,h-60,92,"Reset",[this]{resetSelector();});
    button(w-306,h-60,92,"Save",[this]{saveLayerSettings(false);});
    button(w-204,h-60,174,busy?"Selector open…":"Save & try layer",[this]{saveLayerSettings(true);},true);
  }
  std::vector<std::string> colorRoles() const {
    std::vector<std::string> roles;
    for (const auto& item : palette["colors"].items()) roles.push_back(item.key());
    if (palette.value("generator", "") == "hellwal")
      std::sort(roles.begin(), roles.end(), [](const auto& a, const auto& b) { return a.size() == b.size() ? a < b : a.size() < b.size(); });
    return roles;
  }
  void renderImageAdjustments(float left, float area, float w, float h) {
    const float previewHeight=std::clamp(area*.5F,190.F,400.F), controlsY=200+previewHeight;
    beginScroll(126,h-112,controlsY+430);
    text(*root,left,134,adjustmentSource.filename().string()+(imageDraft==imageSaved?"":" · Unsaved"),14,ink,area);
    rect(*root,left,162,area,previewHeight,rgbHex(appColours.palette.container),8);
    thumbnail(imageAdjustmentPreview(adjustmentSource,imageOriginal?ImageAdjustments{}:imageDraft),
              left,162,area,previewHeight,8,1024,true);
    button(left,controlsY,area/2-4,imageOriginal?"Showing original":"Show original",[this]{imageOriginal=!imageOriginal;invalidate();},imageOriginal);
    button(left+area/2+4,controlsY,area/2-4,"Reset adjustments",[this]{if(!busy){imageDraft={};imageOriginal=false;invalidate();}});
    const std::array<std::string,4> labels{"Hue","Saturation","Brightness","Contrast"};
    const std::array<int ImageAdjustments::*,4> fields{&ImageAdjustments::hue,&ImageAdjustments::saturation,&ImageAdjustments::brightness,&ImageAdjustments::contrast};
    for(std::size_t i=0;i<fields.size();++i) {
      const auto field=fields[i];const float y=controlsY+56+i*60;
      text(*root,left,y,labels[i],13,ink,area-90);
      text(*root,w-110,y,std::to_string(imageDraft.*field)+(i==0?"°":"%"),13,ink,80);
      slider(left,y+22,area,imageDraft.*field,i==0?-180:0,i==0?180:200,1,[this,field](float value){if(!busy){imageDraft.*field=static_cast<int>(value);imageOriginal=false;}});
    }
    text(*root,left,controlsY+302,"Match a theme accent",14,ink,area);
    const auto& theme=borderTheme();
    for(int i=0;i<3;++i) {
      const auto swatch=theme.colours[i];const float width=(area-16)/3;
      button(left+i*(width+8),controlsY+330,width,swatch.label,[this,swatch]{matchImage(swatch.hex);});
      rect(*root,left+i*(width+8)+8,controlsY+363,width-16,3,rgbHex(std::stoul(swatch.hex.substr(1),nullptr,16)),1);
    }
    paragraph(left,controlsY+382,theme.source,area,11,2);
    endScroll();
    text(*root,left,h-96,status,12,muted,area);
    button(left,h-60,92,"Revert",[this]{if(!busy){imageDraft=imageSaved;imageOriginal=false;invalidate();}});
    button(w-346,h-60,160,"Save",[this]{saveImage(false);});
    button(w-174,h-60,144,busy?"Working…":"Save & apply",[this]{saveImage(true);},true);
  }
  void renderColors(float left, float area, float w, float h) {
    if (themeTargetsPage) {
      beginScroll(126, h - 112, 550);
      text(*root, left, 136, "Choose where Ballpaper sends your palette.", 14, muted, area);
      const std::vector<std::pair<std::string, std::string>> targets{{"noctalia", "Noctalia"}, {"hellwal", "Hellwal templates"}};
      for (std::size_t i = 0; i < targets.size(); ++i) {
        const auto [id, label] = targets[i];
        const bool enabled = std::ranges::find(themeSettings.targets, id) != themeSettings.targets.end();
        button(left, 178 + i * 48, area, label + (enabled ? ": On" : ": Off"), [this, id] {
          if (busy) return;
          auto& targets = themeSettings.targets;
          if (std::ranges::find(targets, id) == targets.end()) targets.push_back(id); else std::erase(targets, id);
          persistThemeSettings();
        }, enabled);
      }
      button(left, 282, area, std::string("Follow wallpaper changes: ") + (themeSettings.followWallpaper ? "On" : "Off"), [this] {
        if (busy) return;
        themeSettings.followWallpaper = !themeSettings.followWallpaper; persistThemeSettings();
      }, themeSettings.followWallpaper);
      button(left, 330, area, "Automatic palette style: " + themeSettings.style, [this] {
        if (busy) return;
        const std::vector<std::string> styles{"comfort", "classic", "neon", "monochrome"};
        auto it = std::ranges::find(styles, themeSettings.style);
        themeSettings.style = it == styles.end() || ++it == styles.end() ? styles.front() : *it;
        persistThemeSettings();
      });
      button(left, 378, area, std::string("Saved Noctalia palettes: ") + (themeSettings.noctaliaSavedPalettes ? "On" : "Off"), [this] {
        if (busy) return;
        themeSettings.noctaliaSavedPalettes = !themeSettings.noctaliaSavedPalettes; persistThemeSettings();
      }, themeSettings.noctaliaSavedPalettes);
      paragraph(left, 426, "Use the palette saved on a Noctalia wallpaper favourite. No saved palette keeps the current colours. Overrides automatic Noctalia export.", area, 12, 3);
      text(*root, left, 512, "Only applied wallpapers update the theme. Browsing never does.", 12, muted, area);
      endScroll();
      text(*root, left, h - 96, status, 12, muted, area);

      button(w - 174, h - 60, 144, busy ? "Working…" : "Apply now", [this] { saveColors(true); }, true);
      return;
    }
    const float sampleY = palette.empty() ? 300 : 174 + ((colorRoles().size() + 1) / 2) * 52 + 20;
    beginScroll(126, h - 112, sampleY + 112);
    button(left, 126, 112, colorMode == "dark" ? "Dark palette" : "Light palette", [this] {
      colorMode = colorMode == "dark" ? "light" : "dark"; editingRole.clear();
      if (!palette.empty()) selectPaletteMode(palette, colorMode);
      invalidate();
    });
    button(left + 122, 126, area - 270, scheme, [this] {
      const std::vector<std::string> choices{"comfort", "classic", "neon", "monochrome"};
      auto it = std::find(choices.begin(), choices.end(), scheme);
      scheme = it == choices.end() || ++it == choices.end() ? choices.front() : *it; invalidate();
    });
    button(w - 168, 126, 138, "Generate", [this] { generateColors(); });
    text(*root, left, 174, !palette.empty() ? "Editing palette from " + fs::path(palette.value("wallpaper", "")).filename().string() :
      filtered.empty() ? "Select a wallpaper in Local library to generate a palette." : "Generate from " + items[filtered[selected]].name, 12, muted, area);
    if (palette.empty()) {
      text(*root, left, 210, "Give your desktop a colour story.", 24, ink, area);
      text(*root, left, 258, "Generate a palette, edit its roles, then choose your theme targets.", 14, muted, area);
    } else {
      const auto roles = colorRoles();
      const float cell = (area - 16) / 2;
      for (std::size_t i = 0; i < roles.size(); ++i) {
        const auto role = roles[i];
        const auto hex = palette["colors"][role][colorMode]["color"].get<std::string>();
        const float x = left + (i % 2) * (cell + 16), y = 210 + (i / 2) * 52;
        surface(*root, x, y, cell, 44, role == editingRole ? rgbHex(appColours.palette.hover) : rgbHex(appColours.palette.container), 8);
        rect(*root, x + 10, y + 8, 28, 28, rgbHex(std::stoul(hex.substr(1), nullptr, 16)), 6);
        std::string label = role; std::replace(label.begin(), label.end(), '_', ' ');
        text(*root, x + 48, y + 4, label, 12, ink, cell - 58);
        text(*root, x + 48, y + 24, hex, 10, muted, cell - 58);
        hit(x, y, cell, 44, [this, role, hex] {
          editingRole = role; hexDraft = hex; replaceHex = true; pageScroll = scrollLimit; invalidate();
        });
      }
      if (!editingRole.empty()) {
        surface(*root, left, sampleY + 36, area, 60, rgbHex(appColours.palette.container), 10);
        text(*root, left + 14, sampleY + 44, editingRole + " · " + colorMode, 11, muted, area - 225);
        text(*root, left + 14, sampleY + 66, hexDraft + "│", 18, ink, area - 225);
        button(w - 228, sampleY + 46, 92, "Reset", [this] {
          if (generated.contains("colors") && generated["colors"].contains(editingRole)) {
            hexDraft = generated["colors"][editingRole][colorMode]["color"].get<std::string>();
            setPaletteRole(palette, editingRole, colorMode, hexDraft);
            paletteDraft = true;
          }
          invalidate();
        });
        button(w - 128, sampleY + 46, 98, "Update", [this] {
          try { setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; editingRole.clear(); status = "Colour updated. Save or apply to keep your edits."; }
          catch (const std::exception& e) { status = e.what(); }
          invalidate();
        }, true);
      } else {
        auto roleColor = [&](const char* role, unsigned fallback) {
          if (!palette["colors"].contains(role)) return rgbHex(fallback);
          return rgbHex(std::stoul(palette["colors"][role][colorMode]["color"].get<std::string>().substr(1), nullptr, 16));
        };
        rect(*root, left, sampleY + 36, area, 60, roleColor("color0", 0x20252c), 10);
        text(*root, left + 16, sampleY + 52, "A preview of your atmosphere", 17, roleColor("color15", 0xffffff), area - 150);
        rect(*root, w - 150, sampleY + 50, 104, 32, roleColor("color4", 0xeac59b), 8);
        text(*root, w - 136, sampleY + 56, "Make it yours", 11, roleColor("color0", 0x101319), 90);
      }
    }
    endScroll();
    text(*root, left, h - 96, status, 12, muted, area);
    button(w - 346, h - 60, 160, "Save palette", [this] { saveColors(false); });
    button(w - 174, h - 60, 144, "Apply theme", [this] { themeTargetsPage = true; editingRole.clear(); invalidate(); }, true);
  }

  bool galleryActive() const { return !bucketsPage && !layerSettings && !colors && !about && (!remote || whPage=="results"); }
  LayoutStyle galleryStyle(GalleryView view) const {
    auto style=layerConfig.layouts[static_cast<int>(view)];
    if(view==GalleryView::Slices){style.borderColor=layerConfig.borderColor;style.borderThemeRole=layerConfig.borderThemeRole;style.borderWidth=layerConfig.borderWidth;}
    return style;
  }
  void setGalleryView(GalleryView view) {
    layerSettings = colors = about = editingBorder = libraryReveal = false;
    gallery.preview = false; gallery.style=galleryStyle(view);gallery.setView(view); gallery.select(selected,false);
    try { writeSettings(settingsPath("picker.toml"), {{"version",1},{"view",galleryIds[static_cast<int>(view)]}}); }
    catch(const std::exception& e) { status=e.what(); }
    invalidate();
  }
  void navigateGallery(int step,bool repeat=false) {
    if(filtered.empty())return;
    gallery.setHover({});
    std::size_t next;
    if(repeat)next=gallery.repeatTarget(step);
    else next=gallery.navigationTarget(step);
    select(next);
  }
  void saveTransitionSettings(std::function<void(TransitionConfig&)> change,TransitionUse use=TransitionUse::Schedule) {
    try {
      auto settings=loadTransitionConfig(use);
      change(settings);
      settings=resolveTransitionConfig(settings);
      saveTransitionConfig(settings,use);
      if(use==TransitionUse::Library)libraryTransition=settings;else transition=savedTransition=settings;
      status=bucketStatus="Changes saved.";
    } catch(const std::exception& e) { status=bucketStatus=e.what(); }
    invalidate();
  }
  void renderLibraryReveal(float left,float area,float w,float h) {
    const auto& settings=libraryTransition;
    surface(*root,left,218,area,h-370,rgbHex(appColours.palette.container),10);
    beginScroll(224,h-152,700);
    renderScheduleTransition(left,area,230,TransitionUse::Library);
    paragraph(left+12,382,"Saved immediately for Library and Wallhaven. Scheduled transitions are separate.",area-24,12,2);
    text(*root,left+12,436,"Window reveal starts",13,ink,area-150);
    text(*root,w-150,436,std::to_string(settings.revealStart)+"%",13,ink,108);
    slider(left+12,456,area-24,settings.revealStart,0,100,5,[this](float v){saveTransitionSettings([v](auto& c){c.revealStart=v;},TransitionUse::Library);});
    text(*root,left+12,490,"Window fade duration",13,ink,area-150);
    text(*root,w-150,490,std::to_string(settings.revealDuration)+" ms",13,ink,108);
    slider(left+12,510,area-24,settings.revealDuration,100,5000,100,[this](float v){saveTransitionSettings([v](auto& c){c.revealDuration=v;},TransitionUse::Library);});
    button(left+12,552,190,"Reset window timing",[this]{saveTransitionSettings([](auto& c){c.revealStart=TransitionConfig{}.revealStart;c.revealDuration=TransitionConfig{}.revealDuration;},TransitionUse::Library);});
    text(*root,left+12,612,"Layer picker fade",13,ink,area-150);
    text(*root,w-150,612,std::to_string(savedTransition.revealDuration)+" ms",13,ink,108);
    slider(left+12,632,area-24,savedTransition.revealDuration,100,5000,100,[this](float v){saveTransitionSettings([v](auto& c){c.revealDuration=v;});});
    paragraph(left+12,660,"For --layer, after departure, expansion and fullscreen hold.",area-24,12,2);
    endScroll();
  }
  void renderGallery(float w,float h) {
    const float left = 216, area = w - left - 30;
    gallery.style=selectionMode?defaultLayoutStyle(GalleryView::Wall):galleryStyle(gallery.view);
    gallery.selectionMode=selectionMode;gallery.checked=marked;
    const auto [displayWidth,displayHeight]=editorDisplay();gallery.displayAspect=displayWidth/displayHeight;
    gallery.setSize(area,h-376,layerConfig.angle,window.effectiveBufferScale());
    auto canvas=std::make_unique<GalleryNode>(gallery);galleryNode=canvas.get();
    canvas->setPosition(left,224);canvas->setSize(area,h-376);root->addChild(std::move(canvas));
    if(filtered.empty()) {
      text(*root,left,h*.45F,scanning?"Reading your collection…":"Choose your next wallpaper",23,ink,area);
      text(*root,left,h*.45F+40,remote?"Search Wallhaven above and press Enter.":"Choose a folder with images or videos to get started.",13,muted,area);
    }
    text(*root,left,59,editingPath?"Open saves this folder as the default for the app and layer picker.":remote?(whCollection.empty()?"Wallhaven · "+std::to_string(whTotal)+" results":whCollection.value("label","Collection")):selectionMode?"Selecting from All wallpapers":"Bucket: "+bucketConfig["buckets"][bucketConfig["active_bucket"].get<std::string>()]["name"].get<std::string>()+" · "+directory.string(),10,muted,area);
    const float searchWidth = area - (remote && !editingPath ? 290 : 190);
    surface(*root,left,80,searchWidth,36,rgbHex(appColours.palette.container),10);
    text(*root,left+12,89,editingPath?pathDraft+"│":editingSearch?query+"│":query.empty()?(remote?"Search Wallhaven…":"Search wallpapers…"):query,13,editingSearch||editingPath?ink:muted,searchWidth-24,editingPath||editingSearch?TextEllipsize::Start:TextEllipsize::End);
    hit(left,80,searchWidth,36,[this]{if(!editingPath)editingSearch=true;invalidate();});
    if(remote && !editingPath){button(w-312,80,88,"Browse",[this]{openWallhaven("search");});button(w-216,80,92,"Details",[this]{openWallhavenDetails();});}
    if (!remote || editingPath) button(w-212,80,88,editingPath?"Cancel":"Folder…",[this]{if(editingPath){editingPath=false;invalidate();}else chooseFolder();});
    button(w-116,80,86,editingPath?"Open":remote?"Search":"Refresh",[this]{if(editingPath)openFolder();else if(remote){whCollection=Json::object();searchRemote();}else rescan();});
    const float toolbarWidth=(area-8)/2;
    button(left,126,toolbarWidth,"View: "+std::string(galleryNames[static_cast<int>(gallery.view)])+" ▾",[this]{if(selectionMode)return;viewMenu=!viewMenu;libraryReveal=false;invalidate();});
    button(left+toolbarWidth+8,126,toolbarWidth,"Effect: "+effectName(libraryTransition.effect)+" ▾",[this]{libraryReveal=!libraryReveal;viewMenu=false;invalidate();},libraryReveal);
    button(left,172,area-(remote?132:252),output=="*"?"All displays":output,[this]{nextOutput();});
    if(!remote)iconButton(w-274,172,112,selectionMode?"x":"checks",selectionMode?"Done":"Select",[this]{toggleSelection();},selectionMode);
    button(w-154,172,124,"Fit: "+mode,[this]{nextMode();});
    if(!filtered.empty()) {
      const auto& item=items[filtered[selected]];
      const bool video=isVideo(item.path);
      text(*root,left,h-142,item.name,18,ink,area);
      if(video){
        button(left,h-110,90,paused?"Resume":"Pause",[this]{paused=!paused;playback("pause",paused);},false,28);
        button(left+98,h-110,90,mutedAudio?"Unmute":"Mute",[this]{mutedAudio=!mutedAudio;playback("mute",mutedAudio);},false,28);
        button(left+196,h-110,100,"Vol "+std::to_string(volume),[this]{volume=volume>=100?0:volume+10;playback("volume",volume);},false,28);
      } else text(*root,left,h-108,std::to_string(selected+1)+" / "+std::to_string(filtered.size())+" · "+status,11,muted,area);
    } else text(*root,left,h-108,status,12,muted,area);
    if(selectionMode) {
      iconButton(left,h-64,112,"select-all","Select all",[this]{for(auto i:filtered)marked.insert(items[i].path);invalidate();});
      iconButton(left+120,h-64,90,"x","Clear",[this]{marked.clear();invalidate();});
      const bool hasTarget=!libraryBucketTarget.empty() && bucketConfig["buckets"].contains(libraryBucketTarget);
      const auto addLabel=hasTarget?"Add "+std::to_string(marked.size())+" to "+bucketConfig["buckets"][libraryBucketTarget]["name"].get<std::string>():"Add to bucket…";
      iconButton(left+218,h-64,area-218,"folder-plus",addLabel,[this,hasTarget]{
        if(marked.empty()){status="Select wallpapers to add.";invalidate();return;}
        const auto target=libraryBucketTarget;openBuckets();
        if(hasTarget)addMarkedToBucket(target);
        else {bucketMenu=true;addingToBucket=true;}
      });
      text(*root,left,h-20,std::to_string(marked.size())+" selected · Click wallpapers to select them",11,muted,area);
    } else {
      button(left,h-64,36,"←",[this]{if(remote){if(remotePage>1)searchRemote(remotePage-1);}else navigateGallery(-1);});
      button(left+44,h-64,36,"→",[this]{if(remote){if(remotePage<remoteLastPage)searchRemote(remotePage+1);}else navigateGallery(1);});
      button(left+88,h-64,104,gallery.preview?"Back to view":"Preview",[this]{gallery.preview=!gallery.preview;invalidate();});

      button(w-174,h-64,144,busy?"Working…":remote?"Download + set":"Set wallpaper",[this]{apply();},true);
    }
    if (viewMenu) {
      surface(*root,left,170,area,108,rgbHex(appColours.palette.container),10);
      const auto first = hits.size();
      const float cell = (area - 40) / 4;
      for (int i=0;i<static_cast<int>(galleryNames.size());++i)
        button(left+8+(i%4)*(cell+8),178+(i/4)*46,cell,std::string(galleryNames[i]),
          [this,i]{viewMenu=false;setGalleryView(static_cast<GalleryView>(i));},static_cast<int>(gallery.view)==i);
      std::rotate(hits.begin(),hits.begin()+first,hits.end());
    }
    if(libraryReveal)renderLibraryReveal(left,area,w,h);
    if(gallery.moving())window.requestFrameTick();
  }
  void navigation(float y, const std::string& label, std::function<void()> action, bool active) {
    if (active) surface(*root, 14, y, 160, 34, rgbHex(appColours.palette.hover), 8);
    else if (pointerInside && px >= 14 && px < 174 && py >= y && py < y + 34)
      surface(*root, 14, y, 160, 34, rgbHex(appColours.palette.container), 8);
    if (active) rect(*root, 14, y + 10, 3, 18, accent, 1);
    const std::map<std::string,std::string> symbols{{"Library","photo"},{"Wallhaven","world"},{"Buckets","folders"},{"Workspaces","layout-grid"},{"Schedule","clock"},{"Colours","palette"},{"Layer picker","stack-2"},{"Effects","sparkles"},{"Appearance","adjustments"},{"About","info-circle"}};
    icon(27,y+7,symbols.at(label),20,active?ink:muted);
    text(*root, 56, y + 8, label, 13, active ? ink : muted, 110);
    hit(14, y, 160, 34, [this, action=std::move(action)] {
      bucketsPage=false;bucketEdit.clear();dropdown.reset();
      libraryReveal = false;
      viewMenu = editingPath = editingSearch = editingBorder = importingEffect = editingEffectSearch = false; hoveredEffect.clear();
      editingRole.clear(); action();
    });
  }

  bool tintGlassFallback = false;
  void rebuild() {
    dirty = false; hits.clear(); controls.clear(); controlBounds.clear(); previewNode = nullptr; galleryNode=nullptr;selectionPreviewNode=nullptr;selectionPreviewDesktop=nullptr;
    visibleThumbnails.clear();
    scrollContent = nullptr; scrollLimit = 0; placementBounds={};colourPlane={};hueStrip={}; effectCards.clear();effectTileNodes.clear();motionTileFrames.clear();
    const auto currentPage = pageId();
    if (scrollPage != currentPage) { pageScroll = 0; draggingScroll = false; scrollPage = currentPage; }
    if (!effectsActive()) previewTimer.stop();
    if (!layerSettings || !effectsTab) preview.clear();
    window.setSceneRoot(nullptr);
    root = std::make_unique<RectNode>();
    const float w = window.width(), h = window.height(), left = 216, area = w - left - 30;
    root->setSize(w, h); root->setStyle({.fillMode = FillMode::None}); root->setClipChildren(true);
    const float opacity = appearance.opacity / 100;
    auto panel = [&](float x, float width, unsigned color) {
      auto fill = rgbHex(color); fill.a = opacity;
      auto* node = rect(*root, x, 0, width, h, fill);
      node->setStyle({.fill = fill, .noAa = true});
    };
    // Adjacent panels avoid stacking alpha: the sidebar and body have the same chosen opacity.
    panel(0, 188, appColours.palette.sidebar); panel(188, w - 188, appColours.palette.surface);
    tintGlassFallback=!runtime.connection.extension<CompositorBlur>().supported();
    window.setOpaque(appearance.opacity == 100);
    const int logoSize = savedAppearance.sidebarLogo == 0 ? 32 : 48;
    sidebarLogo(savedAppearance.sidebarLogo, 40 - logoSize / 2.0F, 42 - logoSize / 2.0F, logoSize);
    text(*root, 68, 30, "Ballpaper", 23, ink);
    text(*root, 26, 88, "WALLPAPERS", 10, muted, 150);
    navigation(108,"Library",[this]{localLibrary();},galleryActive()&&!remote);
    navigation(144,"Wallhaven",[this]{if(selectionMode)toggleSelection();whBucketTarget.clear();openWallhaven("discover");},remote&&!bucketsPage&&!layerSettings&&!colors&&!about);
    navigation(180,"Buckets",[this]{openBuckets();},bucketsPage&&!workspacePage&&!schedulePage);
    navigation(216,"Workspaces",[this]{openBuckets();refreshWorkspaces();},bucketsPage&&workspacePage);
    navigation(252,"Schedule",[this]{openBuckets();schedulePage=true;invalidate();},bucketsPage&&schedulePage);
    text(*root,26,300,"CUSTOMISE",10,muted,150);
    navigation(322,"Colours",[this]{theme();},colors);
    navigation(358,"Layer picker",[this]{openLayerSettings();},layerSettings&&!appearanceTab&&!effectsTab);
    navigation(394,"Effects",[this]{openEffects();},layerSettings&&effectsTab);
    navigation(430,"Appearance",[this]{openLayerSettings();appearanceTab=true;invalidate();},layerSettings&&appearanceTab);
    navigation(h-54,"About",[this]{about=true;colors=layerSettings=editingBorder=false;editingRole.clear();invalidate();},about);
    const std::string title = bucketsPage?(workspacePage?"Workspaces":schedulePage?"Schedule":"Buckets"):galleryActive() ? (remote ? "Wallhaven" : "Library") : colors ? (imageAdjustmentsPage ? "Image adjustments" : "Colours") : remote&&!layerSettings&&!colors&&!about ? "Wallhaven" : about ? "About Ballpaper" : appearanceTab ? "Appearance" : effectsTab ? "Effects library" : editingBorder?"Border colour":"Layer picker";
    text(*root,left,27,title,23,ink,area-110);
    button(w-116,22,38,window.fullscreen()?"↙":"↗",[this]{window.toggleFullscreen();});
    button(w-68,22,38,"×",[this]{running=false;});
    if(bucketsPage){renderBuckets(left,area,w,h);finishScene();return;}
    if(remote && !layerSettings && !colors && !about && whPage!="results"){renderWallhaven(left,area,h);finishScene();return;}
    if(galleryActive()){renderGallery(w,h);finishScene();return;}
    if (layerSettings) {
      if (effectsTab && !effectAssignment) {
        button(left,80,140,"My effects",[this]{effectMenu=true;addingEffects=importingEffect=editingEffectSearch=false;effectQuery.clear();invalidate();},effectMenu&&!addingEffects&&!importingEffect);
        button(left+150,80,140,"Edit effect",[this]{effectMenu=importingEffect=editingEffectSearch=false;closeEffectMenu();},!effectMenu&&!importingEffect);
      } else if(!effectAssignment)text(*root,left,84,appearanceTab?"How Ballpaper looks on your desktop.":editingBorder?"Choose a custom colour or follow your theme.":selectorLibrary?"Choose a layout, then arrange it on your screen.":"Arrange this picker visually, then save it for your hotkey.",13,muted,area);
      if (effectsTab) renderEffects(left, area, w, h);
      else if (appearanceTab) renderAppearance(left, area, w, h);
      else renderLayerSettings(left, area, w, h);
      finishScene(); return;
    }
    if (colors) {
      button(left,80,112,"Palette",[this]{theme();},!themeTargetsPage&&!imageAdjustmentsPage);
      button(left+122,80,156,"Theme targets",[this]{imageAdjustmentsPage=false;themeTargetsPage=true;editingRole.clear();try{themeSettings=loadThemeSettings();}catch(const std::exception& e){status=e.what();}invalidate();},themeTargetsPage);
      button(left+288,80,std::min(186.F,area-288),"Image",[this]{openImageAdjustments();},imageAdjustmentsPage);
      if(imageAdjustmentsPage)renderImageAdjustments(left,area,w,h);else renderColors(left, area, w, h); finishScene(); return;
    }
    beginScroll(116,h-40,366);
    text(*root,left,160,"Ballpaper / native Wayland",25,ink,area);
    text(*root,left,212,"Inspired by skwd-wall, by liixini. MIT-licensed reference.",14,muted,area);
    text(*root,left,248,"Native UI components: Noctalia Authors, MIT.",14,muted,area);
    text(*root,left,284,"C++ · Wayland · EGL · no Qt or GTK",14,accent,area);
    text(*root,left,322,"Eight views. One library. Your atmosphere.",18,ink,area);
    endScroll();
    finishScene();
  }
};
}

int main(int argc, char** argv) {
  try {
    ballpaper::fs::path directory;
    bool layer = false, settings = false, appearanceSettings = false, effectSettings = false;
    std::string view;
    std::string output;
    const std::string help = "Usage: ballpaper [--layer | --settings | --appearance | --effects] [--directory PATH] [--output NAME] [--view MODE] [--windowed]\n"
      "       --layer applies to all displays unless --output NAME is specified.\n"
      "       The app starts windowed; --windowed remains accepted for compatibility.\n"
      "Layer mode: --view MODE or 1–8/G chooses layout; hover/arrows/wheel browse; Enter/click applies; Escape cancels; F2 selector settings; F3 appearance; F4 effects.\n"
      "Picker: 1–8/G switches Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan; Space previews; F11 toggles fullscreen.\n"
      "Z/X browse left/right; Ctrl+L changes folder; Ctrl+F searches; F2 selector settings; F3 appearance; F4 effects.\n";
    for (int i = 1; i < argc; ++i) {
      const std::string option = argv[i];
      if(option=="--windowed")continue; // Windowed is now the default.
      if(option=="--view" && i+1<argc){view=argv[++i];if(view=="grid")view="wall";if(std::ranges::find(ballpaper::galleryIds,view)==ballpaper::galleryIds.end())throw std::runtime_error("Unknown picker view: "+view);continue;}
      if (option == "--help") { std::cout << help; return 0; }
      if (option == "--layer") layer = true;
      else if (option == "--settings") settings = true;
      else if (option == "--appearance") appearanceSettings = true;
      else if (option == "--effects") effectSettings = true;
      else if (option == "--directory" && i + 1 < argc) directory = ballpaper::fs::absolute(argv[++i]);
      else if (option == "--output" && i + 1 < argc) output = argv[++i];
      else throw std::runtime_error(help);
    }
    if (int(layer) + int(settings) + int(appearanceSettings) + int(effectSettings) > 1)
      throw std::runtime_error("Choose --layer, --settings, --appearance or --effects");
    if (layer) {
      const auto next = ballpaper::runSlices(directory, output, [](const auto& path, const auto& target, const auto& alive, const auto& picker, bool present, int handoffDuration) {
        ballpaper::applyWallpaper(path, target, "cover", alive,picker,present,handoffDuration);
      }, view, &view);
      if (next == ballpaper::SelectorExit::Closed) return 0;
      // Release the exclusive layer before restarting in window mode. Native asset/renderer
      // services are process-wide and deliberately support only one initialization.
      const auto executable = ballpaper::fs::read_symlink("/proc/self/exe").string();
      std::vector<std::string> args{executable, next == ballpaper::SelectorExit::Effects ? "--effects" : next == ballpaper::SelectorExit::Appearance ? "--appearance" : "--settings"};
      args.insert(args.end(),{"--view",view});
      if (!directory.empty()) { args.push_back("--directory"); args.push_back(directory.string()); }
      std::vector<char*> command;
      for (auto& arg : args) command.push_back(arg.data());
      command.push_back(nullptr);
      execv(executable.c_str(), command.data());
      throw std::runtime_error("Could not open settings: " + std::string(std::strerror(errno)));
    }
    if (!output.empty()) throw std::runtime_error("--output is used with --layer");
    const auto appSocket=ballpaper::socketPath().string()+".app";
    // Lock before initializing Wayland/renderer services so simultaneous launches
    // cannot create duplicate windows. The server has a separate socket lock.
    ballpaper::SessionLock instanceLock(appSocket+".launch.lock");
    if(!instanceLock.acquired()) {
      const char* token=std::getenv("XDG_ACTIVATION_TOKEN");
      const ballpaper::Json message{{"command","activate"},{"directory",directory.string()},{"view",view},
        {"page",effectSettings?"effects":appearanceSettings?"appearance":settings?"settings":""},
        {"activation_token",token?token:""}};
      const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(10);
      do {
        // The primary may still be replacing a stale socket after a crash.
        // Never create a second window if the existing process cannot respond.
        if(ballpaper::fs::exists(appSocket)) {
          std::optional<ballpaper::Json> result;
          try {result=ballpaper::request(message,appSocket);} catch(const std::exception&) {}
          if(result) {
            if(!result->value("ok",false))throw std::runtime_error(result->value("error","Could not activate Ballpaper"));
            return 0;
          }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      } while(std::chrono::steady_clock::now()<deadline);
      throw std::runtime_error("The existing Ballpaper window is not responding");
    }
    if (directory.empty()) {
      directory = ballpaper::defaultLibrary();
      try { const auto config = ballpaper::loadLayerConfig(); if (!config.directory.empty()) directory = config.directory; } catch (...) {}
      try {const auto config=ballpaper::loadBuckets();if(config.contains("directory"))directory=config["directory"].get<std::string>();}catch(...){}
    }
    ballpaper::Picker picker(directory, settings, appearanceSettings, effectSettings, view); picker.run(); return 0;
  } catch (const std::exception& e) { std::cerr << "ballpaper: " << e.what() << '\n'; return 1; }
}
