#pragma once
#include "model.h"
#include <functional>
#include <random>

namespace ballpaper {
fs::path bucketsPath();
Json defaultBuckets();
Json loadBuckets();
void validateBuckets(const Json& config);
// Read-modify-write under a process lock; never overwrite another editor's changes.
Json editBuckets(const std::function<void(Json&)>& edit);
std::string bucketId(const Json& config, const std::string& idOrName);
Json changeBuckets(const Json& operation);
std::string bucketPickerView(const Json& config, const std::string& id, const std::string& fallback);
std::vector<Item> bucketItems(const Json& config, const std::string& id, const fs::path& directory,
                             const std::atomic_bool* alive = nullptr);
std::string workspaceKey(const Json& workspace);
std::string workspaceIdentity(const Json& workspace);
std::string workspaceBindingKey(const Json& config, const Json& workspace);
bool workspaceWallpapersEnabled(const Json& config);
bool sameWallpaperOnOutputs(const Json& config);
std::string effectiveBucket(const Json& config, const Json& workspace);
std::string layerBucket(const Json& config, const std::string& output);
bool rotationEnabled(const Json& bucket);
// Draw once per cycle, retaining the draw in persisted context state.
int rotationInterval(const Json& bucket, Json& timer, std::mt19937& random);
std::string durationLabel(int seconds);
// A separate sequence is kept for each workspace/output, even when buckets overlap.
class RotationSequence {
public:
  std::string next(const std::vector<Item>& items, const std::string& order, const std::string& current);
private:
  std::vector<std::string> remaining, membership;
  std::mt19937 random{std::random_device{}()};
};
}
