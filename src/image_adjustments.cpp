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
  if(s.effects.size()>16)throw std::runtime_error("Use at most 16 image effects");
  for(const auto& effect:s.effects) {
    if(effect.kind!="grayscale" && effect.kind!="sepia" && effect.kind!="invert" && effect.kind!="warm" && effect.kind!="cool" && effect.kind!="posterize" && effect.kind!="vignette" && effect.kind!="blur")throw std::runtime_error("Unknown image effect");
    if(effect.amount<0 || effect.amount>100)throw std::runtime_error("Image effect amount must be 0–100");
  }
}
}
Json imageAdjustmentsJson(const ImageAdjustments& s) {
  validate(s);
  Json result{{"enabled",s.enabled},{"hue",s.hue},{"saturation",s.saturation},{"brightness",s.brightness},{"contrast",s.contrast}};
  if(!s.effects.empty()){result["effects"]=Json::array();for(const auto& effect:s.effects)result["effects"].push_back({{"kind",effect.kind},{"amount",effect.amount}});}
  return result;
}
ImageAdjustments parseImageAdjustments(const Json& data) {
  ImageAdjustments result{data.value("hue",0),data.value("saturation",100),data.value("brightness",100),data.value("contrast",100)};
  result.enabled = data.value("enabled", true);
  if(data.contains("effects")){if(!data["effects"].is_array())throw std::runtime_error("Image effects must be an array");for(const auto& effect:data["effects"])result.effects.push_back({effect.at("kind"),effect.value("amount",100)});}
  validate(result); return result;
}
ImageAdjustments loadImageAdjustments(const fs::path& source) {
  const auto path = adjustmentSettingsPath(source);
  if (!fs::exists(path)) return {.enabled = false};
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
void adjustImagePixels(std::span<std::uint8_t> rgba, const ImageAdjustments& settings,int width,int height) {
  validate(settings);
  if (!settings.changesPixels()) return;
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
  const bool geometry=width>0 && height>0 && static_cast<std::size_t>(width)*height*4==rgba.size();
  for(const auto& effect:settings.effects) {
    const float amount=effect.amount/100.F;if(amount==0)continue;
    if(effect.kind=="blur") {
      if(!geometry)continue;
      const int radius=std::clamp(static_cast<int>(std::round(std::min(width,height)*amount*.02F)),1,128);
      std::vector<std::uint8_t> temporary(rgba.begin(),rgba.end());
      // Two sliding box passes, O(pixels), retaining the original alpha channel.
      for(int pass=0;pass<2;++pass) {
        const int lines=pass?width:height,length=pass?height:width;
        auto offset=[&](int line,int at){
          const auto row=static_cast<std::size_t>(pass?at:line);
          return (row*width+(pass?line:at))*4;
        };
        for(int line=0;line<lines;++line) {
          std::array<unsigned,3> sum{};int first=0,last=-1;
          for(int at=0;at<length;++at) {
            const int high=std::min(length-1,at+radius),low=std::max(0,at-radius);
            while(last<high){++last;for(int c=0;c<3;++c)sum[c]+=temporary[offset(line,last)+c];}
            while(first<low){for(int c=0;c<3;++c)sum[c]-=temporary[offset(line,first)+c];++first;}
            for(int c=0;c<3;++c)rgba[offset(line,at)+c]=sum[c]/(last-first+1);
          }
        }
        if(!pass)std::copy(rgba.begin(),rgba.end(),temporary.begin());
      }
      continue;
    }
    for(std::size_t i=0;i+3<rgba.size();i+=4) {
      const float r=rgba[i]/255.F,g=rgba[i+1]/255.F,b=rgba[i+2]/255.F;
      std::array<float,3> next{r,g,b};
      if(effect.kind=="grayscale")next.fill(.2126F*r+.7152F*g+.0722F*b);
      else if(effect.kind=="sepia")next={.393F*r+.769F*g+.189F*b,.349F*r+.686F*g+.168F*b,.272F*r+.534F*g+.131F*b};
      else if(effect.kind=="invert")next={1-r,1-g,1-b};
      else if(effect.kind=="warm")next={r+.2F,g+.04F,b-.15F};
      else if(effect.kind=="cool")next={r-.15F,g+.02F,b+.2F};
      else if(effect.kind=="posterize") {const float levels=3;next={std::round(r*levels)/levels,std::round(g*levels)/levels,std::round(b*levels)/levels};}
      else if(effect.kind=="vignette" && geometry) {
        const float x=(static_cast<float>((i/4)%width)+.5F)/width*2-1,y=(static_cast<float>((i/4)/width)+.5F)/height*2-1;
        const float shade=1-std::clamp((x*x+y*y-.2F)/1.8F,0.F,1.F);next={r*shade,g*shade,b*shade};
      }
      for(int c=0;c<3;++c)rgba[i+c]=static_cast<std::uint8_t>(std::lround(std::clamp(rgba[i+c]/255.F*(1-amount)+std::clamp(next[c],0.F,1.F)*amount,0.F,1.F)*255));
    }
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
