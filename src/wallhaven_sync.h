#pragma once
#include "online.h"
#include <thread>
namespace ballpaper {
std::string wallhavenSourceId(const Json& source);
Json wallhavenSourceStatus(const Json& source);
std::vector<Item> wallhavenSourceItems(const Json& source);
void refreshWallhavenSource(const Json& source);
// Injectable API/downloader keep sync tests offline and deterministic.
void syncWallhavenSource(const Json& source,const fs::path& directory,const WallhavenClient& client,
                        const std::atomic_bool* alive=nullptr,
                        const std::function<fs::path(const Item&)>& download={});
class WallhavenSync {
public:
  WallhavenSync();
  ~WallhavenSync();
private:
  std::atomic_bool alive=true;
  std::thread worker;
};
}
