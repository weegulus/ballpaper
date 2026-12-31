#include "settings.h"
#include <sstream>
#include "asset_paths.h"
#include "library.h"
#include "schedule.h"
#include "providers.h"
#include "palette_library.h"
#include "look_pack.h"
#include "playback_policy.h"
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
#include "theme_model.h"
#include "noctalia_transfer.h"
#include "online.h"
#include "online_sources.h"
#include "wallhaven_keyring.h"
#include "wallhaven_sync.h"
#include "wallhaven_storage.h"
#include "wallpaper_actions.h"
#include "wallpaper_service.h"
#include "wallpaper_portal.h"
#include "background_targets.h"
#include "event_hooks.h"
#include "slices.h"
#include "slice_node.h"
#include "selection_timing.h"
#include "layer_config.h"
#include "appearance.h"
#include "desktop_launcher.h"
#include "app_palette.h"
#include "decoder.h"
#include "thumbnail_warmer.h"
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
#include "core/files/file_watcher.h"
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
#include <charconv>
#include <ranges>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <iomanip>
#include <set>
#include <linux/input-event-codes.h>
#include <wayland-client-protocol.h>
#include <thread>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

namespace ballpaper {
namespace {
struct Hit { float x, y, w, h; std::function<void()> action; };
}

// A compositor close request stops the surface before its callback runs.
struct PickerWindow : ToplevelSurface {
  using ToplevelSurface::ToplevelSurface;
  void keepOpen() { setRunning(true); }
};

class Picker : public PollSource {
public:
  explicit Picker(fs::path directory, bool settings = false, bool appearanceSettings = false, bool effectSettings = false, std::string initialView = {}) : directory(std::move(directory)), window(runtime.connection), instance([this](const Json& message){return activate(message);}, socketPath().string()+".app") {
    try { bucketConfig=loadBuckets();selectedBucket=bucketConfig.at("active_bucket"); } catch(const std::exception& e){bucketStatus=e.what();}
    readLayerSettings();
    layerSettings = settings || appearanceSettings || effectSettings; appearanceTab = appearanceSettings; effectsTab = effectSettings;
    if(layerSettings)refreshPickerBucket();
    if(layerSettings && !initialView.empty()){layerConfig.view=initialView;selectorLibrary=false;placementTool=startingTool();}
    effectMenu=effectSettings;
    try{effectLibrary=loadEffectLibrary();}catch(const std::exception& e){effectsStatus=e.what();}
    try { appearance = savedAppearance = loadAppearance(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    try { onlineSources = savedOnlineSources = loadOnlineSources(); } catch (const std::exception& e) { appearanceStatus = e.what(); }
    try { transition = savedTransition = loadTransitionConfig(); } catch (const std::exception& e) { effectsStatus = e.what(); }
    try { whSettings=loadWallhavenSettings();whFilters=whSettings.value("filters",defaultWallhavenSearch()); } catch(const std::exception& e){status=e.what();}
    try { libraryTransition = loadTransitionConfig(TransitionUse::Library); } catch (const std::exception& e) { status = e.what(); }
    try {const auto path=settingsPath("library-view.toml");if(fs::exists(path)){libraryFilters=readSettings(path);validateLibraryFilter(libraryFilters);}}catch(const std::exception& e){status=e.what();}
    sampleA.changed = sampleB.changed = [this]{invalidate();};
    preview.changed = [this] {
      if (previewNode) preview.paint(*previewNode);
      window.requestRedraw();
      if (effectsActive() && preview.animating() && (previewPlaying || previewStepping)) window.requestFrameTick();
      if (!preview.animating()) { previewStepping = false; runtime.textures.trimUnused(4); schedulePreview(); }
    };
    runtime.connection.extension<CompositorBlur>().changed = [this] { invalidate(); };
    runtime.renderer.setTextFontFamily("Inter, sans-serif");
    window.setRenderContext(&runtime.renderer);
    window.setConfigureCallback([this](auto, auto) { invalidate(); });
    window.setScaleChangedCallback([this](float) { invalidate(); });
    window.setOutputChangedCallback([this](wl_output*) { invalidate(); });
    window.setClosedCallback([this] { window.keepOpen();closeWindow(); });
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
      if(animationPreviewActive())advanceSelectionPreview(dt);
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
    // Losing focus never delivers the release, so a held arrow must not stay latched.
    runtime.connection.setKeyboardFocusCallback([this](wl_surface*,bool entered){if(!entered)gallery.releaseGlobeArrows();});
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
    refreshAppColours();refreshBorderTheme();themeColourTimer.startRepeating(std::chrono::seconds(1),[this]{refreshAppColours();if(bucketsPage && !workspacePage && !schedulePage)invalidate();if(automationVisible() && ++automationTick>=2)refreshAutomationStatus();if(refreshBorderTheme()){if(galleryNode)galleryNode->markPaintDirty();invalidate();}});
    prepareEffectSamples(); rescan(); invalidate();
  }
  ~Picker() {
    if(scanAlive)*scanAlive=false;
    if(thumbnailBuild)*thumbnailBuild=false;
    if(discoveryAlive)*discoveryAlive=false;
    themeColourTimer.stop();
    sampleA.changed=sampleB.changed={};sampleA.clear();sampleB.clear();
    selectionPreview.changed={};selectionPreviewNode=nullptr;
    gallery.changed = {}; galleryNode = nullptr;
    previewTimer.stop(); preview.changed = {}; preview.clear();
    runtime.connection.extension<CompositorBlur>().changed = {};
    runtime.connection.extension<CompositorBlur>().detach();
    for(auto& [path,thumb]:thumbnails){thumb->subscription.disconnect();runtime.textures.release(thumb->request);}
    thumbnails.clear();
    alive = false;if(themeJob)*themeJob=false;if(themeCatalogJob)*themeCatalogJob=false;
    for (auto& worker : workers) if (worker.valid()) worker.wait();
    runtime.connection.setPointerEventCallback({}); runtime.connection.setKeyboardEventCallback({}); runtime.connection.setKeyboardFocusCallback({});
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
    previewEvents.dispatch(fds,previewPollIndex);
  }
protected:
  void doAddPollFds(std::vector<pollfd>& fds) override {
    if(bucketsPage&&workspacePage)compositorWorkspaces.tick();
    compositorWorkspaces.addFds(fds);
    instancePollIndex=fds.size();instance.addFds(fds);
    previewPollIndex=previewEvents.addPollFds(fds);
  }
private:
  Runtime runtime;
  Workspaces compositorWorkspaces;
  fs::path directory;
  PickerWindow window;
  Server instance;
  std::size_t instancePollIndex=0;
  FileWatcher previewWatcher;
  FileWatchPollSource previewEvents{previewWatcher};
  FileWatcher::WatchId lockPreviewWatch=0;
  std::size_t previewPollIndex=0;
  Json activate(const Json& message) {
    if(message.value("command","")!="activate")return failure("Unknown app command");
    const auto requestedView=message.value("view","");
    const auto view=std::ranges::find(galleryIds,requestedView);
    if(!requestedView.empty() && view==galleryIds.end())return failure("Unknown picker view");
    const auto page=message.value("page","");
    if(!page.empty() && page!="settings" && page!="appearance" && page!="effects")return failure("Unknown app page");
    const auto folder=message.value("directory","");
    const auto show=[this,folder,page,requestedView,view] {
      if(!folder.empty()){directory=folder;localLibrary();}
      if(!page.empty()) {
        resetNavigation();
        if(page=="effects")openEffects();else openLayerSettings();
        appearanceTab=page=="appearance";
        if(!requestedView.empty())chooseSelectorLayout(view-galleryIds.begin());
      } else if(!requestedView.empty()) {
        localLibrary();setGalleryView(static_cast<GalleryView>(view-galleryIds.begin()));
      }
      invalidate();
    };
    if(page=="appearance" && folder.empty() && editingAppSettings())show();
    else if(!folder.empty() || !page.empty() || !requestedView.empty())leavePage(show);
    runtime.connection.activateSurface(window.wlSurface(),message.value("activation_token",""));
    invalidate();return {{"ok",true}};
  }
  std::unique_ptr<RectNode> root;
  std::vector<Item> items;
  int youtubeHeight = 1080;
  std::vector<std::size_t> filtered;
  std::vector<Hit> hits;
  std::vector<GlassControl> controls;
  std::vector<Hit> controlBounds;
  Node* scrollContent = nullptr;
  float pageScroll = 0, scrollTop = 0, scrollBottom = 0, scrollLimit = 0;
  bool draggingScroll = false;
  float scrollGrab = 0;
  std::string scrollPage;
  std::function<void(float)> sliderDrag;
  std::function<void()> sliderRelease;
  struct Dropdown {
    Hit anchor;
    std::vector<std::string> options;
    std::function<void(int)> choose;
    int selected=0, first=0;
    bool actions=false, compact=false;
    std::set<int> disabled;
  };
  static constexpr int dropdownMaxRows=9;
  std::optional<Dropdown> dropdown;
  Hit dropdownBounds;
  std::size_t dropdownHits=0;

  Json bucketConfig=defaultBuckets(), workspaceRows=Json::array();
  // Wallpapers chosen in Multi-select, in the order they were chosen.
  struct Selection {
    std::set<std::string> paths;
    std::vector<std::string> order;
    void add(const std::string& path) { if(paths.insert(path).second)order.push_back(path); }
    void toggle(const std::string& path) { if(paths.erase(path))std::erase(order,path);else add(path); }
    void clear() { paths.clear();order.clear(); }
    bool empty() const { return order.empty(); }
    std::size_t size() const { return order.size(); }
  } marked;
  std::string libraryBucketTarget;
  bool addingToBucket = false;
  bool serviceWorkspaceReady=false,restartingService=false;
  std::string workspaceServiceError;
  bool bucketsPage=false,workspacePage=false,schedulePage=false,fetchingWorkspaces=false,bucketMenu=false,choosingFiles=false,selectionMode=false;
  GalleryView selectionView=GalleryView::Wall;
  enum class TimerField { Every, Shortest, Longest };
  TimerField timerField=TimerField::Every;
  int timerUnit=0; // Hours, minutes, seconds.
  std::array<std::string,3> timerDraft;
  struct BucketTimer { int shortest=1800,longest=1800;bool random=false;int every() const { return shortest+(longest-shortest)/2; } };
  std::map<std::string,BucketTimer> otherTimer; // Each bucket's timing in the mode it last switched away from.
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
  bool animationPreviewReady=false,selectionPreviewStarted=false;
  float selectionPreviewElapsed=0;
  struct EffectCardHit { Hit bounds; std::string id; };
  std::vector<EffectCardHit> effectCards;
  std::vector<std::pair<std::string,TransitionNode*>> effectTileNodes;
  std::vector<std::pair<std::string,std::function<void(float)>>> motionTileFrames;
  TransitionPlayer sampleA{runtime.textures},sampleB{runtime.textures};
  bool selectorLibrary=true, draggingPlacement=false, placementScrolls=false;
  int styleTab=0;
  std::vector<Hit> styleCards;
  // Why layer.toml could not be read. Nothing is saved over it until it can be.
  std::string layerConfigError;
  std::string pickerBucket="all";
  PlacementTool placementTool=PlacementTool::Move;
  Hit placementBounds{}, placementCanvas{};
  Appearance appearance, savedAppearance;
  OnlineSources onlineSources, savedOnlineSources;
  AppPaletteFollower appColours;
  Color ink=rgbHex(0xf3f0e8), muted=rgbHex(0x999fa6), accent=rgbHex(0xeac59b);
  bool connectingNoctalia=false;
  std::string noctaliaConnectionStatus;
  TransitionConfig transition, savedTransition;
  TransitionConfig libraryTransition;
  bool scheduleEffectSetOpen=false;
  Gallery gallery{runtime.textures};
  GalleryNode* galleryNode=nullptr;
  static constexpr float contentLeft=216, galleryTop=164, galleryFooter=140;
  static constexpr auto automationTitle="Automation", effectsTitle="Transitions";
  bool galleryRepeating=false;
  std::uint32_t galleryHeldKey=0;
  float hoverAnchorX=-1000,hoverAnchorY=-1000;
  bool moonPress=false;float moonPressX=0,moonPressY=0;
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
  // Non-null while App Settings builds the layer thumbnail cache; set false to cancel.
  std::shared_ptr<std::atomic_bool> thumbnailBuild;
  ThumbnailProgress thumbnailProgress;
  std::string thumbnailStatus;
  std::vector<std::future<void>> workers;
  bool running = true, dirty = true, busy = false, scanning = false, about = false;
  std::atomic_bool alive = true;
  std::size_t selected = 0;
  std::string query, pathDraft, status, output = "*", mode = "cover";
  bool editingPath = false, editingSearch = false, colors = false, remote = false, replaceInput = false;
  int remotePage = 1, remoteLastPage = 1;
  Json whSettings=Json::object(),whFilters=defaultWallhavenSearch(),whCollections=Json::array(),whCollection=Json::object(),whDetails=Json::object();
  bool whReturnSchedule=false, whActivateSchedule=false;
  Json whReplacingSource=Json::object();
  Json whPendingSource=Json::object();std::optional<Item> whPendingItem,whDetailItem;
  std::string whPage="discover",whEdit,whDraft,whUsername,whKey,whPublic,whSavedName,whCollectionUser,whBucketTarget;
  int whTotal=0,whLimit=120;std::uint64_t whGeneration=0;

  Json palette = Json::object(), generated = Json::object();
  std::vector<std::string> namedPalettes;
  bool paletteDraft = false;
  std::string colorMode = "dark", scheme = "m3-tonal-spot", editingRole, hexDraft;
  Json themeImportReport=Json::object();
  std::string themePathField,relocationFrom,relocationTo;
  ThemeHistory themeHistory;
  std::string themeView="Editor",selectedThemeRole="primary",contrastRole="surface",themeName="My theme";
  std::vector<std::string> componentRoles;
  float themeDivider=.5F;
  bool editingThemeName=false,themePickerOpen=false,themeCompactInspector=false;
  std::string themeSourceCategory="wallpaper",themeCatalogKey;
  std::map<std::string,Json> themeCatalog;
  std::map<std::string,std::string> themeCatalogErrors;
  std::shared_ptr<std::atomic_bool> themeCatalogJob;
  std::shared_ptr<std::atomic_bool> themeJob;
  std::uint64_t themeJobId=0;
  ThemeSettings themeSettings;
  bool themeTargetsPage = false, themeOptionsOpen = false, imageReturnToColours = false;
  bool imageAdjustmentsPage = false, imageOriginal = false;
  // A late download or file chooser must not populate a reopened editor.
  std::uint64_t imageSession = 0;
  fs::path adjustmentSource;
  ImageAdjustments imageDraft, imageSaved;
  bool replaceHex = false;
  LayerConfig layerConfig, savedLayerConfig;
  bool layerSettings = false, editingBorder = false;
  Timer themeColourTimer;
  HsvColour borderHsv;
  std::string borderRoleDraft;
  float borderReturnScroll=0;
  int draggingColour=0;
  Hit colourPlane{}, hueStrip{};
  int settingsRow = 0;
  ScrollInput gridWheel, browseWheel;
  std::string settingsStatus;
  bool paused = false, mutedAudio = true;
  int volume = 50;
  float px = 0, py = 0;
  std::uint64_t scanGeneration = 0;
  std::shared_ptr<std::atomic_bool> scanAlive;

  #include "picker_automation.inc"
  #include "picker_rules.inc"
  #include "picker_library.inc"
  #include "picker_wallhaven.inc"
  #include "picker_current.inc"

  void invalidate() { dirty = true; window.requestUpdate(); }
  void refreshAppColours() {
    try {
      const auto persisted=loadAppearance();
      if(persisted.colourSource!=savedAppearance.colourSource){
        // Follow an explicit CLI/daemon application without discarding an appearance preview.
        if(appearance.colourSource==savedAppearance.colourSource)appearance.colourSource=persisted.colourSource;
        savedAppearance.colourSource=persisted.colourSource;
      }
    }catch(const std::exception&){}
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
    if(scanAlive)*scanAlive=false;
    scanAlive=std::make_shared<std::atomic_bool>(true);
    const auto cancel=scanAlive;
    auto buckets=bucketConfig;const auto localFilters=libraryFilters;
    if(selectionMode)buckets["active_bucket"]="all";
    if(screenLibrary){
      auto& id=screenLibrary->bucket;
      if(!buckets["buckets"].contains(id) || buckets["buckets"][id].value("reserved_for",screenLibrary->target)!=screenLibrary->target)id="all";
      buckets["active_bucket"]=id;
    }
    scanning = true;
    const auto generation = ++scanGeneration;
    const auto path = directory;
    launch([this, path, generation, buckets, localFilters, cancel] {
      std::string error;
      std::vector<Item> result;
      try {
        if (buckets.at("active_bucket")=="all" && !fs::is_directory(path)) error = "Folder not found. Use Folder or Ctrl+L to choose another.";
        else result = filterLibrary(bucketItems(buckets,buckets.at("active_bucket"),path, cancel.get(),localFilters.value("show_hidden",false)),localFilters,cancel.get());
      } catch (const std::exception& e) { error = e.what(); }
      if (!alive) return;
      DeferredCall::callLater([this, generation, result = std::move(result), error] mutable {
        if (!alive || generation != scanGeneration || remote) return;
        const auto previouslySelected=filtered.empty()?std::string{}:items[filtered[selected]].path;
        items = std::move(result); scanning = false; selected = 0;
        if(galleryActive() && !editingPath)status=error;
        filter();
        const auto previous=std::ranges::find_if(filtered,[&](auto index){return items[index].path==previouslySelected;});
        if(previous!=filtered.end()){selected=previous-filtered.begin();gallery.select(selected,false);}
        if (layerSettings && effectsTab) resetPreview();
        invalidate();
      });
    });
    invalidate();
  }
  void filter() {
    filtered.clear();
    const auto needle = lower(query);
    for (std::size_t i = 0; i < items.size(); ++i)
      if (remote || matchesLibraryFilter(items[i],Json{{"q",needle},{"show_hidden",libraryFilters.value("show_hidden",false)}})) filtered.push_back(i);
    selected = std::min(selected, filtered.empty() ? 0UL : filtered.size() - 1);
    std::vector<Item> visible;visible.reserve(filtered.size());
    for(auto i:filtered)visible.push_back(items[i]);
    gallery.setItems(std::move(visible));gallery.select(selected,false);
  }
  void localLibrary() {
    currentWallpapersPage=false;
    automationPage.clear();automationEdit.clear();
    libraryTools=false;libraryEdit.clear();
    cancelLibrarySearch();whEdit.clear();
    bucketsPage=false;
    layerSettings = editingBorder = false;
    if(remote){items.clear();filter();query=localQuery;}
    remote = colors = about = editingSearch = false;
    filter();rescan();
  }
  std::string onlineProvider="Wallhaven";
  std::string localQuery;
  bool discovering=false, discoveryFailed=false;
  std::shared_ptr<std::atomic_bool> discoveryAlive;
  void cancelLibrarySearch() {
    ++whGeneration;if(discoveryAlive)*discoveryAlive=false;discovering=false;
  }
  // Indirect ways into an online source, such as shortcuts and bucket links, explain why it did not open.
  bool requireSource(const std::string& provider) {
    if(savedOnlineSources.enabled(provider))return true;
    status=bucketStatus=provider+" is off. Turn it on in App Settings.";invalidate();return false;
  }
  void runLibrarySearch(std::function<SearchResults(const std::atomic_bool*)> search) {
    cancelLibrarySearch();const auto generation=whGeneration;
    discoveryAlive=std::make_shared<std::atomic_bool>(true);const auto cancel=discoveryAlive;
    remote=true;whPage="results";bucketsPage=layerSettings=colors=about=editingSearch=editingPath=false;
    ++scanGeneration;if(scanAlive)*scanAlive=false;scanning=false;
    discovering=true;discoveryFailed=false;whTotal=0;items.clear();filter();
    status="Searching "+onlineProvider+"…";invalidate();
    launch([this,search=std::move(search),generation,cancel]{
      SearchResults result;std::string error;
      try{result=search(cancel.get());}catch(const std::exception& e){error=e.what();}
      if(!alive || !*cancel)return;
      DeferredCall::callLater([this,result=std::move(result),error,generation]() mutable {
        if(!alive || !remote || generation!=whGeneration)return;
        discovering=false;discoveryFailed=!error.empty();
        items=std::move(result.items);remotePage=result.page;remoteLastPage=result.lastPage;whTotal=result.total;
        if(onlineProvider=="Wallhaven" && !result.seed.empty())whFilters["seed"]=result.seed;
        if(galleryActive())status=error.empty()?(items.empty()?"No results. Try another search.":(onlineProvider=="Wallhaven"?"Download keeps a copy in your folder.":"Choose a wallpaper to download and set.")):error;
        selected=0;filter();invalidate();
      });
    });
  }
  void showLibrary() {
    automationPage.clear();automationEdit.clear();libraryTools=false;libraryEdit.clear();
    currentWallpapersPage=false;
    bucketsPage=layerSettings=colors=about=editingPath=editingSearch=false;
    if(remote && !savedOnlineSources.enabled(onlineProvider)){localLibrary();return;}
    if(remote && whPage=="details"){
      if(whDetailsReturn==0)openWallhaven("results");else localLibrary();
      return;
    }
    invalidate();
  }
  void chooseLibrarySource(int index) {
    if(busy){status="Wait for the current download or save to finish.";invalidate();return;}
    if(!remote)localQuery=query;
    currentWallpapersPage=false;
    cancelLibrarySearch();closeDropdown();libraryReveal=false;
    automationPage.clear();automationEdit.clear();libraryTools=false;libraryEdit.clear();
    bucketsPage=layerSettings=colors=about=editingPath=editingSearch=false;
    if(selectionMode){selectionMode=false;marked.clear();gallery.setView(selectionView);}
    whEdit.clear();whBucketTarget.clear();whReturnSchedule=whActivateSchedule=false;whReplacingSource=Json::object();whCollection=Json::object();items.clear();filtered.clear();selected=0;
    if(index==0){query=localQuery;localLibrary();return;}
    if(index==1){openWallhaven("discover");return;}
    openDiscovery(index==2?"Bing":"YouTube");
  }
  void searchDiscovery() {
    if(busy)return;
    const auto provider=onlineProvider,search=query;const auto library=directory;
    runLibrarySearch([provider,search,library](const auto* alive){return provider=="Bing"?searchBing(library,search.empty()?"en-GB":search,alive):searchYouTube(search,library,alive);});
  }
  void openDiscovery(const std::string& provider) {
    cancelLibrarySearch();onlineProvider=provider;query=provider=="Bing"?"en-GB":"";
    whEdit.clear();whCollection=Json::object();remote=true;whPage="results";
    bucketsPage=layerSettings=colors=about=editingPath=false;discoveryFailed=false;
    items.clear();filtered.clear();selected=0;whTotal=0;filter();
    status.clear();
    editingSearch=provider=="YouTube";replaceInput=true;
    if(provider=="Bing")searchDiscovery();else invalidate();
  }
  void searchRemote(int number = 1) {
    if(!requireSource(onlineProvider))return;
    if(onlineProvider!="Wallhaven"){searchDiscovery();return;}
    if(busy)return;
    if(whPage!="results" && whPage!="details")whResultsFrom=whPage;
    whEdit.clear();
    if(whCollection.empty())whFilters["q"]=query;
    if(number==1)whFilters["seed"]="";
    const auto filters=whFilters,source=whCollection;const auto library=directory;
    try{whSettings["filters"]=filters;saveWallhavenSettings(whSettings);}catch(const std::exception& e){status=e.what();}
    runLibrarySearch([filters,source,library,number](const auto* alive){
      WallhavenClient client(wallhavenApiKey(alive),alive);
      auto result=source.empty()?client.search(filters,number,library):client.collection(source,number,library);
      for(auto& item:result.items)item=cachedWallhavenItem(std::move(item));
      return result;
    });
  }
  void select(std::size_t index) {
    if (index >= filtered.size()) return;
    if(index==selected && gallery.view!=GalleryView::Fan)return;
    if(themeJob){*themeJob=false;themeJob.reset();++themeJobId;}
    if(themeCatalogJob){*themeCatalogJob=false;themeCatalogJob.reset();themeCatalogKey.clear();}
    selected = index; gallery.select(index); invalidate(); window.requestFrameTick();
  }
  void selectFromPointer(std::size_t index) {
    if(gallery.view!=GalleryView::Fan && !gallery.globe()){select(index);return;}
    if(index>=filtered.size() || index==selected)return;
    selected=index;gallery.focus(index);invalidate();
  }
  void work(std::function<std::string()> task, std::function<void()> onSuccess = {}) {
    if (busy) return;
    busy = true; status = "Working…"; invalidate();
    const auto page=pageId();
    launch([this, page, task = std::move(task), onSuccess = std::move(onSuccess)]() mutable {
      std::string message;
      try { message = task(); } catch (const std::exception& e) { message = e.what(); onSuccess = {}; }
      if (!alive) return;
      DeferredCall::callLater([this, page, message, onSuccess = std::move(onSuccess)] {
        if (!alive) return;
        busy = false;
        if(page==pageId()) {
          status=message;
          if(onSuccess)onSuccess();
        }
        if(std::exchange(displayRefreshPending,false) && automationPage=="displays")
          displayCommand(Json::object());
        invalidate();
      });
    });
  }
  void apply(bool keepLooping = false) {
    if (filtered.empty() || busy || !galleryActive()) return;
    auto item = items[filtered[selected]];
    if(screenLibrary){
      if(scanning)return;
      if(screenLibrary->forRule) {
        closeScreenLibrary();
        changeRule([&](auto& rule){rule["path"]=item.path;});
      }else setExternalBackground(std::move(item),screenLibrary->target);
      return;
    }
    if (item.metadata.value("provider", "") == "YouTube") item.metadata["max_height"] = youtubeHeight;
    const auto target = output, fit = mode;
    paused = false; mutedAudio = true; volume = 50;
    work([this, item, target, fit, keepLooping, picker=std::string(galleryIds[static_cast<int>(gallery.view)])] {
      const auto path = downloadOnlineItem(item, &alive);
      applyWallpaper(path.string(), target, fit, alive, picker);
      if (keepLooping) {
        const auto reply = request({{"command", "lock"}, {"output", target}});
        if (!reply.value("ok", false)) throw std::runtime_error(reply.value("error", "Could not lock displays"));
        return std::string("Rotation locked. In Displays, open Display controls and choose Allow rotation.");
      }
      return std::string("Wallpaper applied. You can close the picker.");
    });
  }
  void theme() {
    try{namedPalettes=listNamedPalettes().get<std::vector<std::string>>();}catch(const std::exception& e){status=e.what();}
    bucketsPage=false;
    layerSettings = editingBorder = false;
    about = false; colors = true; editingSearch = editingPath = false;
    themeTargetsPage = imageAdjustmentsPage = false;
    try { themeSettings = loadThemeSettings(); scheme = themeSettings.style; }
    catch (const std::exception& e) { status = e.what(); }
    if (!paletteDraft) {
      try {
        std::ifstream file(palettePath());
        if (file) { palette = upgradeTheme(Json::parse(file)); generated = palette; colorMode = palette.value("mode", "dark"); status = "Saved palette loaded. Select a role to edit its hex colour."; }
      } catch (...) { palette = Json::object(); }
      if(!filtered.empty())try{if(auto association=loadWallpaperPalette(items[filtered[selected]].path)){palette=*association;generated=palette;colorMode=palette.value("mode","dark");status="Selected wallpaper association loaded.";}}catch(const std::exception& e){status=e.what();}
      if (palette.empty()) generateColors(false);
    }
    invalidate();
  }
  void generateColors(bool draft = true) {
    if(filtered.empty())return;
    if(themeJob)*themeJob=false;
    auto token=themeJob=std::make_shared<std::atomic_bool>(true);
    const auto id=++themeJobId;const auto item=items[filtered[selected]];const auto selectedScheme=scheme;
    status="Generating "+scheme+"…";invalidate();
    launch([this,item,selectedScheme,token,id,draft]{
      Json result;std::string error;
      try{result=upgradeTheme(generatePalette(downloadOnlineItem(item,token.get()),selectedScheme,token.get()));}catch(const std::exception& e){error=e.what();}
      if(!alive || !*token)return;
      DeferredCall::callLater([this,token,id,draft,error,result=std::move(result)]() mutable {
        if(!alive || !*token || id!=themeJobId)return;
        themeJob.reset();if(!error.empty()){if(!imageAdjustmentsPage)status=error;invalidate();return;}
        themeHistory.remember(palette);
        if(!palette.empty() && palette.value("wallpaper","")==result.value("wallpaper",""))regenerateTheme(palette,std::move(result));else palette=std::move(result);
        generated=palette;paletteDraft=draft;editingRole.clear();
        if(!imageAdjustmentsPage)status="Palette ready. Previous edits can be restored with Undo.";
        invalidate();
      });
    });
  }
  void saveColors(bool applyTemplates) {
    if (palette.empty() || busy) return;
    try { setThemePolicy(palette,palette["theme"].value("mode_policy","dark")); }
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
        if (file) { current = Json::parse(file); current=upgradeTheme(current);setThemePolicy(current,current["theme"].value("mode_policy","dark")); }
      }
      writeState(palettePath(), current);
      if (applyTemplates) applyThemeTargets(current, targets, &alive);
      DeferredCall::callLater([this, draft, current = std::move(current)] mutable {
        if (!alive) return;
        palette = std::move(current); if (!draft) generated = palette;
        paletteDraft = false; editingRole.clear(); invalidate();
      });
      return std::string(applyTemplates ? (std::ranges::find(targets,"noctalia")!=targets.end()?"Applied. Noctalia derives some shell roles; Ballpaper retains exact colours.":"Current palette applied to the selected theme targets.") : "Palette saved in Ballpaper, including your edits.");
    });
  }
  void persistThemeSettings() {
    try {
      saveThemeSettings(themeSettings);
      status = "Saved. These choices apply when the wallpaper changes.";
    }
    catch (const std::exception& e) { status = e.what(); }
    invalidate();
  }
  void loadAdjustmentImage(const Item& item) {
    if (busy) return;
    if (isVideo(item.path) || item.metadata.value("provider", "") == "YouTube") {
      status = "Videos cannot be adjusted. Choose a still image.";
      invalidate();
      return;
    }
    work([this,item,page=pageId()] {
      const auto source = downloadOnlineItem(item,&alive);
      if (!fs::is_regular_file(source)) throw std::runtime_error("Image unavailable. Choose another file.");
      const auto saved = loadImageAdjustments(source);
      DeferredCall::callLater([this,source,saved,page] {
        if (!alive || pageId() != page) return;
        adjustmentSource=source;
        imageDraft=imageSaved=saved;
        imageOriginal=false;
        invalidate();
      });
      return std::string("Save remembers this setting and edits for this image only.");
    });
  }
  void openImageAdjustments() {
    if (editingImage()) return;
    ++imageSession;
    if (!colors || !imageAdjustmentsPage) imageReturnToColours=colors;
    bucketsPage=layerSettings=about=themeTargetsPage=editingSearch=editingPath=false;
    colors=imageAdjustmentsPage=true;
    editingThemeName=false;
    themePathField.clear();
    editingRole.clear();
    adjustmentSource.clear();
    pageScroll=0;
    status.clear();
    invalidate();
    if (!filtered.empty()) loadAdjustmentImage(items[filtered[selected]]);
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
        auto effects=std::move(imageDraft.effects);imageDraft=matched;imageDraft.effects=std::move(effects);imageOriginal=false;invalidate();
      });
      return "Matched the dominant colour. Fine-tune the sliders before saving.";
    });
  }
  void saveImage(bool applyNow, std::function<void()> afterSave = {}) {
    if (busy || adjustmentSource.empty()) return;
    const auto source=adjustmentSource; const auto settings=imageDraft;
    const auto target=output,fit=mode;
    work([this,source,settings,applyNow,target,fit] {
      saveImageAdjustments(source,settings);
      DeferredCall::callLater([this,source,settings] {
        if (!alive) return;
        imageSaved=settings;
        invalidateThumbnail(source.string());
        filter();invalidate();
      });
      if (applyNow) applyWallpaper(source.string(),target,fit,alive);
      return std::string(applyNow ? "Image adjustments saved and wallpaper queued." : "Image adjustments saved. They will be used next time this wallpaper is applied.");
    }, [this,afterSave] {
      if (afterSave && imageDraft==imageSaved) afterSave();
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
  void beginPath() {
    if(remote)localLibrary();else showLibrary();
    libraryReveal=false;closeDropdown();
    editingPath=true;editingSearch=false;replaceInput=true;pathDraft=directory.string();invalidate();
  }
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
      layerConfig.directory = savedLayerConfig.directory = saved.directory;
      bucketConfig=changeBuckets({{"action","directory"},{"directory",path.string()}});
    } catch (const std::exception& e) {
      status = "Could not save default folder: " + std::string(e.what()); invalidate(); return;
    }
    directory = path; editingPath = false; remote = false; query.clear();localQuery.clear();rescan();
  }
  void paste() {
    const auto field = editingThemeName?"theme-name":themePathField=="from"?"theme-from":themePathField=="to"?"theme-to":!automationEdit.empty()?"automation" : !libraryEdit.empty()?"library" : !whEdit.empty() ? "wallhaven" : !bucketEdit.empty() ? "bucket" : importingEffect ? "effect-import" : editingEffectSearch ? "effect-search" : editingBorder ? "border" : !editingRole.empty() ? "role" : editingPath ? "path" : "search";
    const auto role = editingRole;
    const auto notePath=libraryDisplay && libraryEdit=="notes"?libraryAnnotationPath:fs::path{};
    work([this, field = std::string(field), role, notePath] {
      const auto result = runTool({"wl-paste", "--no-newline", "--type", "text"}, std::chrono::seconds(3), &alive);
      if (result.code) throw std::runtime_error("No text is available on the clipboard");
      auto value = result.output.substr(0, 4096);
      if(notePath.empty())std::erase(value, '\n');
      std::erase(value, '\r');
      DeferredCall::callLater([this, value, field, role, notePath] {
        if (!alive) return;
        if(field=="theme-name" && editingThemeName){themeName=value.substr(0,90);replaceInput=false;}
        else if(field=="theme-from" && themePathField=="from"){relocationFrom=value;replaceInput=false;}
        else if(field=="theme-to" && themePathField=="to"){relocationTo=value;replaceInput=false;}
        else if(field=="automation" && !automationEdit.empty()){automationDraft=value;replaceInput=false;}
        else if(field=="library" && !libraryEdit.empty() &&
                (notePath.empty() || (libraryEdit=="notes" && libraryAnnotationPath==notePath))){
          libraryDraft=value;replaceInput=false;
        }
        else if(field=="wallhaven" && !whEdit.empty()){whDraft=value;replaceInput=false;}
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
    if(event.type==PointerEvent::Type::Button && event.button==BTN_RIGHT && event.pressed && galleryActive() && !dropdown && !editingPath && !libraryReveal && !selectionMode) {
      if(auto index=gallery.hit(px-contentLeft,py-galleryTop))wallpaperMenu(*index,px,py);
      return;
    }
    if (event.type == PointerEvent::Type::Leave) { gallery.cancelGlobeDrag();gallery.endMoonDrag();moonPress=false;gallery.setMoonHover({});finishSlider();draggingColour=0;gallery.setHover({});if(galleryNode)galleryNode->markPaintDirty();window.requestRedraw(); pointerInside = pointerDown = draggingScroll = draggingPlacement = false; hoveredEffect.clear(); updateControls(); invalidate(); }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) pointerInside = true;
    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT) {
      pointerDown = event.pressed;
      if (!event.pressed) {finishSlider();draggingColour=0;draggingScroll = draggingPlacement = false;}
      updateControls();
      if(!event.pressed && moonPress) {
        moonPress=false;gallery.endMoonDrag();
        if(std::hypot(px-contentLeft-moonPressX,py-galleryTop-moonPressY)<5)
          if(auto moon=gallery.moonAt(px-contentLeft,py-galleryTop))selected=gallery.toggleMoon(*moon);
        invalidate();return;
      }
      if(!event.pressed && gallery.draggingGlobe()) {
        const auto hit=gallery.endGlobeDrag(px-contentLeft,py-galleryTop);
        if(hit){selectFromPointer(*hit);if(!busy)apply();}
        invalidate();return;
      }
    }
    if (event.type == PointerEvent::Type::Enter || event.type == PointerEvent::Type::Motion) {
      const bool wasInNavigation = px < 188 || py < 54;
      const auto previousHint=squareHintAt();
      const auto styleCardAt=[this]{return std::ranges::find_if(styleCards,[this](const auto& card){return inside(card,px,py);});};
      const auto previousCard=styleCardAt();
      if(event.type==PointerEvent::Type::Enter && styleLibraryOpen())refreshPickerBucket();
      px = event.sx; py = event.sy; updateControls();
      if (px < 188 || py < 54 || wasInNavigation || dropdown || previousHint!=squareHintAt() || previousCard!=styleCardAt()) invalidate();
      if(moonPress) {
        if(std::hypot(px-contentLeft-moonPressX,py-galleryTop-moonPressY)>=5)gallery.dragMoons(px-contentLeft,py-galleryTop);
        invalidate();return;
      }
      if(gallery.draggingGlobe()) {
        selected=gallery.dragGlobe(px-contentLeft,py-galleryTop);invalidate();return;
      }
      if(galleryActive() && !editingPath && !libraryReveal && !dropdown) {
        auto hit=gallery.hit(px-contentLeft,py-galleryTop);
        if(gallery.view==GalleryView::Fan && event.type==PointerEvent::Type::Enter)hit.reset();
        const auto moon=gallery.moonAt(px-contentLeft,py-galleryTop);gallery.setMoonHover(moon);
        if(moon)hit.reset();
        gallery.setHover(hit);
        if(galleryNode)galleryNode->markPaintDirty();
        window.requestRedraw();
        if(!gallery.grid() && !gallery.globe() && !gallery.preview && hit && *hit!=selected && !editingSearch &&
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
      if(dialog){
        for(const auto& target:hits)if(inside(target,px,py)){auto action=target.action;action();return;}
        return;
      }
      if(dropdown){
        if(!inside(dropdownBounds,px,py)){closeDropdown();invalidate();return;}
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
      for (const auto& hit : hits) if (px >= hit.x && px < hit.x + hit.w && py >= hit.y && py < hit.y + hit.h) {
        auto action = hit.action; action(); return;
      }
      if (libraryReveal) return;
      if (py < 58 && px > 188 && px < window.width() - 130) { window.beginMove(event.serial); return; }
      if(galleryActive() && !editingPath) {
        if(gallery.beginMoonDrag(px-contentLeft,py-galleryTop)){editingSearch=false;moonPress=true;moonPressX=px-contentLeft;moonPressY=py-galleryTop;return;}
        if(gallery.globe() && gallery.beginGlobeDrag(px-contentLeft,py-galleryTop)){editingSearch=false;return;}
        auto hit=gallery.hit(px-contentLeft,py-galleryTop);
        if(hit){
          editingSearch=false;selectFromPointer(*hit);
          if(selectionMode)markWallpaper();else if(!gallery.preview)apply();
          invalidate();return;
        }
      }
      editingPath = editingSearch = false;
    }
    if(dialog && event.type==PointerEvent::Type::Axis)return;
    if(dropdown && event.type==PointerEvent::Type::Axis){
      dropdown->first=std::clamp(dropdown->first+(event.axisValue>0?1:-1),0,std::max(0,static_cast<int>(dropdown->options.size())-dropdownMaxRows));invalidate();return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axis == 0 && event.axisValue != 0
        && (!galleryActive() || libraryReveal) && !draggingPlacement && px >= 188 && py >= scrollTop && py < scrollBottom) {
      const bool smooth = event.axisSource == WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource == WL_POINTER_AXIS_SOURCE_CONTINUOUS;
      scrollBy(smooth ? event.axisValue : (event.axisLines ? event.axisLines * 42 : event.axisValue * 2.8F));
      return;
    }
    if (event.type == PointerEvent::Type::Axis && event.axisValue != 0 && galleryActive() && !editingPath && !libraryReveal &&
        !filtered.empty() && px >= contentLeft && px < window.width()-30 && py >= galleryTop && py < window.height()-galleryFooter) {
      if(gallery.grid()) {
        if(event.axis!=0)return;
        hoverAnchorX=px;hoverAnchorY=py;
        const double lines=event.axisLines?event.axisLines:event.axisValue/((event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS)?40.0:15.0);
        const int rows=gridWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(rows){selected=gallery.scroll(rows);invalidate();window.requestFrameTick();}
      } else if(!(runtime.connection.keyboardModifiers()&KeyMod::Ctrl) && gallery.scrollMoonArc(px-contentLeft,py-galleryTop,float(event.axisValue)*2)) {
        invalidate();
      } else if(event.axis==0) {
        const bool smooth=event.axisSource==WL_POINTER_AXIS_SOURCE_FINGER || event.axisSource==WL_POINTER_AXIS_SOURCE_CONTINUOUS;
        const double lines=event.axisLines?event.axisLines:event.axisValue/(smooth?40.0:15.0);
        const int steps=browseWheel.take(lines,event.axisGestureSerial,event.time,event.axisSource);
        if(steps && gallery.globe() && (runtime.connection.keyboardModifiers()&KeyMod::Ctrl)){selected=gallery.zoomGlobe(-steps);invalidate();}
        else if(steps){selected=gallery.browseWheel(steps);invalidate();window.requestFrameTick();}
      }
    }
  }

  void keyboard(const KeyboardEvent& event) {
    if(!event.pressed) {
      if(event.sym==XKB_KEY_Left || event.sym==XKB_KEY_Right || event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down)
        gallery.globeArrow(event.sym==XKB_KEY_Left?-1:event.sym==XKB_KEY_Right?1:0,event.sym==XKB_KEY_Up?-1:event.sym==XKB_KEY_Down?1:0,false);
      if(event.key==galleryHeldKey && galleryRepeating && galleryActive()) {
        selected=gallery.stopRepeating();invalidate();window.requestFrameTick();
      }
      galleryRepeating=false;galleryHeldKey=0;return;
    }
    if (event.preedit) return;
    const bool backShortcut=event.sym==XKB_KEY_Left && (event.modifiers&KeyMod::Alt);
    if(galleryActive() && !libraryReveal && !editingPath && !editingSearch && !dropdown && !filtered.empty() &&
       (event.sym==XKB_KEY_Menu || (event.sym==XKB_KEY_F10 && (event.modifiers&KeyMod::Shift)))) {
      wallpaperMenu(selected,216,window.height()-180);return;
    }
    if(dropdown) {
      if(event.sym==XKB_KEY_Escape || backShortcut)closeDropdown();
      else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_space)chooseDropdownOption(dropdown->selected);
      else if(event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down || event.sym==XKB_KEY_Home || event.sym==XKB_KEY_End) {
        auto& menu=*dropdown;const int last=static_cast<int>(menu.options.size())-1;
        const bool forward=event.sym==XKB_KEY_Down || event.sym==XKB_KEY_Home;
        int next=event.sym==XKB_KEY_Home?0:event.sym==XKB_KEY_End?last:menu.selected+(forward?1:-1);
        while(next>=0 && next<=last && menu.disabled.contains(next))next+=forward?1:-1;
        if(next>=0 && next<=last)menu.selected=next;
        menu.first=std::clamp(menu.selected-dropdownMaxRows/2,0,std::max(0,static_cast<int>(menu.options.size())-dropdownMaxRows));
      }
      invalidate();return;
    }
    if(dialog){
      if(event.sym==XKB_KEY_Escape || backShortcut)closeDialog();
      else if(dialog->enter && (event.sym==XKB_KEY_Return || event.sym==XKB_KEY_KP_Enter))closeDialog(auto(dialog->enter));
      return;
    }
    if(libraryReveal){
      if(event.sym==XKB_KEY_Escape || backShortcut)goBack();
      return;
    }
    if(backShortcut){goBack();return;}
    if(event.sym==XKB_KEY_F11){window.toggleFullscreen();return;}
    if(event.sym==XKB_KEY_F2 || event.sym==XKB_KEY_F3 || event.sym==XKB_KEY_F4){
      auto open=[this,key=event.sym]{
        resetNavigation();
        if(key==XKB_KEY_F4)openEffects();
        else {openLayerSettings();appearanceTab=key==XKB_KEY_F3;}
        invalidate();
      };
      if(event.sym==XKB_KEY_F3 && editingAppSettings())open();else leavePage(std::move(open));
      return;
    }
    if(screenLibrary && (event.modifiers & KeyMod::Ctrl)) {
      if(event.sym==XKB_KEY_l || event.sym==XKB_KEY_L)return;
      if(event.sym==XKB_KEY_f || event.sym==XKB_KEY_F) {
        if(libraryTools)goBack();
        if(!libraryTools){editingSearch=replaceInput=true;invalidate();}
        return;
      }
    }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_l || event.sym == XKB_KEY_L)) { leavePage([this]{resetNavigation();beginPath();});return; }
    if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_f || event.sym == XKB_KEY_F)) {
      if(layerSettings && effectsTab && effectMenu){
        importingEffect=false;editingEffectSearch=true;
      }else if(remote && !galleryActive() && onlineProvider=="Wallhaven" && !currentWallpapersPage &&
               automationPage.empty() && !layerSettings && !colors && !bucketsPage && !about){
        if(libraryTools){
          commitLibraryField();
          if(!libraryEdit.empty())return;
          libraryTools=false;
        }
        openWallhaven("search");whEdit="q";whDraft=query;
      }else{
        leavePage([this]{
          resetNavigation();showLibrary();
          if(!galleryActive())localLibrary();
          editingSearch=replaceInput=true;invalidate();
        });
        return;
      }
      replaceInput=true;invalidate();return;
    }
    if(!automationPage.empty() || (layerSettings && appearanceTab && !automationEdit.empty())){automationKeyboard(event);return;}
    if(libraryTools){libraryKeyboard(event);return;}
    if(currentWallpapersPage && !bucketsPage && !layerSettings && !colors && !about && automationPage.empty()) {
      if(event.sym==XKB_KEY_Escape)goBack();
      else if(event.sym==XKB_KEY_r)refreshCurrentWallpapers();
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(180);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-180);
      return;
    }
    if(!whEdit.empty()){wallhavenKeyboard(event);return;}
    if(bucketsPage && !bucketEdit.empty()) {
      auto& draft=bucketInput();
      if(event.sym==XKB_KEY_Escape){bucketEdit.clear();invalidate();return;}
      if(bucketEdit=="interval" && (event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Page_Up)) {
        scrollBy((event.sym==XKB_KEY_Page_Down?1:-1)*(scrollBottom-scrollTop)*.8F);return;
      }
      if(bucketEdit=="interval" && (event.sym==XKB_KEY_Tab || event.sym==XKB_KEY_ISO_Left_Tab)) {
        const auto field=timerField;
        const bool backwards=event.sym==XKB_KEY_ISO_Left_Tab || (event.modifiers&KeyMod::Shift);
        const int unit=timerUnit+(backwards?-1:1);
        if(unit>=0 && unit<3)beginTimerEdit(selectedBucket,field,unit);
        else if(field==TimerField::Every)beginTimerEdit(selectedBucket,field,backwards?2:0);
        else if(settleTimer())
          beginTimerEdit(selectedBucket,field==TimerField::Shortest?TimerField::Longest:TimerField::Shortest,backwards?2:0);
        return;
      }
      if(event.modifiers & KeyMod::Ctrl) {
        if(event.sym==XKB_KEY_a)replaceInput=true;
        if(event.sym==XKB_KEY_v)paste();
      } else if(event.sym==XKB_KEY_Return || event.sym==XKB_KEY_KP_Enter)commitBucketEdit();
      else if(event.sym==XKB_KEY_BackSpace) {
        if(replaceInput)draft.clear();
        else if(!draft.empty()){auto n=draft.size()-1;while(n && (static_cast<unsigned char>(draft[n])&0xc0)==0x80)--n;draft.erase(n);}
        replaceInput=false;
      } else if(event.utf32>=32 && event.utf32!=127 && !(event.modifiers&(KeyMod::Alt|KeyMod::Super)) &&
                (bucketEdit!="interval" || (event.utf32>='0' && event.utf32<='9'))) {
        if(replaceInput){draft.clear();replaceInput=false;}
        char encoded[5]{};const int n=xkb_keysym_to_utf8(event.sym,encoded,sizeof(encoded));if(n>1 && draft.size()<128)draft.append(encoded,n-1);
      }
      invalidate();return;
    }
    if ((editingThemeName || !themePathField.empty() || importingEffect || editingEffectSearch || editingPath || editingSearch || !editingRole.empty() || editingBorder) && (event.modifiers & KeyMod::Ctrl)) {
      if (event.sym == XKB_KEY_a || event.sym == XKB_KEY_A) { replaceInput = replaceHex = true; invalidate(); return; }
      if (event.sym == XKB_KEY_v || event.sym == XKB_KEY_V) { paste(); return; }
    }
    if (event.sym == XKB_KEY_Escape) {
      if(!goBack())running=false;
      return;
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
        if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_9)chooseSelectorLayout(event.sym-XKB_KEY_1);
        else if(event.sym==XKB_KEY_Return)chooseSelectorLayout(selectorIndex());
        return;
      }
      if (editingBorder) {
        if (event.sym == XKB_KEY_Return) {
          commitBorderColour();
        } else if((event.modifiers & KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S)) {
          if(commitBorderColour())saveLayerSettings(false,true);
        } else if (event.sym == XKB_KEY_BackSpace) {
          borderRoleDraft.clear();
          if (replaceHex) hexDraft.clear(); else if (!hexDraft.empty()) hexDraft.pop_back();
          replaceHex = false;
        } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
          borderRoleDraft.clear();
          if (replaceHex) { hexDraft.clear(); replaceHex = false; }
          if (hexDraft.size() < 9) hexDraft += static_cast<char>(event.utf32);
        }
        if(validHex(hexDraft))borderHsv=hsvFromHex(hexDraft);
      } else if ((event.modifiers & KeyMod::Ctrl) && (event.sym == XKB_KEY_s || event.sym == XKB_KEY_S)) saveLayerSettings(false,true);
      else if (event.sym == XKB_KEY_Return) saveLayerSettings(true,false);
      else if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_9) chooseSelectorLayout(event.sym-XKB_KEY_1);
      else if(event.sym==XKB_KEY_g) cycleSelectorLayout(1);
      else if(event.sym==XKB_KEY_space && animationPreviewActive())restartSelectionPreview();
      else if (event.sym == XKB_KEY_Up) selectStyleRow(settingsRow-1);
      else if (event.sym == XKB_KEY_Down || event.sym == XKB_KEY_Tab) selectStyleRow(settingsRow+1);
      else if (event.sym == XKB_KEY_Left || event.sym == XKB_KEY_Right) adjustLayerSetting(settingsRow, event.sym == XKB_KEY_Right ? 1 : -1);
      invalidate(); return;
    }
    if (colors && imageAdjustmentsPage) {
      if ((event.modifiers & KeyMod::Ctrl) && (event.sym==XKB_KEY_s || event.sym==XKB_KEY_S)) saveImage(false);
      else if (event.sym==XKB_KEY_Return) saveImage(true);
      else if (event.sym==XKB_KEY_o && imageDraft.enabled) { imageOriginal=!imageOriginal;invalidate(); }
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
        try { themeHistory.remember(palette); setPaletteRole(palette, editingRole, colorMode, hexDraft); paletteDraft = true; status = "Colour updated. Save or apply the palette to keep it."; editingRole.clear(); }
        catch (const std::exception& e) { status = e.what(); }
      } else if (event.sym == XKB_KEY_BackSpace) {
        if (replaceHex) hexDraft.clear();
        else if (!hexDraft.empty()) hexDraft.pop_back();
        replaceHex = false;
      } else if (event.utf32 < 128 && (std::isxdigit(static_cast<unsigned char>(event.utf32)) || event.utf32 == '#')) {
        if (replaceHex) { hexDraft.clear(); replaceHex = false; }
        if (hexDraft.size() < 9) hexDraft += static_cast<char>(event.utf32);
      }
      invalidate(); return;
    }
    if(colors && !themePathField.empty()){
      auto& value=themePathField=="from"?relocationFrom:relocationTo;
      if(event.sym==XKB_KEY_Return)themePathField.clear();
      else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)value.clear();else if(!value.empty())value.pop_back();replaceInput=false;}
      else if(event.utf32>=32 && event.utf32<127 && value.size()<4096){if(replaceInput)value.clear();replaceInput=false;value+=char(event.utf32);}
      invalidate();return;
    }
    if(colors && editingThemeName){
      if(event.sym==XKB_KEY_Return)editingThemeName=false;
      else if(event.sym==XKB_KEY_BackSpace){if(replaceInput)themeName.clear();else if(!themeName.empty())themeName.pop_back();replaceInput=false;}
      else if(event.utf32>=32 && event.utf32<127 && themeName.size()<90){if(replaceInput)themeName.clear();replaceInput=false;themeName+=char(event.utf32);}
      invalidate();return;
    }
    if(colors){
      if((event.modifiers & KeyMod::Ctrl) && event.sym==XKB_KEY_z){if(themeHistory.undo(palette))paletteDraft=true;}
      else if((event.modifiers & KeyMod::Ctrl) && event.sym==XKB_KEY_y){if(themeHistory.redo(palette))paletteDraft=true;}
      else if(event.sym==XKB_KEY_Return && !palette.empty()){editingRole=selectedThemeRole;hexDraft=palette["colors"][selectedThemeRole][colorMode]["color"].get<std::string>();replaceHex=true;}
      else if(event.sym==XKB_KEY_g)generateColors();
      else if(event.sym==XKB_KEY_l)colorMode=colorMode=="dark"?"light":"dark";
      else if(event.sym==XKB_KEY_Page_Down || event.sym==XKB_KEY_Down)scrollBy(180);
      else if(event.sym==XKB_KEY_Page_Up || event.sym==XKB_KEY_Up)scrollBy(-180);
      invalidate();return;
    }
    if (about) return;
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
    if(screenLibrary && ((event.modifiers&KeyMod::Ctrl) || event.sym==XKB_KEY_b || event.sym==XKB_KEY_i ||
                         event.sym==XKB_KEY_c || event.sym==XKB_KEY_w))return;
    if(selectionMode && event.sym==XKB_KEY_space){markWallpaper();return;}
    if(!remote && (event.modifiers&KeyMod::Ctrl) && event.sym==XKB_KEY_a){if(!selectionMode)toggleSelection();for(auto i:filtered)marked.add(items[i].path);invalidate();return;}
    if(event.sym==XKB_KEY_f && (!remote || onlineProvider=="Wallhaven")){
      if(remote && !filtered.empty())keepWallhaven(items[filtered[selected]],true);else annotateSelected("favorite");return;
    }
    if(!remote && event.sym==XKB_KEY_h){annotateSelected("hidden");return;}
    if(!remote && event.sym==XKB_KEY_b){openBuckets();return;}
    if (event.sym == XKB_KEY_i) { openImageAdjustments(); return; }
    if (event.sym == XKB_KEY_c) { theme(); return; }
    if (event.sym == XKB_KEY_w) { if(requireSource("Wallhaven"))openWallhaven("discover"); return; }
    if(selectionMode)return;
    if(event.sym==XKB_KEY_space){gallery.preview=!gallery.preview;invalidate();return;}
    if(event.sym>=XKB_KEY_1 && event.sym<=XKB_KEY_9){setGalleryView(static_cast<GalleryView>(event.sym-XKB_KEY_1));return;}
    if(event.sym==XKB_KEY_g || event.sym==XKB_KEY_Tab){setGalleryView(static_cast<GalleryView>((static_cast<int>(gallery.view)+1)%galleryIds.size()));return;}
    if(gallery.globe() && (event.sym==XKB_KEY_Left || event.sym==XKB_KEY_Right || event.sym==XKB_KEY_Up || event.sym==XKB_KEY_Down)) {
      selected=gallery.globeArrow(event.sym==XKB_KEY_Left?-1:event.sym==XKB_KEY_Right?1:0,event.sym==XKB_KEY_Up?-1:event.sym==XKB_KEY_Down?1:0,true);
      invalidate();return;
    }
    if(gallery.globe() && (event.sym==XKB_KEY_plus || event.sym==XKB_KEY_equal || event.sym==XKB_KEY_KP_Add)){selected=gallery.zoomGlobe(1);invalidate();return;}
    if(gallery.globe() && (event.sym==XKB_KEY_minus || event.sym==XKB_KEY_KP_Subtract)){selected=gallery.zoomGlobe(-1);invalidate();return;}
    if(gallery.globe() && event.sym==XKB_KEY_BackSpace && !editingSearch){selected=gallery.clearMoons();invalidate();return;}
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
    if(currentWallpapersPage && !libraryTools)return "current-wallpapers";
    if(!automationPage.empty())return "automation-"+automationPage;
    if(libraryTools)return libraryItem?"wallpaper-details":"library-filters";
    if(bucketsPage)return workspacePage?"workspaces":schedulePage?"schedule":"buckets";
    if(layerSettings && editingBorder)return "border-colour";
    if (layerSettings) return appearanceTab ? "appearance" : effectsTab ? (importingEffect ? "import" : effectMenu ? (addingEffects?"add-effects":"effect-list") : "effects") : selectorLibrary?"picker-library":"picker-style-"+std::to_string(styleTab);
    if (remote && !galleryActive() && !bucketsPage && !layerSettings && !colors && !about)return "wallhaven-"+whPage;
    if (colors && imageAdjustmentsPage) return "image-adjustments-" + std::to_string(imageSession);
    if (colors) return themeTargetsPage ? "theme-targets" : "palette-"+themeView;
    return about ? "about" : remote ? "wallhaven" : "library";
  }
  bool canGoBack() const {
    return screenLibrary || !galleryActive() || remote || editingPath || editingSearch || gallery.preview || selectionMode || libraryReveal;
  }
  bool goBack() {
    if(dropdown){closeDropdown();invalidate();return true;}
    if(libraryReveal){libraryReveal=false;sliderDrag={};}
    else if(libraryTools){commitLibraryField();if(libraryEdit.empty())libraryTools=false;}
    else if(currentWallpapersPage){showLibrary();}
    else if(!automationPage.empty()){
      if(automationPage=="video"){
        commitAutomationField();
        if(!automationEdit.empty())return true;
      }
      if(automationPage=="rule"){
        leavePage([this]{if(automationPage=="rule"){automationPage=ruleFromScreens?"screens":"rules";status.clear();}invalidate();});
        return true;
      }
      automationEdit.clear();
      if(automationPage=="rules" || automationPage=="screens")openSchedule();
      else if(automationPage=="backgrounds" || automationPage=="greeter-command")openAutomation("screens");
      else openCurrentWallpapers();
    }
    else if(bucketsPage){
      settleTimer();
      if(bucketMenu){
        bucketMenu=addingToBucket=false;workspaceTarget.clear();
        if(!whPendingSource.empty() || whPendingItem)bucketsPage=false;
        whPendingSource=Json::object();whPendingItem.reset();
        if(whReturnSchedule){whReturnSchedule=whActivateSchedule=false;openSchedule();}
      }else showLibrary();
      bucketEdit.clear();
    }
    else if(layerSettings){
      if(editingBorder)closeBorderPicker();
      else if(editingEffectSearch)editingEffectSearch=false;
      else if(importingEffect || addingEffects){importingEffect=addingEffects=false;effectMenu=true;}
      else if(effectAssignment){effectAssignment.reset();effectRoleFilter=0;effectsTab=effectMenu=false;}
      else if(effectsTab && !effectMenu){effectMenu=true;}
      else if(!effectsTab && !appearanceTab && !selectorLibrary)leavePage([this]{selectorLibrary=true;settingsStatus.clear();invalidate();});
      else leavePage([this]{showLibrary();});
    }
    else if(colors){
      if(editingThemeName)editingThemeName=false;
      else if(!themePathField.empty())themePathField.clear();
      else if(!editingRole.empty())editingRole.clear();
      else if(imageAdjustmentsPage)leavePage([this]{
        imageAdjustmentsPage=false;
        if(!imageReturnToColours)showLibrary();
        invalidate();
      });
      else if(themeTargetsPage)themeTargetsPage=false;
      else if(themePickerOpen)themePickerOpen=false;
      else if(themeCompactInspector)themeCompactInspector=false;
      else if(themeView!="Editor")themeView="Editor";
      else showLibrary();
    }
    else if(about)showLibrary();
    else if(editingPath || editingSearch){editingPath=editingSearch=false;}
    else if(selectionMode)toggleSelection();
    else if(galleryActive() && gallery.preview)gallery.preview=false;
    else if(screenLibrary)closeScreenLibrary();
    else if(remote){
      if(whPage=="details")backFromWallhavenDetails();
      else if(onlineProvider!="Wallhaven" || whPage=="discover")localLibrary();
      else openWallhaven(whPage=="results"?whResultsFrom:"discover");
    }
    else return false;
    invalidate();return true;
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
  void text(Node& parent, float x, float y, const std::string& value, float size, Color color, float width = 0,
            TextEllipsize ellipsize = TextEllipsize::End, FontWeight weight = FontWeight::Normal) {
    auto node = std::make_unique<TextNode>();
    node->setPosition(x, y + size); node->setSize(width ? width : 600, size + 8);
    node->setText(value); node->setFontSize(size); node->setColor(color); node->setFontWeight(weight);
    node->setMaxWidth(width); node->setMaxLines(1); node->setEllipsize(ellipsize);
    (scrollContent && &parent == root.get() ? *scrollContent : parent).addChild(std::move(node));
  }
  // Baseline that centers capitals and digits, so neighbouring labels line up whatever letters they use.
  float centeredBaseline(float y,float height,float size,FontWeight weight) {
    return y+(height+window.renderTarget().renderer().measureFont(size,TextFont{.weight=weight}).capHeight)/2;
  }
  void centeredText(float x,float y,float width,float height,const std::string& label,float size,Color color,
                    FontWeight weight=FontWeight::Medium) {
    const float padding=std::min(14.0F,width*.09F);
    const float labelWidth=width-2*padding;
    const auto metrics=window.renderTarget().renderer().measureText(label,size,TextFont{.weight=weight},labelWidth,1);
    auto caption=std::make_unique<TextNode>();
    // Lone symbols such as × and − have no cap height to follow, so center their ink instead.
    const bool symbol=std::ranges::none_of(label,[](unsigned char c){return std::isalnum(c);});
    caption->setPosition(x+(width-metrics.inkRight-metrics.inkLeft)/2,
        symbol?y+(height-metrics.inkTop-metrics.inkBottom)/2:centeredBaseline(y,height,size,weight));
    caption->setSize(labelWidth,size+8);caption->setText(label);caption->setFontSize(size);caption->setFontWeight(weight);
    caption->setMaxWidth(labelWidth);caption->setMaxLines(1);caption->setColor(color);
    contentParent().addChild(std::move(caption));
  }
  // Selected fills a chosen option with colour; everything else stays glass. Field is a value to
  // type into, which only brightens while it is being edited.
  enum class ButtonTone { Normal, Secondary, Selected, Field, Primary, Danger };
  // Glass lets a little of the panel through a filled button.
  Color fillInk(const Color& fill) const {
    return readableTextColorForBackground(appearance.glassButtons?lerpColor(fill,rgbHex(appColours.palette.container),.16F):fill);
  }
  Color selectedInk() const { return fillInk(rgbHex(appColours.palette.secondary)); }
  Color fieldInk(bool editing) const { return editing && !appearance.glassButtons?readableTextColorForBackground(accent):ink; }
  void button(float x, float y, float w, const std::string& label, std::function<void()> action,
              bool selected = false, float height = 38, ButtonTone tone = ButtonTone::Normal) {
    if(selected && (tone==ButtonTone::Normal || tone==ButtonTone::Secondary))tone=ButtonTone::Selected;
    auto node = std::make_unique<GlassNode>();
    if(appearance.colourSource!="builtin") {
      node->base=rgbHex(appColours.palette.container);node->sheen=rgbHex(appColours.palette.onSurface);
      node->accent=accent;node->error=rgbHex(appColours.palette.error);
    }
    const bool secondary=tone==ButtonTone::Secondary || tone==ButtonTone::Selected;
    if(secondary)node->accent=rgbHex(appColours.palette.secondary);
    else if(tone==ButtonTone::Primary)node->accent=rgbHex(appColours.palette.tertiary);
    else if(tone==ButtonTone::Danger)node->accent=rgbHex(appColours.palette.error);
    const bool prominent=tone==ButtonTone::Primary || tone==ButtonTone::Selected || tone==ButtonTone::Danger;
    node->prominent=prominent;node->secondary=secondary;
    node->setPosition(x, y); node->setSize(w, height);
    auto* body = node.get(); contentParent().addChild(std::move(node));
    const auto bounds = visibleBounds(x, y, w, height);
    controlBounds.push_back(bounds);
    const bool hovered = pointerInside && px >= bounds.x && px < bounds.x + bounds.w && py >= bounds.y && py < bounds.y + bounds.h;
    controls.push_back({body, selected, hovered, hovered && pointerDown, label == "×"});
    styleGlass(controls.back(), appearance.glassButtons, appearance.frosting, tintGlassFallback);
    if(!label.empty()){
      const auto labelColour=prominent?fillInk(body->accent):fieldInk(tone==ButtonTone::Field && selected);
      centeredText(x,y,w,height,label,height<34?12:13,labelColour,prominent?FontWeight::SemiBold:FontWeight::Medium);
    }
    hit(x, y, w, height, std::move(action));
  }
  void primaryButton(float x,float y,float width,const std::string& label,std::function<void()> action,float height=38) {
    button(x,y,width,label,std::move(action),false,height,ButtonTone::Primary);
  }
  void secondaryButton(float x,float y,float width,const std::string& label,std::function<void()> action,
                       float height=38) {
    button(x,y,width,label,std::move(action),false,height,ButtonTone::Secondary);
  }
  void fieldButton(float x,float y,float width,const std::string& value,std::function<void()> action,bool editing,float height=38) {
    button(x,y,width,value,std::move(action),editing,height,ButtonTone::Field);
  }
  void onOffPair(float right,float y,bool on,const std::function<void(bool)>& set) {
    button(right-112,y,52,"On",[set,on]{if(!on)set(true);},on,34);
    button(right-52,y,52,"Off",[set,on]{if(on)set(false);},!on,34);
  }
  // Text entry: left aligned, with the end of a long value visible while typing.
  void textField(float x,float y,float width,const std::string& value,const std::string& placeholder,bool editing,
                 std::function<void()> action,float height=38) {
    fieldButton(x,y,width,"",std::move(action),editing,height);
    const bool empty=value.empty() && !editing;
    text(*root,x+12,centeredBaseline(y,height,13,FontWeight::Normal)-13,empty?placeholder:editing?value+"│":value,13,
         empty?muted:fieldInk(editing),width-20,
         editing?TextEllipsize::Start:TextEllipsize::End);
  }
  void sectionCard(float x,float y,float width,float height,const std::string& title) {
    surface(*root,x,y,width,height,rgbHex(appColours.palette.container),12);
    text(*root,x+16,y+14,title,16,ink,width-32,TextEllipsize::End,FontWeight::SemiBold);
  }
  // Right-aligned status pill. Returns its width.
  float badge(float right,float y,const std::string& label,Color colour) {
    const float width=window.renderTarget().renderer().measureText(label,11,TextFont{.weight=FontWeight::SemiBold}).width+20;
    auto fill=colour;fill.a=.18F;
    rect(*root,right-width,y,width,24,fill,12);
    centeredText(right-width,y,width,24,label,11,colour,FontWeight::SemiBold);
    return width;
  }
  void finishSlider() {
    sliderDrag={};
    if(auto release=std::exchange(sliderRelease,{}))release();
    finishPlaybackSlider();
  }
  void slider(float x,float y,float width,float value,float low,float high,float step,std::function<void(float)> set,
              std::function<void(float)> release={}) {
    const float fraction=std::clamp((value-low)/(high-low),0.F,1.F);
    rect(*root,x,y+12,width,4,rgbHex(appColours.palette.outline),2);
    rect(*root,x,y+12,width*fraction,4,accent,2);
    rect(*root,x+(width-16)*fraction,y+6,16,16,ink,8);
    hit(x-4,y-2,width+8,32,[this,x,width,low,high,step,set,release]{
      sliderDrag=[this,x,width,low,high,step,set,release](float pointer){
        const auto amount=std::clamp((pointer-x)/width,0.F,1.F)*(high-low);
        const auto value=std::clamp(low+(step>0?std::round(amount/step)*step:amount),low,high);
        if(release)sliderRelease=[release,value]{release(value);};
        set(value);invalidate();
      };sliderDrag(px);
    });
  }
  void dropdownButton(float x,float y,float width,const std::vector<std::string>& options,int selected,std::function<void(int)> choose,
                      const std::string& caption={},bool compact=false,const std::set<int>& disabled={}) {
    const float height=compact?30:38;
    const auto anchor=visibleBounds(x,y,width,height);
    button(x,y,width,"",[this,anchor,options,selected,choose,compact,disabled]{
      dropdown=Dropdown{anchor,options,choose,selected,
                        std::clamp(selected-dropdownMaxRows/2,0,std::max(0,static_cast<int>(options.size())-dropdownMaxRows)),false,compact,disabled};invalidate();
    },false,height);
    const float size=compact?12:13;
    text(*root,x+(compact?10:12),centeredBaseline(y,height,size,FontWeight::Normal)-size,caption.empty()?options.at(selected):caption,
         size,ink,width-(compact?30:40));
    icon(x+width-(compact?20:25),y+(compact?9:12),"chevron-down",compact?12:14,muted);
  }
  // A button that opens a list of actions instead of showing a current choice.
  void menuButton(float x,float y,float width,const std::string& label,const std::vector<std::string>& options,
                  const std::function<void(int)>& choose,float height=38) {
    const auto anchor=visibleBounds(x,y,width,height);
    button(x,y,width,label,[this,anchor,options,choose]{
      dropdown=Dropdown{anchor,options,choose};dropdown->actions=dropdown->compact=true;invalidate();
    },false,height);
  }
  void closeDropdown(){
    dropdown.reset();
    hits.erase(hits.begin(),hits.begin()+dropdownHits);
    dropdownHits=0;
    dropdownBounds={};
  }
  void chooseDropdownOption(int index){
    if(!dropdown || dropdown->disabled.contains(index))return;
    auto choose=std::move(dropdown->choose);
    closeDropdown();
    choose(index);
    invalidate();
  }
  void finishScene() {
    std::erase_if(thumbnails, [this](auto& entry) {
      if (visibleThumbnails.contains(entry.first)) return false;
      entry.second->subscription.disconnect();
      runtime.textures.release(entry.second->request);
      return true;
    });
    runtime.textures.trimUnused(8);
    if(!dropdown && !dialog && pointerInside)if(const auto* hint=squareHintAt()){
      const float width=window.renderTarget().renderer().measureText(hint->second,12).width+20;
      const float x=std::min(hint->first.x,window.width()-width-12);
      const float below=hint->first.y+hint->first.h+5;
      const float y=below+28<=window.height()?below:hint->first.y-33;
      rect(*root,x,y,width,28,rgbHex(appColours.palette.elevated),7);
      text(*root,x+10,y+6,hint->second,12,ink,width-20);
    }
    if(dropdown) {
      auto& menu=*dropdown;
      const int rows=std::min(dropdownMaxRows,static_cast<int>(menu.options.size()));
      const float rowHeight=menu.compact?32:40,fontSize=menu.compact?12:13;
      const float inset=menu.actions?16:36;
      float width=menu.compact?std::max(120.F,menu.anchor.w):std::max(220.F,menu.anchor.w);
      if(menu.compact)for(const auto& option:menu.options)
        width=std::max(width,window.renderTarget().renderer().measureText(option,fontSize).width+inset+16);
      const float minX=libraryReveal?12.F:196.F;
      width=std::min(width,window.width()-minX-18);
      const float height=rows*rowHeight+12;
      const float x=std::clamp(menu.anchor.x,minX,window.width()-width-18);
      const float y=menu.anchor.y+menu.anchor.h+height<window.height()-12?menu.anchor.y+menu.anchor.h+4:std::max(68.F,menu.anchor.y-height-4);
      dropdownBounds={x,y,width,height,{}};
      surface(*root,x-2,y-2,width+4,height+4,rgbHex(appColours.palette.outline),10);
      const auto elevated=rgbHex(appColours.palette.elevated);
      rect(*root,x,y,width,height,elevated,9);
      const auto hoveredFill=lerpColor(elevated,rgbHex(appColours.palette.tertiary),.28F);
      const auto firstHit=hits.size();
      for(int row=0;row<rows && menu.first+row<static_cast<int>(menu.options.size());++row) {
        const int at=menu.first+row;const float yy=y+6+row*rowHeight;
        const bool disabled=menu.disabled.contains(at);
        const bool hovered=!disabled && pointerInside && inside({x,yy,width,rowHeight,{}},px,py);
        auto label=ink;if(disabled)label.a*=.36F;
        if(at==menu.selected || hovered)rect(*root,x+4,yy,width-8,rowHeight-2,
          hovered?hoveredFill:rgbHex(appColours.palette.hover),6);
        if(at==menu.selected && !menu.actions)icon(x+12,yy+(rowHeight-16)/2,"check",16,accent);
        text(*root,x+inset,yy+(rowHeight-fontSize)/2-2,menu.options[at],fontSize,label,width-inset-12);
        hit(x,yy,width,rowHeight,[this,at]{chooseDropdownOption(at);});
      }
      dropdownHits=hits.size()-firstHit;
      std::rotate(hits.begin(),hits.begin()+firstHit,hits.end());
    }
    if(dialog)renderDialog();
    window.setSceneRoot(root.get());
  }
  void invalidateThumbnail(const std::string& path) {
    runtime.textures.invalidatePath(path);
    std::erase_if(thumbnails,[this,&path](auto& entry) {
      if(entry.second->request.path!=path)return false;
      entry.second->subscription.disconnect();runtime.textures.release(entry.second->request);return true;
    });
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
    const auto codepoint=GlyphRegistry::lookup(name);
    const auto metrics=window.renderTarget().renderer().measureGlyph(codepoint,size);
    auto node=std::make_unique<GlyphNode>();node->setCodepoint(codepoint);
    node->setPosition(x+(size-metrics.left-metrics.right)/2,y+(size-metrics.top-metrics.bottom)/2);node->setSize(size,size);node->setFontSize(size);node->setColor(color);
    contentParent().addChild(std::move(node));
  }
  void iconButton(float x,float y,float width,const std::string& symbol,const std::string& label,
                  std::function<void()> action,bool selected=false,ButtonTone tone=ButtonTone::Normal,bool listRow=false) {
    button(x,y,width,"",std::move(action),selected,38,tone);
    const auto color=tone==ButtonTone::Primary?fillInk(rgbHex(appColours.palette.tertiary)):
        selected?selectedInk():ink;
    constexpr float glyph=18,gap=8;
    const float room=width-24-glyph-gap;
    const float labelWidth=std::min(room,std::ceil(window.renderTarget().renderer().measureText(label,13,TextFont{.weight=FontWeight::Medium}).width));
    // List rows keep their icons in a column; other buttons center the icon and label together.
    const float start=listRow?x+12:x+(width-glyph-gap-labelWidth)/2;
    icon(start,y+10,symbol,glyph,color);
    text(*root,start+glyph+gap,centeredBaseline(y,38,13,FontWeight::Medium)-13,label,13,color,listRow?room:labelWidth+1,TextEllipsize::End,FontWeight::Medium);
  }
  std::vector<std::pair<Hit,std::string>> squareHints;
  const std::pair<Hit,std::string>* squareHintAt() const {
    const auto hint=std::ranges::find_if(squareHints,[this](const auto& entry){return inside(entry.first,px,py);});
    return hint==squareHints.end()?nullptr:&*hint;
  }
  void squareIconButton(float x,float y,const std::string& name,const std::string& hint,std::function<void()> action,
                        bool active=false) {
    constexpr float size=40, glyph=20;
    button(x,y,size,"",std::move(action),active,size);
    const auto bounds=visibleBounds(x,y,size,size);
    if(bounds.h>0)squareHints.emplace_back(bounds,hint);
    const auto colour=active?selectedInk():ink;
    icon(x+(size-glyph)/2,y+(size-glyph)/2,name,glyph,colour);
  }
  void choose(const std::string& title,bool folder,bool multiple,std::function<void(const std::vector<fs::path>&)> accept,FileKind kind=FileKind::Media) {
    if(choosingFiles)return;
    choosingFiles=true;invalidate();const auto initial=directory;
    launch([this,title,folder,multiple,initial,kind,accept=std::move(accept)]{
      std::vector<fs::path> paths;std::string error;
      try{paths=chooseFiles(title,folder,multiple,initial,alive,kind);}catch(const std::exception& e){error=e.what();}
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
  // Asks for a decision before anything else on the page can be used. Escape picks nothing.
  struct DialogButton { std::string label;float width;ButtonTone tone;std::function<void()> action; };
  struct Dialog { std::string title,message;std::vector<DialogButton> buttons;std::function<void()> enter; };
  std::optional<Dialog> dialog;
  void openDialog(Dialog next) { closeDropdown();finishSlider();dialog=std::move(next);invalidate(); }
  void closeDialog(const std::function<void()>& action={}) {
    dialog.reset();
    if(action)action();
    invalidate();
  }
  bool editingAppSettings() const { return layerSettings && appearanceTab; }
  bool editingImage() const {
    return colors && imageAdjustmentsPage && !adjustmentSource.empty();
  }
  bool unsavedChanges() const {
    if(editingImage())return imageDraft!=imageSaved;
    if(editingPickerStyle())return pickerStyleChanged();
    return editingAppSettings()?!(appearance==savedAppearance && onlineSources==savedOnlineSources):automationPage=="rule" && ruleDraft!=savedRuleDraft;
  }
  // Runs action, which leaves the page, after handling unsaved edits.
  void leavePage(std::function<void()> action) {
    dialog.reset();
    if(screenLibrary)closeScreenLibrary();
    if(editingAppSettings() || automationPage=="rule"){
      commitAutomationField();
      if(!automationEdit.empty())return;
    }
    if(!unsavedChanges()){action();return;}
    if(editingImage() && busy) {
      status="Wait for the current image operation to finish.";
      invalidate();
      return;
    }
    const auto finish=[this,action](bool save) {
      if(editingImage()) {
        if(save)saveImage(false,action);
        else {
          imageDraft=imageSaved;
          imageOriginal=false;
          status.clear();
          action();
        }
        return;
      }
      const bool rule=automationPage=="rule",picker=editingPickerStyle();
      if(save && picker) {
        // Part of a failed save can already be stored, so ask the save itself. Other pages compare their drafts.
        if(!saveLayerSettings(false,false)){if(effectsTab)effectsStatus=settingsStatus;return;}
      }
      else if(save){if(rule){saveRule(action);return;}else saveAppAppearance();}
      else if(rule)ruleDraft=savedRuleDraft;
      else if(picker){
        revertPickerStyle();
        if(editingBorder)closeBorderPicker();
        settingsStatus.clear();
      }
      else{appearance=savedAppearance;onlineSources=savedOnlineSources;refreshAppColours();appearanceStatus="Unsaved changes were discarded.";}
      // A failed save keeps the page open with its error.
      if(!unsavedChanges())action();
    };
    openDialog({"Unsaved changes",editingImage() ? "Save changes to this image’s adjustments before leaving?"
                                               : "Changes are unsaved, would you like to save them?",{
      {"Cancel",92,ButtonTone::Normal,{}},
      {"Don't Save",114,ButtonTone::Danger,[finish]{finish(false);}},
      {"Save",92,ButtonTone::Primary,[finish]{finish(true);}}},[finish]{finish(true);}});
  }
  void closeWindow() { settleTimer();leavePage([this]{running=false;}); }
  void renderDialog() {
    constexpr float height=160;
    const float w=window.width(),h=window.height();
    const float width=std::min(460.F,w-48),x=(w-width)/2,y=(h-height)/2;
    hits.clear();controls.clear();controlBounds.clear();squareHints.clear();
    rect(*root,0,0,w,h,rgba(0,0,0,.55F));
    rect(*root,x-1,y-1,width+2,height+2,rgbHex(appColours.palette.outline),15);
    rect(*root,x,y,width,height,rgbHex(appColours.palette.elevated),14);
    icon(x+20,y+20,"alert-triangle",22,rgbHex(appColours.palette.error));
    text(*root,x+52,y+20,dialog->title,18,ink,width-72,TextEllipsize::End,FontWeight::SemiBold);
    text(*root,x+20,y+60,dialog->message,14,ink,width-40);
    float right=x+width-20;
    for(const auto& choice:std::views::reverse(dialog->buttons)) {
      button(right-choice.width,y+104,choice.width,choice.label,[this,action=choice.action]{closeDialog(action);},false,38,choice.tone);
      right-=choice.width+8;
    }
  }
  void saveAppAppearance() {
    commitAutomationField();
    if(!automationEdit.empty())return;
    try {
      saveAppearance(appearance);
      savedAppearance = appearance;
      saveOnlineSources(onlineSources);
      savedOnlineSources = onlineSources;
      appearanceStatus = "App settings saved.";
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
      appearanceStatus = "App settings saved. Launcher icon update failed: " + std::string(e.what());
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
      settingsStatus.clear();animationPreviewReady=false;invalidate();return;
    }
    if(!effect->supports(Wallpaper) || (effectRoleFilter && effectRoleFilter!=Wallpaper)) {
      auto& style=layerConfig.layouts[selectorIndex()];
      if(effectRoleFilter==Departure)style.departureEffect=id;
      else if(effect->supports(Expansion))style.expansionEffect=id;
      else style.departureEffect=id;
      effectsTab=effectMenu=false;selectorLibrary=false;animationPreviewReady=false;settingsStatus.clear();openStyleTab(StyleAnimation);return;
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
  void paragraph(float x,float y,const std::string& value,float width,float size=12,int lines=3,std::optional<Color> colour={}){
    auto node=std::make_unique<TextNode>();node->setPosition(x,y+size);node->setSize(width,(size+6)*lines);
    node->setText(value);node->setFontSize(size);node->setColor(colour.value_or(muted));node->setMaxWidth(width);node->setMaxLines(lines);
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
    auto& colour=index==0?node->config.borderColor:node->config.layouts[index].borderColor;
    colour=resolvedBorderColour(colour,index==0?layerConfig.borderThemeRole:layerConfig.layouts[index].borderThemeRole);
    const auto [dw,dh]=editorDisplay();node->displayWidth=dw;node->displayHeight=dh;node->guides=guides;node->tool=placementTool;
    box->addChild(std::move(node));contentParent().addChild(std::move(box));
  }
  fs::path pickerAsset(const fs::path& name) const {
    return ballpaperAsset(name);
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
    if(effectAssignment)secondaryButton(left,80,area,"← Back to picker · choosing "+roleName(*effectAssignment),[this]{effectAssignment.reset();effectRoleFilter=0;effectsTab=false;effectMenu=false;invalidate();});
    button(left,126,140,addingEffects?"← My effects":"Add effects",[this]{addingEffects=!addingEffects;effectQuery.clear();editingEffectSearch=false;invalidate();});
    if(!effectAssignment)button(w-192,126,162,"Import effect…",[this]{importingEffect=true;editingEffectSearch=false;importError.clear();replaceInput=true;invalidate();});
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
        auto update=[tile,id=e.id,width=cell-16,expanding,pageTurns=layerConfig.layouts[selectorIndex()].slatPageTurns](float t){
          GalleryCard source;source.x=width/2;source.y=44;source.width=width*.52F;source.height=62;
          const auto card=expanding?departingCard(source,departureMotion(id,GalleryView::Slices),true,t,width,88):
            departingEffectCard(source,id,GalleryView::Slices,t,width,88);
          tile->setPosition(card.x-card.width/2,card.y-card.height/2);tile->setSize(card.width,card.height);
          tile->sliceWidth=card.width;tile->setOpacity(card.alpha);tile->setRotation(card.rotation);tile->yaw=card.yaw;tile->depth=card.depth;
          tile->expansionEffect=expanding?id:"";tile->expansionProgress=t;tile->markPaintDirty();
          tile->slatPageTurns=pageTurns;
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
    secondaryButton(w-192,h-60,162,"Import & preview",[this]{importEffect();});
  }
  void renderEffects(float left, float area, float w, float h) {
    if(importingEffect){renderEffectImport(left,area,w,h);return;}
    if(effectMenu){renderEffectLibrary(left,area,w,h);return;}
    const bool cutout = transition.effect == "photo-cutout";
    const bool slats = transition.effect == "slat-turn";
    const float optionsHeight = cutout || slats ? 92.0F : 0.0F;
    const float contentHeight = std::max(h, 700.0F + optionsHeight);
    beginScroll(116, h - 112, contentHeight - 106);
    text(*root, left, 123, "Preview only · Save makes this your default", 12, muted, area);
    button(left, 150, area - 88, effectName(transition.effect), [this] { effectMenu = !effectMenu; invalidate(); });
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
    if(slats) {
      text(*root,left,292,"Page turns",13,ink,130);
      text(*root,w-70,292,std::to_string(transition.slatPageTurns),13,ink,40);
      slider(left+148,302,area-208,transition.slatPageTurns,0,maxSlatPageTurns,1,[this](float v){transition.slatPageTurns=static_cast<int>(v);changeEffectSettings();});
      text(*root,left,340,"1 turn = 180° · 0 = no page spin",12,muted,area);
    }
    if(cutout) {
      text(*root,left,292,"Cutout shape",13,ink,130);
      const auto shape=std::ranges::find(cutoutShapes,transition.cutoutShape)-cutoutShapes.begin();
      dropdownButton(left+148,282,area-148,{"Scalloped","Circle","Polygon","Star","Diamond"},shape,[this](int at){transition.cutoutShape=cutoutShapes[at];changeEffectSettings();});
      if(transition.cutoutShape=="polygon" || transition.cutoutShape=="star") {
        text(*root,left,338,transition.cutoutShape=="star"?"Star points":"Polygon sides",13,ink,140);
        text(*root,w-70,338,std::to_string(transition.cutoutSides),13,ink,40);
        slider(left+148,348,area-208,transition.cutoutSides,3,12,1,[this](float v){transition.cutoutSides=static_cast<int>(v);changeEffectSettings();});
      }
    }
    const float previewHeight = contentHeight - 472 - optionsHeight;
    rect(*root, left, 288+optionsHeight, area, previewHeight, rgbHex(appColours.palette.sidebar));
    auto node = std::make_unique<TransitionNode>(); previewNode = node.get();
    node->setPosition(left, 288+optionsHeight); node->setSize(area, previewHeight); preview.paint(*node); contentParent().addChild(std::move(node));
    text(*root, left, contentHeight - 178, previewCaption, 12, muted, area);
    button(left, contentHeight - 148, 90, "Previous", [this] { stepPreview(-1); });
    button(left + 98, contentHeight - 148, 100, previewPlaying ? "Pause" : "Play", [this] { togglePreview(); });
    button(left + 206, contentHeight - 148, 90, "Next", [this] { stepPreview(1); });
    text(*root, left + 310, contentHeight - 137, "← → browse · Space pause", 10, muted, area - 310);
    endScroll();
    text(*root, left, h - 96, effectsStatus, 12, muted, area);
    button(left, h - 60, 92, "Reset", [this] { const auto start=transition.revealStart,duration=transition.revealDuration; transition = {}; transition.revealStart=start;transition.revealDuration=duration;changeEffectSettings(); });
    button(w - 278, h - 60, 100, "Revert", [this] { transition = savedTransition; changeEffectSettings(); });
    primaryButton(w-168,h-60,138,"Save",[this]{saveEffects();});
  }
  void markWallpaper() {
    if(remote || filtered.empty())return;
    const auto path=items[filtered[selected]].path;
    marked.toggle(path);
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
      const auto action=operation.at("action").get<std::string>();
      const bool presentationOnly=action=="picker" || action=="workspace-transition" || (action=="rotation" && !operation.contains("order"));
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
    if(!addBucketPaths(id,marked.order))return false;
    if(selectionMode)toggleSelection();else marked.clear();
    addingToBucket=false;bucketMenu=false;
    return true;
  }
  std::string& bucketInput() {return bucketEdit=="interval"?timerDraft[timerUnit]:bucketDraft;}
  std::string newBucketTarget;
  void beginBucketEdit(const std::string& field,const std::string& target={}) {
    newBucketTarget=target;
    bucketMenu=false;bucketEdit=field;replaceInput=true;
    bucketDraft=field=="rename"?bucketConfig["buckets"][selectedBucket]["name"].get<std::string>():"";
    pageScroll=0;bucketStatus.clear();invalidate();
  }
  static constexpr int maxTimer=31536000;
  BucketTimer bucketTimer(const std::string& id) const {
    const auto& bucket=bucketConfig["buckets"][id];
    const int low=bucket.value("interval_seconds",0);
    if(!low)return {}; // Never set: show what turning it on would use.
    const int high=bucket.value("interval_max_seconds",low);
    return {low,high,high>low};
  }
  bool saveTimer(const std::string& id,int shortest,int longest,bool enabled) {
    if(!bucketOperation({{"action","rotation"},{"bucket",id},{"seconds",shortest},{"max_seconds",longest},{"enabled",enabled}}))return false;
    if(enabled)startAutomation();
    return true;
  }
  void beginTimerEdit(const std::string& id,TimerField field,int unit=0) {
    // Keep all three components together, including a temporarily zero duration.
    if(bucketEdit=="interval" && selectedBucket==id && timerField==field) {
      if(timerUnit!=unit){timerUnit=unit;replaceInput=true;invalidate();}
      return;
    }
    if(!settleTimer())return;
    const auto timer=bucketTimer(id);
    selectedBucket=id;bucketEdit="interval";timerField=field;timerUnit=unit;replaceInput=true;
    const int seconds=field==TimerField::Every?timer.every():field==TimerField::Shortest?timer.shortest:timer.longest;
    timerDraft={std::to_string(seconds/3600),std::to_string(seconds/60%60),std::to_string(seconds%60)};
    bucketStatus="Hours, minutes, seconds. Tab to move between fields; Enter to save.";invalidate();
  }
  std::optional<int> timerValue() const {
    long long seconds=0;
    static constexpr std::array<int,3> units{3600,60,1};
    for(int i=0;i<3;++i) {
      const auto value=wholeNumber(timerDraft[i],0,maxTimer);
      if(!value)return {};
      seconds+=static_cast<long long>(*value)*units[i];
    }
    if(seconds<1 || seconds>maxTimer)return {};
    return static_cast<int>(seconds);
  }
  void commitTimer() {
    const auto value=timerValue();
    if(!value){bucketStatus="Use whole hours, minutes and seconds, totalling 1 second to 8760 hours. Choose Off to stop a timer.";invalidate();return;}
    auto timer=bucketTimer(selectedBucket);
    if(timerField==TimerField::Every)timer.shortest=timer.longest=*value;
    else {
      // Entering one end past the other moves the other end along with it.
      if(timerField==TimerField::Shortest){timer.shortest=std::min(*value,maxTimer-1);timer.longest=std::max(timer.longest,timer.shortest+1);}
      else{timer.longest=std::max(*value,2);timer.shortest=std::min(timer.shortest,timer.longest-1);}
    }
    if(saveTimer(selectedBucket,timer.shortest,timer.longest,rotationEnabled(bucketConfig["buckets"][selectedBucket])))bucketEdit.clear();
    invalidate();
  }
  // Saves an open timer field before another control acts. False keeps the invalid value open.
  bool settleTimer() {
    if(bucketEdit=="interval")commitTimer();
    return bucketEdit!="interval";
  }
  void setTimerMode(const std::string& id,bool random) {
    if(!settleTimer())return;
    const auto timer=bucketTimer(id);
    if(timer.random==random)return;
    const int every=timer.every(),low=std::max(1,every/2);
    BucketTimer next=random?BucketTimer{low,std::min(maxTimer,std::max(low+1,every+every/2)),true}:BucketTimer{every,every,false};
    if(const auto saved=otherTimer.find(id);saved!=otherTimer.end() && saved->second.random==random)next=saved->second;
    if(saveTimer(id,next.shortest,next.longest,rotationEnabled(bucketConfig["buckets"][id])))otherTimer[id]=timer;
  }
  void startAutomation() {
    const bool linked=std::ranges::any_of(bucketConfig["buckets"],[](const auto& b){return !b.value("wallhaven",Json::array()).empty();});
    launch([this,linked]{
      std::string error;try{ensureDaemon(alive);if(!request({{"command","workspaces"}}).value("ok",false))throw std::runtime_error("Restart the older wallpaper service from Workspaces to apply assignments and timers.");
        if(linked && !request({{"command","wallhaven"}}).value("ok",false))throw std::runtime_error("Restart the older wallpaper service from Workspaces to refresh Wallhaven sources.");
      }catch(const std::exception& e){error=e.what();}
      if(!alive)return;
      DeferredCall::callLater([this,error]{if(!alive)return;
        if(!error.empty()){bucketStatus="Saved, but automation could not start: "+error;if(!automationPage.empty())status=bucketStatus;}
        invalidate();});
    });
  }
  void commitBucketEdit() {
    if(bucketEdit=="interval"){commitTimer();return;}
    try {
      Json op{{"action",bucketEdit},{"bucket",selectedBucket}};
      const auto field=bucketEdit,draft=bucketDraft;
      op["name"]=draft;
      if(field=="create" && !newBucketTarget.empty())op["reserved_for"]=newBucketTarget;
      if(bucketOperation(op)) {
        bucketEdit.clear();if(field=="create") {
          selectedBucket=bucketId(bucketConfig,draft);
          if(!whPendingSource.empty() || whPendingItem)finishWallhavenBucket(selectedBucket);
          else if(addingToBucket)addMarkedToBucket(selectedBucket);
        }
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
      DeferredCall::callLater([this,message]{if(!alive)return;bucketStatus=message;refreshAutomationStatus();invalidate();});
    });
  }
  std::vector<std::string> bucketIds() const {
    std::vector<std::string> ids;for(const auto& [id,value]:bucketConfig["buckets"].items())ids.push_back(id);
    std::sort(ids.begin(),ids.end(),[this](const auto& a,const auto& b){if(a=="all" || b=="all")return a=="all" && b!="all";return lower(bucketConfig["buckets"][a]["name"])<lower(bucketConfig["buckets"][b]["name"]);});
    return ids;
  }
  std::vector<std::string> targetBuckets(const std::string& target="desktop") const {
    auto ids=bucketIds();
    std::erase_if(ids,[&](const auto& id){return bucketConfig["buckets"][id].value("reserved_for","desktop")!=target;});
    return ids;
  }
  void renderBucketEditor(float left,float area,float h) {
    text(*root,left,132,bucketEdit=="create"?"Create a bucket":"Rename bucket",20,ink,area);
    text(*root,left,170,newBucketTarget.empty()?"Give this collection a name.":"Reserved for "+screenName(newBucketTarget)+". Give this collection a name.",13,muted,area);
    fieldButton(left,210,area,bucketDraft+"│",[this]{replaceInput=true;},true);
    iconButton(left,266,120,"check","Save",[this]{commitBucketEdit();},false,ButtonTone::Primary);
    iconButton(left+128,266,120,"x","Cancel",[this]{bucketEdit.clear();invalidate();});
    text(*root,left,h-26,bucketStatus,12,muted,area);
  }
  void renderBucketMenu(float left,float area,float h) {
    text(*root,left,130,!whPendingSource.empty()?"Link Wallhaven source to…":whPendingItem?"Add Wallhaven wallpaper to…":addingToBucket?"Add "+std::to_string(marked.size())+" selected to…":workspaceTarget.empty()?"Choose a bucket":"Assign a bucket",20,ink,area);
    auto ids=workspaceTarget.empty()?bucketIds():targetBuckets();if(addingToBucket || !whPendingSource.empty() || whPendingItem)std::erase(ids,"all");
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
      },false,ButtonTone::Normal,true);
    }
    endScroll();
    iconButton(left,h-60,130,"arrow-left","Back",[this]{goBack();},false,ButtonTone::Secondary);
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
    text(*root,left,138,connected?std::to_string(workspaceRows.size())+" workspaces · "+compositorWorkspaces.provider:workspaceRows.empty()?"Connecting to "+compositorWorkspaces.provider+"…":compositorWorkspaces.provider+" disconnected · showing last known workspaces",14,ink,area-(serviceIssue?154:312));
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
      text(*root,left+64,top+26,connected?"No workspaces in this session":compositorWorkspaces.error.empty()?"Reading your workspaces…":"Could not read "+compositorWorkspaces.provider+" workspaces",18,ink,area-80);
      const auto detail=connected?compositorWorkspaces.provider+" is connected but reported an empty workspace list.":compositorWorkspaces.error.empty()?"Named and unnamed workspaces will appear here automatically.":compositorWorkspaces.error+" The page will reconnect automatically.";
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
      const auto ids=targetBuckets();std::vector<std::string> names{"Default · active bucket"};int chosen=0;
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
  // Effect, direction and duration controls, without a card or heading.
  void renderTransitionFields(float x,float y,float width,TransitionUse use) {
    const bool library=use==TransitionUse::Library;
    const auto& settings=library?libraryTransition:savedTransition;
    std::vector<std::string> ids,names;
    for(const auto& effect:effectLibrary.effects)if(effect.supports(Wallpaper) && (library || effect.enabled || effect.id==settings.effect)) {
      ids.push_back(effect.id);names.push_back(effect.name);
    }
    const auto found=std::ranges::find(ids,settings.effect);
    dropdownButton(x,y,width-168,names,found==ids.end()?0:found-ids.begin(),[this,ids,use](int at){
      saveTransitionSettings([this,id=ids[at]](auto& c){
        if(c.effect!=id){c.duration=effectLibrary.find(id)->duration;c.direction=defaultTransitionDirection(id);}c.effect=id;
      },use);
    });
    text(*root,x,y+56,"Duration",13,muted,72);
    text(*root,x+width-92,y+56,std::to_string(settings.duration)+" ms",13,ink,92);
    slider(x+76,y+50,width-184,settings.duration,100,5000,100,[this,use](float v){saveTransitionSettings([v](auto& c){c.duration=v;},use);});
    const auto motion=transitionMotion(settings.effect);
    if(motion==TransitionMotion::Cardinal || motion==TransitionMotion::Vertical) {
      const std::vector<std::string> directions=motion==TransitionMotion::Vertical?std::vector<std::string>{"up","down"}:std::vector<std::string>{"left","right","up","down"};
      std::vector<std::string> names;for(const auto& direction:directions)names.push_back("Direction: "+direction);
      const auto at=std::ranges::find(directions,settings.direction);
      dropdownButton(x+width-160,y,160,names,at==directions.end()?0:at-directions.begin(),[this,directions,use](int at){saveTransitionSettings([direction=directions[at]](auto& c){c.direction=direction;},use);});
    } else text(*root,x+width-160,y+11,motion==TransitionMotion::Falling?"Falls down":"Fixed motion",12,muted,160);
  }
  void renderRotationStatus(float left,float area,float y,float height) {
    const float x=left+16,right=left+area-16,inner=area-32;
    auto outputs=automationOnline?automationStatus.value("outputs",Json::array_t{}):Json::array_t{};
    std::ranges::sort(outputs,{},[](const auto& row){return row.value("name","");});
    const bool paused=!outputs.empty() && std::ranges::all_of(outputs,[](const auto& row){return row.value("rotation_paused",false);});
    sectionCard(left,y,area,height,"Now");
    iconButton(right-236,y+9,114,paused?"player-play":"player-pause",paused?"Resume all":"Pause all",[this,paused]{rotationControl(paused?"resume":"pause");});
    iconButton(right-114,y+9,114,"player-skip-forward","Next now",[this]{rotationControl("next");});
    float line=y+58;
    if(outputs.empty())text(*root,x,line+7,!automationChecked?"Checking displays…":automationOnline?"No displays are connected.":"The wallpaper service is not running. It starts when you turn on a bucket timer.",13,muted,inner);
    for(const auto& row:outputs) {
      const auto name=row.value("name","");
      const auto rule=row.value("schedule_rule","");
      const auto bucket=row.value("bucket","");
      const auto& buckets=bucketConfig["buckets"];
      const auto& settings=buckets.contains(bucket)?buckets[bucket]:buckets["all"];
      const bool rotating=rotationEnabled(settings);
      const auto error=row.value("error","");
      std::string detail=error;
      if(detail.empty() && !rule.empty())detail="Following rule “"+rule+"”";
      if(detail.empty()) {
        detail=settings.value("name",bucket);
        const long long low=settings.value("interval_seconds",0),high=settings.value("interval_max_seconds",low);
        if(rotating)detail+=" · "+(high>low?"random, "+describeDuration(low)+" to "+describeDuration(high):describeInterval(low));
      }
      const auto [state,colour]=row.value("locked",false)?std::pair{"Locked",rgbHex(appColours.palette.secondary)}:
          row.value("rotation_paused",false)?std::pair{"Paused",rgbHex(appColours.palette.secondary)}:
          !rule.empty()?std::pair{"Rule active",accent}:
          rotating?std::pair{"Rotating",rgbHex(appColours.palette.tertiary)}:std::pair{"Not rotating",muted};
      icon(x,line+6,"device-desktop",19,muted);
      const float nameWidth=std::min(180.F,inner*.32F);
      text(*root,x+30,centeredBaseline(line,32,18,FontWeight::SemiBold)-18,name,18,ink,nameWidth,TextEllipsize::End,FontWeight::SemiBold);
      const float badgeWidth=badge(right,line+4,state,colour);
      text(*root,x+38+nameWidth,centeredBaseline(line,32,12,FontWeight::Normal)-12,detail,12,error.empty()?muted:rgbHex(appColours.palette.error),inner-46-nameWidth-badgeWidth);
      line+=36;
    }
    line=y+height-54;
    auto divider=rgbHex(appColours.palette.outline);divider.a=.5F;
    rect(*root,x,line,inner,1,divider);
    const bool shared=sameWallpaperOnOutputs(bucketConfig);
    text(*root,x,line+9,"Same wallpaper on all displays",14,ink,inner-124);
    text(*root,x,line+30,shared?"Active bucket: "+bucketConfig["buckets"][bucketConfig.at("active_bucket").get<std::string>()]["name"].get<std::string>():"Each display rotates independently",11,muted,inner-124);
    onOffPair(right,line+11,shared,[this](bool on){
      if(bucketOperation({{"action","same-wallpaper"},{"enabled",on}})) {
        bucketStatus=on?"Workspace assignments are suspended while sharing; saved assignments are kept.":"Each display rotates independently.";
        if(on)startAutomation();
      }
    });
  }
  static float timerCardHeight(bool wide) { return wide?176:222; }
  void renderTimerCard(const std::string& id,float left,float y,float area,bool wide) {
    static const std::array<const char*,6> orders{"shuffle","name","name-desc","newest","oldest","manual"};
    static const std::vector<std::string> styles{"Choose Randomly","Alphabetical (A-Z)","Alphabetical (Z-A)","Last Modified Order","Oldest Modified Order","Bucket Added Order"};
    const float x=left+16,right=left+area-16,inner=area-32;
    const auto& bucket=bucketConfig["buckets"][id];
    const auto timer=bucketTimer(id);
    const bool editing=bucketEdit=="interval" && selectedBucket==id;
    surface(*root,left,y,area,timerCardHeight(wide),rgbHex(appColours.palette.container),12);

    const auto sources=bucket.value("wallhaven",Json::array()).size();
    const float sourceWidth=wide?190:124;
    icon(x,y+18,"folder",20,accent);
    text(*root,x+30,y+18,bucket["name"],16,ink,inner-30-124-sourceWidth-8,TextEllipsize::End,FontWeight::SemiBold);
    button(right-120-sourceWidth,y+12,sourceWidth,sources?"Wallhaven · "+std::to_string(sources)+(!wide?"":sources==1?" source":" sources"):
        wide?"Add Wallhaven Source":"Wallhaven…",[this,id]{
      if(!settleTimer())return;
      const bool linked=!bucketConfig["buckets"][id].value("wallhaven",Json::array()).empty();
      if(!linked && !requireSource("Wallhaven"))return;
      whReplacingSource=Json::object();whCollection=Json::object();
      whReturnSchedule=true;whActivateSchedule=id=="all";whBucketTarget=id=="all"?"":id;
      if(linked) {
        selectedBucket=id;schedulePage=false;pageScroll=0;invalidate();
      } else openWallhaven("search");
    },false,34);
    onOffPair(right,y+12,rotationEnabled(bucket),[this,id](bool on){
      if(!settleTimer())return;
      const auto timer=bucketTimer(id);
      saveTimer(id,timer.shortest,timer.longest,on);
    });

    float line=y+58;
    auto duration=[&](float at,float width,TimerField which,int value) {
      const std::array<int,3> parts{value/3600,value/60%60,value%60};
      static const std::array<const char*,3> labels{" h"," m"," s"};
      for(int unit=0;unit<3;++unit) {
        const bool draft=editing && timerField==which,active=draft && timerUnit==unit;
        const float fieldWidth=(width-8)*(unit==0?.44F:.28F);
        const auto label=(draft?timerDraft[unit]:std::to_string(parts[unit]))+(active?"│":"")+labels[unit];
        fieldButton(at,line,fieldWidth,label,[this,id,which,unit]{beginTimerEdit(id,which,unit);},active);
        at+=fieldWidth+4;
      }
    };
    // The bar beside the mode, or below it in a narrow window, shows only that mode's controls.
    const float barWidth=wide?std::min(400.F,inner-292):inner;
    text(*root,x,line+10,"Shuffle Rules",14,ink,110);
    dropdownButton(wide?right-barWidth-168:right-160,line,160,{"Randomised time","Every"},timer.random?0:1,[this,id](int at){setTimerMode(id,at==0);});
    if(!wide)line+=46;
    const float bar=right-barWidth;
    if(timer.random) {
      const float width=(barWidth-28)/2;
      duration(bar,width,TimerField::Shortest,timer.shortest);
      centeredText(bar+width,line,28,38,"to",13,muted);
      duration(bar+width+28,width,TimerField::Longest,timer.longest);
    } else {
      const auto step=[this,id](int change) {
        if(!settleTimer())return;
        const int seconds=std::clamp(bucketTimer(id).every()+change,1,maxTimer);
        saveTimer(id,seconds,seconds,rotationEnabled(bucketConfig["buckets"][id]));
      };
      button(bar,line,36,"−",[step]{step(-1);});
      duration(bar+40,barWidth-80,TimerField::Every,timer.every());
      button(right-36,line,36,"+",[step]{step(1);});
    }
    line+=46;

    const auto at=std::ranges::find(orders,bucket["order"].get<std::string>())-orders.begin();
    // Added order only means something for wallpapers chosen one by one.
    const bool chosen=!bucket["members"].empty();
    text(*root,x,line+2,"Set shuffle style",12,muted,inner);
    dropdownButton(x,line+22,wide?std::min(360.F,inner):inner,styles,at,[this,id](int at){
      if(settleTimer())bucketOperation({{"action","rotation"},{"bucket",id},{"order",orders[at]}});
    },{},false,chosen?std::set<int>{}:std::set<int>{5});
  }
  void renderSchedule(float left,float area,float h) {
    const float x=left+16,right=left+area-16,inner=area-32;
    const bool wide=area>=676;
    automationTabs(left);
    const auto ids=targetBuckets();
    const auto displays=automationOnline?automationStatus.value("outputs",Json::array()).size():0;
    const bool fixed=savedTransition.selection=="fixed",custom=savedTransition.selection=="set";
    std::vector<EffectDefinition> choices;
    for(const auto& e:effectLibrary.effects)if(e.supports(Wallpaper) && e.id!="instant")choices.push_back(e);
    const int columns=std::max(2,static_cast<int>((inner+8)/188));
    const float cell=(inner-(columns-1)*8)/columns;
    const int effectRows=(choices.size()+columns-1)/columns;
    const float bucketTop=172,cardHeight=timerCardHeight(wide);
    const float statusTop=bucketTop+ids.size()*(cardHeight+12);
    const float statusHeight=58+36*std::max<std::size_t>(displays,1)+8+54;
    const float swapTop=statusTop+statusHeight+12;
    const float swapHeight=56+(fixed?88:custom?52+(scheduleEffectSetOpen?effectRows*44+4:0):30);
    beginScroll(130,h-54,swapTop+swapHeight+8);

    text(*root,left,142,"Bucket Timers",16,ink,area,TextEllipsize::End,FontWeight::SemiBold);
    float y=bucketTop;
    for(const auto& id:ids) {
      if(y+cardHeight>=scrollTop+pageScroll && y<=scrollBottom+pageScroll)renderTimerCard(id,left,y,area,wide);
      y+=cardHeight+12;
    }
    renderRotationStatus(left,area,statusTop,statusHeight);

    sectionCard(left,swapTop,area,swapHeight,"Swap transition");
    const std::array<std::pair<const char*,const char*>,3> modes{{{"fixed","Fixed"},{"random","Random"},{"set","My set"}}};
    for(int i=0;i<3;++i) {
      const bool active=savedTransition.selection==modes[i].first;
      button(right-298+i*68,swapTop+10,64,modes[i].second,[this,at=i,active]{
        if(active)return;
        saveTransitionSettings([this,at](auto& c){
          c.selection=at==0?"fixed":at==1?"random":"set";
          if(at==0 && !effectLibrary.find(c.effect)){c.effect="crossfade";c.duration=300;c.direction="left";}
          if(at==2 && c.effects.empty())c.effects={c.effect=="instant"?"crossfade":c.effect};
        });
        scheduleEffectSetOpen=at==2;
      },active,34);
    }
    secondaryButton(right-86,swapTop+10,86,"Preview…",[this]{openEffects();effectRoleFilter=Wallpaper;invalidate();},34);
    if(fixed)renderTransitionFields(x,swapTop+56,inner,TransitionUse::Schedule);
    else if(!custom)text(*root,x,swapTop+56,"A new effect each swap, from your enabled wallpaper effects. Each keeps its own timing.",12,muted,inner);
    else {
      button(x,swapTop+54,194,scheduleEffectSetOpen?"Done choosing":"Choose effects…",[this]{scheduleEffectSetOpen=!scheduleEffectSetOpen;invalidate();},false,36);
      text(*root,x+206,swapTop+64,std::to_string(savedTransition.effects.size())+" selected · a new one each swap",12,muted,inner-206);
      if(scheduleEffectSetOpen)for(std::size_t i=0;i<choices.size();++i) {
        const auto& e=choices[i];const bool selected=std::ranges::find(savedTransition.effects,e.id)!=savedTransition.effects.end();
        const float top=swapTop+102+44*(i/columns);
        if(top+38<scrollTop+pageScroll || top>scrollBottom+pageScroll)continue;
        iconButton(x+(i%columns)*(cell+8),top,cell,selected?"checkbox":"square",e.name,[this,id=e.id,selected]{
          saveTransitionSettings([id,selected](auto& c){
            if(selected) {if(c.effects.size()==1)throw std::runtime_error("Keep at least one effect in the set");std::erase(c.effects,id);}
            else c.effects.push_back(id);
          });
        },selected,ButtonTone::Normal,true);
      }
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
    beginScroll(182,h-76,selectedBucket=="all"?394:std::max(550.0,602.0+(folders.size()+members.size())*66+sources.size()*124));
    const auto reserved=b.value("reserved_for","desktop");
    const bool desktop=reserved=="desktop";
    if(selectedBucket!="all")dropdownButton(left+area-180,190,180,{"Desktop","Lock screen only","Login only"},
        desktop?0:reserved=="lockscreen"?1:2,[this](int at){
      bucketOperation({{"action","reserve"},{"bucket",selectedBucket},{"target",at==1?"lockscreen":at==2?"greeter":"desktop"}});
    });
    if(desktop)iconButton(left,190,selectedBucket=="all"?area:area-188,active?"circle-check":"circle",active?"Active in Library and layer picker":"Use in Library and layer picker",[this]{bucketOperation({{"action","activate"},{"bucket",selectedBucket}});},active);
    else button(left,190,area-188,"Manage screen rules…",[this,reserved]{
      backgroundTargetChoice=reserved=="greeter";openAutomation("screens");
    });
    if(!desktop) {
      text(*root,left,256,"Rotation order",14,ink,area-238);
      const std::vector<std::string> orders{"shuffle","name","name-desc","newest","oldest","manual"};
      dropdownButton(left+area-220,244,220,{"Shuffle","Name A–Z","Name Z–A","Newest","Oldest","Added order"},
        std::ranges::find(orders,b.value("order",""))-orders.begin(),[this,orders](int at){
          bucketOperation({{"action","rotation"},{"bucket",selectedBucket},{"order",orders[at]}});
        });
    }else {
      text(*root,left,256,"Layer picker style",14,ink,area-238);
      std::vector<std::string> styles{"Use default"};for(const auto name:galleryNames)styles.emplace_back(name);
      const auto view=b.value("picker_view",std::string("default"));
      const int chosen=view=="default"?0:1+std::distance(galleryIds.begin(),std::ranges::find(galleryIds,view));
      dropdownButton(left+area-220,244,220,styles,chosen,[this](int at){
        bucketOperation({{"action","picker"},{"bucket",selectedBucket},{"view",at?std::string(galleryIds[at-1]):"default"}});
      });
    }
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
      iconButton(left+half+8,344,half,"world","Link Wallhaven…",[this]{if(!requireSource("Wallhaven"))return;whBucketTarget=selectedBucket;whReplacingSource=Json::object();openWallhaven("search");});
      text(*root,left,414,std::to_string(members.size())+" files · "+std::to_string(folders.size())+" folders · "+std::to_string(sources.size())+" sources",14,ink,area-246);
      iconButton(w-272,402,120,"pencil","Rename",[this]{beginBucketEdit("rename");});
      iconButton(w-144,402,114,"trash","Delete",[this]{bucketOperation({{"action","delete"},{"bucket",selectedBucket}});});
      std::string destination;
      try{destination=wallhavenDownloadDirectory(bucketConfig,selectedBucket,loadWallhavenSettings(),directory).string();}
      catch(const std::exception& e){destination=e.what();}
      text(*root,left,460,"Wallhaven downloads: "+destination,11,muted,area);
      button(left,484,half,"Choose download folder…",[this]{chooseBucketDownloadFolder(selectedBucket);});
      button(left+half+8,484,half,"Use bucket folder / default",[this]{bucketOperation({{"action","download-folder"},{"bucket",selectedBucket},{"path",""}});});
      if(members.empty() && folders.empty() && sources.empty())paragraph(left,566,"This bucket is empty. Add folders or files from your computer, or select wallpapers from your Library.",area,14,3);
      for(std::size_t i=0;i<folders.size()+members.size();++i) {
        const float y=562+i*66;if(y+60<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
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
        const auto source=sources[i];const float y=562+(folders.size()+members.size())*66+i*124;
        if(y+118<scrollTop+pageScroll || y>scrollBottom+pageScroll)continue;
        surface(*root,left,y,area,116,rgbHex(appColours.palette.container),8);
        text(*root,left+12,y+10,"Wallhaven · "+source.value("label","Source"),14,ink,area-24);
        std::string message="Waiting for first sync";
        try {const auto state=wallhavenSourceStatus(source);const auto count=wallhavenSourceItems(source).size();
          message=std::to_string(count)+" cached · "+(!savedOnlineSources.wallhaven?"Not refreshing while Wallhaven is off":state.value("syncing",false)?"Syncing "+std::to_string(state.value("progress",0)):state.value("error","").empty()?"Refreshes hourly":state.value("error",""));
        }catch(const std::exception& e){message=e.what();}
        text(*root,left+12,y+36,message,11,muted,area-24);
        iconButton(left+12,y+66,(area-40)/3,"refresh","Refresh",[this,source]{if(!requireSource("Wallhaven"))return;refreshWallhavenSource(source);startAutomation();bucketStatus="Refresh requested. Cached wallpapers remain available.";invalidate();});
        button(left+20+(area-40)/3,y+66,(area-40)/3,"Edit filters…",[this,source]{
          if(!requireSource("Wallhaven"))return;
          whReplacingSource=source;whBucketTarget=selectedBucket;whLimit=source.value("limit",240);
          if(source["kind"]=="search"){whFilters=source.at("filters");query=whFilters.value("q","");whSavedName=source.value("label","");whCollection=Json::object();openWallhaven("search");}
          else {whCollection=source;openWallhaven("collections");}
        });
        iconButton(left+28+2*(area-40)/3,y+66,(area-40)/3,"minus","Unlink",[this,source]{bucketOperation({{"action","unlink-wallhaven"},{"bucket",selectedBucket},{"source",source}});});
      }
    }
    endScroll();text(*root,left,h-38,bucketStatus,12,muted,area);
  }
  void renderAppearance(float left, float area, float w, float h) {
    const float x=left+16,right=left+area-16,inner=area-32;
    const bool noctalia=appearance.colourSource=="noctalia";
    constexpr int logoChoices=Appearance::logoCount+1;
    constexpr int logoPreview=48;
    constexpr float tileHeight=64;
    const float windowTop=92,windowHeight=184,coloursTop=windowTop+windowHeight+10,coloursHeight=noctalia?200:122;
    const float sourcesTop=coloursTop+coloursHeight+10,sourcesHeight=202;
    const float logoTop=sourcesTop+sourcesHeight+10,logoHeight=46+tileHeight+14,packsTop=logoTop+logoHeight+10,packsHeight=116;
    const float cacheTop=packsTop+packsHeight+10,cacheHeight=146;
    text(*root,left,59,tintGlassFallback?"Desktop blur unavailable · tinted glass keeps controls readable":"Background blur available · strength follows compositor settings",12,muted,area);
    beginScroll(84,h-104,cacheTop+cacheHeight);

    sectionCard(left,windowTop,area,windowHeight,"Window & Buttons");
    auto percent=[&](float y,const std::string& label,const std::string& id,float value,float Appearance::* member) {
      const bool editing=automationEdit==id;
      text(*root,x,y+10,label,14,ink,150);
      slider(x+158,y+4,inner-158-84,value,0,100,1,[this,member,id](float v){
        if(automationEdit==id)automationEdit.clear();
        else {
          commitAutomationField();
          if(!automationEdit.empty())return;
        }
        appearance.*member=v;previewAppearance();
      });
      const auto shown=std::to_string(static_cast<int>(std::round(value)));
      fieldButton(right-68,y+3,68,editing?automationDraft+"│":shown+"%",[this,id,shown,editing]{
        if(editing)return;
        commitAutomationField();
        if(automationEdit.empty()){automationEdit=id;automationDraft=shown;replaceInput=true;}
        invalidate();
      },editing,32);
    };
    percent(windowTop+46,"Background opacity","@opacity",appearance.opacity,&Appearance::opacity);
    percent(windowTop+90,"Frosting","@frosting",appearance.frosting,&Appearance::frosting);
    text(*root,x,windowTop+146,"Button finish",14,ink,inner-168);
    const auto finish=[this](bool glass){if(appearance.glassButtons!=glass){appearance.glassButtons=glass;previewAppearance();}};
    button(right-156,windowTop+138,74,"Glass",[finish]{finish(true);},appearance.glassButtons,34);
    button(right-74,windowTop+138,74,"Flat",[finish]{finish(false);},!appearance.glassButtons,34);

    sectionCard(left,coloursTop,area,coloursHeight,"Colour source");
    const std::array<std::pair<const char*,const char*>,3> sources{{{"builtin","Built-in"},{"ballpaper","Ballpaper"},{"noctalia","Noctalia"}}};
    const float sourceWidth=(inner-16)/3;
    for(int i=0;i<3;++i)
      button(x+i*(sourceWidth+8),coloursTop+46,sourceWidth,sources[i].second,[this,source=std::string(sources[i].first)]{chooseColourSource(source);},appearance.colourSource==sources[i].first);
    paragraph(x,coloursTop+93,appColours.status,inner,12,2);
    if(noctalia) {
      button(right-190,coloursTop+146,190,connectingNoctalia?"Connecting…":"Connect / refresh",[this]{connectNoctalia();});
      paragraph(x,coloursTop+146,noctaliaConnectionStatus.empty()?"Uses Noctalia's application colours and light/dark mode. Your wallpaper stays independent.":noctaliaConnectionStatus,inner-206,12,2);
    }

    sectionCard(left,sourcesTop,area,sourcesHeight,"Online sources");
    text(*root,x,sourcesTop+40,"Off until you turn them on. Local wallpapers are always available.",12,muted,inner);
    const std::array<std::pair<const char*,bool OnlineSources::*>,3> online{{
      {"Wallhaven",&OnlineSources::wallhaven},{"Bing Daily",&OnlineSources::bing},{"YouTube",&OnlineSources::youtube}}};
    for(int i=0;i<3;++i) {
      const float y=sourcesTop+68+i*42;
      const auto member=online[i].second;
      text(*root,x,y+8,online[i].first,14,ink,inner-128);
      onOffPair(right,y,onlineSources.*member,[this,member](bool on){
        onlineSources.*member=on;
        appearanceStatus=onlineSources==savedOnlineSources?"Online sources are already applied.":"Save to apply the online sources.";
        invalidate();
      });
    }

    sectionCard(left,logoTop,area,logoHeight,"Sidebar logo");
    const float tileWidth=std::min(112.F,(inner-(logoChoices-1)*8)/logoChoices);
    for(int index=0;index<logoChoices;++index) {
      const int choice=index==Appearance::logoCount?0:index+1;
      const float tileX=x+index*(tileWidth+8),y=logoTop+46;
      const bool selected=appearance.sidebarLogo==choice;
      button(tileX,y,tileWidth,"",[this,choice]{
        appearance.sidebarLogo=choice;
        appearanceStatus=choice==savedAppearance.sidebarLogo?"Sidebar logo is already applied.":"Save to apply the sidebar logo.";
        invalidate();
      },selected,tileHeight);
      sidebarLogo(choice,tileX+(tileWidth-logoPreview)/2,y+(tileHeight-logoPreview)/2,logoPreview);
      if(selected)icon(tileX+tileWidth-21,y+6,"check",14,selectedInk());
    }

    sectionCard(left,packsTop,area,packsHeight,"Look packs");
    text(*root,x,packsTop+40,"Appearance, layouts, transitions and palette. Import keeps a settings backup.",12,muted,inner);
    button(x,packsTop+66,(inner-8)/2,"Export saved look",[this]{
      choose("Export look pack to folder",true,false,[this](const auto& paths){try{
        auto path=paths.front()/"ballpaper-look.toml";for(int n=1;fs::exists(path);++n)path=paths.front()/("ballpaper-look-"+std::to_string(n)+".toml");
        writeSettings(path,makeLookPack());appearanceStatus="Saved look exported to "+path.string();
      }catch(const std::exception& e){appearanceStatus=e.what();}invalidate();});
    });
    button(x+(inner+8)/2,packsTop+66,(inner-8)/2,"Import look pack",[this]{
      choose("Import Ballpaper look pack",false,false,[this](const auto& paths){try{
        const auto backup=importLookPack(readSettings(paths.front()));
        appearance=savedAppearance=loadAppearance();readLayerSettings();
        transition=savedTransition=loadTransitionConfig();libraryTransition=loadTransitionConfig(TransitionUse::Library);
        refreshAppColours();appearanceStatus="Look imported. Previous settings: "+backup.string();
      }catch(const std::exception& e){appearanceStatus=e.what();}invalidate();},FileKind::LookPack);
    });

    sectionCard(left,cacheTop,area,cacheHeight,"Thumbnail cache");
    text(*root,x,cacheTop+40,"Prepares small previews for your wallpapers. Larger previews load as needed.",12,muted,inner);
    const unsigned cores=std::max(1U,std::thread::hardware_concurrency());
    const bool building=thumbnailBuild!=nullptr;
    const auto& p=thumbnailProgress;
    const float barWidth=inner-196;
    rect(*root,x,cacheTop+78,barWidth,8,rgbHex(appColours.palette.outline),4);
    if(p.total && p.done)rect(*root,x,cacheTop+78,std::max(8.F,barWidth*p.done/p.total),8,accent,4);
    const auto line=building?(p.total?"Building "+std::to_string(p.done)+" of "+std::to_string(p.total)+" · "+std::to_string(p.created)+" new":thumbnailStatus)
        :!thumbnailStatus.empty()?thumbnailStatus:"Uses up to "+std::to_string(std::max(1U,cores-1))+" CPU cores at low priority. Also fills in slowly on its own while sorting is Random.";
    paragraph(x,cacheTop+96,line,barWidth,12,2);
    if(building)button(right-180,cacheTop+68,180,"Cancel",[this]{toggleThumbnailBuild();});
    else primaryButton(right-180,cacheTop+68,180,"Build now",[this]{toggleThumbnailBuild();});
    endScroll();
    text(*root, left, h - 96, appearanceStatus, 12, muted, area);
    button(left, h - 60, 100, "Defaults", [this] { automationEdit.clear(); appearance = {}; onlineSources = {}; previewAppearance(); });
    button(w - 284, h - 60, 106, "Revert edits", [this] { automationEdit.clear(); appearance = savedAppearance; onlineSources = savedOnlineSources; refreshAppColours();appearanceStatus = "Saved settings restored."; invalidate(); });
    primaryButton(w-168,h-60,138,"Save",[this]{saveAppAppearance();});
  }
  void toggleThumbnailBuild() {
    if(thumbnailBuild){*thumbnailBuild=false;thumbnailStatus="Cancelling…";invalidate();return;}
    auto running=std::make_shared<std::atomic_bool>(true);
    thumbnailBuild=running;thumbnailProgress={};thumbnailStatus="Finding wallpapers…";invalidate();
    launch([this,running,directory=directory]{
      const auto started=std::chrono::steady_clock::now();
      ThumbnailProgress result;std::string error;
      try {
        result=buildLayerThumbnails(0,ThumbnailPriority::Foreground,[this,running](const ThumbnailProgress& p){
          DeferredCall::callLater([this,running,p]{if(!alive || thumbnailBuild!=running)return;thumbnailProgress=p;invalidate();});
        },*running,0,directory);
      }catch(const std::exception& e){error=e.what();}
      const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
      if(!alive)return;
      DeferredCall::callLater([this,running,result,error,seconds]{
        if(!alive || thumbnailBuild!=running)return;
        const bool cancelled=!*running;thumbnailBuild.reset();thumbnailProgress=result;
        char time[32];std::snprintf(time,sizeof(time),"%.1f s",seconds);
        const auto cached=std::to_string(result.done-result.created-result.failed);
        const auto unreadable=result.failed?" · "+std::to_string(result.failed)+" couldn’t be read":std::string{};
        thumbnailStatus=!error.empty()?error:cancelled?"Cancelled after "+std::to_string(result.done)+" of "+std::to_string(result.total)+".":
          result.created?"Built "+std::to_string(result.created)+" thumbnails in "+time+" · "+cached+" were already cached"+unreadable+".":
          "All "+std::to_string(result.done-result.failed)+" thumbnails were already cached"+unreadable+".";
        invalidate();
      });
    });
  }
  void readLayerSettings() {
    try { layerConfig=savedLayerConfig=loadLayerConfig();layerConfigError.clear(); }
    catch(const std::exception& e) { layerConfigError="Picker styles can't be saved until layer.toml is fixed: "+std::string(e.what()); }
  }
  void openLayerSettings() {
    if(!layerConfigError.empty())readLayerSettings();
    closeDropdown();selectionPreview.cancelDeparture();effectAssignment.reset();effectRoleFilter=0;
    bucketsPage=false;
    libraryReveal = false;
    appearanceTab = effectsTab = effectMenu = importingEffect = editingEffectSearch = false; selectorLibrary=true; settingsStatus.clear(); refreshPickerBucket();
    layerSettings = true; colors = about = editingPath = editingSearch = editingBorder = false;
    editingRole.clear(); invalidate();
  }
  int selectorIndex() const {return std::ranges::find(galleryIds,layerConfig.view)-galleryIds.begin();}
  std::string& selectorBorderColor() {return selectorIndex()==0?layerConfig.borderColor:layerConfig.layouts[selectorIndex()].borderColor;}
  std::string& selectorBorderRole() {return selectorIndex()==0?layerConfig.borderThemeRole:layerConfig.layouts[selectorIndex()].borderThemeRole;}
  void openBorderPicker(){
    refreshBorderTheme();borderReturnScroll=pageScroll;editingBorder=true;
    hexDraft=selectorBorderColor();borderRoleDraft=selectorBorderRole();borderHsv=hsvFromHex(hexDraft);replaceHex=true;settingsStatus.clear();invalidate();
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
    secondaryButton(left,126,area,"← Back to "+std::string(galleryNames[selectorIndex()])+" settings",[this]{closeBorderPicker();});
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
      fieldButton(left,462,area,"Hex (optional): "+hexDraft,[this]{replaceHex=true;invalidate();},true);
    }
    const auto sample=resolvedBorderColour(validHex(hexDraft)?hexDraft:selectorBorderColor(),borderRoleDraft);
    rect(*root,left,514,area,44,rgbHex(std::stoul(sample.substr(1),nullptr,16)),8);
    surface(*root,left+3,517,area-6,38,rgbHex(appColours.palette.container),6);text(*root,left+14,527,"Border preview",13,ink,area-28);
    endScroll();
    text(*root,left,h-96,!settingsStatus.empty()?settingsStatus:validHex(hexDraft)?"Preview only · Use colour, then save the style":"Choose a colour or enter a complete #RRGGBB value.",11,muted,area);
    button(left,h-60,110,"Cancel",[this]{closeBorderPicker();});
    primaryButton(w-192,h-60,162,"Use colour",[this]{commitBorderColour();});
  }
  void chooseSelectorLayout(int index) {
    auto open=[this,index] {
      layerConfig.view=galleryIds[index];settingsRow=styleTab=0;pageScroll=0;editingBorder=selectorLibrary=animationPreviewReady=false;
      placementTool=startingTool();
      settingsStatus.clear();invalidate();
    };
    if(selectorLibrary || index==selectorIndex())open();else leavePage(std::move(open));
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
  struct SelectorRow {std::string label,value;bool color=false;std::function<void(int)> adjust;float number=0,low=0,high=0,step=1;std::function<void(float)> set;std::vector<std::string> options;int choice=0;std::function<void(int)> choose;std::optional<EffectRole> role;int tab=0;std::string section;};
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
    // Each section is a card on its tab, and starts at the next row added.
    struct Section {std::size_t first;int tab;std::string title;};
    std::vector<Section> sections;
    auto section=[&](int tab,std::string title){sections.push_back({rows.size(),tab,std::move(title)});};
    section(StyleLayout,"Placement on screen");
    if(index==0) {
      add("Picker height",layerConfig.height,10,100,5,"%");add("Picker position",layerConfig.position,0,100,5,"%");
      section(StyleLayout,"Slices");
      add("Gap between slices",layerConfig.gap,0,80,2," px");add("Slice angle",layerConfig.angle,-35,35,2,"°");
      section(StyleAppearance,"Corners & borders");
      add("Corner radius",layerConfig.radius,0,80,4," px");add("Border width",layerConfig.borderWidth,0,12,1," px");
    } else {
      add("Picker height",s.height,10,100,5,"%");add("Picker position",s.position,0,100,5,"%");
      section(StyleLayout,index==7?"Fan":index==8?"Globe":index==2 || index==3?"Grid":"Cards");
      if(index==7) {
        add("Spread",s.fanSpread,30,360,15,"°");
        const float base=fanBaseDegrees(s);
        SelectorRow aim{"Aim angle",std::to_string(static_cast<int>(fanDirectionDegrees(s)))+"°",false,[p=&s](int d){p->fanRotation=std::fmod(p->fanRotation+d*5+360.F,360.F);}};
        aim.number=fanDirectionDegrees(s);aim.low=0;aim.high=360;aim.step=1;aim.set=[p=&s,base](float v){p->fanRotation=std::fmod(v-base+360.F,360.F);};rows.push_back(aim);
        add("Wallpaper count",s.fanCount,3,24,1,"");add("Gap",s.fanGap,0,80,1," px");
        section(StyleLayout,"Fan centre");
        const std::vector<std::string> edges{"bottom","left","top","right"};
        choice("Screen edge",{"Bottom","Left","Top","Right"},std::ranges::find(edges,s.edge)-edges.begin(),[p=&s,edges](int at){
          int turns=(at-(std::ranges::find(edges,p->edge)-edges.begin())+4)%4;
          while(turns--){const auto x=p->fanX;p->fanX=100-p->fanY;p->fanY=x;}p->edge=edges[at];
        });
        add("Horizontal position",s.fanX,-100,200,1,"%");add("Vertical position",s.fanY,-100,200,1,"%");
        add("Centre opening",s.fanOpening,0,50,2,"%");
      } else if(index==8) {
        add("Tile seams",s.gap,0,12,1," px");
      } else if(index==2 || index==3) {
        add("Columns",s.columns,2,10,1,"");
        add("Rows",s.rows,2,8,1,"");
        add("Cell gap",s.gap,0,160,2," px");
      } else {
        choice("Card sizing",{"Keep proportions","Separate width & height"},s.independentCardSize?1:0,[p=&s](int at){p->independentCardSize=at==1;});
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
          add("Perspective angle",s.angle,0,75,2,"°");add("Depth falloff",s.falloff,0,800,20," px");
        } else if(index==4) {
          add("Ring width",s.ringWidth,10,90,2,"%");add("Ring height",s.ringHeight,10,90,2,"%");
          add("Card tilt",s.angle,0,45,2,"°");
        } else if(index==5) {
          add("Curve angle",s.angle,0,160,5,"°");
          const std::vector<std::string> edges{"bottom","left","top","right"};
          choice("Screen edge",{"Bottom","Left","Top","Right"},std::ranges::find(edges,s.edge)-edges.begin(),[p=&s,edges](int at){p->edge=edges[at];});
        } else add("Card tilt",s.angle,0,45,2,"°");
      }
      if(hasPreviewCard(static_cast<GalleryView>(index))) {
        section(StyleLayout,"Selected wallpaper");
        choice("Selected size",{"Same as other cards","Custom size","Fixed shape"},!s.separatePreview?0:s.previewAspect=="free"?1:2,[p=&s](int at){
          p->separatePreview=at!=0;if(at==1)p->previewAspect="free";else if(at==2 && p->previewAspect=="free")p->previewAspect="display";
        });
        if(s.separatePreview) {
          if(s.previewAspect=="free") {
            add("Selected width",s.previewWidth,10,90,1,"%");add("Selected height",s.previewHeight,10,100,1,"%");
          } else {
            const std::vector<std::string> aspects{"display","16:9","16:10","21:9","4:3","3:2","1:1","9:16"};
            choice("Selected shape",{"Match display","16:9","16:10","21:9","4:3","3:2","1:1","9:16"},std::ranges::find(aspects,s.previewAspect)-aspects.begin(),[p=&s,aspects](int at){p->previewAspect=aspects[at];});
            // Both limits scale together; the chosen aspect stays locked inside them.
            const float ratio=s.previewHeight/s.previewWidth;
            const float maxWidth=std::min(90.F,100.F/ratio),minSize=std::max(10.F,10.F/ratio)/maxWidth*100;
            add("Selected scale",s.previewWidth,minSize,100,1,"%");
            auto& size=rows.back();size.number=s.previewWidth/maxWidth*100;size.value=std::to_string(static_cast<int>(std::round(size.number)))+"%";
            size.set=[p=&s,ratio,maxWidth](float size){p->previewWidth=std::clamp(maxWidth*size/100,10.F,90.F);p->previewHeight=std::clamp(p->previewWidth*ratio,10.F,100.F);};
            size.adjust=[set=size.set,value=size.number,minSize](int d){set(std::clamp(value+d,minSize,100.F));};
          }
        }
      }
      section(StyleAppearance,index==3 || index==7 || index==8?"Borders":"Corners & borders");
      if(index!=3 && index!=7 && index!=8)add("Corner radius",s.radius,0,80,4," px");
      add("Border width",s.borderWidth,0,12,1," px");
    }
    rows.push_back({"Border colour",selectorBorderRole().empty()?selectorBorderColor():"Theme · "+selectorBorderRole(),true,[this](int){openBorderPicker();}});
    section(StyleAppearance,"Desktop backdrop · all pickers");
    choice("Frozen desktop frost",{"Off","On"},layerConfig.desktopFrost?1:0,
      [this](int at){layerConfig.desktopFrost=at==1;});
    auto effectChoice=[&](const std::string& label,std::string& value,EffectRole role,const std::string& fallback,const std::string& fallbackLabel) {
      std::vector<std::string> ids{fallback},names{fallbackLabel};
      for(const auto& e:effectLibrary.effects)if(e.supports(role) && (e.enabled || e.id==value)){ids.push_back(e.id);names.push_back(e.name);}
      // The legacy Slide departure is now unambiguously named Slide apart.
      const auto found=std::ranges::find(ids,role==Departure && value=="slide"?std::string("slide-apart"):value);
      choice(label,names,found==ids.end()?0:found-ids.begin(),[p=&value,ids](int at){*p=ids[at];});rows.back().role=role;
    };
    auto duration=[&](const std::string& label,int& value,float low,float high) {
      add(label,value,low,high,100,"");rows.back().value=secondsLabel(value);
    };
    section(StyleAnimation,"Other wallpapers leave");
    effectChoice("Departure effect",s.departureEffect,Departure,"default","Picker default");
    duration("Departure duration",s.departureDuration,500,10000);
    section(StyleAnimation,"Chosen wallpaper opens");
    effectChoice("Expansion effect",s.expansionEffect,Expansion,"default","Picker default");
    duration("Expansion duration",s.expansionDuration,500,10000);
    if(s.expansionEffect=="slat-turn")add("Page turns (180°)",s.slatPageTurns,0,maxSlatPageTurns,1,"");
    section(StyleAnimation,"Before your windows return");
    duration("Fullscreen hold",s.fullscreenHold,0,3000);
    for(std::size_t i=0;i<sections.size();++i) {
      rows[sections[i].first].section=sections[i].title;
      const auto end=i+1<sections.size()?sections[i+1].first:rows.size();
      for(auto row=sections[i].first;row<end;++row)rows[row].tab=sections[i].tab;
    }
    return rows;
  }
  void adjustLayerSetting(int row,int direction) {
    auto rows=selectorRows();if(row<0 || row>=static_cast<int>(rows.size()) || rows[row].tab!=styleTab)return;
    rows[row].adjust(direction);replayStyleAnimation(row);styleEdited(row);
  }
  void resetSelector() {
    if(selectorIndex()==0) {
      LayerConfig defaults;layerConfig.layouts[0]=defaults.layouts[0];
      layerConfig.height=defaults.height;layerConfig.position=defaults.position;layerConfig.gap=defaults.gap;
      layerConfig.angle=defaults.angle;layerConfig.radius=defaults.radius;layerConfig.borderWidth=defaults.borderWidth;layerConfig.borderColor=defaults.borderColor;
      layerConfig.borderThemeRole=defaults.borderThemeRole;
    } else layerConfig.layouts[selectorIndex()]=defaultLayoutStyle(static_cast<GalleryView>(selectorIndex()));
    editingBorder=animationPreviewReady=false;settingsStatus="Defaults restored. Save to keep them.";invalidate();
  }
  // With use, a style that isn't in use yet replaces the one that is. Returns whether it was saved.
  bool saveLayerSettings(bool preview,bool use) {
    if (busy) {settingsStatus="Still working. Try saving again in a moment.";invalidate();return false;}
    bool saved=false;
    try {
      if (editingBorder && !commitBorderColour())return false;
      refreshPickerBucket();
      const auto view=layerConfig.view;const std::string name(galleryNames[selectorIndex()]);
      const bool switching=use && currentPickerStyle()!=view;
      applyPickerStyle(layerConfig,switching);layerConfig=savedLayerConfig;layerConfig.view=view;saved=true;
      settingsStatus=name+(switching?" is now used in the fullscreen picker and Library.":" saved.");
      if (preview) {
        const auto executable = fs::read_symlink("/proc/self/exe").string();
        work([this, executable, view=layerConfig.view] {
          const auto result = runTool({executable, "--layer", "--view", view}, std::chrono::hours(24), &alive);
          const auto message = result.code ? "The picker failed: " + result.error.substr(0, 180) : "Picker closed. Your settings are saved.";
          DeferredCall::callLater([this, message] { if (alive) { settingsStatus = message; refreshPickerBucket(); invalidate(); } });
          return message;
        });
      }
    } catch (const std::exception& e) { settingsStatus = e.what(); }
    invalidate();return saved;
  }
  float selectionPreviewHeight=300,selectionPreviewScale=1;
  #include "picker_styles.inc"
  std::vector<std::string> colorRoles() const {
    std::vector<std::string> roles;
    for (const auto& item : palette["colors"].items()) roles.push_back(item.key());
    if (palette.value("generator", "") == "hellwal")
      std::sort(roles.begin(), roles.end(), [](const auto& a, const auto& b) { return a.size() == b.size() ? a < b : a.size() < b.size(); });
    return roles;
  }
  void renderImageAdjustments(float left, float area, float w, float h) {
    if (adjustmentSource.empty()) {
      text(*root,left,148,busy ? "Working…" : "Choose a still image",18,ink,area);
      if (busy) return;
      paragraph(left,184,"Open a file or select a wallpaper in the Library. Adjustments are saved separately for each image.",area,13,3);
      primaryButton(left,256,156,"Choose image…",[this] {
        choose("Choose a still image",false,false,[this,page=pageId()](const auto& paths) {
          if (pageId()!=page || !adjustmentSource.empty()) return;
          Item item;
          item.path=paths.front().string();
          loadAdjustmentImage(item);
        });
      });
      secondaryButton(left+166,256,130,"Open Library",[this]{showLibrary();});
      if (!filtered.empty() && !isVideo(items[filtered[selected]].path))
        button(left,306,296,"Load selected wallpaper",[this]{openImageAdjustments();});
      text(*root,left,h-96,status,12,muted,area);
      return;
    }
    const float previewHeight=std::clamp(area*.5F,190.F,400.F), controlsY=200+previewHeight;
    beginScroll(126,h-112,imageDraft.enabled ? controlsY+440+imageDraft.effects.size()*94 : controlsY+48);
    text(*root,left+area-258,136,"Enable Adjustment?",13,ink,142);
    onOffPair(left+area,126,imageDraft.enabled,[this](bool on) {
      if (busy) return;
      imageDraft.enabled = on;
      imageOriginal = false;
      status = "Save to keep this setting for this image. Previous edits are preserved.";
      invalidate();
    });
    text(*root,left,134,adjustmentSource.filename().string()+(imageDraft==imageSaved?"":" · Unsaved"),14,ink,area-270);
    rect(*root,left,162,area,previewHeight,rgbHex(appColours.palette.container),8);
    thumbnail(imageAdjustmentPreview(adjustmentSource,imageOriginal?ImageAdjustments{}:imageDraft),
              left,162,area,previewHeight,8,1024,true);
    if (!imageDraft.enabled) {
      text(*root,left,controlsY,"Adjustments are off. This image uses its original colours.",14,muted,area);
    } else {
      button(left,controlsY,area/2-4,imageOriginal?"Showing original":"Show original",[this]{imageOriginal=!imageOriginal;invalidate();},imageOriginal);
      button(left+area/2+4,controlsY,area/2-4,"Reset adjustments",[this]{if(!busy){imageDraft={};imageOriginal=false;invalidate();}});
      const std::array<std::string,4> labels{"Hue","Saturation","Brightness","Contrast"};
      const std::array<int ImageAdjustments::*,4> fields{&ImageAdjustments::hue,&ImageAdjustments::saturation,&ImageAdjustments::brightness,&ImageAdjustments::contrast};
      for(std::size_t i=0;i<fields.size();++i) {
        const auto field=fields[i];const float y=controlsY+56+(i/2)*60,cell=(area-24)/2,x=left+(i%2)*(cell+24);
        text(*root,x,y,labels[i]+" · "+std::to_string(imageDraft.*field)+(i==0?"°":"%"),13,ink,cell);
        slider(x,y+22,cell,imageDraft.*field,i==0?-180:0,i==0?180:200,1,[this,field](float value){if(!busy){imageDraft.*field=static_cast<int>(value);imageOriginal=false;}});
      }
      text(*root,left,controlsY+182,"Match a theme accent",14,ink,area);
      const auto& theme=borderTheme();
      for(int i=0;i<3;++i) {
        const auto swatch=theme.colours[i];const float width=(area-16)/3;
        button(left+i*(width+8),controlsY+210,width,swatch.label,[this,swatch]{matchImage(swatch.hex);});
        rect(*root,left+i*(width+8)+8,controlsY+243,width-16,3,rgbHex(std::stoul(swatch.hex.substr(1),nullptr,16)),1);
      }
      paragraph(left,controlsY+262,theme.source,area,11,2);
      const std::vector<std::string> effectIds{"grayscale","sepia","invert","warm","cool","posterize","vignette","blur"};
      const std::vector<std::string> effectNames{"Grayscale","Sepia","Invert","Warm","Cool","Posterize","Vignette","Blur"};
      text(*root,left,controlsY+312,"Stacked effects · applied in order",14,ink,area);
      menuButton(left,controlsY+340,area-130,"Add effect",effectNames,[this,effectIds](int i){if(imageDraft.effects.size()<16)imageDraft.effects.push_back({effectIds[i],100});imageOriginal=false;invalidate();});
      button(left+area-120,controlsY+340,120,"Export PNG",[this]{const auto source=adjustmentSource;const auto draft=imageDraft;work([source,draft]{auto path=source.parent_path()/(source.stem().string()+"-edited.png");for(int i=2;fs::exists(path);++i)path=source.parent_path()/(source.stem().string()+"-edited-"+std::to_string(i)+".png");exportAdjustedImage(source,path,draft);return "Exported "+path.string();});});
      for(std::size_t i=0;i<imageDraft.effects.size();++i) {
        const float y=controlsY+394+i*94;const auto effect=imageDraft.effects[i];
        text(*root,left,y,effect.kind+" · "+std::to_string(effect.amount)+"%",13,ink,area-190);
        button(left+area-180,y-6,80,"Up",[this,i]{if(i)std::swap(imageDraft.effects[i],imageDraft.effects[i-1]);invalidate();});
        button(left+area-92,y-6,92,"Remove",[this,i]{imageDraft.effects.erase(imageDraft.effects.begin()+i);invalidate();});
        slider(left,y+44,area,effect.amount,0,100,1,[this,i](float value){imageDraft.effects[i].amount=static_cast<int>(value);imageOriginal=false;});
      }
    }
    endScroll();
    text(*root,left,h-96,status,12,muted,area);
    button(left,h-60,92,"Revert",[this]{if(!busy){imageDraft=imageSaved;imageOriginal=false;invalidate();}});
    button(w-346,h-60,160,"Save",[this]{saveImage(false);});
    primaryButton(w-174,h-60,144,busy?"Working…":"Save & apply",[this]{saveImage(true);});
  }
  void renderColors(float left, float area, float w, float h) {
    if (themeTargetsPage) {
      beginScroll(126, h - 112, themeOptionsOpen ? 1050 : 574);
      text(*root,left,136,"Theme updates",20,ink,area);
      std::string destinations;
      const std::vector<std::pair<std::string,std::string>> apps{{"ballpaper","Ballpaper"},{"noctalia","Noctalia"},{"hellwal","template apps"}};
      for (const auto& [id,label] : apps) if (std::ranges::find(themeSettings.targets,id)!=themeSettings.targets.end()) {
        if (!destinations.empty()) destinations += ", ";
        destinations += label;
      }
      std::string summary = themeSettings.followWallpaper
        ? "Each wallpaper uses its saved theme, or gets colours sampled from the image."
        : "Wallpapers with a saved theme restore it. Other wallpapers keep the current colours.";
      summary += destinations.empty() ? " No apps are selected to receive colours." : " Updates go to "+destinations+".";
      if (themeSettings.noctaliaSavedPalettes) summary += " Noctalia uses its own live favourites instead.";
      paragraph(left,174,summary,area,13,4);
      text(*root,left,258,"When the wallpaper changes",15,ink,area);
      const float half=(area-8)/2;
      for (int i=0;i<2;++i) button(left+i*(half+8),290,half,i?"Match every wallpaper":"Saved themes only",[this,i]{
        if(busy)return;
        themeSettings.followWallpaper=i==1;persistThemeSettings();
      },themeSettings.followWallpaper==(i==1));
      paragraph(left,340,themeSettings.followWallpaper
        ? "Saved and imported themes take priority. For other images, Ballpaper creates matching colours."
        : "Use this to keep your chosen colours until a wallpaper has a saved or imported theme.",area,12,2);
      text(*root,left,398,"Use these colours in",15,ink,area);
      auto targetButton = [&](float x,float y,float width,const std::string& id,const std::string& label) {
        const bool enabled=std::ranges::find(themeSettings.targets,id)!=themeSettings.targets.end();
        iconButton(x,y,width,enabled?"square-check":"square",label,[this,id]{
          if(busy)return;
          auto& targets=themeSettings.targets;
          if(std::ranges::find(targets,id)==targets.end())targets.push_back(id);else std::erase(targets,id);
          persistThemeSettings();
        },enabled,ButtonTone::Normal,true);
      };
      targetButton(left,430,half,"ballpaper","Ballpaper app");
      targetButton(left+half+8,430,half,"noctalia","Noctalia shell");
      paragraph(left,480,"Select the apps you want to recolour. This does not change the wallpaper.",area,12,2);
      button(left,528,half,themeOptionsOpen?"Fewer options":"More options…",[this]{themeOptionsOpen=!themeOptionsOpen;invalidate();});
      button(left+half+8,528,half,"Import Noctalia themes…",[this]{
        themeTargetsPage=false;
        themeView="Library";
        scrollPage=pageId();
        pageScroll=themeImportTop-176;
        invalidate();
      });
      if(themeOptionsOpen) {
        float y=592;
        if(themeSettings.followWallpaper) {
          text(*root,left,y,"Style for wallpapers without a saved theme",13,ink,area);
          auto styles=generationSchemes();styles.insert(styles.end(),{"comfort","classic","neon","monochrome"});
          std::vector<std::string> labels;for(const auto& id:styles)labels.push_back(schemeLabel(id));
          auto at=std::ranges::find(styles,themeSettings.style);
          dropdownButton(left,y+28,area,labels,at==styles.end()?0:int(at-styles.begin()),[this,styles](int i){
            if(!busy){themeSettings.style=styles[i];persistThemeSettings();}
          });
          y+=94;
        }
        if(!palette.empty()) {
          text(*root,left,y,"Light or dark when applying the current theme",13,ink,area);
          const std::vector<std::string> modes{"dark","light","auto"},labels{"Dark","Light","Automatic"};
          const auto policy=palette["theme"].value("mode_policy","dark");
          for(int i=0;i<3;++i)button(left+i*(area+8)/3,y+28,(area-16)/3,labels[i],[this,mode=modes[i]]{
            rememberTheme();setThemePolicy(palette,mode);invalidate();
          },policy==modes[i]);
          y+=94;
        }
        targetButton(left,y,area,"hellwal","Apps configured with Hellwal templates");
        paragraph(left,y+48,"Requires your own Hellwal templates. Leave this off if you have not configured them.",area,12,2);
        y+=112;
        button(left,y,area,std::string("Live Noctalia favourites: ")+(themeSettings.noctaliaSavedPalettes?"On":"Off"),[this]{
          if(busy)return;
          themeSettings.noctaliaSavedPalettes=!themeSettings.noctaliaSavedPalettes;persistThemeSettings();
        },themeSettings.noctaliaSavedPalettes);
        paragraph(left,y+48,"Legacy integration: running Noctalia owns its colours through its favourites. Import themes above to manage them here instead.",area,12,3);
      }
      endScroll();
      text(*root,left,h-96,status,12,muted,area);
      text(*root,left,h-57,"Wallpaper rules save automatically.",11,muted,area-170);
      primaryButton(w-190,h-60,160,busy?"Working…":"Apply colours",[this]{saveColors(true);});
      return;
    }
    renderThemeEditor(left,area,w,h);
  }
#include "theme_editor.inc"

  bool galleryActive() const { return automationPage.empty() && !currentWallpapersPage && !libraryTools && !bucketsPage && !layerSettings && !colors && !about && (!remote || whPage=="results"); }
  LayoutStyle galleryStyle(GalleryView view) const {
    auto style=layerConfig.layouts[static_cast<int>(view)];
    if(view==GalleryView::Slices){style.borderColor=layerConfig.borderColor;style.borderThemeRole=layerConfig.borderThemeRole;style.borderWidth=layerConfig.borderWidth;}
    return style;
  }
  void setGalleryView(GalleryView view) {
    layerSettings = colors = about = editingBorder = libraryReveal = false;
    gallery.preview = false; gallery.style=galleryStyle(view);gallery.setView(view); gallery.select(selected,false);
    try { if(!screenLibrary)saveLibraryView(view); }
    catch(const std::exception& e) { status=e.what(); }
    invalidate();
  }
  static void saveLibraryView(GalleryView view) {
    writeSettings(settingsPath("picker.toml"), {{"version",1},{"view",galleryIds[static_cast<int>(view)]}});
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
  void renderTransitionDialog(float w,float h) {
    constexpr float height=416;
    const float width=std::min(620.F,w-48);
    const float x=(w-width)/2,y=(h-height)/2,left=x+20,area=width-40;
    // Only the dialog and any dropdown it opens receive pointer input.
    hits.clear();controls.clear();controlBounds.clear();
    rect(*root,0,0,w,h,rgba(0,0,0,.50F));
    rect(*root,x-1,y-1,width+2,height+2,rgbHex(appColours.palette.outline),15);
    rect(*root,x,y,width,height,rgbHex(appColours.palette.elevated),14);
    const auto& settings=libraryTransition;
    text(*root,left,y+16,"Transition settings",22,ink,area-104,TextEllipsize::End,FontWeight::SemiBold);
    secondaryButton(left+area-86,y+14,86,"← Back",[this]{goBack();},32);
    text(*root,left,y+50,"Changes save as you edit. Set the rotation transition under Automation.",12,muted,area);
    surface(*root,left,y+74,area,140,rgbHex(appColours.palette.container),12);
    text(*root,left+16,y+90,"Library transition",16,ink,area-32);
    renderTransitionFields(left+16,y+122,area-32,TransitionUse::Library);
    text(*root,left,y+224,"Window reveal starts",13,ink,area-126);
    text(*root,left+area-100,y+224,std::to_string(settings.revealStart)+"%",13,ink,100);
    slider(left,y+241,area,settings.revealStart,0,100,5,[this](float v){saveTransitionSettings([v](auto& c){c.revealStart=v;},TransitionUse::Library);});
    text(*root,left,y+271,"Window fade duration",13,ink,area-126);
    text(*root,left+area-100,y+271,std::to_string(settings.revealDuration)+" ms",13,ink,100);
    slider(left,y+288,area,settings.revealDuration,100,5000,100,[this](float v){saveTransitionSettings([v](auto& c){c.revealDuration=v;},TransitionUse::Library);});
    text(*root,left,y+318,"Fullscreen picker fade",13,ink,area-126);
    text(*root,left+area-100,y+318,std::to_string(savedTransition.revealDuration)+" ms",13,ink,100);
    slider(left,y+335,area,savedTransition.revealDuration,100,5000,100,[this](float v){saveTransitionSettings([v](auto& c){c.revealDuration=v;});});
    button(left,y+373,170,"Reset window timing",[this]{saveTransitionSettings([](auto& c){c.revealStart=TransitionConfig{}.revealStart;c.revealDuration=TransitionConfig{}.revealDuration;},TransitionUse::Library);},false,30);
    text(*root,left+184,y+380,status,12,muted,area-184);
  }
  void renderGallery(float w,float h) {
    const float left = contentLeft, area = w - left - 30;
    gallery.style=selectionMode?defaultLayoutStyle(GalleryView::Wall):galleryStyle(gallery.view);
    gallery.selectionMode=selectionMode;gallery.checked=marked.paths;
    const auto [displayWidth,displayHeight]=editorDisplay();gallery.displayAspect=displayWidth/displayHeight;
    const float canvasHeight=h-galleryTop-galleryFooter;
    if(gallery.view==GalleryView::Wall && area<640){
      gallery.style->columns=std::min(gallery.style->columns,std::max(2,static_cast<int>(area/109)));
      gallery.style->rows=std::min(gallery.style->rows,std::max(2,static_cast<int>(canvasHeight/80)));
    }
    gallery.setSize(area,canvasHeight,layerConfig.angle,window.effectiveBufferScale());
    if(!editingPath && !filtered.empty()){
      auto canvas=std::make_unique<GalleryNode>(gallery);galleryNode=canvas.get();
      canvas->setPosition(left,galleryTop);canvas->setSize(area,canvasHeight);root->addChild(std::move(canvas));
    }
    const auto activeBucket=screenLibrary?screenLibrary->bucket:bucketConfig.at("active_bucket").get<std::string>();
    const auto bucketName=bucketConfig["buckets"][activeBucket]["name"].get<std::string>();
    const auto context=editingPath?"Open saves the default folder for Library and the layer picker."
        :remote?(!whCollection.empty()?whCollection.value("label","Collection"):
          onlineProvider=="YouTube"?"Video wallpapers":onlineProvider=="Bing"?"Daily wallpapers by region":
          whTotal>0?"Wallhaven · "+std::to_string(whTotal)+" results":"Wallhaven search results")
        :screenLibrary?(screenLibrary->forRule?"Choose an image for this rule. Save the rule to use it.":
          screenLibrary->target=="greeter"?"Choose a login image. Everyone can see it before sign-in.":"Choose an image for your lock screen.")
        :selectionMode?"Choose wallpapers to add to a bucket":bucketName+"  ·  "+directory.string();
    text(*root,left,59,context,12,muted,area-(canGoBack()?94:0));
    const float searchWidth=area-((editingPath||remote)?186:290);
    surface(*root,left,80,searchWidth,36,rgbHex(appColours.palette.container),10);
    if(editingPath || editingSearch)rect(*root,left+1,114,searchWidth-2,2,accent,1);
    text(*root,left+12,89,editingPath?pathDraft+"│":editingSearch?query+"│":query.empty()?(remote?(onlineProvider=="Bing"?"Region, e.g. en-GB":"Search "+onlineProvider+"…"):"Search by name…"):query,13,editingSearch||editingPath?ink:muted,searchWidth-24,editingPath||editingSearch?TextEllipsize::Start:TextEllipsize::End);
    hit(left,80,searchWidth,36,[this]{libraryReveal=false;if(!editingPath)editingSearch=true;invalidate();});
    if(remote && !editingPath){
      if(onlineProvider!="Wallhaven")button(w-212,80,88,"Clear",[this]{cancelLibrarySearch();query.clear();items.clear();filter();discoveryFailed=false;editingSearch=true;status.clear();invalidate();});
      if(onlineProvider=="Wallhaven")button(w-216,80,92,"Filters",[this]{openWallhaven("search");});
    }
    if(!remote && !editingPath)button(w-312,80,92,!libraryFiltering()?"Filters":"Filters •",[this]{openLibraryTools();});
    if(screenLibrary)button(w-212,80,88,"Favourites",[this]{
      libraryFilters["favorites"]=!libraryFilters.value("favorites",false);saveLibraryFilters();
    },libraryFilters.value("favorites",false));
    else if (!remote || editingPath) button(w-212,80,88,editingPath?"Cancel":"Folder…",[this]{if(editingPath){editingPath=false;invalidate();}else chooseFolder();});
    button(w-116,80,86,editingPath?"Open":discovering?"Cancel":remote?(onlineProvider=="Bing"?"Load":"Search"):"Refresh",[this]{if(discovering){cancelLibrarySearch();status="Search cancelled.";invalidate();}else if(editingPath)openFolder();else if(remote){whCollection=Json::object();searchRemote();}else rescan();},false,38,editingPath || (remote && !discovering)?ButtonTone::Primary:ButtonTone::Normal);
    if(editingPath){
      paragraph(left,140,"Enter a folder path, or use Browse to choose a folder.",area,13,2);
      button(left,188,136,"Browse…",[this]{chooseFolder();});
      text(*root,left,h-36,status,12,muted,area);
      return;
    }
    constexpr float toolbarY=124,viewWidth=106,targetWidth=108,fitWidth=86;
    if(selectionMode){
      button(left,toolbarY,118,"Exit selection",[this]{toggleSelection();},false,30);
    }else{
      const auto view=static_cast<int>(gallery.view);
      const std::vector<std::string> views(galleryNames.begin(),galleryNames.end());
      dropdownButton(left,toolbarY,viewWidth,views,view,[this](int index){setGalleryView(static_cast<GalleryView>(index));},{},true);
      if(screenLibrary) {
        auto ids=bucketIds();
        std::erase_if(ids,[this](const auto& id){return bucketConfig["buckets"][id].value("reserved_for",screenLibrary->target)!=screenLibrary->target;});
        std::vector<std::string> labels;
        for(const auto& id:ids)labels.push_back(bucketConfig["buckets"][id]["name"]);
        dropdownButton(left+viewWidth+8,toolbarY,area-viewWidth-188,labels,std::ranges::find(ids,activeBucket)-ids.begin(),[this,ids](int at){
          screenLibrary->bucket=ids[at];gallery.preview=false;items.clear();filter();rescan();
        },{},true);
        librarySortDropdown(left+area-172,toolbarY,172,true);
      }else {
        std::vector<std::string> outputs{"*"},outputLabels{"All displays"};
        for(const auto& entry:runtime.connection.outputs()){
          outputs.push_back(entry.connectorName);outputLabels.push_back(entry.connectorName);
        }
        auto target=std::ranges::find(outputs,output);
        if(target==outputs.end()){outputs.push_back(output);outputLabels.push_back(output+" (disconnected)");target=std::prev(outputs.end());}
        dropdownButton(left+viewWidth+8,toolbarY,targetWidth,outputLabels,target-outputs.begin(),
          [this,outputs](int index){output=outputs[index];invalidate();},{},true);
        static const std::array<std::string,4> fits{"cover","contain","stretch","center"},fitLabels{"Fill","Fit","Stretch","Centre"};
        const auto fit=std::ranges::find(fits,mode)-fits.begin();
        const float fitX=left+viewWidth+targetWidth+16;
        dropdownButton(fitX,toolbarY,fitWidth,{"Fill (crop to screen)","Fit (show whole image)","Stretch to screen","Centre at actual size"},fit,
                       [this](int index){mode=fits[index];invalidate();},"Fit · "+fitLabels[fit],true);
        const float settingsX=fitX+fitWidth+8;
        if(remote && onlineProvider=="YouTube"){
          static constexpr std::array heights{720,1080,2160};
          dropdownButton(settingsX,toolbarY,150,{"Download · 720p","Download · 1080p","Download · 4K"},
            std::ranges::find(heights,youtubeHeight)-heights.begin(),[this](int i){
              youtubeHeight=heights[i];status="Resolution applies to new downloads.";invalidate();
            },{},true);
        }else button(settingsX,toolbarY,146,"Transition settings…",[this]{editingSearch=false;libraryReveal=true;invalidate();},false,30);
        // Right-aligned so the toolbar keeps its layout; narrow windows still have it in Filters.
        constexpr float sortWidth=172;
        if(!remote && left+area-sortWidth>=settingsX+146+8)librarySortDropdown(left+area-sortWidth,toolbarY,sortWidth,true);
      }
    }
    if(filtered.empty()){
      const float y=galleryTop+10;
      surface(*root,left,y,area,canvasHeight-16,rgbHex(appColours.palette.container),10);
      const bool searching=scanning || discovering;
      const bool noMatches=!query.empty() || libraryFiltering();
      const auto heading=scanning?"Reading wallpapers…":discovering?"Searching "+onlineProvider+"…":remote?
          (discoveryFailed?"Search couldn’t complete":onlineProvider=="YouTube"?"Find a video wallpaper":onlineProvider=="Bing"?"Browse daily wallpapers":"No wallpapers to show"):
          noMatches?"No matching wallpapers":activeBucket=="all"?"Add wallpapers to your library":"This bucket is empty";
      const auto hint=searching?"":remote?(!status.empty()?status:onlineProvider=="YouTube"?"Search or paste a video URL, then press Enter.":"Enter a region such as en-GB, then choose Load."):
          noMatches?"Try a different search or clear your filters.":screenLibrary?"Select another bucket or choose a file outside the Library.":activeBucket=="all"?"Choose a folder with images or videos.":"Add wallpapers from Buckets or switch to All wallpapers.";
      text(*root,left+20,y+16,heading,21,ink,area-40);
      paragraph(left+20,y+48,hint,area-40,13,3);
      if(!remote && !searching) {
        if(noMatches)button(left+20,y+115,158,"Clear search & filters",[this]{query.clear();clearLibraryFilters();});
        else if(screenLibrary){
          if(activeBucket!="all")button(left+20,y+115,150,"All wallpapers",[this]{screenLibrary->bucket="all";rescan();});
          else button(left+20,y+115,150,"Choose file…",[this]{
            const auto choice=*screenLibrary;
            closeScreenLibrary();
            if(choice.forRule)chooseRuleFile();else chooseBackgroundFile(choice.target);
          });
        }
        else if(activeBucket=="all")primaryButton(left+20,y+115,150,"Choose folder…",[this]{chooseFolder();});
        else button(left+20,y+115,150,"Open Buckets",[this,activeBucket]{openBuckets();selectedBucket=activeBucket;});
      }
    }
    if(!filtered.empty()) {
      const auto& item=items[filtered[selected]];
      const bool video=isVideo(item.path);
      text(*root,left,h-132,item.name,18,ink,area);
      if(!screenLibrary && video && (!remote || fs::exists(item.path))){
        button(left,h-106,90,paused?"Resume":"Pause",[this]{paused=!paused;playback("pause",paused);},false,28);
        button(left+98,h-106,90,mutedAudio?"Unmute":"Mute",[this]{mutedAudio=!mutedAudio;playback("mute",mutedAudio);},false,28);
        button(left+196,h-106,100,"Vol "+std::to_string(volume),[this]{volume=volume>=100?0:volume+10;playback("volume",volume);},false,28);
        primaryButton(left+304,h-106,area-304,"Set & lock rotation",[this]{apply(true);},28);
      } else {
        std::string detail = status;
        if(screenLibrary && video && detail.empty())detail="Uses a still frame from this video.";
        if (video && remote && item.metadata.value("provider", "") == "YouTube") {
          detail = item.artist;
          if (item.metadata.value("duration", Json()).is_number()) {
            const auto seconds = std::max(0, int(item.metadata["duration"].get<double>()));
            detail += " · " + std::to_string(seconds/60) + ":" + (seconds%60<10?"0":"") + std::to_string(seconds%60);
          }
          detail += " · Downloads locally and loops automatically";
        }
        text(*root,left,h-104,std::to_string(selected+1)+" / "+std::to_string(filtered.size())+
             (detail.empty()?"":" · "+detail),11,muted,area);
      }
    } else if(!remote)text(*root,left,h-108,status,12,muted,area);
    if(screenLibrary) {
      button(left,h-64,84,"Cancel",[this]{closeScreenLibrary();},false,34);
      if(!filtered.empty()){
        secondaryButton(left+92,h-64,84,gallery.preview?"Close":"Preview",[this]{gallery.preview=!gallery.preview;invalidate();},34);
        const auto label=screenLibrary->forRule?"Use in rule":screenLibrary->target=="greeter"?"Set login image…":"Set lock screen";
        primaryButton(w-212,h-64,182,busy || scanning?"Working…":label,[this]{apply();},34);
      }
      if(gallery.moving())window.requestFrameTick();
      return;
    }
    if(selectionMode) {
      iconButton(left,h-64,112,"select-all","Select all",[this]{for(auto i:filtered)marked.add(items[i].path);invalidate();});
      iconButton(left+120,h-64,90,"x","Clear",[this]{marked.clear();invalidate();});
      const bool hasTarget=!libraryBucketTarget.empty() && bucketConfig["buckets"].contains(libraryBucketTarget);
      const auto addLabel=hasTarget?"Add "+std::to_string(marked.size())+" to "+bucketConfig["buckets"][libraryBucketTarget]["name"].get<std::string>():"Add to bucket…";
      iconButton(left+218,h-64,area-218,"folder-plus",addLabel,[this,hasTarget]{
        if(marked.empty()){status="Select wallpapers to add.";invalidate();return;}
        const auto target=libraryBucketTarget;openBuckets();
        if(hasTarget)addMarkedToBucket(target);
        else {bucketMenu=true;addingToBucket=true;}
      });
      text(*root,left,h-20,std::to_string(marked.size())+" selected",11,muted,area);
    } else if(!remote) {
      float offset=0;
      if(!filtered.empty())offset=isVideo(items[filtered[selected]].path)?78:168;
      button(left+offset,h-64,94,"Multi-select",[this]{toggleSelection();},false,34);
    }
    if(!selectionMode && !filtered.empty()) {
      button(left,h-64,72,"Details",[this]{wallpaperDetails(items[filtered[selected]]);},false,34);
      if(remote && onlineProvider=="Wallhaven")
        button(left+78,h-64,84,"Download",[this]{keepWallhaven(items[filtered[selected]]);},false,34);
      else if(!isVideo(items[filtered[selected]].path))
        button(left+78,h-64,84,"Edit image",[this]{openImageAdjustments();},false,34);

      const bool needsDownload = remote && onlineProvider!="Wallhaven" && !fs::exists(items[filtered[selected]].path);
      primaryButton(w-233,h-64,128,busy?"Working…":needsDownload?"Download + set":"Set wallpaper",[this]{apply();},34);
      secondaryButton(w-99,h-64,69,gallery.preview?"Close":"Preview",[this]{gallery.preview=!gallery.preview;invalidate();},34);
      if(remote && onlineProvider=="Wallhaven" && remoteLastPage>1){
        if(remotePage>1)button(left,h-24,34,"←",[this]{searchRemote(remotePage-1);},false,22);
        text(*root,left+44,h-21,"Page "+std::to_string(remotePage)+" of "+std::to_string(remoteLastPage),11,muted,134);
        if(remotePage<remoteLastPage)button(left+180,h-24,34,"→",[this]{searchRemote(remotePage+1);},false,22);
      }
      if (isVideo(items[filtered[selected]].path) && fs::exists(items[filtered[selected]].path))
        text(*root,left,h-20,status.empty()?"Set & lock rotation keeps this video playing until you unlock the display.":status,11,muted,area);
    }
    if(gallery.globe() && !selectionMode && !remote && !filtered.empty() && !isVideo(items[filtered[selected]].path))text(*root,left,h-20,"Drag or use arrow keys to rotate · +/- to zoom · Click or Enter to set · Backspace clears moons",11,muted,area);
    if(libraryReveal)renderTransitionDialog(w,h);
    if(gallery.moving())window.requestFrameTick();
  }
  void disabledTab(float x,float y,float width,const std::string& label,const std::string& hint) {
    auto colour=muted;colour.a*=.4F;
    centeredText(x,y,width,34,label,13,colour,FontWeight::Medium);
    squareHints.emplace_back(Hit{x,y,width,34,{}},hint);
  }
  void tab(float x,float y,float width,const std::string& label,bool active,std::function<void()> action) {
    const bool hovered=pointerInside && inside({x,y,width,34,{}},px,py);
    if(active || hovered)surface(*root,x,y,width,34,rgbHex(active?appColours.palette.hover:appColours.palette.container),8);
    if(active)rect(*root,x+10,y+32,width-20,2,accent,1);
    centeredText(x,y,width,34,label,13,active?ink:muted,active?FontWeight::SemiBold:FontWeight::Medium);
    hit(x,y,width,34,std::move(action));
  }
  void resetNavigation() {
    settleTimer();dialog.reset();
    status.clear();
    currentWallpapersPage=false;
    whReturnSchedule=whActivateSchedule=false;whReplacingSource=Json::object();whBucketTarget.clear();whEdit.clear();
    automationPage.clear();automationEdit.clear();libraryTools=false;libraryEdit.clear();
    bucketsPage=false;bucketEdit.clear();closeDropdown();
    libraryReveal=false;
    editingPath=editingSearch=editingBorder=importingEffect=editingEffectSearch=false;
    editingThemeName=false;themePathField.clear();editingRole.clear();hoveredEffect.clear();
  }
  void navigation(float y, const std::string& label, std::function<void()> action, bool active) {
    if (active) surface(*root, 14, y, 160, 34, rgbHex(appColours.palette.hover), 8);
    else if (pointerInside && px >= 14 && px < 174 && py >= y && py < y + 34)
      surface(*root, 14, y, 160, 34, rgbHex(appColours.palette.container), 8);
    if (active) rect(*root, 14, y + 10, 3, 18, accent, 1);
    static const std::map<std::string,std::string> symbols{{"Library","photo"},{"Displays","device-desktop"},{"Lock & Login","lock"},{"Buckets","folders"},{"Workspaces","layout-grid"},{automationTitle,"clock"},{"Theme colours","palette"},{"Picker Styles","stack-2"},{effectsTitle,"sparkles"},{"App Settings","adjustments"},{"About","info-circle"}};
    icon(27,y+7,symbols.at(label),20,active?ink:muted);
    const float size=label==effectsTitle?11.5F:13.F;
    text(*root,56,y+8+(13.F-size)*.5F,label,size,active?ink:muted,116,TextEllipsize::End,active?FontWeight::SemiBold:FontWeight::Normal);
    hit(14, y, 160, 34, [this, stay=active && editingAppSettings(), action=std::move(action)] {
      auto go=[this,action]{resetNavigation();action();};
      if(stay)go();else leavePage(std::move(go));
    });
  }

  bool tintGlassFallback = false;
  void rebuild() {
    dirty = false; hits.clear(); squareHints.clear(); dropdownHits=0; controls.clear(); controlBounds.clear(); previewNode = nullptr; galleryNode=nullptr;selectionPreviewNode=nullptr;selectionPreviewDesktop=nullptr;
    visibleThumbnails.clear();
    scrollContent = nullptr; scrollLimit = 0; placementBounds={};colourPlane={};hueStrip={}; effectCards.clear();styleCards.clear();effectTileNodes.clear();motionTileFrames.clear();
    const auto currentPage = pageId();
    if (scrollPage != currentPage) { pageScroll = 0; draggingScroll = false; scrollPage = currentPage; }
    if (!effectsActive()) previewTimer.stop();
    if (!layerSettings || !effectsTab) preview.clear();
    window.setSceneRoot(nullptr);
    root = std::make_unique<RectNode>();
    if (!galleryActive()) gallery.release();
    if (!animationPreviewActive()) {
      animationPreviewReady=false;
      selectionPreview.cancelDeparture();
      selectionPreview.release();
    }
    if (!layerSettings) { sampleA.clear(); sampleB.clear(); }
    const float w = window.width(), h = window.height(), left = contentLeft, area = w - left - 30;
    root->setSize(w, h); root->setStyle({.fillMode = FillMode::None}); root->setClipChildren(true);
    const float opacity = appearance.opacity / 100;
    auto panel = [&](float x, float width, unsigned color) {
      auto fill = rgbHex(color); fill.a = opacity;
      auto* node = rect(*root, x, 0, width, h, fill);
      node->setStyle({.fill = fill, .noAa = true});
    };
    // Adjacent panels avoid stacking alpha: the sidebar and body have the same chosen opacity.
    panel(0, 188, appColours.palette.sidebar); panel(188, w - 188, appColours.palette.surface);
    auto divider=rgbHex(appColours.palette.outline);divider.a=opacity*.48F;
    rect(*root,187,0,1,h,divider);

    tintGlassFallback=!runtime.connection.extension<CompositorBlur>().supported();
    window.setOpaque(appearance.opacity == 100);
    const int logoSize = savedAppearance.sidebarLogo == 0 ? 32 : 48;
    sidebarLogo(savedAppearance.sidebarLogo, 40 - logoSize / 2.0F, 42 - logoSize / 2.0F, logoSize);
    text(*root,68,31,"Ballpaper",19,ink,118,TextEllipsize::End,FontWeight::SemiBold);
    text(*root, 26, 88, "WALLPAPERS", 10, muted, 150);
    const bool displays=currentWallpapersPage || automationPage=="displays" || automationPage=="video" || automationPage=="backgrounds" || automationPage=="greeter-command" ||
        (remote && whPage=="details" && whDetailsReturn==2 && !bucketsPage && !layerSettings && !colors && !about);
    const bool schedule=(bucketsPage && schedulePage) || automationPage=="rules" || automationPage=="rule";
    const bool browsing=!displays && automationPage.empty()&&!bucketsPage&&!layerSettings&&!colors&&!about;
    navigation(108,"Library",[this]{showLibrary();},browsing);
    navigation(144,"Displays",[this]{openCurrentWallpapers();},displays);
    navigation(180,"Buckets",[this]{openBuckets();},bucketsPage&&!workspacePage&&!schedulePage);
    navigation(216,"Workspaces",[this]{openBuckets();refreshWorkspaces();},bucketsPage&&workspacePage);
    navigation(252,automationTitle,[this]{openSchedule();},schedule);
    navigation(288,"Lock & Login",[this]{openAutomation("screens");},automationPage=="screens");
    navigation(322,"Theme colours",[this]{theme();},colors);
    navigation(358,"Picker Styles",[this]{openLayerSettings();},layerSettings&&!appearanceTab&&(!effectsTab||effectAssignment.has_value()));
    navigation(394,effectsTitle,[this]{openEffects();},layerSettings&&effectsTab&&!effectAssignment);
    navigation(430,"App Settings",[this]{openLayerSettings();appearanceTab=true;invalidate();},layerSettings&&appearanceTab);
    navigation(h-54,"About",[this]{about=true;colors=layerSettings=editingBorder=false;editingRole.clear();invalidate();},about);
    const bool showSources=browsing && !screenLibrary && !libraryTools && (!remote || whPage!="details");
    const std::string title=libraryTools?(libraryItem?(libraryDisplay?"Additional Settings":"Wallpaper details"):"Library filters"):
        screenLibrary?"Library · "+screenName(screenLibrary->target):
        automationPage=="screens"?"Lock & Login":
        displays?(currentWallpapersPage || !automationPage.empty()?"Displays":"Wallpaper details"):
        schedule?(automationPage=="rule"?(ruleIndex<0?"New rule":"Edit rule"):automationTitle):
        bucketsPage?(workspacePage?"Workspaces":"Buckets"):colors?(imageAdjustmentsPage?"Image adjustments":"Theme colours"):
        about?"About Ballpaper":layerSettings?(appearanceTab?"App Settings":effectsTab?(effectAssignment?"Choose a transition":effectsTitle):
        editingBorder?"Border colour":selectorLibrary?"Picker Styles":"Edit "+std::string(galleryNames[selectorIndex()])):showSources?"Library":"Wallpaper details";
    // Measure the title in its displayed font so the source tabs cannot truncate it.
    const float titleWidth=std::ceil(window.renderTarget().renderer().measureText(title,25,TextFont{.weight=FontWeight::SemiBold}).width);
    const float sourceStart=left+titleWidth+12;
    // Narrow windows give the title's space to the source tabs, leaving room for Back.
    const bool sourcesOnly=showSources && w<sourceStart+278+216;
    if(!sourcesOnly)text(*root,left,25,title,screenLibrary && area<540?21:25,ink,showSources?titleWidth:area-185,TextEllipsize::End,FontWeight::SemiBold);
    if(showSources) {
      const int source=!remote?0:onlineProvider=="Wallhaven"?1:onlineProvider=="Bing"?2:3;
      const std::array<std::string,4> sources{"Local","Wallhaven","Bing Daily","YouTube"},providers{"","Wallhaven","Bing","YouTube"};
      const float start=sourcesOnly?left:sourceStart, space=std::min(348.F,w-216-start);
      const std::array<float,4> shares{.18F,.285F,.28F,.255F};
      float x=start;
      for(int i=0;i<4;++i){
        const float width=space*shares[i];
        if(i && !savedOnlineSources.enabled(providers[i]))disabledTab(x,20,width,sources[i],"Turn on in App Settings");
        else tab(x,20,width,sources[i],source==i,[this,i,source]{if(i!=source)chooseLibrarySource(i);});
        x+=width;
      }
    }
    if(canGoBack() && !libraryReveal)secondaryButton(w-206,22,80,"← Back",[this]{goBack();});
    button(w-116,22,38,window.fullscreen()?"↙":"↗",[this]{window.toggleFullscreen();});
    button(w-68,22,38,"×",[this]{closeWindow();});
    if(!automationPage.empty()){renderAutomation(left,area,h);finishScene();return;}
    if(libraryTools){renderLibraryTools(left,area,h);finishScene();return;}
    if(bucketsPage){renderBuckets(left,area,w,h);finishScene();return;}
    if(currentWallpapersPage){renderCurrentWallpapers(left,area,h);finishScene();return;}
    if(remote && !layerSettings && !colors && !about && whPage!="results"){renderWallhaven(left,area,h);finishScene();return;}
    if(galleryActive()){renderGallery(w,h);finishScene();return;}
    if (layerSettings) {
      if (effectsTab && !effectAssignment) {
        button(left,80,140,"My effects",[this]{effectMenu=true;addingEffects=importingEffect=editingEffectSearch=false;effectQuery.clear();invalidate();},effectMenu&&!addingEffects&&!importingEffect);
        button(left+150,80,168,"Preview & timing",[this]{effectMenu=importingEffect=editingEffectSearch=false;closeEffectMenu();},!effectMenu&&!importingEffect);
      } else if(editingBorder)text(*root,left,84,"Choose a custom colour or follow your theme.",13,muted,area);
      if (effectsTab) renderEffects(left, area, w, h);
      else if (appearanceTab) renderAppearance(left, area, w, h);
      else renderLayerSettings(left, area, w, h);
      finishScene(); return;
    }
    if (colors) {
      button(left,80,112,"Palette",[this]{leavePage([this]{theme();});},!themeTargetsPage&&!imageAdjustmentsPage);
      button(left+122,80,156,"Theme updates",[this]{
        leavePage([this]{
          imageAdjustmentsPage=false;themeTargetsPage=true;editingRole.clear();
          try{themeSettings=loadThemeSettings();}catch(const std::exception& e){status=e.what();}
          invalidate();
        });
      },themeTargetsPage);
      button(left+288,80,std::min(186.F,area-288),"Image adjustments",[this]{openImageAdjustments();},imageAdjustmentsPage);
      if(imageAdjustmentsPage)renderImageAdjustments(left,area,w,h);else renderColors(left, area, w, h); finishScene(); return;
    }
    beginScroll(116,h-40,366);
    text(*root,left,160,"Ballpaper / native Wayland",25,ink,area);
    text(*root,left,212,"Inspired by skwd-wall, by liixini. MIT-licensed reference.",14,muted,area);
    text(*root,left,248,"Native UI components: Noctalia Authors, MIT.",14,muted,area);
    text(*root,left,284,"C++ · Wayland · EGL · no Qt or GTK",14,accent,area);
    text(*root,left,322,"Nine views. One library. Your atmosphere.",18,ink,area);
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
      "Layer mode: --view MODE or 1–9/G chooses layout; hover/arrows/wheel browse; Enter/click applies; Escape cancels; F2 picker styles; F3 appearance; F4 effects.\n"
      "Picker: 1–9/G switches Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan, Globe; Space previews; F11 toggles fullscreen.\n"
      "Globe: drag or use the arrows to rotate, two at once for diagonals; release a drag to stop; Ctrl+wheel, + and - zoom; click a tile or Enter to apply.\n"
      "Z/X browse left/right; Ctrl+L changes folder; Ctrl+F searches; F2 picker styles; F3 appearance; F4 effects.\n";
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
      ballpaper::fs::path savedDirectory;auto buckets=ballpaper::Json::object();
      try {savedDirectory=ballpaper::loadLayerConfig().directory;}catch(...){}
      try {buckets=ballpaper::loadBuckets();}catch(...){}
      directory=ballpaper::resolveLibraryDirectory(buckets,savedDirectory);
    }
    ballpaper::Picker picker(directory, settings, appearanceSettings, effectSettings, view); picker.run(); return 0;
  } catch (const std::exception& e) { std::cerr << "ballpaper: " << e.what() << '\n'; return 1; }
}
