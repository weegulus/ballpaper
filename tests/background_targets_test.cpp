#include "background_targets.h"
#include "background_schedule.h"
#include "decoder.h"
#include "event_hooks.h"
#include "greeter_publish.h"
#include <cairo.h>
#include <png.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
using namespace ballpaper;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
template<class F> void fails(F task){bool failed=false;try{task();}catch(const std::exception&){failed=true;}check(failed,"Expected failure");}
std::string bytes(const fs::path& path){std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
void adjustedLockImage(const fs::path& root) {
  const auto source=root/"alpha.png";
  png_image fixture{};fixture.version=PNG_IMAGE_VERSION;
  fixture.width=17;fixture.height=9;fixture.format=PNG_FORMAT_RGBA;
  std::vector<std::uint8_t> pixels(PNG_IMAGE_SIZE(fixture),255);
  for(std::size_t i=0;i<pixels.size();i+=4) {
    pixels[i]=i%251;pixels[i+1]=(i*7)%255;pixels[i+2]=(i*11)%253;
  }
  pixels[pixels.size()-5]=0;pixels.back()=127;
  check(png_image_write_to_file(&fixture,source.c_str(),0,pixels.data(),0,nullptr),"Cannot write alpha fixture");
  const auto original=bytes(source);
  const ImageAdjustments settings{37,118,93,107,{{"warm",22},{"blur",40},{"vignette",35}}};
  saveImageAdjustments(source,settings);
  adjustImagePixels(pixels,settings,fixture.width,fixture.height);
  std::atomic_bool alive=true;
  const auto output=exportBackgroundImage(source,"lockscreen",alive);
  const auto loaded=RasterDecoder{}.loadFile(output.string(),0,false);
  check(loaded && loaded->width==17 && loaded->height==9 && loaded->rgba==pixels,
        "Lock export changed saved effects, RGB or alpha");
  fails([&]{exportAdjustedImage(source,output,{});});
  check(bytes(source)==original && loadImageAdjustments(source)==settings,"Export modified the source or edits");
}
void hookBurst(const fs::path& root) {
  // Use this executable as a gate-controlled ballpaperctl, with the real Child supervisor.
  fs::create_symlink(fs::read_symlink("/proc/self/exe"),root/"ballpaperctl");
  setenv("PATH",root.c_str(),1);
  setLockScreenWallpaperHook(true);
  EventHooks hooks;
  const auto gate=root/"release",log=root/"calls";
  const auto wait=[&](auto done) {
    for(int n=0;n<500;++n) {
      hooks.tick();
      if(done())return;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    throw std::runtime_error("Timed out waiting for wallpaper hook");
  };
  const auto emit=[&](const std::string& name){hooks.emit("wallpaper","DP-1",{{"path",(root/name).string()}});};
  emit("first");
  wait([&]{return bytes(log)=="first\n";});
  for(int i=0;i<12;++i)emit(std::to_string(i));
  emit("last");
  check(hooks.status()["running"]==1 && hooks.status()["lockscreen_pending"]==true,"Burst launched duplicate workers");
  std::ofstream(gate).close();
  wait([&]{return hooks.status()["running"]==0;});
  check(bytes(log)=="first\nlast\n" && hooks.status()["error"]=="","Failed to coalesce lock updates");
  fs::remove(gate);
  emit("again");
  wait([&]{return bytes(log).ends_with("again\n");});
  emit("cancelled");
  setLockScreenWallpaperHook(false);
  std::ofstream(gate).close();
  wait([&]{return hooks.status()["running"]==0;});
  check(bytes(log).ends_with("again\n"),"Disabled hook applied a pending update");
}
int main(int argc,char** argv) {
  if(argc==5 && std::string(argv[1])=="backgrounds" && std::string(argv[2])=="set" && std::string(argv[3])=="lockscreen") {
    const fs::path path=argv[4];
    std::ofstream(path.parent_path()/"calls",std::ios::app)<<path.filename().string()<<'\n';
    while(!fs::exists(path.parent_path()/"release"))std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return 0;
  }
  if(argc==2 && std::string(argv[1])=="--fail-refresh")return 2;
  if(argc==6 && std::string(argv[1])=="--capture-refresh") {
    std::ofstream(argv[2])<<Json({argv[3],argv[4],argv[5]}).dump();return 0;
  }
  char temporary[]="/tmp/ballpaper-backgrounds-XXXXXX";const auto* dir=mkdtemp(temporary);if(!dir)return 1;
  const fs::path root=dir;
  struct Cleanup {fs::path path;~Cleanup(){fs::remove_all(path);}} cleanup{root};
  try {
    setenv("XDG_RUNTIME_DIR",root.c_str(),1);
    setenv("XDG_STATE_HOME",(root/"state").c_str(),1);setenv("XDG_CONFIG_HOME",(root/"config").c_str(),1);
    setenv("XDG_CACHE_HOME",(root/"cache").c_str(),1);
    const auto source=root/"image ' $ strange.png";
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_RGB24,32,20);auto* cr=cairo_create(surface);
    cairo_set_source_rgb(cr,1,0,0);cairo_paint(cr);check(cairo_surface_write_to_png(surface,source.c_str())==CAIRO_STATUS_SUCCESS,"Fixture failed");
    cairo_destroy(cr);cairo_surface_destroy(surface);
    std::atomic_bool alive=true;
    check(!backgroundTargetsStatus()["lockscreen"]["enabled"],"Targets must be opt-in");
    fails([&]{setBackgroundImage(source,"lockscreen",alive);});
    fails([&]{configureBackgroundTarget("lockscreen",true);});
    fails([&]{configureBackgroundAutomation("lockscreen",true);});
    Json rule{{"target","lockscreen"},{"bucket","bucket-1"},{"cadence","unlock"}};
    Json saved{{"rule",rule},{"day",1},{"session","a"},{"changed_at",10}};
    check(!backgroundDue(rule,saved,1000,2,"b",false) && backgroundDue(rule,saved,10,1,"a",true),"Unlock cadence followed time");
    rule["cadence"]="daily";saved["rule"]=rule;
    check(!backgroundDue(rule,saved,99999,1,"b",true) && backgroundDue(rule,saved,11,2,"a",false),"Daily cadence ignored local date");
    rule["target"]="greeter";rule["cadence"]="session";saved["rule"]=rule;
    check(!backgroundDue(rule,saved,99999,2,"a",true) && backgroundDue(rule,saved,11,1,"b",false),"Session cadence followed timer");
    rule.erase("cadence");rule["interval_seconds"]=15;saved["rule"]=rule;
    check(!backgroundDue(rule,saved,24,1,"a",false) && backgroundDue(rule,saved,25,1,"a",false),"Screen repeat timing failed");
    check(backgroundDue(rule,Json::object(),10,1,"a",false),"First image was not prepared on entry");
    configureBackgroundConsumer("lockscreen","custom");
    configureBackgroundTarget("lockscreen",true);
    check(!backgroundTargetsStatus()["lockscreen"]["automatic"],"Manual enable started automatic updates");
    configureBackgroundAutomation("lockscreen",true);
    check(backgroundTargetsStatus()["lockscreen"]["automatic"],"Automatic opt-in failed");
    adjustedLockImage(root);
    const auto copied=exportBackgroundImage(source,"lockscreen",alive);
    check(bytes(copied)==bytes(source),"Unadjusted lock image was re-encoded");
    check(!fs::equivalent(copied,source),"Lock image must not alias the source");
    saveImageAdjustments(source,{.hue=120,.enabled=false});
    check(bytes(exportBackgroundImage(source,"lockscreen",alive))==bytes(source),"Disabled edits re-encoded the lock image");
    const auto truncatedSource=root/"truncated.png";
    std::ofstream(truncatedSource,std::ios::binary)<<bytes(source).substr(0,48);
    fails([&]{copyLockScreenPng(truncatedSource,root/"staged.png");});
    check(!fs::exists(root/"staged.png"),"Rejected copy left a partial file");
    saveImageAdjustments(source,{120});
    const auto result=setBackgroundImage(source,"lockscreen",alive);
    const fs::path image=result["image"].get<std::string>();
    RasterDecoder decoder;auto loaded=decoder.loadFile(image.string(),0,false);
    check(loaded && loaded->width==32 && loaded->height==20,"Export did not decode");
    check(loaded->rgba[1]>240 && loaded->rgba[0]<10,"Saved adjustments were not exported");
    const auto previous=bytes(image);
    const auto bad=root/"bad.png";std::ofstream(bad)<<"not an image";
    fails([&]{setBackgroundImage(bad,"lockscreen",alive);});
    check(bytes(image)==previous,"Failed decode replaced lock wallpaper");
    alive=false;fails([&]{setBackgroundImage(source,"lockscreen",alive);});alive=true;
    check(bytes(image)==previous,"Cancellation changed lock wallpaper");
    exportBackgroundImage(source,"lockscreen",alive,false);
    check(bytes(image)==bytes(source),"Unadjusted export changed the original PNG");
    loaded=decoder.loadFile(image.string(),0,false);
    check(loaded && loaded->rgba[0]>240 && loaded->rgba[1]<10,"Portal export inherited saved image edits");
    const auto executable=fs::read_symlink("/proc/self/exe").string();
    const auto capture=root/"refresh.json";
    configureBackgroundRefresh({executable,"--capture-refresh",capture.string(),"{image}","{image:toml}","' $ untouched"});
    setBackgroundImage(source,"lockscreen",alive);
    auto args=Json::parse(bytes(capture));const fs::path snapshot=args[0].get<std::string>();
    check(snapshot!=image && bytes(snapshot)==bytes(image),"Refresh did not receive durable snapshot");
    check(args[1]==Json(snapshot.string()).dump() && args[2]=="' $ untouched","Refresh argument substitution failed");
    // Exercise the same prepared-image route used by portal requests.
    {PreparedBackground prepared(source,"lockscreen",alive,false);prepared.refreshConsumer(alive);prepared.commit();}
    args=Json::parse(bytes(capture));
    check(args[0]!=snapshot.string() && fs::is_regular_file(snapshot),"New image did not get a new durable cache key");
    const auto beforeRefreshFailure=bytes(image);
    configureBackgroundRefresh({executable,"--fail-refresh"});
    fails([&]{setBackgroundImage(source,"lockscreen",alive);});
    check(bytes(image)==beforeRefreshFailure,"Failed refresh replaced stable image");
    configureBackgroundRefresh({});
    configureBackgroundConsumer("lockscreen","noctalia");
    check(!backgroundTargetsStatus()["lockscreen"]["automatic"],"Consumer change retained automatic consent");
    check(!backgroundTargetsStatus()["lockscreen"]["enabled"],"Changing consumers must require setup confirmation");
    fails([&]{configureBackgroundTarget("lockscreen",true);});
    check(backgroundSetup("noctalia").find("blurred_desktop false")!=std::string::npos &&
          backgroundSetup("noctalia").find("refresh-command")!=std::string::npos,"Noctalia guide lacks setup steps");
    configureBackgroundConsumer("lockscreen","custom");configureBackgroundTarget("lockscreen",true);
    for(const auto* name:{"swaylock","hyprlock","regreet","sddm","noctalia","noctalia-greeter"})check(!backgroundSetup(name).empty(),"Missing setup adapter");
    fails([&]{backgroundSetup("unknown");});fails([&]{configureBackgroundTarget("desktop",true);});
    const auto system=root/"system";fs::create_directory(system);fs::permissions(system,fs::perms::owner_all);
    const auto shared=system/"shared";
    setupGreeterDirectory(shared,getuid());
    setupGreeterDirectory(shared,getuid()); // Setup is repeatable without broadening access.
    const auto userDirectory=shared/("user-"+std::to_string(getuid()));
    publishGreeterPng(image,userDirectory,getuid());
    check(bytes(userDirectory/"greeter.png")==bytes(image),"Unprivileged publication after setup failed");
    exportBackgroundImage(source,"lockscreen",alive,true);
    publishGreeterPng(image,userDirectory,getuid());
    check(bytes(userDirectory/"greeter.png")==bytes(image),"Repeated publication after setup failed");
    fs::remove(userDirectory/"greeter.png");fs::remove(userDirectory/".publish.lock");fs::remove(userDirectory);
    fs::create_directory_symlink(root,userDirectory);
    fails([&]{setupGreeterDirectory(shared,getuid());});
    check(fs::is_symlink(userDirectory),"Setup followed or replaced an unsafe directory");
    const auto destination=system/"ballpaper";
    publishGreeterPng(image,destination,getuid());
    const auto published=bytes(destination/"greeter.png");check(published==bytes(image),"Published image differs");
    struct stat info{};stat((destination/"greeter.png").c_str(),&info);check((info.st_mode&0777)==0644,"Greeter image is not readable before login");
    fs::create_symlink(image,root/"link.png");
    fails([&]{publishGreeterPng(root/"link.png",destination,getuid());});
    fails([&]{publishGreeterPng(image,destination,getuid()+1);});
    fails([&]{publishGreeterPng(bad,destination,getuid());});
    auto truncated=published.substr(0,published.size()-3);std::ofstream(bad,std::ios::binary)<<truncated;
    fails([&]{publishGreeterPng(bad,destination,getuid());});
    check(bytes(destination/"greeter.png")==published,"Rejected publication changed existing background");
    fs::create_directory_symlink(destination,system/"redirect");
    fails([&]{publishGreeterPng(image,system/"redirect",getuid());});
    fs::remove(destination/"greeter.png");fs::create_symlink(source,destination/"greeter.png");
    fails([&]{publishGreeterPng(image,destination,getuid());});
    configureBackgroundTarget("lockscreen",false);fails([&]{requireBackgroundTarget("lockscreen");});
    hookBurst(root);
    std::cout<<"Portable background export and greeter publication checks passed\n";return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
