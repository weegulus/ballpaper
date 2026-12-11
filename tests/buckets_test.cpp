#include "buckets.h"
#include <fstream>
#include <iostream>
#include <set>
using namespace ballpaper;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main() {
  auto temp=(fs::temp_directory_path()/"ballpaper-buckets-XXXXXX").string();if(!mkdtemp(temp.data()))return 1;
  setenv("XDG_CONFIG_HOME",temp.c_str(),1);int result=0;
  try {
    const fs::path a=fs::path(temp)/"a.png",b=fs::path(temp)/"b.png",c=fs::path(temp)/"c.png";
    for(const auto& path:{a,b,c})std::ofstream(path)<<"test";
    require(loadBuckets()==defaultBuckets(),"Missing bucket config did not use catch-all");
    require(!sameWallpaperOnOutputs(loadBuckets()),"Shared schedule was enabled by default");
    auto oldConfig=defaultBuckets();oldConfig.erase("same_wallpaper_on_outputs");
    validateBuckets(oldConfig);require(!sameWallpaperOnOutputs(oldConfig),"Legacy config enabled shared scheduling");
    const auto folder=fs::path(temp)/"sorted wallpapers",nested=folder/"nested",empty=fs::path(temp)/"empty";
    fs::create_directories(nested);fs::create_directories(empty);
    const auto image=folder/"one.PNG",video=nested/"two.mp4",later=nested/"later.webp";
    for(const auto& path:{image,video,nested/"notes.txt"})std::ofstream(path)<<"test";
    auto folderConfig=changeBuckets({{"action","create"},{"name","Folders"}});
    const auto folderId=bucketId(folderConfig,"Folders");
    changeBuckets({{"action","add"},{"bucket",folderId},{"paths",{image.string()}}});
    folderConfig=changeBuckets({{"action","add-folder"},{"bucket",folderId},{"paths",{folder.string(),nested.string(),folder.string(),empty.string()}}});
    require(folderConfig["buckets"][folderId]["folders"].size()==3,"Duplicate folder link accepted");
    require(bucketItems(loadBuckets(),folderId,temp).size()==2,"Recursive folders, supported media or overlapping sources failed");
    std::ofstream(later)<<"test";
    require(bucketItems(loadBuckets(),folderId,temp).size()==3,"Linked folder did not pick up new wallpaper");
    fs::remove(video);
    require(bucketItems(loadBuckets(),folderId,temp).size()==2,"Removed folder wallpaper remained playable");
    const auto beforeFolders=loadBuckets();
    for(const auto& paths:{Json::array({folder.string(),(fs::path(temp)/"missing").string()}),Json::array({image.string()})}) {
      bool rejected=false;try{changeBuckets({{"action","add-folder"},{"bucket",folderId},{"paths",paths}});}catch(...){rejected=true;}
      require(rejected && loadBuckets()==beforeFolders,"Invalid folder selection partially changed the bucket");
    }
    for(const auto& folders:{Json::array({"relative"}),Json::array({folder.string(),folder.string()}),Json("invalid")}) {
      auto invalid=beforeFolders;invalid["buckets"][folderId]["folders"]=folders;
      bool rejected=false;try{validateBuckets(invalid);}catch(...){rejected=true;}
      require(rejected,"Invalid folder configuration accepted");
    }
    auto invalidAll=beforeFolders;invalidAll["buckets"]["all"]["folders"]={folder.string()};
    bool rejectedAll=false;try{validateBuckets(invalidAll);}catch(...){rejectedAll=true;}
    require(rejectedAll,"Catch-all accepted custom folders");
    fs::rename(nested,folder/"moved");
    require(bucketItems(loadBuckets(),folderId,temp).size()==2,"Unavailable linked subfolder broke remaining sources");
    folderConfig=changeBuckets({{"action","remove-folder"},{"bucket",folderId},{"paths",{folder.string(),nested.string(),empty.string()}}});
    require(bucketItems(folderConfig,folderId,temp).size()==1 && fs::exists(folder/"moved/later.webp"),"Unlinking a folder removed files or explicit membership");
    std::atomic_bool cancelled=false;
    require(bucketItems(beforeFolders,folderId,temp,&cancelled).empty(),"Cancelled folder scan continued");
    changeBuckets({{"action","create"},{"name","Nature"}});
    auto config=changeBuckets({{"action","create"},{"name","Quiet"}});
    const auto nature=bucketId(config,"Nature"),quiet=bucketId(config,"quiet");
    changeBuckets({{"action","add"},{"bucket",nature},{"paths",{a.string(),b.string(),a.string()}}});
    config=changeBuckets({{"action","add"},{"bucket",quiet},{"paths",{a.string(),c.string()}}});
    require(config["buckets"][nature]["members"].size()==2,"Duplicate membership accepted");
    require(bucketItems(config,quiet,temp).size()==2,"Overlapping membership lost");
    config=changeBuckets({{"action","remove"},{"bucket",nature},{"paths",{a.string()}}});
    require(bucketItems(config,nature,temp).size()==1 && bucketItems(config,quiet,temp).size()==2 && fs::exists(a),"Removing membership altered another bucket or file");
    const auto key=workspaceKey({{"named",true},{"name","work"},{"output","DP-1"},{"index",2}});
    require(key==workspaceKey({{"named",true},{"name","work"},{"output","DP-2"},{"index",1}}),"Named workspace identity changed on move");
    const auto anonymous=workspaceKey({{"named",false},{"id","ws-4"},{"session","test-session"},{"output","DP-1"},{"index",2}});
    require(anonymous==workspaceKey({{"named",false},{"id","ws-4"},{"session","test-session"},{"output","DP-2"},{"index",1}}),"Anonymous workspace assignment followed output/index instead of stable ID");
    require(anonymous!=workspaceKey({{"named",false},{"id","ws-4"},{"session","new-session"},{"output","DP-1"},{"index",2}}),"A reused ID inherited another compositor session's assignment");
    require(workspaceKey({{"named",false},{"output",nullptr},{"index",nullptr}}).empty(),"Detached unnamed workspace gained a selector");
    config=changeBuckets({{"action","assign"},{"workspace",key},{"bucket",quiet}});
    require(!workspaceWallpapersEnabled(config) && effectiveBucket(config,{{"named",true},{"name","work"}})=="all","Workspace wallpapers were not opt-in");
    auto legacy=config;legacy.erase("workspace_wallpapers_enabled");
    require(!workspaceWallpapersEnabled(legacy),"Legacy config silently enabled workspace routing");
    config=changeBuckets({{"action","workspace-enabled"},{"enabled",true}});
    require(effectiveBucket(config,{{"named",true},{"name","work"}})==quiet,"Workspace bucket ignored");
    const auto sharedBindings=config["workspaces"];
    config=changeBuckets({{"action","same-wallpaper"},{"enabled",true}});
    require(sameWallpaperOnOutputs(config) && effectiveBucket(config,{{"named",true},{"name","work"}})=="all" && layerBucket(config,"DP-1")=="all","Shared schedule did not use the active bucket");
    config=changeBuckets({{"action","same-wallpaper"},{"enabled",false}});
    require(config["workspaces"]==sharedBindings && effectiveBucket(config,{{"named",true},{"name","work"}})==quiet,"Shared schedule lost workspace assignments");
    const auto bindings=config["workspaces"];
    config=changeBuckets({{"action","workspace-enabled"},{"enabled",false}});
    require(effectiveBucket(config,{{"named",true},{"name","work"}})=="all" && config["workspaces"]==bindings,"Disabling lost assignments or kept routing");
    require(layerBucket(config,"DP-1")=="all","Disabled layer picker still routed by workspace");
    config=changeBuckets({{"action","workspace-enabled"},{"enabled",true}});
    changeBuckets({{"action","activate"},{"bucket",quiet}});
    config=changeBuckets({{"action","rotation"},{"bucket",quiet},{"seconds",3600},{"order","name-desc"}});
    const auto descending=bucketItems(config,quiet,temp);require(descending.front().path==c.string(),"Reverse name order ignored");
    fs::remove(c);require(bucketItems(config,quiet,temp).size()==1,"Missing file remained playable");
    require(bucketPickerView(config,nature,"depth")=="depth","Legacy bucket did not inherit global style");
    changeBuckets({{"action","picker"},{"bucket",nature},{"view","fan"}});
    changeBuckets({{"action","picker"},{"bucket",quiet},{"view","wall"}});
    config=loadBuckets();
    require(bucketPickerView(config,nature,"depth")=="fan" && bucketPickerView(config,quiet,"depth")=="wall","Bucket picker styles did not persist independently");
    config=changeBuckets({{"action","picker"},{"bucket",quiet},{"view","default"}});
    require(bucketPickerView(config,quiet,"hex")=="hex","Default style did not restore inheritance");
    changeBuckets({{"action","workspace-transition"},{"milliseconds",1250}});
    require(loadBuckets()["workspace_transition_ms"]==1250,"Workspace duration did not persist");
    changeBuckets({{"action","workspace-transition"},{"milliseconds",0}});
    require(loadBuckets()["workspace_transition_ms"]==0,"Instant workspace arrival rejected");
    config=changeBuckets({{"action","rotation"},{"bucket",nature},{"seconds",900},{"max_seconds",5400}});
    auto range=config["buckets"][nature];
    require(rotationEnabled(range) && range["interval_max_seconds"]==5400,"Random interval did not persist");
    std::mt19937 random(42);Json timer=Json::object();
    const int delay=rotationInterval(range,timer,random);
    require(delay>=900 && delay<=5400,"Random wait escaped its range");
    const auto afterDraw=random;
    for(int tick=0;tick<100;++tick)require(rotationInterval(range,timer,random)==delay,"Polling redrew the random wait");
    require(random==afterDraw,"Polling consumed random state");
    auto restoredTimer=Json::parse(timer.dump());std::mt19937 restarted(123);
    require(rotationInterval(range,restoredTimer,restarted)==delay,"Restart lost the chosen wait");
    std::set<int> waits;
    for(int cycle=0;cycle<30;++cycle){Json fresh;waits.insert(rotationInterval(range,fresh,random));}
    require(waits.size()>1,"Random cycles always chose the same wait");
    range["interval_seconds"]=10;range["interval_max_seconds"]=20;
    require(rotationInterval(range,timer,random)>=10 && timer["seconds"]<=20,"Range edit reused an obsolete draw");
    config=changeBuckets({{"action","rotation"},{"bucket",nature},{"enabled",false}});
    require(!rotationEnabled(config["buckets"][nature]) && config["buckets"][nature]["interval_seconds"]==900,"Disabling erased the interval");
    config=changeBuckets({{"action","rotation"},{"bucket",nature},{"order","name"},{"enabled",true}});
    require(rotationEnabled(config["buckets"][nature]) && config["buckets"][nature]["interval_max_seconds"]==5400,"Order or enable edit erased the range");
    config=changeBuckets({{"action","rotation"},{"bucket",nature},{"seconds",60}});
    require(config["buckets"][nature]["interval_max_seconds"]==60 && rotationInterval(config["buckets"][nature],timer,random)==60,"Legacy fixed interval did not replace a range");
    require(durationLabel(5405)=="1 h 30 min 5 sec" && durationLabel(86400)=="1 d","Mixed duration label is misleading");
    const auto before=loadBuckets();
    for(const auto& op:{Json{{"action","rotation"},{"bucket",quiet},{"seconds",-1}},
      Json{{"action","rotation"},{"bucket",quiet},{"seconds",1},{"order","bad"}},
      Json{{"action","rotation"},{"bucket",quiet},{"seconds",60},{"max_seconds",30}},
      Json{{"action","rotation"},{"bucket",quiet},{"seconds",0},{"max_seconds",60}},
      Json{{"action","rotation"},{"bucket",quiet},{"seconds",60},{"max_seconds",31536001}},
      Json{{"action","rotation"},{"bucket",quiet},{"seconds",60},{"max_seconds",60.5}},
      Json{{"action","rotation"},{"bucket",quiet},{"enabled","yes"}},
      Json{{"action","picker"},{"bucket",quiet},{"view","bad"}},
      Json{{"action","workspace-transition"},{"milliseconds",-1}},
      Json{{"action","workspace-transition"},{"milliseconds",5001}},
      Json{{"action","workspace-transition"},{"milliseconds",1.5}},
      Json{{"action","workspace-enabled"},{"enabled","yes"}},
      Json{{"action","same-wallpaper"},{"enabled","yes"}},
      Json{{"action","create"},{"name","QUIET"}},Json{{"action","delete"},{"bucket","all"}}}) {
      bool rejected=false;try{changeBuckets(op);}catch(...){rejected=true;}
      require(rejected && loadBuckets()==before,"Invalid operation replaced valid configuration");
    }
    config=changeBuckets({{"action","delete"},{"bucket",quiet}});
    require(config["active_bucket"]=="all" && !config["workspaces"].contains(key) && fs::exists(a),"Deleting bucket left dangling references or removed files");
    RotationSequence shuffle;std::vector<Item> items{{"a","A"},{"b","B"},{"c","C"}};std::string previous;
    for(int cycle=0;cycle<10;++cycle) {
      std::set<std::string> seen;
      for(int i=0;i<3;++i){const auto next=shuffle.next(items,"shuffle",previous);require(next!=previous,"Shuffle repeated adjacent wallpapers");seen.insert(next);previous=next;}
      require(seen.size()==3,"Shuffle repeated before exhausting the bucket");
    }
    RotationSequence ordered;require(ordered.next(items,"name","c")=="a","Ordered rotation did not wrap");
    require(ordered.next({},"shuffle","").empty(),"Empty bucket selected a wallpaper");
    require(ordered.next({{"only","Only"}},"shuffle","only")=="only","Single-image bucket failed");
    std::cout<<"Bucket membership, assignments, persistence and rotation sequences passed\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';result=1;}
  fs::remove_all(temp);return result;
}
