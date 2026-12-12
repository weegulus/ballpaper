#include "wallhaven_sync.h"
#include "wallhaven_keyring.h"
#include "buckets.h"
#include "process.h"
#include <set>
#include <fstream>
namespace ballpaper {
namespace {
long long now(){return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
fs::path manifest(const Json& source){return statePath().parent_path()/"wallhaven"/(wallhavenSourceId(source)+".json");}
}
std::string wallhavenSourceId(const Json& source) {
  validateWallhavenSource(source);auto identity=source;identity.erase("label");
  std::uint64_t hash=14695981039346656037ULL;for(unsigned char c:identity.dump()){hash^=c;hash*=1099511628211ULL;}return std::to_string(hash);
}
Json wallhavenSourceStatus(const Json& source) {
  const auto path=manifest(source);
  if(!fs::exists(path))return {{"items",Json::array()},{"next_sync",0},{"updated",0},{"error",""},{"progress",0}};
  if(fs::file_size(path)>16*1024*1024)throw std::runtime_error("Wallhaven cache is too large");
  std::ifstream input(path);return Json::parse(input);
}
std::vector<Item> wallhavenSourceItems(const Json& source) {
  std::vector<Item> items;
  try {for(const auto& row:wallhavenSourceStatus(source).value("items",Json::array())) {
    const auto path=row.at("path").get<std::string>();std::error_code ec;
    if(fs::is_regular_file(path,ec))items.push_back({path,fs::path(path).stem().string(),{},{},row.value("source",""),{}});
  }}catch(...){}return items;
}
void refreshWallhavenSource(const Json& source) {
  // A separate request marker avoids racing a worker's manifest replacement.
  writeState(manifest(source).string()+".refresh",{{"requested",now()}});
}
void syncWallhavenSource(const Json& source,const fs::path& directory,const WallhavenClient& client,
                        const std::atomic_bool* alive,const std::function<fs::path(const Item&)>& downloader) {
  validateWallhavenSource(source);const auto path=manifest(source);fs::create_directories(path.parent_path());
  SessionLock lock(path.string()+".lock");if(!lock.acquired())return;
  auto cache=wallhavenSourceStatus(source);Json downloaded=Json::array();std::set<std::string> seen;
  auto filters=source.value("filters",defaultWallhavenSearch());filters["seed"]="";
  const int limit=source.value("limit",240);cache["error"]="";cache["progress"]=0;cache["syncing"]=true;
  writeState(path,cache);
  try {
    for(int page=1;page<=100;++page) {
      if(alive && !*alive)throw std::runtime_error("Cancelled");
      const auto result=source["kind"]=="search"?client.search(filters,page,directory):client.collection(source,page,directory);
      if(!result.seed.empty())filters["seed"]=result.seed;
      for(const auto& item:result.items) {
        if(alive && !*alive)throw std::runtime_error("Cancelled");
        if(!seen.insert(item.path).second)continue;
        const auto saved=downloader?downloader(item):downloadWallhaven(item,alive);
        downloaded.push_back({{"path",saved.string()},{"source",item.source}});
        cache["progress"]=downloaded.size();
        if(cache.value("updated",0LL)==0)cache["items"]=downloaded;
        writeState(path,cache);
        if(downloaded.size()>=static_cast<std::size_t>(limit))break;
      }
      cache["total"]=result.total;
      if(page>=result.lastPage || downloaded.size()>=static_cast<std::size_t>(limit))break;
    }
    cache["items"]=downloaded;cache["updated"]=now();cache["next_sync"]=now()+3600;cache["syncing"]=false;
  } catch(const std::exception& e) {
    cache["error"]=e.what();cache["next_sync"]=now()+300;cache["syncing"]=false;writeState(path,cache);throw;
  }
  writeState(path,cache);
}
WallhavenSync::WallhavenSync():worker([this]{
  while(alive) {
    try {
      const auto config=loadBuckets();std::set<std::string> seen;
      for(const auto& [id,bucket]:config["buckets"].items())for(const auto& source:bucket.value("wallhaven",Json::array())) {
        if(!alive)return;
        const auto identity=wallhavenSourceId(source);if(!seen.insert(identity).second)continue;
        const auto path=manifest(source);const auto refresh=fs::path(path.string()+".refresh");
        auto state=wallhavenSourceStatus(source);
        if(!fs::exists(refresh) && state.value("next_sync",0LL)>now())continue;
        std::error_code ec;fs::remove(refresh,ec);
        try {
          WallhavenClient client(wallhavenApiKey(&alive),&alive);
          syncWallhavenSource(source,config.value("directory",defaultLibrary().string()),client,&alive);
        }catch(const std::exception& e) {
          // Also report failures before sync starts (for example a locked keyring).
          state=wallhavenSourceStatus(source);state["error"]=e.what();state["next_sync"]=now()+300;state["syncing"]=false;
          writeState(path,state);
        }
      }
    } catch(...) {} // A malformed config must never stop wallpaper playback.
    for(int i=0;i<50 && alive;++i)std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
}){}
WallhavenSync::~WallhavenSync(){alive=false;worker.join();}
}
