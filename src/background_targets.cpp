#include "background_targets.h"
#include "decoder.h"
#include "process.h"
#include "settings.h"
#include "greeter_publish.h"
#include <gio/gio.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <string_view>
#include <thread>
#include <fcntl.h>

namespace ballpaper {
namespace {
void validateTarget(const std::string& target) {
  if(target!="lockscreen" && target!="greeter")throw std::runtime_error("Background target must be lockscreen or greeter");
}
// Called under the publication lock. A failed removal can wait for the next
// refresh and must not turn an already committed update into a failure.
void pruneLockSnapshots(const fs::path& active) {
  constexpr std::string_view prefix="lockscreen-",suffix=".png";
  std::error_code error;
  for(fs::directory_iterator it(active.parent_path(),error),end;!error && it!=end;it.increment(error)) {
    const auto& path=it->path();
    if(path==active)continue;
    const auto name=path.filename().string();
    if(name.size()!=prefix.size()+64+suffix.size() || !name.starts_with(prefix) || !name.ends_with(suffix))continue;
    const auto hash=std::string_view(name).substr(prefix.size(),64);
    if(hash.find_first_not_of("0123456789abcdef")!=std::string_view::npos)continue;
    std::error_code ignored;
    if(fs::is_regular_file(it->symlink_status(ignored)))unlink(path.c_str());
  }
}
// Independent CLI processes can arrive while the previous consumer is still
// refreshing. Atomically replacing a single empty file unlinks the older ticket.
// Keep its descriptor open to distinguish requests even if a process exits.
std::unique_ptr<SessionLock> latestLock(const fs::path& destination,const fs::path& staging,
                                        const std::atomic_bool& alive) {
  const auto ticket=staging/"request";
  struct Ticket { int fd; ~Ticket(){if(fd>=0)close(fd);} };
  Ticket request{open(ticket.c_str(),O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC,0600)};
  if(request.fd<0)throw std::runtime_error("Cannot queue background request");
  fs::rename(ticket,destination.string()+".latest");
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
  while(alive) {
    auto lock=std::make_unique<SessionLock>(destination.string()+".lock");
    struct stat info{};
    if(fstat(request.fd,&info))throw std::runtime_error("Cannot check background request");
    if(!info.st_nlink)throw BackgroundSuperseded{};
    if(lock->acquired())return lock;
    if(std::chrono::steady_clock::now()>=deadline)throw std::runtime_error("Background update timed out");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  throw std::runtime_error("Background export cancelled");
}
fs::path preferences(){return settingsPath("backgrounds.toml");}
Json load(){return readSettings(preferences());}
std::string shellQuote(const std::string& value) {
  if(value.find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Command paths cannot contain a line break");
  std::string result="'";for(const auto c:value)result+=c=='\''?"'\\''":std::string(1,c);
  return result+"'";
}
fs::path trustedPublisher() {
  // Resolve the sibling of the running installed binary, never an executable
  // supplied by a wallpaper, a portal requester, or a writable PATH entry.
  auto path=fs::canonical(fs::read_symlink("/proc/self/exe").parent_path()/"ballpaper-greeter-publish");
  struct stat info{};
  for(auto part=path;!part.empty();part=part.parent_path()) {
    if(lstat(part.c_str(),&info) || info.st_uid!=0 ||
       ((info.st_mode & 0022) && !(S_ISDIR(info.st_mode) && (info.st_mode & S_ISVTX))))
      throw std::runtime_error("Install Ballpaper's greeter publisher system-wide before applying a login background");
    // Root-owned sticky directories (notably /nix/store) protect their
    // root-owned children from replacement even when the directory is writable.
    if(part==path && (!S_ISREG(info.st_mode) || access(part.c_str(),X_OK)))
      throw std::runtime_error("Greeter publisher is not an executable file");
    if(part==part.root_path())break;
  }
  return path;
}
}
fs::path backgroundImagePath(const std::string& target) {
  validateTarget(target);
  return statePath().parent_path()/"backgrounds"/(target+".png");
}
fs::path publicGreeterImage(){return fs::path("/var/lib/ballpaper")/("user-"+std::to_string(getuid()))/"greeter.png";}
bool greeterUpdatesReady() {
  const auto directory=publicGreeterImage().parent_path();struct stat info{};
  if(lstat(directory.parent_path().c_str(),&info) || !S_ISDIR(info.st_mode) || info.st_uid!=0 || (info.st_mode&0022))return false;
  return !lstat(directory.c_str(),&info) && S_ISDIR(info.st_mode) && info.st_uid==getuid() &&
    !(info.st_mode&0022) && (info.st_mode&0005)==0005 && !access(directory.c_str(),W_OK|X_OK);
}
Json backgroundTargetsStatus() {
  const auto config=load();Json result=Json::object();
  for(const auto* target:{"lockscreen","greeter"}) {
    const auto path=backgroundImagePath(target);
    const auto entry=config.value(target,Json::object());
    result[target]={{"enabled",entry.value("enabled",false) && !entry.value("consumer",std::string{}).empty()},
      {"automatic",entry.value("automatic",false)},{"consumer",entry.value("consumer",std::string{})},{"format",entry.value("format","file")},
      {"image",path.string()},{"exported",fs::is_regular_file(path)}};
  }
  result["greeter"]["published_image"]=publicGreeterImage().string();
  result["greeter"]["updates_ready"]=greeterUpdatesReady();
  result["greeter"]["authorization_required"]=!greeterUpdatesReady();
  result["lockscreen"]["refresh_argv"]=config.value("lockscreen",Json::object()).value("refresh_argv",Json::array());
  return result;
}
void configureBackgroundConsumer(const std::string& target,const std::string& consumer,const std::string& format) {
  validateTarget(target);
  const std::vector<std::string> supported=target=="lockscreen"?
    std::vector<std::string>{"swaylock","hyprlock","noctalia","custom"}:
    std::vector<std::string>{"regreet","sddm","noctalia-greeter","custom"};
  if(std::ranges::find(supported,consumer)==supported.end() || (format!="file" && format!="nixos"))
    throw std::runtime_error("Unsupported background consumer or configuration format");
  fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();if(!config.contains(target))config[target]=Json::object();auto& entry=config[target];
  if(entry.value("consumer",std::string{})!=consumer || entry.value("format","file")!=format) {
    entry["enabled"]=false;entry["automatic"]=false;
    if(target=="lockscreen")entry["refresh_argv"]=Json::array();
  }
  entry["consumer"]=consumer;entry["format"]=format;writeSettings(preferences(),config);
}
void configureBackgroundRefresh(const std::vector<std::string>& argv) {
  if(argv.size()>64)throw std::runtime_error("Too many refresh arguments");
  for(const auto& arg:argv)if(arg.size()>8192 || arg.find('\0')!=std::string::npos)throw std::runtime_error("Invalid refresh argument");
  if(!argv.empty() && argv.front().empty())throw std::runtime_error("Refresh executable cannot be empty");
  fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();config["lockscreen"]["refresh_argv"]=argv;writeSettings(preferences(),config);
}
void configureBackgroundTarget(const std::string& target,bool enabled) {
  validateTarget(target);fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();
  if(enabled && config.value(target,Json::object()).value("consumer",std::string{}).empty())
    throw std::runtime_error("Choose your locker or greeter in Displays > Lock & Login before enabling exports");
  if(enabled && target=="lockscreen" && config[target].value("consumer","")=="noctalia" && config[target].value("refresh_argv",Json::array()).empty())
    throw std::runtime_error("Run the Noctalia setup commands shown in Displays > Lock & Login before enabling exports");
  if(!enabled)config[target]["automatic"]=false;
  config[target]["enabled"]=enabled;writeSettings(preferences(),config);
}
void configureBackgroundAutomation(const std::string& target,bool enabled) {
  validateTarget(target);
  fs::create_directories(preferences().parent_path());SessionLock lock(preferences().string()+".lock");
  if(!lock.acquired())throw std::runtime_error("Background settings are being changed by another process");
  auto config=load();
  if(enabled) {
    requireBackgroundTarget(target);
    if(target=="greeter" && !greeterUpdatesReady())throw std::runtime_error("Allow login image updates in Setup first");
  }
  config[target]["automatic"]=enabled;
  writeSettings(preferences(),config);
}
void requireBackgroundTarget(const std::string& target) {
  validateTarget(target);
  if(!backgroundTargetsStatus()[target].value("enabled",false))
    throw std::runtime_error("Configure your "+target+" to read Ballpaper's image, then enable that background target");
}
PreparedBackground::PreparedBackground(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments,Busy busy) {
  validateTarget(target);
  if(!alive)throw std::runtime_error("Background export cancelled");
  if(!fs::is_regular_file(source))throw std::runtime_error("Background source must be a local image or video");
  destination=backgroundImagePath(target);fs::create_directories(destination.parent_path());
  fs::permissions(destination.parent_path(),fs::perms::owner_all);
  std::string temp=(destination.parent_path()/".export-XXXXXX").string();
  if(!mkdtemp(temp.data()))throw std::runtime_error("Cannot stage background image");
  directory=temp;
  try {
    lock=target=="lockscreen" && busy==Busy::KeepLatest
      ? latestLock(destination,directory,alive)
      : std::make_unique<SessionLock>(destination.string()+".lock");
    if(!lock->acquired())throw std::runtime_error("This background is being updated by another process");
    if(fs::exists(destination) && !fs::is_regular_file(destination))throw std::runtime_error("Background destination is not an image file");
    const auto edits=adjustments?loadImageAdjustments(source):ImageAdjustments{};
    const auto staged=directory/"image.png";
    // Preserve the original bytes only for private lock images. Public login
    // images must still be rendered without the source's metadata.
    if(target!="lockscreen" || edits!=ImageAdjustments{} || !copyLockScreenPng(source,staged))
      exportAdjustedImage(mediaPoster(source,&alive),staged,edits);
    if(!alive)throw std::runtime_error("Background export cancelled");
  }catch(...){std::error_code error;fs::remove_all(directory,error);throw;}
}
PreparedBackground::~PreparedBackground(){std::error_code error;if(!directory.empty())fs::remove_all(directory,error);}
fs::path PreparedBackground::snapshot() {
  g_autoptr(GChecksum) hash=g_checksum_new(G_CHECKSUM_SHA256);
  std::ifstream input(directory/"image.png",std::ios::binary);char bytes[65536];
  while(input.read(bytes,sizeof(bytes)) || input.gcount())g_checksum_update(hash,reinterpret_cast<const guchar*>(bytes),input.gcount());
  if(!input.eof())throw std::runtime_error("Cannot read background snapshot");
  const auto path=destination.parent_path()/(destination.stem().string()+"-"+std::string(g_checksum_get_string(hash))+".png");
  if(link((directory/"image.png").c_str(),path.c_str()) &&
     (errno!=EEXIST || !fs::is_regular_file(fs::symlink_status(path))))
    throw std::runtime_error("Cannot preserve background snapshot");
  return path;
}
fs::path PreparedBackground::commit() {
  fs::rename(directory/"image.png",destination);
  if(!noctaliaSnapshot.empty())pruneLockSnapshots(noctaliaSnapshot);
  return destination;
}
void PreparedBackground::refreshConsumer(const std::atomic_bool& alive) {
  if(destination!=backgroundImagePath("lockscreen"))return;
  const auto config=load().value("lockscreen",Json::object());
  auto args=config.value("refresh_argv",std::vector<std::string>{});
  if(args.empty())return;
  std::string image;
  for(auto& arg:args) {
    if(arg!="{image}" && arg!="{image:toml}")continue;
    if(image.empty())image=snapshot().string();
    arg=arg=="{image}"?image:Json(image).dump();
  }
  const auto result=runTool(args,std::chrono::seconds(15),&alive);
  if(result.code || result.output.starts_with("error:"))throw std::runtime_error("Lock screen refresh failed: "+(result.error+result.output).substr(0,220));
  // Custom lockers may retain multiple snapshot paths. Noctalia replaces one.
  if(config.value("consumer","")=="noctalia")noctaliaSnapshot=image;
}
fs::path exportBackgroundImage(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments) {
  PreparedBackground prepared(source,target,alive,adjustments,PreparedBackground::Busy::KeepLatest);
  return prepared.commit();
}
std::string greeterSetupCommand() {
  const auto publisher=trustedPublisher();
  return "sudo -- "+shellQuote(publisher.string())+" --setup";
}
void authorizeGreeterUpdates(const std::atomic_bool& alive) {
  const auto publisher=trustedPublisher();
  const auto result=runTool({"pkexec","--disable-internal-agent",publisher.string(),"--setup"},std::chrono::seconds(120),&alive);
  if(result.code==126)throw std::runtime_error("Authorization cancelled.");
  if(result.code || !greeterUpdatesReady())
    throw std::runtime_error("Could not allow updates. Check your polkit agent or use the terminal command.");
}
Json setBackgroundImage(const fs::path& source,const std::string& target,const std::atomic_bool& alive,bool adjustments,
                        const std::function<void()>& beforePublish) {
  requireBackgroundTarget(target);
  const auto busy=beforePublish?PreparedBackground::Busy::Reject:PreparedBackground::Busy::KeepLatest;
  PreparedBackground prepared(source,target,alive,adjustments,busy);
  if(beforePublish)beforePublish();
  else requireBackgroundTarget(target); // Consent may have changed while waiting.
  if(target=="greeter") {
    const auto path=prepared.commit();
    if(greeterUpdatesReady()) {
      publishGreeterPng(path,publicGreeterImage().parent_path(),getuid(),0);
      return {{"ok",true},{"target",target},{"published",true},{"image",publicGreeterImage().string()}};
    }
    return {{"ok",true},{"target",target},{"published",false},{"exported_image",path.string()},
      {"published_image",publicGreeterImage().string()},{"command",greeterSetupCommand()},
      {"next_step","Run this one-time setup command, then apply the prepared image. Later changes need no terminal command."}};
  }
  prepared.refreshConsumer(alive);
  const auto path=prepared.commit();
  return {{"ok",true},{"target",target},{"image",path.string()},
    {"takes_effect","when the consumer reloads its background; running programs may cache images"}};
}
std::string backgroundSetup(const std::string& app) {
  const auto lock=backgroundImagePath("lockscreen").string();
  const auto greeter=publicGreeterImage().string();
  if(lock.find_first_of("\r\n")!=std::string::npos)throw std::runtime_error("Background path cannot contain a line break");
  if(app=="swaylock")return "# Merge into ~/.config/swaylock/config\nimage="+lock+"\nscaling=fill\n";
  if(app=="hyprlock")return "# Set path in your existing background block; retain your authentication widgets.\nbackground {\n    path = "+lock+"\n}\n";
  if(app=="regreet")return "# Merge into /etc/greetd/regreet.toml (or your configured --config file).\n[background]\npath = "+Json(greeter).dump()+"\nfit = \"Cover\"\n";
  if(app=="sddm")return "# Merge into your active SDDM theme's theme.conf.user.\n# Requires a theme supporting the background key.\n[General]\nbackground="+greeter+"\n";
  if(app=="noctalia")return "# Run once in a terminal with Noctalia running.\nnoctalia msg config-set lockscreen.wallpaper "+shellQuote(Json(lock).dump())+"\nnoctalia msg config-set lockscreen.blurred_desktop false\nballpaperctl backgrounds refresh-command noctalia msg config-set lockscreen.wallpaper '{image:toml}'\n";
  if(app=="noctalia-greeter")return "# Merge into /var/lib/noctalia-greeter/greeter.toml.\n# If managed by NixOS, select NixOS configuration instead.\n[appearance.wallpaper]\npath = "+Json(greeter).dump()+"\nfill_mode = \"crop\"\n";
  if(app=="noctalia-greeter-nixos")return "# Merge into your NixOS configuration.\nservices.displayManager.noctalia-greeter.settings.appearance.wallpaper = {\n  path = "+Json(greeter).dump()+";\n  fill_mode = \"crop\";\n};\n# Rebuild for the next boot and reboot when convenient.\n";
  if(app=="custom-lockscreen")return "# Configure your locker's background image setting to use:\n"+lock+"\n# Configure its reload command if it caches image paths.\n";
  if(app=="custom-greeter")return "# Configure your greeter's background image setting to use:\n"+greeter+"\n# Keep its existing login and authentication settings.\n";
  throw std::runtime_error("Setup supports swaylock, hyprlock, regreet, sddm, noctalia and noctalia-greeter");
}
}
