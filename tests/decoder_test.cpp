#include "decoder.h"
#include "image_adjustments.h"
#include <cairo.h>
#include <webp/encode.h>
#include <turbojpeg.h>
#include "render/core/image_orientation.h"
#include "render/core/image_resize.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <unistd.h>
#include <array>
#include <cstring>
#include <random>
// Static copies: the reference decoder for comparisons, without clashing with the library's stb.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb/stb_image_write.h>

void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<std::uint8_t> encoded(bool jpeg) {
  // Noise, so codec differences (such as JPEG IDCT rounding) show up in the pixels.
  constexpr int width=64,height=48;std::vector<std::uint8_t> rgb(width*height*3);std::mt19937 random(7);
  for(auto& value:rgb)value=static_cast<std::uint8_t>(random());
  std::vector<std::uint8_t> bytes;
  const auto write=[](void* context,void* data,int size){auto& out=*static_cast<std::vector<std::uint8_t>*>(context);out.insert(out.end(),static_cast<std::uint8_t*>(data),static_cast<std::uint8_t*>(data)+size);};
  if(jpeg)stbi_write_jpg_to_func(write,&bytes,width,height,3,rgb.data(),90);
  else stbi_write_png_to_func(write,&bytes,width,height,3,rgb.data(),width*3);
  return bytes;
}
// The decoder must match stb exactly: PNG through its fast path, and JPEG through stb itself.
void matchesStb(ballpaper::RasterDecoder& decoder,bool jpeg) {
  const auto bytes=encoded(jpeg);int width=0,height=0,channels=0;
  auto* reference=stbi_load_from_memory(bytes.data(),static_cast<int>(bytes.size()),&width,&height,&channels,4);
  check(reference,"Reference decode failed");
  const auto decoded=decoder.decode(bytes.data(),bytes.size(),0);
  const bool same=decoded && decoded->width==width && decoded->height==height
    && std::memcmp(decoded->pixels.data(),reference,decoded->pixels.size())==0;
  stbi_image_free(reference);
  check(same,jpeg?"JPEG did not decode like stb":"PNG fast path differs from stb");
}
// Odd dimensions exercise scaled-IDCT rounding; EXIF must preserve the original
// dimensions even when the thumbnail is square or only one pixel wide.
void jpegThumbnails(ballpaper::RasterDecoder& decoder,const std::filesystem::path& root) {
  constexpr int width=2051,height=1027;
  std::vector<std::uint8_t> rgb(std::size_t(width)*height*3);
  for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
    const auto at=(std::size_t(y)*width+x)*3;
    rgb[at]=x*255/(width-1);rgb[at+1]=y*255/(height-1);rgb[at+2]=x<width/2?40:210;
  }
  const auto path=root/"scaled.jpg";
  check(stbi_write_jpg(path.c_str(),width,height,3,rgb.data(),95),"Cannot write JPEG fixture");
  std::ifstream input(path,std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)),{});
  const auto full=decoder.decode(bytes.data(),bytes.size(),0);
  const auto loaded=decoder.loadFile(path.string(),0,false);
  check(full && loaded && loaded->rgba==full->pixels,"Full-size JPEG pixels changed");
  check(ballpaper::warmThumbnail(path,1024).created,"Cannot warm JPEG thumbnail");
  const auto cached=ballpaper::warmThumbnail(path,1024);
  check(!cached.created && !cached.failed && !cached.full,"Cached JPEG was rebuilt");
  for(const int target:{1,64,256,1024,1025,4096}) {
    const auto image=decoder.loadFile(path.string(),target,false);
    const auto extent=fitImageWithin(width,height,target,target);
    check(image && image->width==extent.width && image->height==extent.height
      && image->sourceWidth==width && image->sourceHeight==height,"Scaled JPEG dimensions changed");
    const auto again=decoder.loadFile(path.string(),target,false);
    check(again && again->rgba==image->rgba,"JPEG thumbnail changed on a cache hit");
    const auto reference=resizeToRgba(full->pixels.data(),width,height,ResizeSourceLayout::Rgba,extent.width,extent.height);
    double error=0;
    for(std::size_t i=0;i<reference.size();++i) {
      error+=std::abs(int(image->rgba[i])-int(reference[i]));
      if(i%4==3)check(image->rgba[i]==255,"JPEG thumbnail lost opacity");
    }
    check(error/reference.size()<3.0,"Scaled JPEG differs excessively from full-size filtering");
  }
  // 1025 bypasses the disk cache, so these compare orientation exactly without
  // introducing a second lossy WebP encode in a different orientation.
  const auto unrotated=decoder.loadFile(path.string(),1025,false);
  for(int orientation=2;orientation<=8;++orientation) {
    std::vector<std::uint8_t> oriented=bytes;
    const std::vector<std::uint8_t> exif{0xff,0xe1,0,34,'E','x','i','f',0,0,'I','I',42,0,8,0,0,0,
      1,0,0x12,1,3,0,1,0,0,0,static_cast<std::uint8_t>(orientation),0,0,0,0,0,0,0};
    oriented.insert(oriented.begin()+2,exif.begin(),exif.end());
    const auto rotatedPath=root/("orientation-"+std::to_string(orientation)+".jpg");
    {std::ofstream out(rotatedPath,std::ios::binary);out.write(reinterpret_cast<const char*>(oriented.data()),oriented.size());}
    auto expected=unrotated->rgba;int w=unrotated->width,h=unrotated->height;
    applyImageOrientation(expected,w,h,static_cast<ImageOrientation>(orientation));
    const auto image=decoder.loadFile(rotatedPath.string(),1025,false);
    check(image && image->width==w && image->height==h && image->rgba==expected,"Scaled JPEG ignored EXIF orientation");
    check(image->sourceWidth==(orientation>=5?height:width) && image->sourceHeight==(orientation>=5?width:height),
      "Rotated JPEG lost source dimensions");
    if(orientation==6) {
      auto pixels=full->pixels;int outWidth=width,outHeight=height;
      applyImageOrientation(pixels,outWidth,outHeight,ImageOrientation::Rotate90);
      const auto output=root/"rotated.png";
      ballpaper::exportAdjustedImage(rotatedPath,output,{});
      const auto exported=decoder.loadFile(output.string(),0,false);
      check(exported && exported->width==outWidth && exported->height==outHeight && exported->rgba==pixels,
        "PNG export changed the oriented full-resolution JPEG");
    }
  }
  const auto square=decoder.loadFile(path.string(),64,true);
  check(square && square->width==64 && square->height==64 && square->sourceWidth==width,"JPEG square crop changed");
  // Progressive and greyscale JPEGs should use the same fitting rules; CMYK must
  // remain readable through the original decoder when RGB output is unsupported.
  for(const int format:{TJPF_RGB,TJPF_GRAY,TJPF_CMYK}) {
    const int channels=tjPixelSize[format];std::vector<std::uint8_t> pixels(std::size_t(width)*height*channels,100);
    unsigned char* compressed=nullptr;unsigned long length=0;
    const auto encoder=tjInitCompress();check(encoder,"Cannot create JPEG fixture encoder");
    const int result=tjCompress2(encoder,pixels.data(),width,0,height,format,&compressed,&length,
      format==TJPF_GRAY?TJSAMP_GRAY:TJSAMP_444,90,TJFLAG_PROGRESSIVE);
    tjDestroy(encoder);check(result==0,"Cannot encode JPEG variant");
    const auto variant=root/("variant-"+std::to_string(format)+".jpg");
    {std::ofstream out(variant,std::ios::binary);out.write(reinterpret_cast<const char*>(compressed),length);}
    tjFree(compressed);
    const auto image=decoder.loadFile(variant.string(),256,false);
    check(image && image->width==256 && image->height==128 && image->sourceWidth==width,"JPEG variant failed");
  }
  // A truncated header is rejected, including when a scaled thumbnail was requested.
  {std::ofstream out(root/"broken.jpg",std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),20);}
  check(!decoder.loadFile((root/"broken.jpg").string(),64,false),"Truncated JPEG accepted");
  auto oversized=bytes;bool found=false;
  for(std::size_t i=0;i+8<oversized.size();++i)if(oversized[i]==0xff && oversized[i+1]==0xc0) {
    // A small scaled output must not bypass the 64-megapixel source limit.
    oversized[i+5]=oversized[i+7]=9000>>8;oversized[i+6]=oversized[i+8]=9000&255;found=true;break;
  }
  check(found,"JPEG fixture has no baseline frame header");
  {std::ofstream out(root/"oversized.jpg",std::ios::binary);out.write(reinterpret_cast<const char*>(oversized.data()),oversized.size());}
  check(!decoder.loadFile((root/"oversized.jpg").string(),64,false),"Scaled JPEG bypassed source pixel limit");
}
int main() {
  ballpaper::RasterDecoder decoder;
  try {
    char cache[]="/tmp/ballpaper-thumbnails-test-XXXXXX";check(mkdtemp(cache),"Cannot create cache fixture");
    setenv("XDG_CACHE_HOME",cache,1);
    setenv("XDG_CONFIG_HOME",cache,1);
    std::vector<std::uint8_t> png;
    auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 12, 8);
    auto* context = cairo_create(surface); cairo_set_source_rgb(context, 0.8, 0.2, 0.4); cairo_paint(context);
    cairo_surface_write_to_png_stream(surface, [](void* closure, const unsigned char* data, unsigned length) {
      auto& bytes = *static_cast<std::vector<std::uint8_t>*>(closure);
      bytes.insert(bytes.end(), data, data + length); return CAIRO_STATUS_SUCCESS;
    }, &png);
    cairo_destroy(context); cairo_surface_destroy(surface);
    const auto decoded = decoder.decode(png.data(), png.size(), 1000);
    check(decoded && decoded->width == 12 && decoded->height == 8 && decoded->pixels.size() == 384, "PNG decoding failed");
    check(!decoder.decode(png.data(), png.size(), 20), "Declared pixel limit ignored");
    check(!decoder.decode(png.data(), 18, 1000), "Truncated PNG accepted");
    check(!decoder.decode(nullptr, 0, 1000), "Empty input accepted");
    std::uint8_t* webp = nullptr;
    const auto length = WebPEncodeLosslessRGBA(decoded->pixels.data(), 12, 8, 48, &webp);
    const auto image = decoder.decode(webp, length, 1000); WebPFree(webp);
    check(image && image->pixels == decoded->pixels, "Lossless WebP pixels changed");
    char path[] = "/tmp/ballpaper-image-XXXXXX"; const int fd = mkstemp(path); check(fd >= 0, "Cannot create fixture"); close(fd);
    { std::ofstream file(path, std::ios::binary); file.write(reinterpret_cast<const char*>(png.data()), png.size()); }
    const auto small = decoder.loadFile(path, 4, false);
    const auto square = decoder.loadFile(path, 4, true);
    check(small && small->width == 4 && small->height == 3 && small->sourceWidth == 12, "Thumbnail bounds or source dimensions lost");
    check(square && square->width == 4 && square->height == 4, "Square crop failed");
    auto warm=decoder.loadFile(path,4,false);
    check(warm && warm->rgba==small->rgba && warm->sourceWidth==12,"Cached thumbnail changed pixels or dimensions");
    // Thumbnails live in one folder per size.
    const auto thumbnails=[&]{std::vector<std::filesystem::path> files;
      for(const auto& entry:std::filesystem::recursive_directory_iterator(std::filesystem::path(cache)/"ballpaper/thumbnails"))
        if(entry.is_regular_file())files.push_back(entry.path());
      return files;};
    check(!thumbnails().empty(),"No thumbnail was cached");
    for(const auto& file:thumbnails()) {
      check(file.extension()==".thumb","Thumbnail is not a .thumb file");
      std::ifstream in(file,std::ios::binary);std::array<std::uint32_t,5> header{};in.read(reinterpret_cast<char*>(header.data()),sizeof(header));
      check(header[0]==0x50544832,"Thumbnail is not in the WebP format");
    }
    for(const auto& file:thumbnails())std::ofstream(file)<<"damaged cache";
    warm=decoder.loadFile(path,4,true);check(warm && warm->rgba==square->rgba,"Damaged thumbnail did not regenerate");
    // A legacy raw PTH1 thumbnail at the same path must be ignored and replaced.
    for(const auto& file:thumbnails()) {
      const std::array<std::uint32_t,5> legacy{0x50544831,static_cast<std::uint32_t>(small->width),static_cast<std::uint32_t>(small->height),12,8};
      std::vector<std::uint8_t> wrong(small->rgba.size(),0x7f);
      std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<const char*>(legacy.data()),sizeof(legacy));
      out.write(reinterpret_cast<const char*>(wrong.data()),static_cast<std::streamsize>(wrong.size()));
    }
    warm=decoder.loadFile(path,4,true);check(warm && warm->rgba==square->rgba && warm->width==square->width,"Legacy raw thumbnail was read");
    matchesStb(decoder,false);matchesStb(decoder,true);
    jpegThumbnails(decoder,cache);
    ballpaper::saveImageAdjustments(path,{120});
    auto adjusted=decoder.loadFile(path,4,false);
    auto expected=small->rgba;ballpaper::adjustImagePixels(expected,{120});
    check(adjusted && adjusted->rgba==expected,"Warm thumbnail ignored saved adjustment");
    const auto preview=decoder.loadFile(ballpaper::imageAdjustmentPreview(path,{}),4,false);
    check(preview && preview->rgba==small->rgba,"Original comparison used saved edits");
    const auto draft=decoder.loadFile(ballpaper::imageAdjustmentPreview(path,{-120}),4,false);
    expected=small->rgba;ballpaper::adjustImagePixels(expected,{-120});
    check(draft && draft->rgba==expected,"Draft preview used saved settings");
    check(ballpaper::loadImageAdjustments(path).hue==120,"Preview saved a draft");
    ballpaper::saveImageAdjustments(path,{});
    warm=decoder.loadFile(path,4,false);check(warm && warm->rgba==small->rgba,"Cache compounded edits or reset failed");
    {std::ofstream file(path);file<<"corrupt replacement image";}
    check(!decoder.loadFile(path,4,false),"Changed source reused a stale thumbnail");
    unlink(path);std::filesystem::remove_all(cache);
    std::cout << "raster decoder checks passed\n"; return 0;
  } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
