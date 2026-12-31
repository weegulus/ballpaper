#pragma once
#include "model.h"
#include <span>

namespace ballpaper {
struct ImageEffect {
  std::string kind;
  int amount = 100;
  bool operator==(const ImageEffect&) const = default;
};
struct ImageAdjustments {
  int hue = 0, saturation = 100, brightness = 100, contrast = 100;
  std::vector<ImageEffect> effects;
  bool enabled = true;  // Explicit edits and legacy files are active by default.
  bool operator==(const ImageAdjustments&) const = default;
  bool changesPixels() const { return enabled && *this != ImageAdjustments{}; }
};
Json imageAdjustmentsJson(const ImageAdjustments& settings);
ImageAdjustments parseImageAdjustments(const Json& data);
ImageAdjustments loadImageAdjustments(const fs::path& source);
void saveImageAdjustments(const fs::path& source, const ImageAdjustments& settings);
void adjustImagePixels(std::span<std::uint8_t> rgba, const ImageAdjustments& settings, int width = 0, int height = 0);
ImageAdjustments matchImageColour(std::span<const std::uint8_t> rgba, const std::string& colour);
// Private texture identity for a draft. Does not write any settings or alter the source.
std::string imageAdjustmentPreview(const fs::path& source, const ImageAdjustments& settings);
inline constexpr std::string_view imagePreviewPrefix = "ballpaper-image-preview:";
}
