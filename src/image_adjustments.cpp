#include "settings.h"
#include "image_adjustments.h"
#include "colour_picker.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>

namespace ballpaper {
namespace {
fs::path sourcePath(const fs::path& path) { return fs::weakly_canonical(fs::absolute(path)); }
fs::path adjustmentSettingsPath(const fs::path& source) {
  std::uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : sourcePath(source).string()) { hash ^= c; hash *= 1099511628211ULL; }
  return settingsPath(fs::path("image-adjustments") / (std::to_string(hash) + ".toml"));
}
HsvColour hsv(float r, float g, float b) {
  const float high = std::max({r,g,b}), low = std::min({r,g,b}), delta = high-low;
  float hue = delta == 0 ? 0 : high == r ? (g-b)/delta : high == g ? (b-r)/delta+2 : (r-g)/delta+4;
  return {std::fmod(hue/6+1,1.F), high == 0 ? 0 : delta/high, high};
}
void validate(const ImageAdjustments& s) {
  if (s.hue < -180 || s.hue > 180 || s.saturation < 0 || s.saturation > 200
      || s.brightness < 0 || s.brightness > 200 || s.contrast < 0 || s.contrast > 200)
    throw std::runtime_error("Image adjustment is out of range");
}
}
Json imageAdjustmentsJson(const ImageAdjustments& s) {
  validate(s);
  return {{"hue",s.hue},{"saturation",s.saturation},{"brightness",s.brightness},{"contrast",s.contrast}};
}
ImageAdjustments parseImageAdjustments(const Json& data) {
  ImageAdjustments result{data.value("hue",0),data.value("saturation",100),data.value("brightness",100),data.value("contrast",100)};
  validate(result); return result;
}
ImageAdjustments loadImageAdjustments(const fs::path& source) {
  const auto path = adjustmentSettingsPath(source);
  if (!fs::exists(path)) return {};
  if (fs::file_size(path)>65536)throw std::runtime_error("Image adjustments file is too large");
  const auto data = readSettings(path);
  if (data.at("version") != 1 || data.at("source") != sourcePath(source).string())
    throw std::runtime_error("Invalid image adjustments file");
  return parseImageAdjustments(data.at("adjustments"));
}
void saveImageAdjustments(const fs::path& source, const ImageAdjustments& settings) {
  if (isVideo(source)) throw std::runtime_error("Image adjustments support still images only");
  writeSettings(adjustmentSettingsPath(source), {{"version",1},{"source",sourcePath(source).string()},{"adjustments",imageAdjustmentsJson(settings)}});
}
void adjustImagePixels(std::span<std::uint8_t> rgba, const ImageAdjustments& settings) {
  validate(settings);
  if (settings == ImageAdjustments{}) return;
  for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
    auto c = hsv(rgba[i]/255.F, rgba[i+1]/255.F, rgba[i+2]/255.F);
    c.hue = std::fmod(c.hue + settings.hue/360.F + 1, 1.F);
    c.saturation = std::clamp(c.saturation * settings.saturation/100.F, 0.F, 1.F);
    c.value = std::clamp(c.value * settings.brightness/100.F, 0.F, 1.F);
    const float h = c.hue*6, chroma = c.value*c.saturation, x = chroma*(1-std::abs(std::fmod(h,2.F)-1)), m = c.value-chroma;
    const std::array<std::array<float,3>,6> sectors{{{chroma,x,0},{x,chroma,0},{0,chroma,x},{0,x,chroma},{x,0,chroma},{chroma,0,x}}};
    const auto& rgb = sectors[static_cast<int>(h)%6];
    for (int j = 0; j < 3; ++j)
      rgba[i+j] = static_cast<std::uint8_t>(std::lround(std::clamp((rgb[j]+m-.5F)*settings.contrast/100.F+.5F,0.F,1.F)*255));
  }
}
ImageAdjustments matchImageColour(std::span<const std::uint8_t> rgba, const std::string& colour) {
  if (!validHex(colour)) throw std::runtime_error("Choose a valid target colour");
  // Find the strongest hue family, ignoring transparent and nearly neutral pixels.
  std::array<double,36> weights{}, saturation{}, brightness{};
  for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
    const auto c = hsv(rgba[i]/255.F, rgba[i+1]/255.F, rgba[i+2]/255.F);
    const double weight = c.saturation * c.value * rgba[i+3]/255.;
    const auto bin = std::min(35,static_cast<int>(c.hue*36));
    weights[bin] += weight; saturation[bin] += weight*c.saturation; brightness[bin] += weight*c.value;
  }
  const auto bin = std::max_element(weights.begin(),weights.end())-weights.begin();
  const auto target = hsvFromHex(colour);
  if (weights[bin] < .001) throw std::runtime_error("This image has no dominant colour to shift. Use the manual controls.");
  const float sourceHue = (bin+.5F)/36;
  const int shift = static_cast<int>(std::lround(std::remainder((target.hue-sourceHue)*360,360)));
  return {shift,
    std::clamp(static_cast<int>(std::lround(target.saturation/(saturation[bin]/weights[bin])*100)),0,200),
    std::clamp(static_cast<int>(std::lround(target.value/(brightness[bin]/weights[bin])*100)),50,150),100};
}
std::string imageAdjustmentPreview(const fs::path& source, const ImageAdjustments& settings) {
  return std::string(imagePreviewPrefix) + Json{{"source",source.string()},{"adjustments",imageAdjustmentsJson(settings)}}.dump();
}
}
