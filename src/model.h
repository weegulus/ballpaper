#pragma once
#include <filesystem>
#include <atomic>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace ballpaper {
using Json = nlohmann::json;
namespace fs = std::filesystem;
struct Item { std::string path, name, preview, url, source, artist; Json metadata = Json::object(); };
fs::path statePath();
fs::path configDirectory();
fs::path cachePath();
bool isVideo(const fs::path& path);
fs::path socketPath();
fs::path defaultLibrary();
bool validMode(const std::string& mode);
std::vector<Item> scanLibrary(const fs::path& directory, const std::atomic_bool* alive = nullptr);
Json readState(const fs::path& path);
void writeState(const fs::path& path, const Json& state);
void writeFileAtomic(const fs::path& path, const std::string& bytes);
std::string lower(std::string text);
Json failure(const std::string& message);
}
