#include "online.h"
#include "wallhaven_sync.h"
#include "wallhaven_keyring.h"
#include "settings.h"
#include "buckets.h"
#include <fstream>
#include <iostream>
#include <sys/stat.h>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
template<class F> void rejects(F run){bool rejected=false;try{run();}catch(...){rejected=true;}require(rejected,"Invalid input accepted");}
Json wallpaper(const std::string& id,const std::string& purity="sfw") {
  return {{"id",id},{"purity",purity},{"resolution","1920x1080"},{"path","https://w.wallhaven.cc/full/ab/wallhaven-"+id+".jpg"},
    {"thumbs",{{"large","https://th.wallhaven.cc/lg/ab/"+id+".jpg"}}},{"source","https://example.com/artist"},{"colors",{"#000000"}}};
}
Json listing(Json rows,int page=1,int pages=1){return {{"data",rows},{"meta",{{"current_page",page},{"last_page",pages},{"total",2},{"seed","abc123"}}}};}
int main(int argc,char** argv) {
  std::string temp=(fs::temp_directory_path()/"ballpaper-wallhaven-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",(temp+"/config").c_str(),1);setenv("XDG_STATE_HOME",(temp+"/state").c_str(),1);setenv("XDG_CACHE_HOME",(temp+"/cache").c_str(),1);
  int result=0;
  try {
    const auto library=fs::path(temp)/"library";fs::create_directories(library);
    auto settings=loadWallhavenSettings();auto filters=defaultWallhavenSearch();filters["q"]="+nature -city @artist";filters["sorting"]="random";
    settings["filters"]=filters;settings["searches"]=Json::array({{{"name","Nature \"quiet\""},{"filters",filters}}});
    saveWallhavenSettings(settings);require(loadWallhavenSettings()==settings,"TOML settings did not round-trip");
    require(!fs::exists(configDirectory()/"wallhaven.json"),"Created JSON settings");
    struct stat st{};stat((configDirectory()/"wallhaven.toml").c_str(),&st);require((st.st_mode&0777)==0600,"Settings permissions too broad");
    auto invalid=settings;invalid["api_key"]="never-store-this";rejects([&]{saveWallhavenSettings(invalid);});
    require(loadWallhavenSettings()==settings,"Rejected secret changed settings");
    for(const auto& f:std::vector<Json>{{{"apikey","bad"}},{{"categories","000"}},{{"purity","100&apikey=bad"}},{{"sorting","nope"}},{{"seed","bad"}},{{"atleast","../file"}}})rejects([&]{validateWallhavenSearch(f);});
    auto source=wallhavenCollectionLink("https://wallhaven.cc/user/some-user/favorites/42");require(source["id"]==42 && source["username"]=="some-user","Collection URL failed");
    require(wallhavenCollectionLink("https://wallhaven.cc/api/v1/collections/some-user/42")["id"]==42,"API URL failed");
    rejects([&]{wallhavenCollectionLink("https://wallhaven.cc.evil.test/user/a/favorites/1");});
    rejects([&]{wallhavenCollectionLink("https://wallhaven.cc/user/a/favorites/1?apikey=secret");});
    auto results=parseWallhaven(listing(Json::array({wallpaper("abc123"),wallpaper("abc124","nsfw")})),library);
    require(results.items.size()==1 && results.items[0].metadata.contains("favorites"),"SFW filtering or metadata failed");
    require(parseWallhaven(listing(Json::array({wallpaper("abc124","nsfw")})),library,"111").items.size()==1,"Explicit rating filter failed");
    Json received;std::string endpoint;
    WallhavenClient client("",nullptr,[&](const auto& path,const auto& params){endpoint=path;received=params;return listing(Json::array({wallpaper("abc123")}));});
    client.search(filters,2,library);require(received["page"]==2 && received["q"]==filters["q"] && endpoint=="search","Search filters lost");
    client.collection(source,3,library);require(endpoint=="collections/some-user/42" && received==Json({{"page",3},{"purity","100"}}),"Collection used unsupported filters");
    auto bad=source;bad["username"]="../settings";rejects([&]{client.collection(bad,1,library);});
    auto searches=Json{{"kind","search"},{"label","Nature"},{"filters",filters},{"limit",24}};
    int requests=0;
    WallhavenClient pages("",nullptr,[&](const auto&,const auto& params){
      ++requests;const int page=params.at("page");if(page==2)require(params["seed"]=="abc123","Random seed lost across pages");
      return listing(Json::array({wallpaper(page==1?"abc123":"abc124")}),page,2);
    });
    auto download=[](const Item& item){fs::create_directories(fs::path(item.path).parent_path());std::ofstream(item.path)<<"cached";return fs::path(item.path);};
    syncWallhavenSource(searches,library,pages,nullptr,download);
    require(requests==2 && wallhavenSourceItems(searches).size()==2,"Source did not cache both pages");
    auto config=changeBuckets({{"action","create"},{"name","Linked"}});const auto bucket=bucketId(config,"Linked");
    config=changeBuckets({{"action","link-wallhaven"},{"bucket",bucket},{"source",searches}});
    require(bucketItems(config,bucket,library).size()==2,"Bucket did not consume cached source");
    config=changeBuckets({{"action","add"},{"bucket",bucket},{"paths",Json::array({wallhavenSourceItems(searches)[0].path})}});
    require(bucketItems(config,bucket,library).size()==2,"Local/source overlap duplicated wallpapers");
    WallhavenClient failure("",nullptr,[](const auto&,const auto&)->Json{throw std::runtime_error("Offline");});
    rejects([&]{syncWallhavenSource(searches,library,failure,nullptr,download);});
    require(wallhavenSourceItems(searches).size()==2 && wallhavenSourceStatus(searches)["error"]=="Offline","Failed sync lost cached wallpapers");
    syncWallhavenSource(searches,library,client,nullptr,download);
    require(wallhavenSourceItems(searches).size()==1 && fs::exists(library/"Wallhaven/wallhaven-abc124.jpg"),"Refresh did not update membership without deleting originals");
    config=changeBuckets({{"action","unlink-wallhaven"},{"bucket",bucket},{"source",searches}});
    require(config["buckets"][bucket]["wallhaven"].empty() && fs::exists(library/"Wallhaven/wallhaven-abc123.jpg"),"Unlink removed files");
    // A missing keyring fails closed; no credential file or plaintext fallback.
    if(argc==2 && std::string(argv[1])=="--keyring") {
      require(std::getenv("BALLPAPER_TEST_KEYRING")!=nullptr,"Use the isolated keyring test runner");
      const std::string dummy="BallpaperIsolatedTestKey123";
      storeWallhavenApiKey("ballpaper-test",dummy);
      auto account=settings;account["connected"]=true;account["username"]="ballpaper-test";saveWallhavenSettings(account);
      require(wallhavenApiKey()==dummy,"Keyring lookup did not return stored key");
      std::ifstream input(configDirectory()/"wallhaven.toml");const std::string contents((std::istreambuf_iterator<char>(input)),{});
      require(contents.find(dummy)==std::string::npos,"Key leaked into TOML settings");
      removeWallhavenApiKey("ballpaper-test");rejects([&]{wallhavenApiKey();});
    } else {
      setenv("DBUS_SESSION_BUS_ADDRESS","unix:path=/nonexistent",1);
      rejects([&]{storeWallhavenApiKey("test-user","abc123");});
      require(!fs::exists(configDirectory()/"wallhaven.json") && loadWallhavenSettings()==settings,"Keyring failure changed config");
    }
    std::cout<<"Wallhaven TOML, credential rejection, filters, collections, metadata, linked-source sync and offline retention passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
