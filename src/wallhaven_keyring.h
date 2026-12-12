#pragma once
#include <atomic>
#include <string>
namespace ballpaper {
// Call from workers only. These operations can prompt the desktop to unlock.
std::string wallhavenApiKey(const std::atomic_bool* alive = nullptr);
void storeWallhavenApiKey(const std::string& account, const std::string& key, const std::atomic_bool* alive = nullptr);
void removeWallhavenApiKey(const std::string& account, const std::atomic_bool* alive = nullptr);
}
