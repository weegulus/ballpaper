#include "online.h"
#include "process.h"
#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <mutex>
#include <regex>
#include <thread>
#include <set>
#include <unistd.h>
namespace ballpaper {
namespace {
struct Curl {
  CURL* handle;
  Curl() {
    static std::once_flag once;
    std::call_once(once, [] { if (curl_global_init(CURL_GLOBAL_DEFAULT)) throw std::runtime_error("Cannot initialise network client"); });
    handle = curl_easy_init();
    if (!handle) throw std::runtime_error("Cannot create network request");
  }
  ~Curl() { curl_easy_cleanup(handle); }
};
struct Transfer { std::string data; std::size_t limit; const std::atomic_bool* alive; };
std::string fetch(const std::string& url, std::size_t limit, const std::atomic_bool* alive, const std::string& key = {}) {
  Curl curl; Transfer transfer{{}, limit, alive};
  curl_easy_setopt(curl.handle, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl.handle, CURLOPT_USERAGENT, "Ballpaper/0.1 (native Wayland wallpaper browser)");
  curl_easy_setopt(curl.handle, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.handle, CURLOPT_REDIR_PROTOCOLS_STR, "https");
  // Credentials are only supplied to the fixed API origin. Never follow an API redirect.
  curl_easy_setopt(curl.handle, CURLOPT_FOLLOWLOCATION, key.empty()?1L:0L);
  struct Headers {curl_slist* value=nullptr;~Headers(){curl_slist_free_all(value);}} headers;
  if(!key.empty()) {
    if(key.size()>256 || key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)
      throw std::runtime_error("Invalid Wallhaven API key format");
    headers.value=curl_slist_append(nullptr,("X-API-Key: "+key).c_str());
    curl_easy_setopt(curl.handle,CURLOPT_HTTPHEADER,headers.value);
  }
  curl_easy_setopt(curl.handle, CURLOPT_MAXREDIRS, 3L);
  curl_easy_setopt(curl.handle, CURLOPT_CONNECTTIMEOUT, 10L);
  curl_easy_setopt(curl.handle, CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(curl.handle, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl.handle, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl.handle, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(limit));
  curl_easy_setopt(curl.handle, CURLOPT_WRITEDATA, &transfer);
  curl_easy_setopt(curl.handle, CURLOPT_WRITEFUNCTION, +[](char* ptr, std::size_t size, std::size_t count, void* data) -> std::size_t {
    auto& transfer = *static_cast<Transfer*>(data);
    const auto bytes = size * count;
    if (bytes > transfer.limit - transfer.data.size()) return 0;
    try { transfer.data.append(ptr, bytes); } catch (...) { return 0; }
    return bytes;
  });
  curl_easy_setopt(curl.handle, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl.handle, CURLOPT_XFERINFODATA, &transfer);
  curl_easy_setopt(curl.handle, CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
    const auto* alive = static_cast<Transfer*>(data)->alive;
    return alive && !*alive ? 1 : 0;
  });
  const auto code = curl_easy_perform(curl.handle);
  long status = 0; curl_easy_getinfo(curl.handle, CURLINFO_RESPONSE_CODE, &status);
  if (status == 429) throw std::runtime_error("Wallhaven rate limit reached; try again shortly");
  if(status==401)throw std::runtime_error("Wallhaven rejected the API key. Reconnect in Account.");
  if(status==403)throw std::runtime_error("This Wallhaven collection or wallpaper is not accessible to this account.");
  if(status==404)throw std::runtime_error("Wallhaven could not find that user, collection or wallpaper.");
  if(status>=300 && status<400)throw std::runtime_error("Wallhaven redirected an authenticated request; the key was not forwarded.");
  if (code) throw std::runtime_error("Wallhaven request failed: " + std::string(curl_easy_strerror(code)));
  return transfer.data;
}
bool validId(const std::string& id) {
  return id.size() == 6 && std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isalnum(c); });
}
void save(const fs::path& path, const std::string& data) {
  fs::create_directories(path.parent_path());
  std::string temp = path.string() + ".XXXXXX";
  int fd = mkstemp(temp.data());
  if (fd < 0) throw std::runtime_error("Cannot write wallpaper download");
  std::size_t offset = 0;
  while (offset < data.size()) {
    const auto count = write(fd, data.data() + offset, data.size() - offset);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) { close(fd); unlink(temp.c_str()); throw std::runtime_error("Could not save wallpaper download"); }
    offset += count;
  }
  close(fd);
  std::error_code error; fs::rename(temp, path, error);
  if (error) { unlink(temp.c_str()); throw std::system_error(error); }
}
}
SearchResults parseWallhaven(const Json& data, const fs::path& library, const std::string& purity) {
  SearchResults result;
  result.page = data.at("meta").at("current_page"); result.lastPage = data.at("meta").at("last_page");
  result.total=data.at("meta").value("total",0);result.seed=data.at("meta").value("seed",Json()).is_string()?data["meta"]["seed"].get<std::string>():"";
  for (const auto& row : data.at("data")) {
    const auto id = row.at("id").get<std::string>();
    const auto rating=row.value("purity", "");const int ratingIndex=rating=="sfw"?0:rating=="sketchy"?1:rating=="nsfw"?2:-1;
    if (!validId(id) || ratingIndex<0 || purity.size()!=3 || purity[ratingIndex]!='1') continue;
    const auto url = row.at("path").get<std::string>();
    const auto thumb = row.at("thumbs").at("large").get<std::string>();
    const auto ext = fs::path(url).extension().string();
    if (!url.starts_with("https://w.wallhaven.cc/full/") || !thumb.starts_with("https://th.wallhaven.cc/lg/")
        || (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".webp")) continue;
    Json metadata{{"id",id},{"purity",rating},{"resolution",row.value("resolution","")},
      {"category",row.value("category","")},{"favorites",row.value("favorites",0)},
      {"views",row.value("views",0)},{"file_size",row.value("file_size",0)}};
    result.items.push_back({(library / "Wallhaven" / ("wallhaven-" + id + ext)).string(),
      id + " · " + row.value("resolution", ""), thumb, url, "https://wallhaven.cc/w/" + id, row.value("source", ""),metadata});
  }
  return result;
}
SearchResults searchWallhaven(const std::string& query, int page, const fs::path& library, const std::atomic_bool* alive) {
  auto filters=defaultWallhavenSearch();filters["q"]=query;filters["sorting"]=query.empty()?"toplist":"relevance";
  return WallhavenClient({},alive).search(filters,page,library);
}
fs::path wallhavenThumbnail(const std::string& url, const std::atomic_bool* alive) {
  if (!url.starts_with("https://th.wallhaven.cc/lg/")) throw std::runtime_error("Unsupported thumbnail source");
  const auto id = fs::path(url).stem().string();
  if (!validId(id)) throw std::runtime_error("Invalid thumbnail identifier");
  const auto dest = cachePath() / "wallhaven" / (id + ".jpg");
  if (!fs::exists(dest)) save(dest, fetch(url, 4 * 1024 * 1024, alive));
  return dest;
}
fs::path downloadWallhaven(const Item& item, const std::atomic_bool* alive) {
  if (item.url.empty() || fs::exists(item.path)) return item.path;
  if (!item.url.starts_with("https://w.wallhaven.cc/full/")) throw std::runtime_error("Unsupported wallpaper source");
  save(item.path, fetch(item.url, 128 * 1024 * 1024, alive));
  writeState(item.path + ".source.json", {{"provider", "Wallhaven"}, {"page", item.source}, {"artist_source", item.artist}, {"download", item.url}, {"wallpaper",item.metadata}});
  return item.path;
}
Json WallhavenClient::get(const std::string& endpoint,const Json& parameters) const {
  if(transport)return transport(endpoint,parameters);
  const auto rate=cachePath()/"wallhaven-api-rate.json";
  fs::create_directories(rate.parent_path());
  const auto now=[] {return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();};
  // Coordinate UI and service across processes: at most 40 API requests/minute.
  for(;;) {
    if(alive && !*alive)throw std::runtime_error("Cancelled");
    SessionLock lock(rate.string()+".lock");
    if(lock.acquired()) {
      long long last=0;
      if(fs::exists(rate) && fs::file_size(rate)<4096){std::ifstream input(rate);last=Json::parse(input).value("next",0LL);}
      if(last>now()+5000)throw std::runtime_error("Wallhaven rate limit reached; try again in a minute.");
      if(last<=now()) {
        writeState(rate,{{"next",now()+1500}});
        Curl curl;std::string url="https://wallhaven.cc/api/v1/"+endpoint;
        bool first=true;
        for(const auto& [name,value]:parameters.items()) {
          const auto text=value.is_string()?value.get<std::string>():value.dump();
          char* encoded=curl_easy_escape(curl.handle,text.c_str(),text.size());
          if(!encoded)throw std::runtime_error("Cannot encode Wallhaven request");
          url+=(first?"?":"&")+name+"="+encoded;first=false;curl_free(encoded);
        }
        try{return Json::parse(fetch(url,8*1024*1024,alive,key));}
        catch(const std::exception& e) {
          if(std::string(e.what()).find("rate limit")!=std::string::npos)writeState(rate,{{"next",now()+60000}});
          throw;
        }
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}
}
