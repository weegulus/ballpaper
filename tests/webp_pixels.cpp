// Built twice: once with the private decoder and once with the system library.
// Separate processes prevent ELF interposition from making a comparison vacuous.
#include <webp/decode.h>
#include <webp/encode.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;
void generate(const fs::path& directory) {
  fs::create_directories(directory);
  const std::array<std::array<int,2>,5> sizes{{{1,1},{3,17},{31,65},{257,129},{1537,865}}};
  for (const auto& size : sizes) for (bool alpha : {false,true}) for (bool lossless : {false,true}) {
    const auto [w,h] = size;
    std::vector<std::uint8_t> pixels(std::size_t(w)*h*4);
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
      const auto at=(std::size_t(y)*w+x)*4;
      pixels[at]=(x*19+y*3)%256; pixels[at+1]=(y*17+x/7)%256;
      pixels[at+2]=((x/11+y/13)%2)*255; pixels[at+3]=alpha?(x*7+y*11)%256:255;
    }
    std::uint8_t* encoded=nullptr;
    const auto bytes=lossless ? WebPEncodeLosslessRGBA(pixels.data(),w,h,w*4,&encoded)
                             : WebPEncodeRGBA(pixels.data(),w,h,w*4,77,&encoded);
    if (!bytes) throw std::runtime_error("Fixture encoding failed");
    const auto path=directory/(std::to_string(w)+"x"+std::to_string(h)+"-"+
        std::to_string(alpha)+"-"+std::to_string(lossless)+".webp");
    std::ofstream output(path,std::ios::binary);
    output.write(reinterpret_cast<const char*>(encoded),bytes);
    WebPFree(encoded);
    if (!output) throw std::runtime_error("Fixture write failed");
  }
}
int main(int argc,char** argv) {
  try {
    if (argc==3 && std::string(argv[1])=="generate") { generate(argv[2]); return 0; }
    if (argc!=4) throw std::runtime_error("Usage: webp-pixels INPUT SIZE OUTPUT | generate DIRECTORY");
    std::ifstream input(argv[1],std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open input");
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(input),{}};
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config) ||
        WebPGetFeatures(bytes.data(),bytes.size(),&config.input)!=VP8_STATUS_OK)
      throw std::runtime_error("Cannot read WebP features");
    const auto scale=std::min(1.0F,float(std::stoi(argv[2]))/std::max(config.input.width,config.input.height));
    const int w=std::max(1,int(std::lround(config.input.width*scale)));
    const int h=std::max(1,int(std::lround(config.input.height*scale)));
    std::vector<std::uint8_t> pixels(std::size_t(w)*h*4);
    config.options.use_scaling=scale<1;
    config.options.scaled_width=w; config.options.scaled_height=h;
    config.output.colorspace=MODE_RGBA; config.output.is_external_memory=1;
    config.output.u.RGBA.rgba=pixels.data(); config.output.u.RGBA.stride=w*4;
    config.output.u.RGBA.size=pixels.size();
    const auto status=WebPDecode(bytes.data(),bytes.size(),&config);
    WebPFreeDecBuffer(&config.output);
    if (status!=VP8_STATUS_OK) throw std::runtime_error("WebP decode failed");
    std::ofstream output(argv[3],std::ios::binary);
    output<<w<<' '<<h<<'\n';
    output.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());
    if (!output) throw std::runtime_error("Pixel write failed");
  } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
