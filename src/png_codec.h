#pragma once
#include <cstdio>
#include <png.h>
#include <span>
#include <string_view>

struct LoadedImageFile;
namespace ballpaper {
// Validate the compressed pixels in the exact buffer that will be copied.
bool validPngPixels(std::string_view bytes);
bool writeThumbnailPng(FILE* file, const LoadedImageFile& image, std::span<png_text> metadata);
bool writeExportPng(FILE* file, const LoadedImageFile& image);
}
