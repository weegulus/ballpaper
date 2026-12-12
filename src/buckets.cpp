#include "settings.h"
#include "buckets.h"
#include "ipc.h"
#include "layout_style.h"
#include "process.h"
#include "wallhaven_sync.h"
#include <algorithm>
#include <fstream>
#include <set>

namespace ballpaper {
namespace {
bool supported(const fs::path& p) {
  const auto ext=lower(p.extension().string());
  return isVideo(p) || ext==".png" || ext==".jpg" || ext==".jpeg" || ext==".webp";
}
std::string cleanName(std::string s) {
  const auto first=s.find_first_not_of(" \t\r\n"),last=s.find_last_not_of(" \t\r\n");
  return first==std::string::npos?std::string{}:s.substr(first,last-first+1);
}
void label(const std::string& s) {
  if(s.empty() || s.size()>128 || std::ranges::any_of(s,[](unsigned char c){return c<32;}))
    throw std::runtime_error("Use a name of 1–128 characters without control characters");
}
}
fs::path bucketsPath(){return settingsPath("buckets.toml");}
Json defaultBuckets() {
  return {{"version",1},{"active_bucket","all"},{"buckets",{{"all",{{"name","All wallpapers"},
    {"members",Json::array()},{"interval_seconds",0},{"order","shuffle"}}}}},{"workspaces",Json::object()},{"workspace_wallpapers_enabled",false},{"same_wallpaper_on_outputs",false}};
}
void validateBuckets(const Json& c) {
  if(c.at("version")!=1 || !c.at("buckets").is_object() || !c.at("workspaces").is_object()
     || c["buckets"].size()>256 || c["workspaces"].size()>256 || !c["buckets"].contains("all"))
    throw std::runtime_error("Invalid bucket configuration");
  if(c.contains("directory") && !fs::path(c.at("directory").get<std::string>()).is_absolute())throw std::runtime_error("Library folder must be absolute");
  if(c.contains("workspace_wallpapers_enabled") && !c["workspace_wallpapers_enabled"].is_boolean())
    throw std::runtime_error("Workspace wallpapers must be enabled or disabled");
  if(c.contains("same_wallpaper_on_outputs") && !c["same_wallpaper_on_outputs"].is_boolean())
    throw std::runtime_error("Same wallpaper on all displays must be enabled or disabled");
  const auto duration=c.value("workspace_transition_ms",Json(300));
  if(!duration.is_number_integer() || duration.get<long long>()<0 || duration.get<long long>()>5000)
    throw std::runtime_error("Workspace fade must be 0–5000 milliseconds");
  std::set<std::string> names;
  for(const auto& [id,b]:c["buckets"].items()) {
    label(id);const auto name=b.at("name").get<std::string>();label(name);
    if((c["buckets"].contains(name) && name!=id) || !names.insert(lower(name)).second)throw std::runtime_error("Bucket names must be unique");
    const auto& interval=b.at("interval_seconds");
    if(!interval.is_number_integer() || interval.get<long long>()<0 || interval.get<long long>()>31536000)
      throw std::runtime_error("Rotation must be off (0) or 1–31536000 seconds");
    const auto maximum=b.value("interval_max_seconds",interval);
    if(!maximum.is_number_integer() || maximum.get<long long>()<interval.get<long long>() || maximum.get<long long>()>31536000
      || (interval==0 && maximum!=0))throw std::runtime_error("The maximum interval must be at least the minimum, up to 365 days");
    if(b.contains("rotation_enabled") && (!b["rotation_enabled"].is_boolean() || (b["rotation_enabled"]==true && interval==0)))
      throw std::runtime_error("Enabled rotation needs a nonzero interval");
    const auto view=b.value("picker_view",std::string("default"));
    if(view!="default" && std::ranges::find(galleryIds,view)==galleryIds.end())throw std::runtime_error("Unknown layer picker style");
    const auto order=b.at("order").get<std::string>();
    if(order!="shuffle" && order!="name" && order!="name-desc" && order!="newest" && order!="oldest")
      throw std::runtime_error("Order must be shuffle, name, name-desc, newest or oldest");
    if(!b.at("members").is_array() || b["members"].size()>20000)throw std::runtime_error("Too many bucket members");
    std::set<std::string> members;
    for(const auto& member:b["members"]) {
      const auto p=member.get<std::string>();
      if(p.size()>4096 || !fs::path(p).is_absolute() || !members.insert(p).second)throw std::runtime_error("Bucket members must be absolute paths");
    }
    if(id=="all" && !b["members"].empty())throw std::runtime_error("All wallpapers uses the library folder");
    if(b.contains("wallhaven")) {
      if(!b["wallhaven"].is_array() || b["wallhaven"].size()>16 || (id=="all" && !b["wallhaven"].empty()))throw std::runtime_error("Use up to 16 Wallhaven sources in a named bucket");
      std::set<std::string> sources;for(const auto& source:b["wallhaven"])if(!sources.insert(wallhavenSourceId(source)).second)throw std::runtime_error("Wallhaven source is already linked");
    }
    if(b.contains("folders")) {
      if(!b["folders"].is_array() || b["folders"].size()>256)throw std::runtime_error("Too many bucket folders");
      std::set<std::string> folders;
      for(const auto& folder:b["folders"]) {
        const auto p=folder.get<std::string>();
        if(p.size()>4096 || !fs::path(p).is_absolute() || !folders.insert(p).second)throw std::runtime_error("Bucket folders must be unique absolute paths");
      }
      if(id=="all" && !b["folders"].empty())throw std::runtime_error("All wallpapers uses the library folder");
    }
  }
  if(!c["buckets"].contains(c.at("active_bucket").get<std::string>()))throw std::runtime_error("Active bucket does not exist");
  for(const auto& [key,binding]:c["workspaces"].items()) {
    const auto selector=Json::parse(key);
    if(!selector.is_array() || selector.empty() ||
       !((selector[0]=="name" && selector.size()==2 && selector[1].is_string()) ||
         (selector[0]=="id" && selector.size()==3 && selector[1].is_string() && selector[2].is_string())))
      throw std::runtime_error("Invalid workspace selector");
    label(selector[1].get<std::string>());
    if(selector[0]=="id")label(selector[2].get<std::string>());
    if(binding.contains("bucket")) {
      if(binding.size()!=1 || !c["buckets"].contains(binding.at("bucket").get<std::string>()))throw std::runtime_error("Workspace bucket does not exist");
    } else if(binding.contains("path")) {
      if(binding.size()!=1 || !fs::path(binding.at("path").get<std::string>()).is_absolute())throw std::runtime_error("Workspace wallpaper must be an absolute path");
    } else throw std::runtime_error("Workspace needs a bucket or wallpaper");
  }
}
Json loadBuckets() {
  const auto path=bucketsPath();if(!fs::exists(path))return defaultBuckets();
  if(fs::file_size(path)>16*1024*1024)throw std::runtime_error("Bucket configuration is too large");
  auto c=readSettings(path);validateBuckets(c);return c;
}
Json editBuckets(const std::function<void(Json&)>& edit) {
  fs::create_directories(bucketsPath().parent_path());
  SessionLock lock(bucketsPath().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Buckets are being edited; try again");
  auto c=loadBuckets();edit(c);validateBuckets(c);writeSettings(bucketsPath(),c);return c;
}
std::string bucketId(const Json& c,const std::string& value) {
  if(c["buckets"].contains(value))return value;
  for(const auto& [id,b]:c["buckets"].items())if(lower(b.at("name"))==lower(cleanName(value)))return id;
  throw std::runtime_error("Bucket not found: "+value);
}
Json changeBuckets(const Json& op) {
  return editBuckets([&](Json& c){
    const auto action=op.at("action").get<std::string>();
    if(op.contains("directory")) {
      const auto dir=fs::absolute(op.at("directory").get<std::string>()).lexically_normal();
      if(!fs::is_directory(dir))throw std::runtime_error("Choose an existing library folder");
      c["directory"]=dir.string();
    }
    if(action=="directory")return;
    if(action=="workspace-enabled"){c["workspace_wallpapers_enabled"]=op.at("enabled");return;}
    if(action=="same-wallpaper"){c["same_wallpaper_on_outputs"]=op.at("enabled");return;}
    if(action=="workspace-transition"){c["workspace_transition_ms"]=op.at("milliseconds");return;}
    if(action=="assign" || action=="unassign") {
      const auto key=op.at("workspace").get<std::string>();
      if(action=="unassign")c["workspaces"].erase(key);
      else if(op.contains("bucket"))c["workspaces"][key]={{"bucket",bucketId(c,op.at("bucket"))}};
      else {
        const auto path=fs::absolute(op.at("path").get<std::string>()).lexically_normal();
        if(!fs::is_regular_file(path) || !supported(path))throw std::runtime_error("Choose an existing wallpaper file");
        c["workspaces"][key]={{"path",path.string()}};
      }
      return;
    }
    if(action=="create") {
      const auto name=cleanName(op.at("name").get<std::string>());label(name);
      unsigned n=1;while(c["buckets"].contains("bucket-"+std::to_string(n)))++n;
      c["buckets"]["bucket-"+std::to_string(n)]={{"name",name},{"members",Json::array()},{"interval_seconds",0},{"order","shuffle"}};
      return;
    }
    const auto id=bucketId(c,op.at("bucket"));auto& b=c["buckets"][id];
    if(action=="activate")c["active_bucket"]=id;
    else if(action=="picker")b["picker_view"]=op.at("view");
    else if(action=="rename") {if(id=="all")throw std::runtime_error("All wallpapers cannot be renamed");b["name"]=cleanName(op.at("name").get<std::string>());}
    else if(action=="delete") {
      if(id=="all")throw std::runtime_error("All wallpapers cannot be removed");
      c["buckets"].erase(id);if(c["active_bucket"]==id)c["active_bucket"]="all";
      std::vector<std::string> keys;for(const auto& [key,v]:c["workspaces"].items())if(v.value("bucket","")==id)keys.push_back(key);
      for(const auto& key:keys)c["workspaces"].erase(key);
    } else if(action=="rotation") {
      if(op.contains("seconds")) {
        b["interval_seconds"]=op.at("seconds");
        b["interval_max_seconds"]=op.value("max_seconds",op.at("seconds"));
        b["rotation_enabled"]=op.at("seconds")!=0;
      }
      if(op.contains("enabled"))b["rotation_enabled"]=op.at("enabled");
      if(op.contains("order"))b["order"]=op.at("order");
    }
    else if(action=="link-wallhaven" || action=="unlink-wallhaven") {
      if(id=="all")throw std::runtime_error("Create a bucket for linked Wallhaven sources");
      if(!b.contains("wallhaven"))b["wallhaven"]=Json::array();
      const auto source=op.at("source");const auto key=wallhavenSourceId(source);auto& sources=b["wallhaven"];
      const auto it=std::find_if(sources.begin(),sources.end(),[&](const auto& s){return wallhavenSourceId(s)==key;});
      if(action=="link-wallhaven"){if(it==sources.end())sources.push_back(source);}
      else if(it!=sources.end())sources.erase(it);
    }
    else if(action=="add-folder" || action=="remove-folder") {
      if(id=="all")throw std::runtime_error("All wallpapers automatically contains the library folder");
      if(!b.contains("folders"))b["folders"]=Json::array();
      for(const auto& value:op.at("paths")) {
        const auto path=fs::absolute(value.get<std::string>()).lexically_normal();
        auto& folders=b["folders"];const auto it=std::find(folders.begin(),folders.end(),path.string());
        if(action=="add-folder") {
          if(!fs::is_directory(path))throw std::runtime_error("Choose an existing wallpaper folder: "+path.string());
          if(it==folders.end())folders.push_back(path.string());
        } else if(it!=folders.end())folders.erase(it);
      }
    }
    else if(action=="add" || action=="remove") {
      if(id=="all")throw std::runtime_error("All wallpapers automatically contains the library folder");
      for(const auto& value:op.at("paths")) {
        const auto path=fs::absolute(value.get<std::string>()).lexically_normal();
        auto& members=b["members"];const auto it=std::find(members.begin(),members.end(),path.string());
        if(action=="add") {
          if(!fs::is_regular_file(path) || !supported(path))throw std::runtime_error("Choose an existing wallpaper file: "+path.string());
          if(it==members.end())members.push_back(path.string());
        } else if(it!=members.end())members.erase(it);
      }
    } else throw std::runtime_error("Unknown bucket action");
  });
}
std::string bucketPickerView(const Json& c,const std::string& id,const std::string& fallback) {
  const auto view=c.at("buckets").at(id).value("picker_view",std::string("default"));
  return view=="default"?fallback:view;
}
bool rotationEnabled(const Json& bucket) {
  return bucket.at("interval_seconds").get<int>()>0 && bucket.value("rotation_enabled",true);
}
int rotationInterval(const Json& bucket,Json& timer,std::mt19937& random) {
  if(!rotationEnabled(bucket))return 0;
  const int minimum=bucket.at("interval_seconds"),maximum=bucket.value("interval_max_seconds",minimum);
  if(minimum==maximum)return minimum;
  if(timer.is_object() && timer.value("minimum",0)==minimum && timer.value("maximum",0)==maximum) {
    const auto seconds=timer.value("seconds",Json{});
    if(seconds.is_number_integer() && seconds>=minimum && seconds<=maximum)return seconds.get<int>();
  }
  const int seconds=std::uniform_int_distribution<int>(minimum,maximum)(random);
  timer={{"minimum",minimum},{"maximum",maximum},{"seconds",seconds}};
  return seconds;
}
std::string durationLabel(int seconds) {
  if(!seconds)return "Off";
  std::string result;
  for(const auto& [unit,label]:std::array<std::pair<int,const char*>,4>{{{86400,"d"},{3600,"h"},{60,"min"},{1,"sec"}}}) {
    if(seconds>=unit){if(!result.empty())result+=" ";result+=std::to_string(seconds/unit)+" "+label;seconds%=unit;}
  }
  return result;
}
std::vector<Item> bucketItems(const Json& c,const std::string& id,const fs::path& directory,const std::atomic_bool* alive) {
  const auto& b=c.at("buckets").at(id);std::vector<Item> items;
  if(id=="all")items=scanLibrary(directory,alive);
  else for(const auto& value:b.at("members")) {
    if(alive && !*alive)break;
    const fs::path path=value.get<std::string>();std::error_code ec;
    if(fs::is_regular_file(path,ec) && supported(path))items.push_back({path.string(),path.stem().string()});
  }
  if(id!="all") {
    std::set<std::string> seen;for(const auto& item:items)seen.insert(item.path);
    for(const auto& folder:b.value("folders",Json::array())) {
      if(alive && !*alive)break;
      for(auto& item:scanLibrary(folder.get<std::string>(),alive))
        if(seen.insert(item.path).second)items.push_back(std::move(item));
    }
    for(const auto& source:b.value("wallhaven",Json::array()))for(auto& item:wallhavenSourceItems(source))
      if(seen.insert(item.path).second)items.push_back(std::move(item));
  }
  const auto order=b.at("order").get<std::string>();
  std::map<std::string,fs::file_time_type> modified;
  if(order=="newest" || order=="oldest")for(const auto& item:items){std::error_code ec;modified[item.path]=fs::last_write_time(item.path,ec);}
  std::sort(items.begin(),items.end(),[&](const Item& a,const Item& b){
    if(order=="newest" || order=="oldest") {if(modified[a.path]!=modified[b.path])return order=="newest"?modified[a.path]>modified[b.path]:modified[a.path]<modified[b.path];}
    else if(order=="name" || order=="name-desc") {const auto x=lower(a.name),y=lower(b.name);if(x!=y)return order=="name"?x<y:x>y;}
    return a.path<b.path;
  });return items;
}
std::string workspaceIdentity(const Json& w) {
  const auto id=w.value("id",std::string{}),session=w.value("session",std::string{});
  if(!id.starts_with("ws-") || session.empty())return {};
  return Json::array({"id",session,id}).dump();
}
std::string workspaceKey(const Json& w) {
  if(w.value("named",false) && !w.value("name",std::string{}).empty())return Json::array({"name",w.at("name")}).dump();
  return workspaceIdentity(w);
}
std::string workspaceBindingKey(const Json& c,const Json& w) {
  const auto key=workspaceKey(w),identity=workspaceIdentity(w);
  if(c["workspaces"].contains(key))return key;
  if(c["workspaces"].contains(identity))return identity;
  return key;
}
bool workspaceWallpapersEnabled(const Json& c) {return c.value("workspace_wallpapers_enabled",false);}
bool sameWallpaperOnOutputs(const Json& c) {return c.value("same_wallpaper_on_outputs",false);}
std::string effectiveBucket(const Json& c,const Json& w) {
  if(sameWallpaperOnOutputs(c) || !workspaceWallpapersEnabled(c))return c.at("active_bucket");
  const auto key=workspaceBindingKey(c,w);
  if(c["workspaces"].contains(key) && c["workspaces"][key].contains("bucket"))return c["workspaces"][key]["bucket"];
  return c.at("active_bucket");
}
std::string layerBucket(const Json& c,const std::string& output) {
  if(sameWallpaperOnOutputs(c) || !workspaceWallpapersEnabled(c))return c.at("active_bucket");
  try {
    const auto status=request({{"command","workspaces"}});
    for(const auto& w:status.value("workspaces",Json::array()))
      if((output.empty()?w.value("focused",false):(w.contains("output") && w["output"]==output && w.value("active",false))))return effectiveBucket(c,w);
  }catch(const std::exception&){}
  return c.at("active_bucket");
}
std::string RotationSequence::next(const std::vector<Item>& items,const std::string& order,const std::string& current) {
  if(items.empty())return {};
  if(order!="shuffle") {
    const auto it=std::ranges::find(items,current,&Item::path);
    return it==items.end() || std::next(it)==items.end()?items.front().path:std::next(it)->path;
  }
  std::vector<std::string> paths;for(const auto& item:items)paths.push_back(item.path);
  if(paths!=membership){membership=paths;remaining.clear();}
  std::erase(remaining,current);
  if(remaining.empty()) {
    remaining=paths;std::shuffle(remaining.begin(),remaining.end(),random);
    if(remaining.size()>1 && remaining.back()==current)std::swap(remaining.front(),remaining.back());
  }
  const auto result=remaining.back();remaining.pop_back();return result;
}
}
