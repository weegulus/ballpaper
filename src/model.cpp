#include "model.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace ballpaper {
static fs::path home() {
  const auto* value = std::getenv("HOME");
  if (!value || !*value) throw std::runtime_error("HOME is not set");
  return value;
}
// Copy the previous app's settings once. Keep originals and never replace newer settings.
static fs::path migratedDirectory(const fs::path& base, std::initializer_list<const char*> files) {
  const auto target = base / "ballpaper";
  const auto legacy = base / "papers";
  const auto marker = target / ".migrated-from-papers";
  if (!fs::exists(marker) && fs::is_directory(legacy)) {
    fs::create_directories(target);
    for (const auto* file : files) {
      if (!fs::is_regular_file(legacy / file)) continue;
      fs::copy_file(legacy / file, target / file, fs::copy_options::skip_existing);
    }
    std::ofstream done(marker);
    if (!done) throw std::runtime_error("Could not finish Ballpaper settings migration");
  }
  return target;
}
fs::path configDirectory() {
  const auto* base = std::getenv("XDG_CONFIG_HOME");
  return migratedDirectory(base && *base ? fs::path(base) : home() / ".config",
    {"layer.json", "appearance.json", "transitions.json", "picker.json"});
}
fs::path statePath() {
  const auto* base = std::getenv("XDG_STATE_HOME");
  return migratedDirectory(base && *base ? fs::path(base) : home() / ".local/state",
    {"state.json", "palette.json"}) / "state.json";
}
fs::path cachePath() {
  const auto* base = std::getenv("XDG_CACHE_HOME");
  return (base && *base ? fs::path(base) : home() / ".cache") / "ballpaper";
}
bool isVideo(const fs::path& path) {
  const auto ext = lower(path.extension().string());
  return ext == ".mp4" || ext == ".mkv" || ext == ".webm" || ext == ".mov" || ext == ".m4v";
}
fs::path socketPath() {
  if (const auto* path = std::getenv("BALLPAPER_SOCKET"); path && *path) return path;
  if (const auto* path = std::getenv("PAPERS_SOCKET"); path && *path) return path;
  const auto* runtime = std::getenv("XDG_RUNTIME_DIR");
  if (!runtime || !*runtime) throw std::runtime_error("XDG_RUNTIME_DIR is not set");
  const auto* display = std::getenv("WAYLAND_DISPLAY");
  std::string name = display && *display ? display : "wayland-0";
  // Stable hash also separates absolute Wayland socket paths without allowing path traversal.
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : name) { hash ^= c; hash *= 1099511628211ULL; }
  return fs::path(runtime) / ("ballpaper-" + std::to_string(hash) + ".sock");
}
fs::path defaultLibrary() { return home() / "Pictures/Wallpapers"; }
bool validMode(const std::string& mode) {
  return mode == "cover" || mode == "contain" || mode == "stretch" || mode == "center";
}
std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
  return text;
}
std::vector<Item> scanLibrary(const fs::path& directory, const std::atomic_bool* alive) {
  std::vector<Item> items;
  std::error_code ec;
  if (!fs::is_directory(directory, ec)) return items;
  fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec), end;
  while (it != end) {
    if (alive && !*alive) break;
    const auto entry = *it;
    if (entry.is_regular_file(ec)) {
      const auto ext = lower(entry.path().extension().string());
      if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp" || isVideo(entry.path()))
        items.push_back({fs::absolute(entry.path()).lexically_normal().string(), entry.path().stem().string()});
    }
    it.increment(ec);
    if (ec) ec.clear();
  }
  std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.path < b.path; });
  return items;
}
Json readState(const fs::path& path) {
  if (!fs::exists(path)) return {{"version", 1}, {"outputs", Json::object()}};
  if (fs::file_size(path) > 1024 * 1024) throw std::runtime_error("State file is too large");
  std::ifstream stream(path);
  auto state = Json::parse(stream);
  if (state.value("version", 0) != 1 || !state.contains("outputs") || !state["outputs"].is_object())
    throw std::runtime_error("Unsupported Ballpaper state format");
  for (const auto& item : state["outputs"].items()) {
    const auto& entry = item.value();
    if (!entry.is_object() || !entry.contains("path") || !entry["path"].is_string()
        || !entry.contains("mode") || !entry["mode"].is_string()
        || !validMode(entry["mode"].get<std::string>()))
      throw std::runtime_error("Invalid wallpaper assignment in state file");
    if ((entry.contains("paused") && !entry["paused"].is_boolean())
        || (entry.contains("muted") && !entry["muted"].is_boolean())
        || (entry.contains("volume") && (!entry["volume"].is_number_integer()
            || entry["volume"].get<int>() < 0 || entry["volume"].get<int>() > 100)))
      throw std::runtime_error("Invalid playback settings in state file");
  }
  if(state.contains("contexts")) {
    if(!state["contexts"].is_object())throw std::runtime_error("Invalid saved workspace history");
    for(const auto& [key,entry]:state["contexts"].items()) {
      if(!entry.is_object() || !entry.contains("bucket") || !entry["bucket"].is_string()
          || !entry.contains("changed_at") || !entry["changed_at"].is_number_integer() || entry["changed_at"].get<long long>()<0
          || !entry.contains("assignment") || !entry["assignment"].is_object())throw std::runtime_error("Invalid saved workspace history");
      const auto& assignment=entry["assignment"];
      if(!assignment.contains("path") || !assignment["path"].is_string() || !assignment.contains("mode")
          || !assignment["mode"].is_string() || !validMode(assignment["mode"].get<std::string>()))throw std::runtime_error("Invalid saved workspace wallpaper");
    }
  }
  for(const auto* field:{"stopped","rotation_paused"})if(state.contains(field)) {
    if(!state[field].is_object())throw std::runtime_error("Invalid rotation pause state");
    for(const auto& value:state[field])if(!value.is_boolean())throw std::runtime_error("Invalid rotation pause state");
  }
  return state;
}
void writeState(const fs::path& path, const Json& state) {
  writeFileAtomic(path,state.dump(2)+"\n");
}
void writeFileAtomic(const fs::path& path, const std::string& bytes) {
  fs::create_directories(path.parent_path());
  std::string temporary = path.string() + ".XXXXXX";
  const int fd = mkstemp(temporary.data());
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "Create state file");
  try {
    std::size_t offset = 0;
    while (offset < bytes.size()) {
      const auto count = write(fd, bytes.data() + offset, bytes.size() - offset);
      if (count < 0 && errno == EINTR) continue;
      if (count <= 0) throw std::system_error(errno, std::generic_category(), "Write state");
      offset += static_cast<std::size_t>(count);
    }
    if (fsync(fd) != 0) throw std::system_error(errno, std::generic_category(), "Sync state");
    close(fd);
  } catch (...) { close(fd); unlink(temporary.c_str()); throw; }
  std::error_code ec;
  fs::rename(temporary, path, ec);
  if (ec) { unlink(temporary.c_str()); throw std::system_error(ec, "Save state"); }
}
Json failure(const std::string& message) { return {{"ok", false}, {"error", message}}; }
}
