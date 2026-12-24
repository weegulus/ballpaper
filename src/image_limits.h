#pragma once
#include <cstddef>

namespace ballpaper {
inline constexpr std::size_t maxImageBytes = 128ULL * 1024 * 1024;
inline constexpr std::size_t maxImagePixels = 64ULL * 1024 * 1024;
inline constexpr int maxImageDimension = 32768;

constexpr bool validImageDimensions(int width, int height, std::size_t limit = maxImagePixels) {
  return width > 0 && height > 0 && width <= maxImageDimension && height <= maxImageDimension
      && static_cast<std::size_t>(width) <= limit / static_cast<std::size_t>(height);
}
}
