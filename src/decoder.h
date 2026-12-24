#pragma once
#include "render/core/image_decoder.h"
#include <atomic>
#include "image_adjustments.h"
#include "thumbnail_metrics.h"

namespace ballpaper {
class RasterDecoder final : public ImageDecoder {
public:
  std::atomic_bool active = true;
  std::expected<DecodedRasterImage, std::string>
  decode(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) override;
  std::expected<LoadedImageFile, std::string>
  loadFile(const std::string& path, int targetSize, bool centerSquareCrop) override;
};
// Private thumbnail pruning target and background warming's per-run write allowance.
constexpr std::uintmax_t thumbnailBudget = 192ULL * 1024 * 1024;
struct ThumbnailWarm { bool created = false, failed = false, full = false; std::uintmax_t bytes = 0; };
// New bytes written by one build, shared by its workers. The desktop cache belongs
// to every app: we never scan it for a quota or evict another application's files.
class ThumbnailWriteBudget {
public:
  explicit ThumbnailWriteBudget(std::uintmax_t limit=thumbnailBudget):limit(limit){}
  bool reserve(std::uintmax_t bytes) {
    auto current=used.load();
    do {if(current>limit || bytes>limit-current)return false;}while(!used.compare_exchange_weak(current,current+bytes));
    return true;
  }
  void release(std::uintmax_t bytes){used.fetch_sub(bytes);}
  std::uintmax_t bytes()const{return used.load();}
private:
  const std::uintmax_t limit;
  std::atomic<std::uintmax_t> used=0;
};
// Writes the cached thumbnail for a local still image, if it is missing. Nothing is set when it
// was already cached or is a video. A source that failed is not retried until it changes.
// Reuses the desktop cache (including larger tiers) and legacy private thumbnails.
// The budget bounds new writes, not the shared desktop cache's total size.
ThumbnailWarm warmThumbnail(const fs::path& source, int targetSize, std::uintmax_t budget = thumbnailBudget);
ThumbnailWarm warmThumbnail(const fs::path& source, int targetSize, ThumbnailWriteBudget& budget, ThumbnailMetrics* metrics = nullptr);
// Bytes of desktop thumbnails at this tier (including other apps' entries).
std::uintmax_t thumbnailCacheBytes(int targetSize);
// Export the same full-resolution pixels as the preview, without replacing files.
void exportAdjustedImage(const fs::path& source,const fs::path& destination,const ImageAdjustments& settings);
// Copy a static PNG into private lock screen staging, or request the normal exporter.
bool copyLockScreenPng(const fs::path& source,const fs::path& staging);
}
