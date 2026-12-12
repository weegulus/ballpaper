#include "online.h"
#include "settings.h"
#include <regex>
#include <set>
namespace ballpaper {
namespace {
bool username(const std::string& value){return std::regex_match(value,std::regex("[A-Za-z0-9_.-]{1,64}"));}
void fields(const Json& value,const std::set<std::string>& allowed) {
  if(!value.is_object())throw std::runtime_error("Invalid Wallhaven settings");
  for(const auto& [key,unused]:value.items())if(!allowed.contains(key))throw std::runtime_error("Unknown Wallhaven setting: "+key);
}
bool oneOf(const std::string& v,std::initializer_list<const char*> choices){for(auto c:choices)if(v==c)return true;return false;}
void purity(const std::string& value) {
  if(!std::regex_match(value,std::regex("[01]{3}")) || value=="000")throw std::runtime_error("Choose at least one content rating");
}
}
Json defaultWallhavenSearch() {
  return {{"q",""},{"sorting","toplist"},{"order","desc"},{"topRange","1M"},{"categories","111"},
    {"purity","100"},{"atleast",""},{"ratios",""},{"colors",""},{"seed",""}};
}
void validateWallhavenSearch(const Json& f) {
  fields(f,{"q","sorting","order","topRange","categories","purity","atleast","resolutions","ratios","colors","seed"});
  for(const auto& [k,v]:f.items())if(!v.is_string() || v.get<std::string>().size()>1024 || v.get<std::string>().find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Invalid Wallhaven filter");
  if(!oneOf(f.value("sorting","toplist"),{"date_added","relevance","random","views","favorites","toplist"}))throw std::runtime_error("Unknown Wallhaven sorting");
  if(!oneOf(f.value("order","desc"),{"asc","desc"}))throw std::runtime_error("Unknown Wallhaven sort order");
  if(!oneOf(f.value("topRange","1M"),{"1d","3d","1w","1M","3M","6M","1y"}))throw std::runtime_error("Unknown Toplist range");
  purity(f.value("categories","111"));purity(f.value("purity","100"));
  for(const auto* field:{"atleast","resolutions"}) {
    const auto value=f.value(field,"");if(!value.empty() && !std::regex_match(value,std::regex("[1-9][0-9]{1,4}x[1-9][0-9]{1,4}(,[1-9][0-9]{1,4}x[1-9][0-9]{1,4})*")))throw std::runtime_error("Use widthxheight for resolution");
  }
  const auto ratio=f.value("ratios","");if(!ratio.empty() && !std::regex_match(ratio,std::regex("[1-9][0-9]?x[1-9][0-9]?(,[1-9][0-9]?x[1-9][0-9]?)*")))throw std::runtime_error("Use widthxheight for aspect ratio");
  const auto color=f.value("colors","");if(!color.empty() && !std::regex_match(color,std::regex("[A-Fa-f0-9]{6}")))throw std::runtime_error("Use a six-digit colour without #");
  const auto seed=f.value("seed","");if(!seed.empty() && !std::regex_match(seed,std::regex("[a-zA-Z0-9]{6}")))throw std::runtime_error("Invalid random seed");
}
Json loadWallhavenSettings() {
  auto result=readSettings(configDirectory()/"wallhaven.toml");
  if(result.empty())result={{"version",1},{"connected",false},{"username",""},{"searches",Json::array()},{"filters",defaultWallhavenSearch()}};
  if(result.value("version",1)!=1)throw std::runtime_error("Unsupported Wallhaven settings version");
  fields(result,{"version","connected","username","searches","filters","account_filters"});
  if(!result.value("connected",Json(false)).is_boolean())throw std::runtime_error("Invalid Wallhaven account state");
  if(!result.value("username","").empty() && !username(result["username"]))throw std::runtime_error("Invalid Wallhaven username");
  if(!result.value("searches",Json::array()).is_array() || result.value("searches",Json::array()).size()>100)throw std::runtime_error("Too many saved searches");
  for(const auto& search:result.value("searches",Json::array())) {
    fields(search,{"name","filters"});validateWallhavenSearch(search.at("filters"));
    if(search.at("name").get<std::string>().empty() || search.at("name").get<std::string>().size()>128)throw std::runtime_error("Name the saved search (up to 128 characters)");
  }
  validateWallhavenSearch(result.value("filters",defaultWallhavenSearch()));
  if(result.contains("account_filters"))validateWallhavenSearch(result["account_filters"]);
  return result;
}
void saveWallhavenSettings(const Json& settings) {
  fields(settings,{"version","connected","username","searches","filters","account_filters"});
  // Never accept credentials through this settings writer.
  if(settings.value("version",1)!=1 || !settings.value("connected",Json(false)).is_boolean())throw std::runtime_error("Invalid Wallhaven settings");
  if(!settings.value("username","").empty() && !username(settings["username"]))throw std::runtime_error("Invalid Wallhaven username");
  validateWallhavenSearch(settings.value("filters",defaultWallhavenSearch()));
  if(!settings.value("searches",Json::array()).is_array() || settings.value("searches",Json::array()).size()>100)throw std::runtime_error("Too many saved searches");
  for(const auto& entry:settings.value("searches",Json::array())) {
    fields(entry,{"name","filters"});validateWallhavenSearch(entry.at("filters"));
    if(entry.at("name").get<std::string>().empty() || entry.at("name").get<std::string>().size()>128)throw std::runtime_error("Name the saved search (up to 128 characters)");
  }
  if(settings.contains("account_filters"))validateWallhavenSearch(settings["account_filters"]);
  writeSettings(configDirectory()/"wallhaven.toml",settings);
}
void validateWallhavenSource(const Json& source) {
  fields(source,{"kind","label","filters","username","id","purity","limit"});
  const auto label=source.value("label","");if(label.empty() || label.size()>128)throw std::runtime_error("Name the Wallhaven source");
  const auto limit=source.value("limit",240);if(limit<24 || limit>2400)throw std::runtime_error("Keep 24–2400 wallpapers per source");
  if(source.at("kind")=="search")validateWallhavenSearch(source.at("filters"));
  else if(source.at("kind")=="collection") {
    if(!username(source.at("username")) || !source.at("id").is_number_integer() || source.at("id").get<long long>()<=0)throw std::runtime_error("Invalid Wallhaven collection");
    purity(source.value("purity","100"));
  } else throw std::runtime_error("Unknown Wallhaven source");
}
Json wallhavenCollectionLink(const std::string& link) {
  std::smatch match;
  const std::regex pattern(R"(^https://(?:www\.)?wallhaven\.cc/(?:user/([A-Za-z0-9_.-]+)/favorites/([0-9]+)|api/v1/collections/([A-Za-z0-9_.-]+)/([0-9]+))/?$)");
  if(!std::regex_match(link,match,pattern))throw std::runtime_error("Paste a Wallhaven collection URL, or enter a username to browse public collections.");
  const auto user=match[1].matched?match[1].str():match[3].str();
  const auto id=std::stoll(match[2].matched?match[2].str():match[4].str());
  Json source{{"kind","collection"},{"username",user},{"id",id},{"label",user+" · "+std::to_string(id)},{"purity","100"},{"limit",240}};
  validateWallhavenSource(source);return source;
}
WallhavenClient::WallhavenClient(std::string key,const std::atomic_bool* alive,Transport transport):key(std::move(key)),alive(alive),transport(std::move(transport)){}
SearchResults WallhavenClient::search(const Json& filters,int page,const fs::path& library) const {
  validateWallhavenSearch(filters);Json params=filters;params["page"]=std::max(1,page);
  for(auto it=params.begin();it!=params.end();)if(it.value()=="")it=params.erase(it);else ++it;
  return parseWallhaven(get("search",params),library,filters.value("purity","100"));
}
SearchResults WallhavenClient::collection(const Json& source,int page,const fs::path& library) const {
  validateWallhavenSource(source);
  return parseWallhaven(get("collections/"+source.at("username").get<std::string>()+"/"+std::to_string(source.at("id").get<long long>()),
    {{"page",std::max(1,page)},{"purity",source.value("purity","100")}}),library,source.value("purity","100"));
}
Json WallhavenClient::collections(const std::string& user) const {
  if(!user.empty() && !username(user))throw std::runtime_error("Enter a Wallhaven username");
  if(user.empty() && key.empty() && !transport)throw std::runtime_error("Connect your Wallhaven account first");
  auto data=get(user.empty()?"collections":"collections/"+user).at("data");
  if(!data.is_array() || data.size()>1000)throw std::runtime_error("Unexpected collection response");
  for(auto& row:data) {
    if(!row.at("id").is_number_integer() || row.at("id").get<long long>()<=0 || !row.at("label").is_string())throw std::runtime_error("Invalid collection response");
    row={{"id",row.at("id")},{"label",row.at("label").get<std::string>().substr(0,128)},{"count",row.value("count",0)}};
  }
  return data;
}
Json WallhavenClient::details(const std::string& id) const {
  if(!std::regex_match(id,std::regex("[A-Za-z0-9]{6}")))throw std::runtime_error("Invalid wallpaper ID");
  const auto row=get("w/"+id).at("data");
  Json result{{"id",id},{"resolution",row.value("resolution","")},{"category",row.value("category","")},
    {"purity",row.value("purity","")},{"favorites",row.value("favorites",0)},{"views",row.value("views",0)},{"file_size",row.value("file_size",0)},
    {"uploader",{{"username",row.value("uploader",Json::object()).value("username","")}}},{"colors",Json::array()},{"tags",Json::array()}};
  for(const auto& color:row.value("colors",Json::array()))if(color.is_string() && std::regex_match(color.get<std::string>(),std::regex("#[A-Fa-f0-9]{6}")) && result["colors"].size()<8)result["colors"].push_back(color);
  for(const auto& tag:row.value("tags",Json::array()))if(tag.at("id").is_number_integer() && tag.at("name").is_string() && result["tags"].size()<100)result["tags"].push_back({{"id",tag.at("id")},{"name",tag.at("name").get<std::string>().substr(0,128)}});
  return result;
}
Json WallhavenClient::settings() const {return get("settings").at("data");}
}
