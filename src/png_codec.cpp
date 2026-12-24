#include "png_codec.h"
#include "image_limits.h"
#include "render/core/image_decoder.h"
#include <cstring>
#include <unistd.h>
#include <zlib.h>

namespace ballpaper {
namespace {
void pngError(png_structp png, const char*) { png_longjmp(png, 1); }
void pngWarning(png_structp, const char*) {}

void readBytes(png_structp png, png_bytep data, png_size_t size) {
  auto& bytes = *static_cast<std::string_view*>(png_get_io_ptr(png));
  if (size > bytes.size()) png_error(png, "Truncated PNG");
  std::memcpy(data, bytes.data(), size);
  bytes.remove_prefix(size);
}

// Keep the jump target inside the codec call, below all C++ resource owners.
bool readRows(png_structp png, png_infop info, std::string_view bytes) {
  if (setjmp(png_jmpbuf(png))) return false;
  png_set_read_fn(png, &bytes, readBytes);
  png_set_user_limits(png, maxImageDimension, maxImageDimension);
  png_set_chunk_malloc_max(png, 1024ULL * 1024);
  png_set_chunk_cache_max(png, 128);
  png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
#ifdef PNG_BENIGN_ERRORS_SUPPORTED
  // Treat extra rows and compressed data beyond the final row as corruption.
  png_set_benign_errors(png, 0);
#endif
  png_read_info(png, info);
  const int width = png_get_image_width(png, info), height = png_get_image_height(png, info);
  if (!validImageDimensions(width, height)) return false;
  const int passes = png_set_interlace_handling(png);
  png_read_update_info(png, info);
  // libpng inflates and unfilters into its own row buffers. No RGBA frame is needed.
  for (int pass = 0; pass < passes; ++pass)
    for (int y = 0; y < height; ++y) png_read_row(png, nullptr, nullptr);
  png_read_end(png, info);
  return bytes.empty();
}

bool opaqueImage(const LoadedImageFile& image) {
  for (std::size_t i = 3; i < image.rgba.size(); i += 4)
    if (image.rgba[i] != 255) return false;
  return true;
}

enum class Encoding { Fast, Adaptive };
bool writeRows(FILE* file, const LoadedImageFile& image, std::span<png_text> metadata,
               bool opaque, Encoding encoding) {
  struct Writer {
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, pngError, pngWarning);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    ~Writer() { if (png) png_destroy_write_struct(&png, &info); }
  } writer;
  const auto png = writer.png;
  if (!png || !writer.info) return false;
  if (setjmp(png_jmpbuf(png))) return false;
  png_init_io(png, file);
  if (encoding == Encoding::Fast) {
    png_set_filter(png, PNG_FILTER_TYPE_BASE, PNG_FILTER_SUB);
    png_set_compression_level(png, Z_BEST_SPEED);
    png_set_compression_strategy(png, Z_RLE);
  } else {
    png_set_filter(png, PNG_FILTER_TYPE_BASE, PNG_ALL_FILTERS);
    png_set_compression_strategy(png, Z_DEFAULT_STRATEGY);
  }
  png_set_compression_buffer_size(png, 65536);
  png_set_IHDR(png, writer.info, image.width, image.height, 8,
               opaque ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_RGBA,
               PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
  if (!metadata.empty()) png_set_text(png, writer.info, metadata.data(), static_cast<int>(metadata.size()));
  png_write_info(png, writer.info);
  if (opaque) png_set_filler(png, 0, PNG_FILLER_AFTER);
  const auto stride = static_cast<std::size_t>(image.width) * 4;
  for (int y = 0; y < image.height; ++y) png_write_row(png, image.rgba.data() + stride * y);
  png_write_end(png, writer.info);
  return fflush(file) == 0;
}
}

bool validPngPixels(std::string_view bytes) {
  auto png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, pngError, pngWarning);
  if (!png) return false;
  auto info = png_create_info_struct(png);
  const bool valid = info && readRows(png, info, bytes);
  png_destroy_read_struct(&png, &info, nullptr);
  return valid;
}

bool writeThumbnailPng(FILE* file, const LoadedImageFile& image, std::span<png_text> metadata) {
  return writeRows(file, image, metadata, false, Encoding::Fast);
}

bool writeExportPng(FILE* file, const LoadedImageFile& image) {
  if (!validImageDimensions(image.width, image.height)
      || image.rgba.size() != static_cast<std::size_t>(image.width) * image.height * 4) return false;
  const bool opaque = opaqueImage(image);
  if (!writeRows(file, image, {}, opaque, Encoding::Fast)) return false;
  auto size = ftello(file);
  if (size <= 0) return false;
  if (static_cast<std::size_t>(size) <= maxImageBytes) return true;

  // Sub/RLE misses vertical repetition. Retry only the oversized temporary file.
  if (fseeko(file, 0, SEEK_SET) || ftruncate(fileno(file), 0)) return false;
  if (!writeRows(file, image, {}, opaque, Encoding::Adaptive)) return false;
  size = ftello(file);
  return size > 0 && static_cast<std::size_t>(size) <= maxImageBytes;
}
}
