#include "event_hooks.h"
#include "settings.h"
#include <algorithm>
#include <fstream>
#include <toml++/toml.hpp>
namespace ballpaper {
namespace {
constexpr std::size_t maxEventHooks=16, maxRunningHooks=8;
const Json lockScreenHook{{"event","wallpaper"},{"argv",{"ballpaperctl","backgrounds","set","lockscreen","{path}"}}};
// Keep this block literal. The general TOML formatter sorts keys and chooses its own quotes.
const std::string lockScreenHookToml=R"([[hooks]]
event = "wallpaper"
argv = ["ballpaperctl", "backgrounds", "set", "lockscreen", "{path}"])";
bool isLockScreenHook(const Json& hook) {
  return hook.at("event")==lockScreenHook.at("event") && hook.at("argv")==lockScreenHook.at("argv");
}
// toml++ positions count Unicode characters, while string edits use byte offsets.
std::size_t offset(const std::string& text,toml::source_position pos) {
  std::size_t i=text.starts_with("\xef\xbb\xbf")?3:0;
  for(unsigned line=1;line<pos.line;++line) {
    const auto next=text.find('\n',i);
    if(next==std::string::npos)throw std::runtime_error("Invalid hook source position");
    i=next+1;
  }
  for(unsigned column=1;column<pos.column;++column) {
    ++i;
    while(i<text.size() && (text[i]&0xc0)==0x80)++i;
  }
  return i;
}
void removeHook(std::string& text,const toml::table& hook) {
  const auto begin=offset(text,hook.source().begin);
  if(hook.is_inline()) {
    auto end=offset(text,hook.source().end);
    // A trailing comma after the previous item is valid TOML.
    const auto comma=text.find_first_not_of(" \t",end);
    if(comma!=std::string::npos && text[comma]==',')end=comma+1;
    text.erase(begin,end-begin);
    return;
  }
  if(begin>=2 && std::string_view(text).substr(begin-2)=="\n\n"+lockScreenHookToml) {
    text.resize(begin-2);
    return;
  }
  const auto last=std::max(hook.at("event").source().end,hook.at("argv").source().end);
  const auto end=text.find('\n',offset(text,last));
  text.erase(begin,end==std::string::npos?end:end+1-begin);
}
}
void validateEventHooks(const Json& config) {
  if(config.value("version",1)!=1 || !config.value("hooks",Json::array()).is_array() || config.value("hooks",Json::array()).size()>maxEventHooks)throw std::runtime_error("Invalid event hooks");
  for(const auto& hook:config.value("hooks",Json::array())) {
    const auto event=hook.at("event").get<std::string>();if(event!="wallpaper" && event!="stop")throw std::runtime_error("Hook event must be wallpaper or stop");
    if(!hook.at("argv").is_array() || hook["argv"].empty() || hook["argv"].size()>64)throw std::runtime_error("Hooks need an executable and arguments");
    for(const auto& arg:hook["argv"])if(!arg.is_string() || arg.get_ref<const std::string&>().size()>8192 || arg.get_ref<const std::string&>().find('\0')!=std::string::npos)throw std::runtime_error("Invalid hook argument");
    if(hook["argv"][0].get<std::string>().empty())throw std::runtime_error("Hook executable cannot be empty");
  }
}
bool lockScreenWallpaperHookEnabled() {
  const auto config=readSettings(settingsPath("hooks.toml"));
  validateEventHooks(config);
  if(!config.contains("hooks"))return false;
  const auto& hooks=config.at("hooks");
  return std::any_of(hooks.begin(),hooks.end(),isLockScreenHook);
}
void setLockScreenWallpaperHook(bool enabled) {
  const auto path=settingsPath("hooks.toml");
  fs::create_directories(path.parent_path());
  SessionLock lock(path.string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Event hooks are being changed by another process");
  // Edit the original text so unrelated commands and comments survive a round trip.
  std::string text;
  if(fs::exists(path)) {
    if(fs::file_size(path)>16*1024*1024)throw std::runtime_error("Settings file is too large");
    std::ifstream file(path,std::ios::binary);
    file.exceptions(std::ios::badbit|std::ios::failbit);
    text.assign(std::istreambuf_iterator<char>(file),{});
  }
  const auto standalone="version = 1\n\n"+lockScreenHookToml;
  if(text.empty()){if(enabled)writeFileAtomic(path,standalone);return;}
  if(text==standalone){if(!enabled)fs::remove(path);return;}

  auto expected=parseSettings(text);
  validateEventHooks(expected);
  if(!expected.contains("hooks"))expected["hooks"]=Json::array();
  auto& hooks=expected["hooks"];
  if(std::any_of(hooks.begin(),hooks.end(),isLockScreenHook)==enabled)return;
  const auto document=toml::parse(text);
  const auto* entries=document.get_as<toml::array>("hooks");
  const bool inlined=entries && (entries->empty() || entries->front().as_table()->is_inline());
  if(enabled) {
    if(hooks.size()>=maxEventHooks)throw std::runtime_error("The event hook limit has been reached.");
    if(inlined) {
      // TOML forbids mixing inline arrays and [[hooks]] in one document.
      const auto entry="{event = \"wallpaper\", argv = "+lockScreenHook["argv"].dump()+"}";
      text.insert(offset(text,entries->source().begin)+1,entry+(entries->empty()?"":","));
      hooks.insert(hooks.begin(),lockScreenHook);
    }else {
      text+="\n\n"+lockScreenHookToml;
      hooks.push_back(lockScreenHook);
    }
  }else {
    for(std::size_t i=hooks.size();i-->0;)if(isLockScreenHook(hooks[i])) {
      removeHook(text,*entries->at(i).as_table());
      hooks.erase(i);
    }
    if(hooks.empty() && !inlined)expected.erase("hooks");
  }
  if(parseSettings(text)!=expected)throw std::runtime_error("Could not safely edit hooks.toml");
  writeFileAtomic(path,text);
}
void EventHooks::start(const std::vector<std::string>& args,bool lockScreen) {
  running.push_back({std::make_unique<Child>(args,"/dev/null","/dev/null"),
                     std::chrono::steady_clock::now()+std::chrono::seconds(15),lockScreen});
}
bool EventHooks::canStartLockScreen() const {
  return running.size()<maxRunningHooks && std::ranges::none_of(running,&Running::lockScreen);
}
void EventHooks::emit(const std::string& event,const std::string& output,const Json& assignment) {
  try {
    const auto path=settingsPath("hooks.toml");if(!fs::exists(path))return;
    const auto config=readSettings(path);validateEventHooks(config);
    reap();
    for(const auto& hook:config.value("hooks",Json::array()))if(hook.at("event")==event) {
      auto args=hook.at("argv").get<std::vector<std::string>>();
      // Each placeholder is a whole argument; wallpaper names are never shell code.
      for(auto& arg:args) {
        if(arg=="{path}")arg=assignment.value("path","");else if(arg=="{output}")arg=output;
        else if(arg=="{event}")arg=event;else if(arg=="{mode}")arg=assignment.value("mode","");
      }
      if(isLockScreenHook(hook)) {
        // All outputs share one lock image. Keep just the last selection while busy.
        pendingLockScreen.clear();
        if(canStartLockScreen())start(args,true);
        else pendingLockScreen=std::move(args);
      }else if(running.size()<maxRunningHooks)start(args,false);
      else error="Too many running event hooks";
    }
  }catch(const std::exception& e){error=e.what();}
}
void EventHooks::reap() {
  std::erase_if(running,[&](auto& job){
    if(const auto code=job.child->poll()){if(*code)error="Event hook exited with status "+std::to_string(*code);return true;}
    if(std::chrono::steady_clock::now()>=job.deadline){job.child->stop();error="Event hook exceeded 15 seconds";return true;}
    return false;
  });
}
void EventHooks::tick() {
  reap();
  if(pendingLockScreen.empty() || !canStartLockScreen())return;
  try {
    // The user may have disabled the hook while the previous export was busy.
    if(lockScreenWallpaperHookEnabled())start(pendingLockScreen,true);
  }catch(const std::exception& e){error=e.what();}
  pendingLockScreen.clear();
}
Json EventHooks::status() const {
  return {{"running",running.size()},{"lockscreen_pending",!pendingLockScreen.empty()},{"error",error}};
}
}
