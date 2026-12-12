#include "background.h"
#include "ipc.h"
#include "buckets.h"
#include "workspaces.h"
#include "layer_config.h"
#include "video.h"
#include "layout_style.h"
#include "theme_targets.h"
#include "wallhaven_sync.h"
#include "core/deferred_call.h"
#include <iostream>
#include <map>
#include <set>

namespace ballpaper {
class Daemon final : public PollSource {
public:
  Daemon() : state(readState(statePath())), server([this](const Json& value) { return handle(value); }) {
    if (!runtime.connection.extension<BackgroundShell>().manager)
      throw std::runtime_error("This compositor does not advertise wlr-layer-shell");
    runtime.connection.setOutputChangeCallback([this] {
      if (!refreshQueued) { refreshQueued = true; DeferredCall::callLater([this] { refreshQueued = false; refresh(); }); }
    });
    if(!state.contains("contexts") || !state["contexts"].is_object())state["contexts"]=Json::object();
    if(!state.contains("stopped") || !state["stopped"].is_object())state["stopped"]=Json::object();
    if(!state.contains("rotation_paused"))state["rotation_paused"]=Json::object();
    refresh();
  }
  ~Daemon() { runtime.connection.setOutputChangeCallback({}); }
  void run() { runtime.run([] { return true; }, this); }
  int pollTimeoutMs() const override {
    int timeout = server.timeout();
    timeout=timeout<0?250:std::min(timeout,250);
    for (const auto& [name, slot] : slots) for (const auto* video : {slot.video.get(), slot.pendingVideo.get()}) if (video) {
      const int value = video->timeout();
      if (value >= 0) timeout = timeout < 0 ? value : std::min(timeout, value);
    }
    return timeout;
  }
  void dispatch(const std::vector<pollfd>& fds, std::size_t start) override {
    workspaces.dispatch(fds,workspacePollIndex);
    server.dispatch(fds, start);
    for (auto& [name, slot] : slots) {
      if (slot.pendingVideo) {
        slot.pendingVideo->tick();
        if (!slot.pendingVideo->error.empty()) {
          slot.error = slot.pendingVideo->error; slot.pendingVideo.reset(); if(slot.pending.value("automatic",false))slot.policy.clear();slot.pending = nullptr;slot.retryAt=nowSeconds()+10;
        } else if (slot.pendingVideo->ready()) {
          slot.video = std::move(slot.pendingVideo); slot.background.reset();
          const auto assignment = slot.pending; complete(name, assignment);
        }
      }
      if (slot.video) {
        slot.video->tick();
        if (!slot.video->error.empty()) { slot.error = slot.video->error; slot.video.reset(); }
      }
    }
    automate();
  }
protected:
  void doAddPollFds(std::vector<pollfd>& fds) override {
    server.addFds(fds);
    workspacePollIndex=workspaces.addFds(fds);
    for (const auto& [name, slot] : slots) for (const auto* video : {slot.video.get(), slot.pendingVideo.get()})
      if (video) video->addFds(fds);
  }
private:
  struct Slot {
    std::unique_ptr<Background> background;
    std::unique_ptr<Video> video, pendingVideo;
    Json current, pending;
    std::uint64_t themeRequest = 0;
    std::string error, policy, attempted;
    long long retryAt=0;
    std::uint64_t generation=0;
    bool restoring=false;
  };
  Runtime runtime;
  Json state;
  std::map<std::string, Slot> slots;
  Server server;
  ThemeFollower themes;
  Workspaces workspaces;
  WallhavenSync wallhavenSync;
  std::size_t workspacePollIndex=0;
  Json buckets=defaultBuckets();
  std::string bucketError;
  std::map<std::string,RotationSequence> sequences;
  std::mt19937 intervalRandom{std::random_device{}()}, effectRandom{std::random_device{}()};
  long long nextConfigRead=0;
  static long long nowSeconds() {return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
  Json activeWorkspace(const std::string& output) const {
    if(sameWallpaperOnOutputs(buckets) || !workspaceWallpapersEnabled(buckets))return Json::object();
    if(workspaces.connected)for(const auto& w:workspaces.rows)
      if(w.value("active",false) && w.at("output").is_string() && w["output"]==output)return w;
    return Json::object();
  }
  std::string contextFor(const std::string& output) const {
    const auto workspace=activeWorkspace(output);
    auto key=workspaceIdentity(workspace);if(key.empty())key=workspaceKey(workspace);
    return key.empty()?Json::array({"display",output}).dump():key;
  }
  static std::string sharedContext() {return Json::array({"schedule","all-outputs"}).dump();}
  std::string sharedPolicy() const {return sharedContext()+":"+buckets.at("active_bucket").get<std::string>();}
  void automateShared(bool force,long long now) {
    const auto context=sharedContext(),policy=sharedPolicy(),id=buckets.at("active_bucket").get<std::string>();
    std::vector<std::string> outputs;
    bool changed=false;
    for(const auto& [name,slot]:slots) {
      if(state["stopped"].value(name,false) || state["rotation_paused"].value(name,false) || (!force && now<slot.retryAt))continue;
      // Wait for the whole group to finish loading before drawing another cycle.
      if(!slot.pending.is_null())return;
      outputs.push_back(name);changed|=slot.policy!=policy;
    }
    if(outputs.empty())return;
    const auto saved=state["contexts"].value(context,Json::object());
    auto timer=saved.value("bucket","")==id?saved.value("rotation_timer",Json::object()):Json::object();
    const auto seconds=rotationInterval(buckets["buckets"][id],timer,intervalRandom);
    if(!seconds && !force)return;
    if(timer!=saved.value("rotation_timer",Json::object())) {
      state["contexts"][context]=saved;state["contexts"][context]["rotation_timer"]=timer;
      try {writeState(statePath(),state);}catch(const std::exception& e){bucketError=e.what();}
    }
    const auto changedAt=saved.value("changed_at",now);
    const bool due=seconds>0 && saved.contains("assignment") && (now-changedAt>=seconds || now<changedAt);
    if(!changed && !due && !force)return;
    try {
      const auto layer=loadLayerConfig();
      const auto directory=buckets.contains("directory")?fs::path(buckets["directory"].get<std::string>()):layer.directory.empty()?defaultLibrary():fs::path(layer.directory);
      const auto items=bucketItems(buckets,id,directory);
      if(items.empty())throw std::runtime_error("Bucket has no available wallpapers: "+buckets["buckets"][id]["name"].get<std::string>());
      Json assignment=Json::object();std::string path;
      if(!due && !force && saved.value("bucket","")==id && saved.contains("assignment")) {
        assignment=saved.at("assignment");const auto old=assignment.value("path","");
        if(std::ranges::find(items,old,&Item::path)!=items.end())path=old;
      }
      if(path.empty()) {
        const auto& first=slots.at(outputs.front());
        const auto current=!first.error.empty()?first.attempted:saved.value("assignment",Json::object()).value("path",first.current.is_object()?first.current.value("path",""):std::string{});
        path=sequences[context+":"+id].next(items,buckets["buckets"][id]["order"],current);
        assignment={{"path",path},{"mode","cover"},{"media",isVideo(path)?"video":"image"}};
      }
      assignment["context"]=context;assignment["bucket"]=id;assignment["automatic"]=true;
      assignment["timed_rotation"]=true;assignment["workspace_key"]="";
      assignment["changed_at"]=!due && !force && saved.value("bucket","")==id && saved.value("assignment",Json::object()).value("path","")==path?changedAt:now;
      const auto requestId=++themeRequest;
      const auto selectedTransition=chooseScheduledTransition(loadTransitionConfig(),effectRandom);
      for(const auto& output:outputs) {
        auto& slot=slots.at(output);slot.policy=policy;slot.retryAt=0;slot.restoring=false;
        try {
          if(slot.current.is_object() && slot.current.value("path","")==path && slot.current.value("mode","")==assignment.at("mode").get<std::string>()) {
            slot.themeRequest=0;complete(output,assignment);
          } else apply(output,assignment,true,requestId,0,selectedTransition);
        }catch(const std::exception& e){slot.error=e.what();slot.pending=nullptr;slot.retryAt=now+10;slot.policy.clear();}
      }
    }catch(const std::exception& e) {
      for(const auto& output:outputs){auto& slot=slots.at(output);slot.error=e.what();slot.retryAt=now+10;slot.policy.clear();}
    }
  }
  void automate(bool force=false,const std::string& target="*") {
    workspaces.tick();const auto now=nowSeconds();
    if(now>=nextConfigRead) {
      nextConfigRead=now+1;
      try {
        auto next=loadBuckets();
        // Presentation preferences must not restart rotation timers or wallpaper selection.
        const auto policy=[](Json c){c.erase("workspace_transition_ms");for(auto& b:c["buckets"])b.erase("picker_view");return c;};
        if(policy(next)!=policy(buckets))for(auto& [name,s]:slots){s.policy.clear();s.retryAt=0;}
        buckets=std::move(next);bucketError.clear();
      }
      catch(const std::exception& e){bucketError=e.what();}
    }
    if(sameWallpaperOnOutputs(buckets)){automateShared(force,now);return;}
    for(auto& [output,slot]:slots) {
      if(target!="*" && target!=output)continue;
      if(state["stopped"].value(output,false) || (!force && now<slot.retryAt))continue;
      // Keep the existing wallpaper while an established compositor connection is down.
      if(workspaceWallpapersEnabled(buckets) && !workspaces.connected && !workspaces.rows.empty())continue;
      const auto workspace=activeWorkspace(output);const auto context=contextFor(output);
      const auto binding=buckets["workspaces"].value(workspaceBindingKey(buckets,workspace),Json::object());
      const auto id=effectiveBucket(buckets,workspace);
      const auto policy=context+":"+(binding.contains("path")?binding.dump():id);
      const bool changed=slot.policy!=policy;
      // Let startup/output restoration finish before considering an automatic
      // assignment. Otherwise it can be replaced with an identical "new" apply
      // and unnecessarily change the user's current theme.
      if (!force && slot.current.is_null() && !slot.pending.is_null() && !slot.themeRequest) continue;
      if(slot.restoring && !slot.pending.is_null())continue;
      if(!slot.pending.is_null() && !changed)continue;
      // Disabling workspace behaviour keeps the visible wallpaper and shares it
      // across this display's workspaces, without overwriting their saved choices.
      if(!workspaceWallpapersEnabled(buckets) && slot.current.is_object() && slot.pending.is_null()
         && slot.current.value("context","")!=context) {
        auto shared=slot.current;
        shared["context"]=context;shared["workspace_key"]="";shared["bucket"]=id;
        shared["changed_at"]=now;shared["automatic"]=false;shared["timed_rotation"]=false;
        complete(output,shared);
      }
      const auto saved=state["contexts"].value(context,state["contexts"].value(workspaceKey(workspace),Json::object()));
      auto timer=saved.value("rotation_timer",Json::object());
      const auto oldTimer=timer;
      const auto seconds=binding.contains("path")?0:rotationInterval(buckets["buckets"][id],timer,intervalRandom);
      if(timer!=oldTimer) {
        state["contexts"][context]=saved;state["contexts"][context]["rotation_timer"]=timer;
        try {writeState(statePath(),state);}catch(const std::exception& e){slot.error=e.what();}
      }
      const auto changedAt=saved.value("changed_at",now);
      const bool due=!changed && seconds>0 && !state["rotation_paused"].value(output,false) && (now-changedAt>=seconds || now<changedAt);
      if(!changed && !due && !force)continue;
      const bool restored=slot.restoring && slot.current.is_object() && slot.current.value("context","")==context;
      slot.restoring=false;
      slot.policy=policy;slot.retryAt=0;
      try {
        std::string path;Json assignment;
        if(binding.contains("path"))path=binding.at("path");
        else if(binding.empty() && seconds==0 && !force) {
          if(!saved.contains("assignment"))continue;
          assignment=saved.at("assignment");path=assignment.at("path");
        } else {
          const auto layer=loadLayerConfig();const auto directory=buckets.contains("directory")?fs::path(buckets["directory"].get<std::string>()):layer.directory.empty()?defaultLibrary():fs::path(layer.directory);
          const auto items=bucketItems(buckets,id,directory);
          if(items.empty())throw std::runtime_error("Bucket has no available wallpapers: "+buckets["buckets"][id]["name"].get<std::string>());
          if(!due && !force && saved.value("bucket","")==id && saved.contains("assignment")) {
            assignment=saved.at("assignment");const auto old=assignment.value("path","");
            if(std::ranges::find(items,old,&Item::path)!=items.end())path=old;
          }
          if(path.empty()) {
            const auto current=!slot.error.empty()?slot.attempted:slot.current.is_object()?slot.current.value("path",""):std::string{};
            path=sequences[context+":"+id].next(items,buckets["buckets"][id]["order"],current);
            assignment=Json::object();
          }
        }
        if(!fs::is_regular_file(path))throw std::runtime_error("Workspace wallpaper is unavailable: "+path);
        if(assignment.empty())assignment={{"path",path},{"mode","cover"},{"media",isVideo(path)?"video":"image"}};
        assignment["context"]=context;assignment["bucket"]=id;assignment["automatic"]=true;assignment["timed_rotation"]=due || force;assignment["workspace_key"]=workspaceKey(workspace);
        // Workspace arrivals restore the saved choice with a background fade and start a fresh visible interval.
        assignment["changed_at"]=((!changed || restored) && !due && !force && saved.contains("assignment") && saved["assignment"].value("path","")==path)?changedAt:now;
        if(slot.current.is_object() && slot.current.value("path","")==path && slot.pending.is_null()){slot.themeRequest=0;complete(output,assignment);}
        else apply(output,assignment,true,++themeRequest);
      }catch(const std::exception& e){slot.error=e.what();slot.retryAt=now+10;slot.policy.clear();}
    }
  }

  std::uint64_t themeRequest = 0, imageGeneration=0;
  bool refreshQueued = false;
  static std::string name(const WaylandOutput& output) {
    return output.connectorName.empty() ? output.interfaceName : output.connectorName;
  }
  void refresh() {
    std::set<std::string> present;
    for (const auto& output : runtime.connection.outputs()) if (output.hasUsableGeometry()) present.insert(name(output));
    std::erase_if(slots, [&present](const auto& item) { return !present.contains(item.first); });
    for (const auto& output : runtime.connection.outputs()) {
      const auto key = name(output);
      if (!output.hasUsableGeometry() || slots.contains(key)) continue;
      slots.try_emplace(key);
      if (state["outputs"].contains(key)) {
        try { slots.at(key).restoring=true;apply(key, state["outputs"][key], false); }
        catch (const std::exception& e) { slots.at(key).error = e.what(); slots.at(key).pending = nullptr; }
      }
    }
    runtime.textures.trimUnused();
  }
  void apply(const std::string& outputName, Json assignment, bool present = true, std::uint64_t requestId = 0, int handoffDuration = 0, std::optional<TransitionConfig> scheduled = {}) {
    if(present && assignment.value("automatic",false) && assignment.value("timed_rotation",false)) {
      if(!scheduled)scheduled=chooseScheduledTransition(loadTransitionConfig(),effectRandom);
      assignment["transition_effect"]=scheduled->effect;
    }
    auto& slot = slots.at(outputName);
    slot.pendingVideo.reset();
    if (slot.background) slot.background->cancelPending();
    slot.error.clear(); slot.pending = assignment; slot.themeRequest = requestId;
    const auto generation=slot.generation=++imageGeneration;slot.attempted=assignment.at("path");
    if (isVideo(assignment.at("path").get<std::string>())) {
      slot.pendingVideo = std::make_unique<Video>(outputName, assignment);
      return;
    }
    if (!slot.background || !slot.background->running()) {
      const auto& outputs = runtime.connection.outputs();
      auto it = std::find_if(outputs.begin(), outputs.end(), [&](const auto& output) { return name(output) == outputName; });
      if (it == outputs.end()) throw std::runtime_error("Output disconnected");
      slot.background = std::make_unique<Background>(runtime, it->output);
    }
    slot.background->apply(assignment.at("path"), assignment.at("mode"), [this, outputName, assignment, generation](bool success) {
      auto it = slots.find(outputName);
      if (it == slots.end() || it->second.generation!=generation) return;
      auto& slot = it->second;
      slot.pending = nullptr;
      if (success) {
        slot.video.reset(); complete(outputName, assignment);
      } else {slot.error = "Could not decode image; previous wallpaper retained";slot.retryAt=nowSeconds()+10;if(assignment.value("automatic",false))slot.policy.clear();}
      DeferredCall::callLater([this] { runtime.textures.trimUnused(); });
    },assignment.value("picker", ""), !present?(handoffDuration?WallpaperPresentation::PickerHandoff:WallpaperPresentation::Immediate):
      assignment.value("automatic",false)?(assignment.value("timed_rotation",false)?WallpaperPresentation::Background:WallpaperPresentation::WorkspaceArrival):WallpaperPresentation::Foreground, handoffDuration?handoffDuration:buckets.value("workspace_transition_ms",300),scheduled);
  }
  void rememberAssignment(const Json& assignment) {
    if(assignment.contains("context")) {
      auto& saved=state["contexts"][assignment.at("context").get<std::string>()];
      const auto old=saved.is_object()?saved:Json::object();
      const auto started=assignment.value("changed_at",nowSeconds());
      const auto bucket=assignment.value("bucket","all");
      saved={{"assignment",assignment},{"bucket",bucket},{"changed_at",started}};
      if(old.value("changed_at",0LL)==started && old.value("bucket","")==bucket
        && old.value("assignment",Json::object()).value("path","")==assignment.value("path","") && old.contains("rotation_timer"))
        saved["rotation_timer"]=old["rotation_timer"];
    }
    if(assignment.contains("workspace_key")) {
      const auto key=assignment["workspace_key"].get<std::string>();
      if(key.starts_with("[\"name\","))state["contexts"][key]=state["contexts"][assignment.at("context").get<std::string>()];
    }
  }
  void complete(const std::string& name, const Json& assignment) {
    auto& slot = slots.at(name);
    slot.error.clear();slot.current = assignment; slot.pending = nullptr;
    state["outputs"][name] = assignment;
    rememberAssignment(assignment);
    try { writeState(statePath(), state); }
    catch (const std::exception& e) { slot.error = e.what(); }
    if (slot.themeRequest) themes.applied(assignment.at("path").get<std::string>(), slot.themeRequest);
    slot.themeRequest=0;
  }
  Json handle(const Json& request) {
    if (!request.is_object()) return failure("Expected an object");
    const auto command = request.value("command", "");
    if(command=="wallhaven")return {{"ok",true},{"linked_sources",true}};
    if(command=="workspaces")return {{"ok",true},{"enabled",workspaceWallpapersEnabled(buckets)},{"connected",workspaces.connected},{"error",workspaces.error},{"workspaces",workspaces.connected?workspaces.rows:Json::array()}};
    if(command=="rotation") {
      const auto action=request.at("action").get<std::string>(),target=request.value("output","*");
      if(target!="*" && !slots.contains(target))return failure("Output not found: "+target);
      if(action!="pause" && action!="resume" && action!="next")return failure("Use pause, resume or next");
      for(auto& [key,slot]:slots)if(target=="*" || key==target){state["rotation_paused"][key]=action=="pause";if(action!="pause")state["stopped"][key]=false;slot.retryAt=0;if(action=="resume")slot.policy.clear();}
      writeState(statePath(),state);nextConfigRead=0;automate(action=="next",target);return {{"ok",true}};
    }
    if (command == "outputs" || command == "status") {
      Json outputs = Json::array();
      for (const auto& output : runtime.connection.outputs()) {
        const auto key = name(output);
        Json row{{"name", key}, {"width", output.effectiveLogicalWidth()}, {"height", output.effectiveLogicalHeight()}, {"scale", output.configuredScale()}};
        if (const auto it = slots.find(key); it != slots.end()) {
          row["current"] = it->second.current; row["pending"] = it->second.pending;
          row["error"] = it->second.error;
          row["bucket"]=effectiveBucket(buckets,activeWorkspace(key));row["rotation_paused"]=state["stopped"].value(key,false) || state["rotation_paused"].value(key,false);row["workspace"]=activeWorkspace(key);
          row["running"] = (it->second.background && it->second.background->running())
            || (it->second.video && it->second.video->running());
        }
        outputs.push_back(row);
      }
      return {{"ok", true}, {"outputs", outputs}, {"theme", themes.status()},{"bucket_error",bucketError},{"workspace_error",workspaces.error}};
    }
    if (command != "apply" && command != "stop" && command != "playback") return failure("Unknown command");
    const auto target = request.value("output", "*");
    if (target != "*" && !slots.contains(target)) return failure("Output not found: " + target);
    if (command == "playback") {
      const auto property = request.at("property").get<std::string>();
      const auto value = request.at("value");
      if ((property == "pause" || property == "mute") ? !value.is_boolean()
          : property != "volume" || !value.is_number_integer() || value.get<int>() < 0 || value.get<int>() > 100)
        return failure("Use pause/mute with a boolean or volume with an integer from 0 to 100");
      int changed = 0;
      for (auto& [key, slot] : slots) if ((target == "*" || key == target) && slot.video && slot.video->ready()) {
        slot.video->control(property, value);
        slot.current[property == "pause" ? "paused" : property == "mute" ? "muted" : "volume"] = value;
        state["outputs"][key] = slot.current; rememberAssignment(slot.current); ++changed;
      }
      if (!changed) return failure("No playing video on the selected display(s)");
      writeState(statePath(), state);
      return {{"ok", true}, {"changed", changed}};
    }
    if (command == "stop") {
      for (auto& [key, slot] : slots) if (target == "*" || key == target) {slot = {};state["stopped"][key]=true;}
      if (target == "*") state["outputs"] = Json::object(); else state["outputs"].erase(target);
      writeState(statePath(), state); runtime.textures.trimUnused();
      return {{"ok", true}};
    }
    const auto mode = request.value("mode", "cover");
    if (!validMode(mode)) return failure("Unknown fit mode");
    const auto path = fs::path(request.at("path").get<std::string>());
    if (!path.is_absolute() || !fs::is_regular_file(path)) return failure("Image must be an existing absolute file path");
    if (slots.empty()) return failure("No outputs available");
    // Explicit apply also reloads a file edited in place (including a previously failed decode).
    runtime.textures.invalidatePath(path.string());
    const auto picker=request.value("picker", "");
    if(!picker.empty() && std::ranges::find(galleryIds,picker)==galleryIds.end())return failure("Unknown picker layout");
    const int handoffDuration=request.value("handoff_ms",0);
    if(handoffDuration<0 || handoffDuration>15000 || (handoffDuration && (picker.empty() || request.value("present",true))))return failure("Invalid picker handoff duration");
    Json assignment{{"picker",picker},{"path", path.string()}, {"mode", mode}, {"media", isVideo(path) ? "video" : "image"}};
    if (isVideo(path)) { assignment["paused"] = false; assignment["muted"] = true; assignment["volume"] = 50; }
    const auto requestId = ++themeRequest;
    for (auto& [key, slot] : slots) if (target == "*" || target == key) {
      try {
        auto chosen=assignment;chosen["context"]=contextFor(key);chosen["bucket"]=effectiveBucket(buckets,activeWorkspace(key));chosen["changed_at"]=nowSeconds();chosen["workspace_key"]=workspaceKey(activeWorkspace(key));
        if(sameWallpaperOnOutputs(buckets) && target=="*")chosen["context"]=sharedContext();
        state["stopped"][key]=false;slot.retryAt=0;
        const auto binding=buckets["workspaces"].value(workspaceBindingKey(buckets,activeWorkspace(key)),Json::object());
        slot.policy=sameWallpaperOnOutputs(buckets)?sharedPolicy():contextFor(key)+":"+(binding.contains("path")?binding.dump():effectiveBucket(buckets,activeWorkspace(key)));
        apply(key, chosen, request.value("present", true), requestId, handoffDuration);
      }
      catch (const std::exception& e) { slot.pending = nullptr; slot.error = e.what(); }
    }
    return {{"ok", true}, {"queued", true}, {"message", "Decoding; inspect status for completion"}};
  }
};
}
int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "--help") {
    std::cout << "Usage: ballpaperd\nForeground wallpaper service; restores Ballpaper assignments. Stop with SIGINT/SIGTERM.\n"; return 0;
  }
  if (argc != 1) { std::cerr << "Usage: ballpaperd\n"; return 1; }
  try { ballpaper::Daemon daemon; daemon.run(); return 0; }
  catch (const std::exception& e) { std::cerr << "ballpaperd: " << e.what() << '\n'; return 1; }
}
