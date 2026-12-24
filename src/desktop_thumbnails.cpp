#include "desktop_thumbnails.h"
#include "png_codec.h"
#include "render/core/image_resize.h"
#include <glib.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace ballpaper {
namespace {
constexpr std::array<int,4> tiers{128,256,512,1024};
constexpr std::array<const char*,4> directories{"normal","large","x-large","xx-large"};
fs::path desktopRoot() {
  const char* cache=getenv("XDG_CACHE_HOME");
  if(cache && *cache && fs::path(cache).is_absolute())return fs::path(cache)/"thumbnails";
  const char* home=getenv("HOME");
  return home && *home?fs::path(home)/".cache/thumbnails":fs::path{};
}
bool inside(const fs::path& path,const fs::path& root) {
  const auto relative=path.lexically_relative(root);
  return !relative.empty() && *relative.begin()!="..";
}
std::optional<std::int64_t> integer(const char* text) {
  if(!text)return {};
  const std::string_view value(text);std::int64_t result=0;
  const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),result);
  if(error!=std::errc{} || end!=value.data()+value.size())return {};
  return result;
}
// libpng's longjmp stays inside these C-style helpers. C++ owners live in their
// callers, so errors cannot jump over destructors or invalidate automatic owners.
void pngError(png_structp png,const char*){png_longjmp(png,1);}
void pngWarning(png_structp,const char*){}
bool readInfo(png_structp png,png_infop info,FILE* file) {
  if(setjmp(png_jmpbuf(png)))return false;
  png_init_io(png,file);png_set_user_limits(png,1024,1024);
  png_set_chunk_malloc_max(png,64*1024);png_set_chunk_cache_max(png,32);
  png_read_info(png,info);return true;
}
bool readPixels(png_structp png,png_infop info,png_bytepp rows) {
  if(setjmp(png_jmpbuf(png)))return false;
  png_read_image(png,rows);png_read_end(png,info);return true;
}
bool rgbaFormat(png_structp png,png_infop info) {
  if(setjmp(png_jmpbuf(png)))return false;
  const int type=png_get_color_type(png,info),depth=png_get_bit_depth(png,info);
  if(depth==16)png_set_strip_16(png);
  if(type==PNG_COLOR_TYPE_PALETTE)png_set_palette_to_rgb(png);
  if(type==PNG_COLOR_TYPE_GRAY && depth<8)png_set_expand_gray_1_2_4_to_8(png);
  if(png_get_valid(png,info,PNG_INFO_tRNS))png_set_tRNS_to_alpha(png);
  else if(!(type&PNG_COLOR_MASK_ALPHA))png_set_add_alpha(png,255,PNG_FILLER_AFTER);
  if(type==PNG_COLOR_TYPE_GRAY || type==PNG_COLOR_TYPE_GRAY_ALPHA)png_set_gray_to_rgb(png);
  png_set_interlace_handling(png);png_read_update_info(png,info);return true;
}
struct PngReader {
  FILE* file=nullptr;
  png_structp png=png_create_read_struct(PNG_LIBPNG_VER_STRING,nullptr,pngError,pngWarning);
  png_infop info=png?png_create_info_struct(png):nullptr;
  ~PngReader(){if(png)png_destroy_read_struct(&png,&info,nullptr);if(file)fclose(file);}
};
const char* attribute(png_structp png,png_infop info,const char* key) {
  png_textp text=nullptr;const int count=png_get_text(png,info,&text,nullptr);
  for(int i=0;i<count;++i)if(std::string_view(text[i].key)==key)return text[i].text;
  return nullptr;
}
std::optional<LoadedImageFile> readOne(const fs::path& path,const DesktopThumbnailSource& source,int tier) {
  std::error_code error;const auto bytes=fs::file_size(path,error);
  if(error || bytes>16*1024*1024)return {};
  PngReader reader;if(!reader.png || !reader.info)return {};
  reader.file=fopen(path.c_str(),"rb");if(!reader.file || !readInfo(reader.png,reader.info,reader.file))return {};
  const int width=png_get_image_width(reader.png,reader.info),height=png_get_image_height(reader.png,reader.info);
  if(width<=0 || height<=0 || width>tier || height>tier || !rgbaFormat(reader.png,reader.info))return {};
  if(png_get_rowbytes(reader.png,reader.info)!=std::size_t(width)*4)return {};
  LoadedImageFile image{std::vector<std::uint8_t>(std::size_t(width)*height*4),width,height,width,height};
  std::vector<png_bytep> rows(height);
  for(int y=0;y<height;++y)rows[y]=image.rgba.data()+std::size_t(y)*width*4;
  // Read end metadata too: other generators may put their text after IDAT.
  if(!readPixels(reader.png,reader.info,rows.data()))return {};
  const auto uri=attribute(reader.png,reader.info,"Thumb::URI");
  if(!uri || source.uri!=uri || integer(attribute(reader.png,reader.info,"Thumb::MTime"))!=source.seconds)return {};
  if(const auto value=attribute(reader.png,reader.info,"Thumb::Size"))
    if(integer(value)!=static_cast<std::int64_t>(source.size))return {};
  if(const auto value=attribute(reader.png,reader.info,"X-Ballpaper::MTimeNS"))
    if(integer(value)!=source.nanoseconds)return {};
  const auto w=integer(attribute(reader.png,reader.info,"Thumb::Image::Width"));
  const auto h=integer(attribute(reader.png,reader.info,"Thumb::Image::Height"));
  if(w && h && *w>0 && *h>0 && *w<=32768 && *h<=32768) {
    // Some desktop writers record unrotated source dimensions for upright pixels.
    const auto upright=std::abs(*w*height-*h*width),rotated=std::abs(*h*height-*w*width);
    if(std::min(upright,rotated)<=std::max(*w,*h)) {
      image.sourceWidth=rotated<upright?*h:*w;image.sourceHeight=rotated<upright?*w:*h;
    }
  }
  return image;
}
bool privateDirectory(const fs::path& directory) {
  if(directory.empty())return false;
  std::error_code error;fs::create_directories(directory.parent_path(),error);
  if(error)return false;
  if(mkdir(directory.c_str(),0700)!=0 && errno!=EEXIST)return false;
  return fs::is_directory(directory,error);
}
}
int desktopThumbnailTier(int requested) {
  if(requested<=0 || requested>1024)return 0;
  for(const int tier:tiers)if(requested<=tier)return tier;
  return 0;
}
std::optional<DesktopThumbnailSource> desktopThumbnailSource(const fs::path& path) {
  const auto root=desktopRoot();if(root.empty())return {};
  const auto absolute=fs::absolute(path).lexically_normal();
  if(isDesktopThumbnailFile(absolute))return {};
  struct stat info{};
  if(stat(absolute.c_str(),&info)!=0 || !S_ISREG(info.st_mode) || access(absolute.c_str(),R_OK)!=0)return {};
  char* uri=g_filename_to_uri(absolute.c_str(),nullptr,nullptr);if(!uri)return {};
  DesktopThumbnailSource result{absolute,uri,static_cast<std::uintmax_t>(info.st_size),info.st_mtim.tv_sec,info.st_mtim.tv_nsec};
  g_free(uri);return result;
}
bool isDesktopThumbnailFile(const fs::path& path) {
  const auto root=desktopRoot();if(root.empty())return false;
  const auto absolute=fs::absolute(path).lexically_normal();
  if(inside(absolute,root))return true;
  std::error_code error;const auto canonical=fs::weakly_canonical(absolute,error);
  if(error)return false;
  const auto canonicalRoot=fs::weakly_canonical(root,error);
  return !error && inside(canonical,canonicalRoot);
}
fs::path desktopThumbnailPath(const DesktopThumbnailSource& source,int tier) {
  char* digest=g_compute_checksum_for_string(G_CHECKSUM_MD5,source.uri.c_str(),source.uri.size());
  const std::string name=std::string(digest)+".png";g_free(digest);
  for(std::size_t i=0;i<tiers.size();++i)if(tiers[i]==tier)return desktopRoot()/directories[i]/name;
  return {};
}
std::optional<LoadedImageFile> readDesktopThumbnail(const DesktopThumbnailSource& source,int requested) {
  const int minimum=desktopThumbnailTier(requested);if(!minimum)return {};
  for(const int tier:tiers)if(tier>=minimum)if(auto image=readOne(desktopThumbnailPath(source,tier),source,tier)) {
    // The directory name alone is not proof of resolution. Reject an undersized
    // entry when its metadata says that the original can supply more pixels.
    if(std::max(image->width,image->height)<std::min(requested,std::max(image->sourceWidth,image->sourceHeight)))continue;
    if(desktopThumbnailSource(source.path)!=source)return {};
    const auto extent=fitImageWithin(image->width,image->height,requested,requested);
    if(extent.width!=image->width || extent.height!=image->height) {
      image->rgba=resizeToRgba(image->rgba.data(),image->width,image->height,ResizeSourceLayout::Rgba,extent.width,extent.height);
      if(image->rgba.empty())return {};
      image->width=extent.width;image->height=extent.height;
    }
    return image;
  }
  return {};
}
ThumbnailWarm writeDesktopThumbnail(const DesktopThumbnailSource& source,int tier,const LoadedImageFile& image,ThumbnailWriteBudget* budget) {
  if(!desktopThumbnailTier(tier) || desktopThumbnailTier(tier)!=tier || image.width<=0 || image.height<=0
      || image.width>tier || image.height>tier || image.rgba.size()!=std::size_t(image.width)*image.height*4)return {.failed=true};
  if(desktopThumbnailSource(source.path)!=source)return {.failed=true};
  const auto target=desktopThumbnailPath(source,tier);
  if(!privateDirectory(target.parent_path().parent_path()) || !privateDirectory(target.parent_path()))return {.failed=true};
  std::string temporary=target.string()+".ballpaper-XXXXXX";const int fd=mkstemp(temporary.data());
  if(fd<0)return {.failed=true};
  struct Output {
    const std::string& path;FILE* file;
    ~Output(){if(file)fclose(file);unlink(path.c_str());}
  } output{temporary,fdopen(fd,"wb")};
  if(!output.file){close(fd);return {.failed=true};}
  const std::array<std::string,7> values{source.uri,std::to_string(source.seconds),std::to_string(source.size),
    std::to_string(source.nanoseconds),std::to_string(image.sourceWidth),std::to_string(image.sourceHeight),"Ballpaper"};
  const std::array<const char*,7> keys{"Thumb::URI","Thumb::MTime","Thumb::Size","X-Ballpaper::MTimeNS","Thumb::Image::Width","Thumb::Image::Height","Software"};
  std::array<png_text,7> text{};
  for(std::size_t i=0;i<text.size();++i){text[i].compression=PNG_TEXT_COMPRESSION_NONE;text[i].key=const_cast<char*>(keys[i]);text[i].text=const_cast<char*>(values[i].c_str());}
  if(!writeThumbnailPng(output.file,image,text))return {.failed=true};
  const auto length=ftell(output.file);if(length<=0)return {.failed=true};
  if(desktopThumbnailSource(source.path)!=source)return {.failed=true};
  const auto bytes=static_cast<std::uintmax_t>(length);
  if(budget && !budget->reserve(bytes))return {.full=true};
  if(rename(temporary.c_str(),target.c_str())!=0){if(budget)budget->release(bytes);return {.failed=true};}
  return {.created=true,.bytes=bytes};
}
}
