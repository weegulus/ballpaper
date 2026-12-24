#include "decoder.h"
#include "image_limits.h"
#include "png_codec.h"
#include "desktop_thumbnails.h"
#include "providers.h"
#include "process.h"
#include "online.h"
#include "image_adjustments.h"
#include "render/core/image_orientation.h"
#include "render/core/image_resize.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <array>
#include <mutex>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <limits>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 32768
#include <stb/stb_image.h>
#include <webp/decode.h>
#include <webp/encode.h>
#include <turbojpeg.h>
// noctalia_theme_dep exports no include path: adding its root would make render/core/*.h ambiguous
// with noctalia-ui's headers of the same names, which live in a different namespace.
#include "../vendor/noctalia-theme/theme/raster.h"
#include <set>

namespace ballpaper {
namespace {
// Small WebP thumbnails avoid decoding a multi-megapixel source on every grid visit. At about
// 90–130 KB per 1024 px thumbnail, the per-size budget holds roughly 1,500–2,200 wallpapers
// (raw RGBA held about 90). Source metadata and decode options invalidate the cache naturally.
constexpr std::uint32_t thumbnailMagic=0x50544832; // "PTH2"; legacy raw files used PTH1 and .rgba
// Decode JPEG thumbnails with a scaled IDCT, then filter only the smaller buffer.
// Keep full-resolution decoding and square crops on the original path. CMYK and
// JPEG variants unsupported by TurboJPEG also fall back to that decoder.
std::optional<LoadedImageFile> decodeJpegScaled(const std::vector<std::uint8_t>& bytes,int target,ThumbnailTimer& timer) {
  struct Decoder {
    tjhandle handle=tjInitDecompress();
    ~Decoder(){if(handle)tjDestroy(handle);}
  } decoder;
  if(!decoder.handle)return {};
  int width=0,height=0,subsampling=0,colourspace=0;
  if(tjDecompressHeader3(decoder.handle,bytes.data(),bytes.size(),&width,&height,&subsampling,&colourspace)!=0)return {};
  if(!validImageDimensions(width,height)
      || std::max(width,height)<=target || colourspace==TJCS_CMYK || colourspace==TJCS_YCCK)return {};
  const auto extent=fitImageWithin(width,height,target,target);
  int count=0;const auto* factors=tjGetScalingFactors(&count);
  if(!factors)return {};
  int scaledWidth=width,scaledHeight=height;
  for(int i=0;i<count;++i) {
    const int w=TJSCALED(width,factors[i]),h=TJSCALED(height,factors[i]);
    if(w>=extent.width && h>=extent.height && w<=scaledWidth && h<=scaledHeight){scaledWidth=w;scaledHeight=h;}
  }
  LoadedImageFile image{std::vector<std::uint8_t>(std::size_t(scaledWidth)*scaledHeight*4),scaledWidth,scaledHeight,width,height};
  if(tjDecompress2(decoder.handle,bytes.data(),bytes.size(),image.rgba.data(),scaledWidth,scaledWidth*4,scaledHeight,
      TJPF_RGBA,TJFLAG_ACCURATEDCT|TJFLAG_STOPONWARNING)!=0)return {};
  if(scaledWidth!=extent.width || scaledHeight!=extent.height) {
    timer.change(ThumbnailMetrics::Resize);
    image.rgba=resizeToRgba(image.rgba.data(),scaledWidth,scaledHeight,ResizeSourceLayout::Rgbx,extent.width,extent.height);
    timer.change(ThumbnailMetrics::Decode);
    if(image.rgba.empty())return {};
    image.width=extent.width;image.height=extent.height;
  }
  const auto orientation=exifOrientation(bytes.data(),bytes.size());
  applyImageOrientation(image.rgba,image.width,image.height,orientation);
  if(orientation>=ImageOrientation::Transpose && orientation<=ImageOrientation::Rotate270)std::swap(image.sourceWidth,image.sourceHeight);
  return image;
}
// Scaling inside libwebp skips the full-size RGBA buffer and the separate resize pass.
std::optional<LoadedImageFile> decodeWebpScaled(const std::vector<std::uint8_t>& bytes,int target) {
  WebPDecoderConfig config;
  if(!WebPInitDecoderConfig(&config) || WebPGetFeatures(bytes.data(),bytes.size(),&config.input)!=VP8_STATUS_OK)return {};
  const int width=config.input.width,height=config.input.height;
  if(!validImageDimensions(width,height))return {};
  if(std::max(width,height)<=target)return {};
  const auto extent=fitImageWithin(width,height,target,target);
  LoadedImageFile image{std::vector<std::uint8_t>(std::size_t(extent.width)*extent.height*4),extent.width,extent.height,width,height};
  config.options.use_scaling=1;config.options.scaled_width=extent.width;config.options.scaled_height=extent.height;
  config.output.colorspace=MODE_RGBA;config.output.is_external_memory=1;
  config.output.u.RGBA.rgba=image.rgba.data();config.output.u.RGBA.stride=extent.width*4;config.output.u.RGBA.size=image.rgba.size();
  if(WebPDecode(bytes.data(),bytes.size(),&config)!=VP8_STATUS_OK)return {};
  applyImageOrientation(image.rgba,image.width,image.height,exifOrientation(bytes.data(),bytes.size()));
  if(image.width!=extent.width)std::swap(image.sourceWidth,image.sourceHeight);
  return image;
}
fs::path thumbnailPath(const fs::path& source,int target,bool square) {
  if(target<=0 || target>1024 || isDesktopThumbnailFile(source))return {};
  std::string key=fs::absolute(source).string()+"|"+std::to_string(fs::file_size(source))+"|"
    +std::to_string(fs::last_write_time(source).time_since_epoch().count())+"|"+std::to_string(target)+(square?"|square-v1":"|fit-v1");
  std::uint64_t hash=14695981039346656037ULL;
  for(unsigned char byte:key){hash^=byte;hash*=1099511628211ULL;}
  // One directory and budget per size, so a large view cannot evict the small globe set.
  return cachePath()/"thumbnails"/std::to_string(target)/(std::to_string(hash)+".thumb");
}
std::optional<LoadedImageFile> readThumbnail(const fs::path& path,int limit) {
  if(path.empty())return {};
  std::ifstream file(path,std::ios::binary|std::ios::ate);if(!file)return {};
  const auto length=static_cast<std::size_t>(file.tellg());
  std::array<std::uint32_t,5> header{};
  if(length<=sizeof(header) || length>16*1024*1024)return {};
  file.seekg(0);
  if(!file.read(reinterpret_cast<char*>(header.data()),sizeof(header)) || header[0]!=thumbnailMagic
      || !header[1] || !header[2] || header[1]>static_cast<unsigned>(limit) || header[2]>static_cast<unsigned>(limit)
      || !header[3] || !header[4] || header[3]>32768 || header[4]>32768)return {};
  std::vector<std::uint8_t> webp(length-sizeof(header));
  if(!file.read(reinterpret_cast<char*>(webp.data()),webp.size()))return {};
  int width=0,height=0;
  if(!WebPGetInfo(webp.data(),webp.size(),&width,&height) || width!=static_cast<int>(header[1]) || height!=static_cast<int>(header[2]))return {};
  LoadedImageFile result{{},width,height,static_cast<int>(header[3]),static_cast<int>(header[4])};
  result.rgba.resize(static_cast<std::size_t>(width)*height*4);
  if(!WebPDecodeRGBAInto(webp.data(),webp.size(),result.rgba.data(),result.rgba.size(),width*4))return {};
  std::error_code ignored;fs::last_write_time(path,fs::file_time_type::clock::now(),ignored);
  return result;
}
// Each open has its own flock, so this also serializes workers in the same process.
// Lock the size directory itself: readers need no lock and no extra cache files.
class ThumbnailWriteLock {
public:
  explicit ThumbnailWriteLock(const fs::path& directory) {
    fd=open(directory.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd<0)return;
    while(flock(fd,LOCK_EX)<0) {
      if(errno==EINTR)continue;
      close(fd);fd=-1;break;
    }
  }
  ~ThumbnailWriteLock(){if(fd>=0)close(fd);}
  ThumbnailWriteLock(const ThumbnailWriteLock&)=delete;
  ThumbnailWriteLock& operator=(const ThumbnailWriteLock&)=delete;
  bool acquired()const{return fd>=0;}
private:
  int fd=-1;
};
// Private specialty previews keep their own bounded cache. Shared desktop PNGs
// are written separately without directory-wide locks, scans or eviction.
ThumbnailWarm writeThumbnail(const fs::path& path,const LoadedImageFile& image) {
  if(path.empty())return {};
  fs::create_directories(path.parent_path());
  std::string temporary=path.string()+".tmp-XXXXXX";
  int fd=mkstemp(temporary.data());if(fd<0)return {.failed=true};close(fd);
  struct Temporary {const std::string& path;~Temporary(){unlink(path.c_str());}} cleanup{temporary};
  // Fast encoder settings: thumbnails are written on the cold path, while a picker may be waiting.
  WebPConfig config;WebPPicture picture;WebPMemoryWriter writer;WebPMemoryWriterInit(&writer);
  const bool pictureReady=WebPConfigInit(&config) && WebPPictureInit(&picture);
  bool encodedOk=pictureReady;
  if(encodedOk){config.quality=90;config.method=0;picture.use_argb=1;picture.width=image.width;picture.height=image.height;
    picture.writer=WebPMemoryWrite;picture.custom_ptr=&writer;
    encodedOk=WebPPictureImportRGBA(&picture,image.rgba.data(),image.width*4) && WebPEncode(&config,&picture);}
  if(pictureReady)WebPPictureFree(&picture);
  std::uint8_t* webp=writer.mem;const auto encoded=encodedOk?writer.size:0;
  if(!encoded){WebPMemoryWriterClear(&writer);return {.failed=true};}
  const std::array<std::uint32_t,5> header{thumbnailMagic,static_cast<unsigned>(image.width),static_cast<unsigned>(image.height),static_cast<unsigned>(image.sourceWidth),static_cast<unsigned>(image.sourceHeight)};
  {std::ofstream file(temporary,std::ios::binary);file.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
    file.write(reinterpret_cast<const char*>(webp),static_cast<std::streamsize>(encoded));WebPMemoryWriterClear(&writer);
    file.close();if(!file)return {.failed=true};}
  const auto size=sizeof(header)+encoded;
  ThumbnailWriteLock lock(path.parent_path());
  if(!lock.acquired())return {.failed=true};
  std::error_code error;fs::rename(temporary,path,error);
  if(error)return {.failed=true};
  const ThumbnailWarm result{.created=true,.bytes=size};
  // Occasionally prune only our private files and remove obsolete formats.
  static std::atomic_uint writes=0;
  if(writes.fetch_add(1)%16)return result;
  struct Entry {fs::path path;fs::file_time_type time;std::uintmax_t size;};
  std::vector<Entry> entries;std::uintmax_t bytes=0;
  for(const auto& item:fs::directory_iterator(path.parent_path())) {
    if(item.path().extension()==".rgba"){fs::remove(item.path(),error);continue;} // Legacy raw thumbnails.
    if(item.path().extension()!=".thumb")continue;
    const auto size=item.file_size();bytes+=size;entries.push_back({item.path(),item.last_write_time(),size});
  }
  std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.time<b.time;});
  for(const auto& item:entries){if(bytes<=thumbnailBudget)break;fs::remove(item.path,error);if(!error)bytes-=item.size;}
  // Thumbnails from before the per-size layout are never read again.
  for(const auto& item:fs::directory_iterator(path.parent_path().parent_path(),error))
    if(item.path().extension()==".rgba")fs::remove(item.path(),error);
  return result;
}

// Thumbnails are lossy, so return what later opens will read back: a wallpaper never changes
// slightly between its first and later appearances.
void storeThumbnail(const fs::path& path,LoadedImageFile& image,int limit) {
  try {
    writeThumbnail(path,image);
    if(auto cached=readThumbnail(path,limit))image=std::move(*cached);
  }catch(const fs::filesystem_error&) {}
}
bool isPng(const std::uint8_t* data,std::size_t size) {
  return size>=8 && std::memcmp(data,"\x89PNG\r\n\x1a\n",8)==0;
}
void fitThumbnail(LoadedImageFile& image,int target) {
  const auto extent=fitImageWithin(image.width,image.height,target,target);
  if(extent.width==image.width && extent.height==image.height)return;
  image.rgba=resizeToRgba(image.rgba.data(),image.width,image.height,ResizeSourceLayout::Rgba,extent.width,extent.height);
  image.width=extent.width;image.height=extent.height;
}
std::optional<LoadedImageFile> legacyThumbnail(const fs::path& source,int target) {
  // Retain already-paid-for decodes when migrating from the private WebP cache.
  for(int tier:{target,128,256,512,768,1024})if(tier>=target)
    if(auto image=readThumbnail(thumbnailPath(source,tier,false),tier)){fitThumbnail(*image,target);return image;}
  return {};
}
// Reads, decodes, crops and resizes a source to thumbnail size. `label` names it in errors.
std::expected<LoadedImageFile,std::string> decodeThumbnailSource(RasterDecoder& decoder,const fs::path& source,
                                                                 const std::string& label,int targetSize,bool centerSquareCrop,ThumbnailMetrics* metrics=nullptr) {
  ThumbnailTimer timer(metrics,ThumbnailMetrics::Read);
  std::ifstream file(source, std::ios::binary | std::ios::ate);
  if (!file) return std::unexpected("Cannot open image: " + label);
  const auto length = file.tellg();
  if (length <= 0 || length > static_cast<std::streamoff>(maxImageBytes))
    return std::unexpected("Empty or oversized image file");
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
  file.seekg(0);
  if (!file.read(reinterpret_cast<char*>(bytes.data()), length)) return std::unexpected("Image read failed");
  const bool jpeg = bytes.size() >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff;
  const bool webp = bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0 && std::memcmp(bytes.data() + 8, "WEBP", 4) == 0;
  if(metrics){metrics->sourceBytes+=bytes.size();++metrics->formats[jpeg?0:isPng(bytes.data(),bytes.size())?1:webp?2:3];}
  timer.change(ThumbnailMetrics::Decode);
  struct WebpTiming {
    ThumbnailMetrics* metrics;int format=0;
    std::chrono::steady_clock::time_point started{};
    double cpuStarted=-1;
    ~WebpTiming(){if(metrics) {
      metrics->webpDecodeSeconds[format]+=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
      const auto cpu=thumbnailThreadCpuSeconds();
      if(cpu>=0 && cpuStarted>=0)metrics->webpDecodeCpuSeconds[format]+=std::max(0.0,cpu-cpuStarted);
      else metrics->cpuTimeAvailable=false;
    }}
  } webpTiming{metrics && webp?metrics:nullptr};
  if(webpTiming.metrics) {
    webpTiming.started=std::chrono::steady_clock::now();
    webpTiming.cpuStarted=thumbnailThreadCpuSeconds();
    WebPBitstreamFeatures features{};
    if(WebPGetFeatures(bytes.data(),bytes.size(),&features)==VP8_STATUS_OK) {
      webpTiming.format=std::clamp(features.format,0,2);
      metrics->webpAlpha+=features.has_alpha;metrics->webpAnimated+=features.has_animation;
    }
    ++metrics->webpFormats[webpTiming.format];
  }
  if (auto scaled = jpeg && targetSize > 0 && !centerSquareCrop ? decodeJpegScaled(bytes, targetSize,timer) : std::nullopt) {
    if(metrics)++metrics->scaledJpeg;
    return std::move(*scaled);
  }
  if (auto scaled = webp && targetSize > 0 && !centerSquareCrop ? decodeWebpScaled(bytes, targetSize) : std::nullopt) {
    if(metrics)++metrics->scaledWebp;
    return std::move(*scaled);
  }
  auto decoded = decoder.decode(bytes.data(), bytes.size(), maxImagePixels);
  if (!decoded) return std::unexpected(decoded.error());
  bytes = {};
  LoadedImageFile image{std::move(decoded->pixels), decoded->width, decoded->height, decoded->width, decoded->height};
  timer.change(ThumbnailMetrics::Resize);
  if (centerSquareCrop) {
    const int side = std::min(image.width, image.height);
    std::vector<std::uint8_t> cropped(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y)
      std::memcpy(cropped.data() + static_cast<std::size_t>(y) * side * 4,
        image.rgba.data() + (static_cast<std::size_t>(y + (image.height - side) / 2) * image.width
        + (image.width - side) / 2) * 4, static_cast<std::size_t>(side) * 4);
    image.rgba = std::move(cropped); image.width = side; image.height = side;
  }
  if (targetSize > 0 && std::max(image.width, image.height) > targetSize) {
    const auto extent = fitImageWithin(image.width, image.height, targetSize, targetSize);
    image.rgba = resizeToRgba(image.rgba.data(), image.width, image.height, ResizeSourceLayout::Rgba,
      extent.width, extent.height);
    if (image.rgba.empty()) return std::unexpected("Image resize failed");
    image.width = extent.width; image.height = extent.height;
  }
  return image;
}
}
std::expected<DecodedRasterImage, std::string>
RasterDecoder::decode(const std::uint8_t* data, std::size_t size, std::size_t maxPixels) {
  if (!data || !size || size > maxImageBytes) return std::unexpected("Empty or oversized image");
  const bool webp = size >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0;
  int width = 0, height = 0, channels = 0;
  const bool valid = webp ? WebPGetInfo(data, size, &width, &height)
    : stbi_info_from_memory(data, static_cast<int>(size), &width, &height, &channels);
  const auto limit = maxPixels ? std::min(maxPixels, maxImagePixels) : maxImagePixels;
  if (!valid || !validImageDimensions(width,height,limit))
    return std::unexpected("Invalid image or image exceeds the 64-megapixel limit");
  DecodedRasterImage result{{}, width, height};
  if (webp) {
    result.pixels.resize(static_cast<std::size_t>(width) * height * 4);
    if (!WebPDecodeRGBAInto(data, size, result.pixels.data(), result.pixels.size(), width * 4))
      return std::unexpected("Could not decode WebP image");
  } else {
    // PNG only: in optimised builds Wuffs decodes PNG about 1.5–1.9× faster than stb, with
    // identical pixels, and applies EXIF orientation itself. Its JPEG pixels differ slightly from
    // stb's (up to 3 per channel), so JPEG stays on stb and looks as it always has.
    if (isPng(data, size)) {
      if (auto fast = noctalia::theme::decodeThemeRasterImage(data, size); fast && !fast->pixels.empty()) {
        result.pixels = std::move(fast->pixels); result.width = fast->width; result.height = fast->height;
        return result;
      }
    }
    auto* rgba = stbi_load_from_memory(data, static_cast<int>(size), &width, &height, &channels, 4);
    if (!rgba) return std::unexpected("Could not decode PNG/JPEG image");
    result.pixels.resize(static_cast<std::size_t>(width) * height * 4);
    std::memcpy(result.pixels.data(), rgba, result.pixels.size());
    stbi_image_free(rgba);
  }
  applyImageOrientation(result.pixels, result.width, result.height, exifOrientation(data, size));
  return result;
}
std::expected<LoadedImageFile, std::string>
RasterDecoder::loadFile(const std::string& path, int targetSize, bool centerSquareCrop) {
  fs::path source;
  ImageAdjustments adjustments;
  try {
    if (path.starts_with(imagePreviewPrefix)) {
      const auto draft = Json::parse(path.substr(imagePreviewPrefix.size()));
      source = draft.at("source").get<std::string>();
      adjustments = parseImageAdjustments(draft.at("adjustments"));
      if (!source.is_absolute() || isVideo(source)) throw std::runtime_error("Image preview requires a local still image");
    } else {
      source = path.starts_with("https://") ? onlineThumbnail(path, &active) : mediaPoster(path, &active);
      if (!path.starts_with("https://") && !isVideo(path)) adjustments = loadImageAdjustments(path);
    }
  }
  catch (const std::exception& e) { return std::unexpected(e.what()); }
  // Only original local still images enter the desktop cache. Draft adjustments,
  // remote provider files and video posters must not pollute shared originals.
  if(targetSize>0 && targetSize<=1024 && !centerSquareCrop && !path.starts_with("https://") && !isVideo(path)) {
    try {if(const auto original=desktopThumbnailSource(source)) {
      auto image=readDesktopThumbnail(*original,targetSize);
      if(!image) {
        const int tier=desktopThumbnailTier(targetSize);
        image=legacyThumbnail(source,tier);
        if(!image) {
          auto decoded=decodeThumbnailSource(*this,source,path,tier,false);
          if(!decoded)return std::unexpected(decoded.error());
          image=std::move(*decoded);
        }
        if(desktopThumbnailSource(source)!=original)return std::unexpected("Image changed while preparing thumbnail");
        writeDesktopThumbnail(*original,tier,*image);
        fitThumbnail(*image,targetSize);
      }
      adjustImagePixels(image->rgba,adjustments,image->width,image->height);return std::move(*image);
    }}catch(const fs::filesystem_error&){} // An unavailable disk cache must not prevent display.
  }
  fs::path thumbnail;
  try {thumbnail=thumbnailPath(source,targetSize,centerSquareCrop);if(auto image=readThumbnail(thumbnail,targetSize)){
    adjustImagePixels(image->rgba,adjustments,image->width,image->height);return std::move(*image);
  }}
  catch(const fs::filesystem_error&) {thumbnail.clear();}
  auto image = decodeThumbnailSource(*this, source, path, targetSize, centerSquareCrop);
  if (!image) return std::unexpected(image.error());
  storeThumbnail(thumbnail,*image,targetSize);
  adjustImagePixels(image->rgba,adjustments,image->width,image->height);
  return std::move(*image);
}
ThumbnailWarm warmThumbnail(const fs::path& source,int targetSize,std::uintmax_t budget) {
  ThumbnailWriteBudget writes(budget?budget:thumbnailBudget);
  return warmThumbnail(source,targetSize,writes);
}
ThumbnailWarm warmThumbnail(const fs::path& source,int targetSize,ThumbnailWriteBudget& budget,ThumbnailMetrics* metrics) {
  ThumbnailTimer lookup(metrics,ThumbnailMetrics::Lookup);
  // Sources that failed are retried only after they change: their key holds size and mtime.
  static std::mutex failing;static std::set<std::string> failed;
  if(isVideo(source))return {};
  fs::path thumbnail;
  std::optional<DesktopThumbnailSource> original;
  try {
    original=desktopThumbnailSource(source);
    if(!original || !desktopThumbnailTier(targetSize))return {.failed=true};
    thumbnail=thumbnailPath(source,targetSize,false);
    if(readDesktopThumbnail(*original,targetSize))return {};
  }catch(const fs::filesystem_error&){return {.failed=true};}
  {std::lock_guard lock(failing);if(failed.contains(thumbnail.string()))return {.failed=true};}
  // Only fills the cache: no read-back or image adjustments, which loadFile adds for display.
  const int tier=desktopThumbnailTier(targetSize);
  RasterDecoder decoder;
  auto legacy=legacyThumbnail(source,tier);
  lookup.stop();
  if(metrics && legacy)++metrics->legacyHits;
  auto image=legacy?std::expected<LoadedImageFile,std::string>(std::move(*legacy)):decodeThumbnailSource(decoder,source,source.string(),tier,false,metrics);
  if(!image){std::lock_guard lock(failing);failed.insert(thumbnail.string());return {.failed=true};}
  if(metrics && !legacy) {
    const auto pixels=std::uint64_t(image->sourceWidth)*image->sourceHeight;
    metrics->sourcePixels+=pixels;metrics->maxSourcePixels=std::max(metrics->maxSourcePixels,pixels);
  }
  ThumbnailTimer encoding(metrics,ThumbnailMetrics::EncodeWrite);
  try{return writeDesktopThumbnail(*original,tier,*image,&budget);}
  catch(const fs::filesystem_error&){return {.failed=true};}
}
std::uintmax_t thumbnailCacheBytes(int targetSize) {
  std::uintmax_t bytes=0;std::error_code error;
  DesktopThumbnailSource dummy;dummy.uri="file:///";
  const auto directory=desktopThumbnailPath(dummy,desktopThumbnailTier(targetSize)).parent_path();
  for(const auto& item:fs::directory_iterator(directory,error))
    if(item.path().extension()==".png"){const auto size=item.file_size(error);if(!error)bytes+=size;}
  return bytes;
}
bool copyLockScreenPng(const fs::path& source,const fs::path& staging) {
  if(lower(source.extension().string())!=".png")return false;
  std::ifstream input(source,std::ios::binary|std::ios::ate);
  const auto size=input.tellg();
  if(size<45 || size>static_cast<std::streamoff>(maxImageBytes))return false;
  std::string bytes(static_cast<std::size_t>(size),'\0');
  input.seekg(0);
  if(!input.read(bytes.data(),size))return false;
  const auto* data=reinterpret_cast<const std::uint8_t*>(bytes.data());
  if(!isPng(data,bytes.size()) || exifOrientation(data,bytes.size())!=ImageOrientation::Normal)return false;
  // APNGs need a poster. libpng validates the complete static stream below,
  // including checksums and the pixel data, before we stage the original bytes.
  for(std::size_t pos=8;bytes.size()-pos>=12;) {
    const auto length=png_get_uint_32(data+pos);
    if(length>bytes.size()-pos-12)break;
    const auto chunk=std::string_view(bytes).substr(pos+4,4);
    if(chunk=="acTL")return false;
    if(chunk=="IEND")break;
    pos+=length+12;
  }
  if(!validPngPixels(bytes))throw std::runtime_error("Invalid lock screen PNG");
  writeFileAtomic(staging,bytes);
  return true;
}
void exportAdjustedImage(const fs::path& source,const fs::path& destination,const ImageAdjustments& settings) {
  if(lower(destination.extension().string())!=".png")throw std::runtime_error("Export destination must end in .png");
  if(fs::exists(destination))throw std::runtime_error("Export destination already exists");
  RasterDecoder decoder;const auto image=decoder.loadFile(imageAdjustmentPreview(fs::absolute(source),settings),0,false);
  if(!image)throw std::runtime_error(image.error());
  const auto parent=fs::absolute(destination).parent_path();fs::create_directories(parent);
  std::string temporary=(parent/".ballpaper-export-XXXXXX").string();const int fd=mkstemp(temporary.data());
  if(fd<0)throw std::runtime_error("Cannot create exported image");
  struct File {
    FILE* stream;
    const std::string& path;
    ~File(){if(stream)fclose(stream);unlink(path.c_str());}
  } file{fdopen(fd,"wb"),temporary};
  if(!file.stream){close(fd);throw std::runtime_error("Cannot open exported PNG");}
  if(!writeExportPng(file.stream,*image) || fsync(fd)!=0)throw std::runtime_error("Cannot write exported PNG");
  // link() is an atomic no-replace publication in the destination directory.
  if(link(temporary.c_str(),fs::absolute(destination).c_str())!=0)throw std::runtime_error("Could not publish PNG; destination may already exist");
}

}
