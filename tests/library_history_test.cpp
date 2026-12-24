#include "library.h"
#include "settings.h"
#include "history.h"
#include "buckets.h"
#include "event_hooks.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
template<class F> void rejects(F fn){bool rejected=false;try{fn();}catch(...){rejected=true;}check(rejected,"Invalid input accepted");}
int main() {
  char pattern[]="/tmp/ballpaper-library-history-XXXXXX";const fs::path root=mkdtemp(pattern);
  try {
    setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);setenv("XDG_STATE_HOME",(root/"state").c_str(),1);
    fs::create_directories(root/"library/nested");
    const auto a=root/"library/a.png",b=root/"library/nested/b.mp4",c=root/"library/c.jpg";
    std::ofstream(a)<<"a";std::ofstream(b)<<"bb";std::ofstream(c)<<"ccc";
    editLibraryAnnotation(a,{{"favorite",true},{"tags",{"Nature","blue","nature"}},{"notes","Quiet lake"}});
    editLibraryAnnotation(b,{{"tags",{"night"}},{"hidden",true}});
    check(libraryAnnotation(loadLibraryAnnotations(),a)["tags"].size()==2,"Tags were not deduplicated");
    check(filterLibrary(scanLibrary(root/"library"),Json::object()).size()==2,"Hidden wallpaper visible");
    auto found=filterLibrary(scanLibrary(root/"library"),{{"favorites",true},{"q","quiet lake"},{"tags",{"NATURE"}}});
    check(found.size()==1 && found[0].path==a,"Combined favourite/text/tag filters failed");
    found=filterLibrary(scanLibrary(root/"library"),{{"type","video"},{"show_hidden",true},{"folder",(root/"library/nested").string()}});
    check(found.size()==1 && found[0].path==b,"Hidden/type/folder filters failed");
    check(filterLibrary(scanLibrary(root/"library"),{{"folder",(root/"lib").string()}}).empty(),"Folder matching used string prefix");
    found=filterLibrary(scanLibrary(root/"library"),{{"sort","largest"}});check(found.front().path==c,"File-size sort failed");
    found=filterLibrary(scanLibrary(root/"library"),{{"sort","name-desc"}});check(found.front().path==c,"Reverse name sort failed");
    {
      std::vector<Item> many;for(int i=0;i<40;++i)many.push_back({"/w/"+std::to_string(i)+".png",std::to_string(i)});
      auto first=many,second=many;sortItems(first,"random");sortItems(second,"random");
      check(first.size()==many.size() && std::ranges::is_permutation(first,many,{},&Item::path,&Item::path),"Random order lost wallpapers");
      check(std::ranges::equal(first,second,{},&Item::path,&Item::path),"Random order changed between rescans");
      check(!std::ranges::equal(first,many,{},&Item::path,&Item::path),"Random order kept the input order");
      auto kept=many;sortItems(kept,"manual");check(std::ranges::equal(kept,many,{},&Item::path,&Item::path),"Manual order moved wallpapers");
    }
    rejects([]{validateLibraryFilter({{"sort","sideways"}});});
    check(clearedLibraryFilters({{"sort","random"},{"favorites",true},{"q","lake"},{"tags",{"blue"}}})==Json{{"sort","random"}},"Clearing filters lost the sort or kept a filter");
    check(clearedLibraryFilters({{"sort","manual"},{"type","video"}})==Json::object(),"Clearing filters kept the default sort");
    check(librarySortOrder()=="manual","Layer order without a saved Library sort");
    writeSettings(settingsPath("library-view.toml"),{{"sort","random"}});check(librarySortOrder()=="random","Layer did not follow the Library sort");
    writeSettings(settingsPath("library-view.toml"),{{"sort","sideways"}});check(librarySortOrder()=="manual","Invalid Library sort reached the layer");
    Item fixture{a.string(),"fixture"};fixture.metadata={{"width",3840},{"height",1600},{"duration",12.5},{"colour","#204060"}};
    check(matchesLibraryFilter(fixture,{{"orientation","ultrawide"},{"min_width",3000},{"max_duration",13},{"colour","#204060"},{"colour_distance",0}}),"Metadata bounds failed");
    check(!matchesLibraryFilter(fixture,{{"orientation","portrait"}}),"Portrait accepted landscape");
    check(!matchesLibraryFilter(fixture,{{"colour","#ffffff"},{"colour_distance",10}}),"Colour distance ignored");
    rejects([]{validateLibraryFilter({{"min_width",200},{"max_width",100}});});
    rejects([]{validateLibraryFilter({{"unknown",true}});});rejects([&]{editLibraryAnnotation(a,{{"favorite","yes"}});});
    changeBuckets({{"action","create"},{"name","Smart"}});
    auto config=changeBuckets({{"action","filter"},{"bucket","Smart"},{"filter",{{"favorites",true}}}});
    const auto id=bucketId(config,"Smart");found=bucketItems(config,id,root/"library");check(found.size()==1 && found[0].path==a,"Smart bucket did not filter library");
    config=changeBuckets({{"action","assign-output"},{"bucket",id},{"output","DP-2"}});
    check(effectiveBucket(config,Json::object(),"DP-2")==id && effectiveBucket(config,Json::object(),"DP-1")=="all","Display assignment leaked");
    config=changeBuckets({{"action","delete"},{"bucket",id}});check(!config["outputs"].contains("DP-2"),"Deleted bucket left display assignment");
    changeBuckets({{"action","create"},{"name","Manual"}});
    changeBuckets({{"action","add"},{"bucket","Manual"},{"paths",{a.string(),c.string()}}});
    changeBuckets({{"action","filter"},{"bucket","Manual"},{"filter",{{"sort","name"}}}});
    config=changeBuckets({{"action","reorder"},{"bucket","Manual"},{"paths",{c.string(),a.string()}}});
    found=bucketItems(config,bucketId(config,"Manual"),root/"library");check(found.size()==2 && found[0].path==c,"Manual order was overridden by filter sorting");
    rejects([&]{changeBuckets({{"action","reorder"},{"bucket","Manual"},{"paths",{a.string()}}});});
    Json state=Json::object();auto assign=[](const fs::path& p){return Json{{"path",p.string()},{"mode","cover"}};};
    recordHistory(state,"DP-1",assign(a),1);recordHistory(state,"DP-1",assign(a),2);
    check(outputHistory(state,"DP-1")["entries"].size()==1,"Duplicate history entry");
    recordHistory(state,"DP-1",assign(b),3);recordHistory(state,"DP-1",assign(c),4);
    auto previous=navigateHistory(state,"DP-1",-1);check(previous["path"]==b.string(),"Previous history entry incorrect");
    check(outputHistory(state,"DP-1")["cursor"]==2,"History changed before successful presentation");
    recordHistory(state,"DP-1",previous,5);check(outputHistory(state,"DP-1")["cursor"]==1,"History cursor not committed");
    auto next=navigateHistory(state,"DP-1",1);check(next["path"]==c.string(),"Forward history incorrect");
    recordHistory(state,"DP-1",assign(a),6);check(outputHistory(state,"DP-1")["entries"].size()==3,"History branch not truncated");
    fs::remove(b);check(navigateHistory(state,"DP-1",-1)["path"]==a.string(),"Missing history files not skipped");
    for(int i=0;i<100;++i)recordHistory(state,"DP-2",assign(i%2?a:c),i);
    check(outputHistory(state,"DP-2")["entries"].size()==64,"History was not bounded");validateHistory(state);
    rejects([&]{state["history"]["DP-1"]["cursor"]=100;validateHistory(state);});
    validateEventHooks({{"hooks",Json::array({{{"event","wallpaper"},{"argv",{"printf","{path}"}}}})}});
    rejects([]{validateEventHooks({{"hooks",Json::array({{{"event","wallpaper"},{"argv",Json::array()}}})}});});
    const auto hooksPath=settingsPath("hooks.toml");
    const std::string expected=R"(version = 1

[[hooks]]
event = "wallpaper"
argv = ["ballpaperctl", "backgrounds", "set", "lockscreen", "{path}"])";
    auto hookBytes=[&]{
      std::ifstream file(hooksPath,std::ios::binary);
      return std::string(std::istreambuf_iterator<char>(file),{});
    };
    const Json follow{{"event","wallpaper"},{"argv",{"ballpaperctl","backgrounds","set","lockscreen","{path}"}}};
    check(!lockScreenWallpaperHookEnabled() && !fs::exists(hooksPath),"Lock screen hook enabled by default");
    setLockScreenWallpaperHook(true);setLockScreenWallpaperHook(true);
    check(hookBytes()==expected,"Lock screen hook TOML must match the exact template");
    check(lockScreenWallpaperHookEnabled() && readSettings(hooksPath)==Json{{"version",1},{"hooks",Json::array({follow})}},"Incorrect or duplicate lock screen hook");
    setLockScreenWallpaperHook(false);
    check(!fs::exists(hooksPath),"Empty hooks file left behind");
    const Json other{{"event","stop"},{"argv",follow["argv"]}};
    const Json original{{"version",1},{"hooks",Json::array({other})}};
    writeSettings(hooksPath,original);
    check(!lockScreenWallpaperHookEnabled(),"Stop hook mistaken for wallpaper hook");
    setLockScreenWallpaperHook(true);
    check(readSettings(hooksPath)["hooks"]==Json::array({other,follow}),"Existing hook lost");
    check(hookBytes().ends_with(expected.substr(expected.find("[[hooks]]"))),"Lock screen hook formatting changed alongside other hooks");
    setLockScreenWallpaperHook(false);
    check(readSettings(hooksPath)==original,"Unrelated hook removed");
    for(const std::string custom:{
      "# my hooks\nversion = 1\n[[hooks]]\nevent = 'stop' # keep this\nargv = ['echo', 'done']\n",
      "hooks = [ { event='stop', argv=['echo'] } ] # inline\n",
      "hooks = [] # empty array\n",
      "# leave my comments alone\n"}) {
      writeFileAtomic(hooksPath,custom);
      setLockScreenWallpaperHook(true);
      check(lockScreenWallpaperHookEnabled(),"Custom file lost the lock screen hook");
      setLockScreenWallpaperHook(false);
      check(hookBytes()==custom,"Toggle changed unrelated text in hooks.toml");
    }
    const std::string legacy="version = 1\n[[hooks]]\nargv = ['ballpaperctl','backgrounds','set','lockscreen','{path}']\nevent = 'wallpaper'\n";
    writeFileAtomic(hooksPath,legacy+"# keep\n[[hooks]]\nevent='stop'\nargv=['echo']\n");
    setLockScreenWallpaperHook(false);
    check(hookBytes()=="version = 1\n# keep\n[[hooks]]\nevent='stop'\nargv=['echo']\n","Removing an older hook changed its neighbour");
    const Json full{{"version",1},{"hooks",Json(16,other)}};
    writeSettings(hooksPath,full);rejects([]{setLockScreenWallpaperHook(true);});
    check(readSettings(hooksPath)==full,"Full hook list overwritten");
    writeFileAtomic(hooksPath,"invalid = [");
    rejects([]{setLockScreenWallpaperHook(true);});
    rejects([]{setLockScreenWallpaperHook(false);});
    rejects([&]{readSettings(hooksPath);});
    fs::remove_all(root);std::cout<<"Library and history checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';fs::remove_all(root);return 1;}
}
