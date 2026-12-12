#pragma once
#include "model.h"
#include <atomic>
#include <functional>
namespace ballpaper {
struct SearchResults { std::vector<Item> items; int page = 1, lastPage = 1, total = 0; std::string seed; };
Json defaultWallhavenSearch();
void validateWallhavenSearch(const Json& filters);
Json loadWallhavenSettings();
void saveWallhavenSettings(const Json& settings);
Json wallhavenCollectionLink(const std::string& link);
void validateWallhavenSource(const Json& source);
class WallhavenClient {
public:
  using Transport = std::function<Json(const std::string&, const Json&)>;
  explicit WallhavenClient(std::string key = {}, const std::atomic_bool* alive = nullptr, Transport transport = {});
  SearchResults search(const Json& filters, int page, const fs::path& library) const;
  SearchResults collection(const Json& source, int page, const fs::path& library) const;
  Json collections(const std::string& username = {}) const;
  Json details(const std::string& id) const;
  Json settings() const;
private:
  std::string key;
  const std::atomic_bool* alive;
  Transport transport;
  Json get(const std::string& endpoint, const Json& parameters = Json::object()) const;
};
SearchResults searchWallhaven(const std::string& query, int page, const fs::path& library, const std::atomic_bool* alive = nullptr);
fs::path wallhavenThumbnail(const std::string& url, const std::atomic_bool* alive = nullptr);
fs::path downloadWallhaven(const Item& item, const std::atomic_bool* alive = nullptr);
SearchResults parseWallhaven(const Json& data, const fs::path& library, const std::string& purity = "100");
}
