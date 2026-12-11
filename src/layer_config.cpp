#include "layer_config.h"
#include "theme.h"
#include "transition_config.h"
#include "gallery_layout.h"
#include "colour_picker.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
namespace ballpaper {
fs::path layerConfigPath() {
  return configDirectory() / "layer.json";
}
void validateLayerConfig(const LayerConfig& c) {
  auto range = [](float value, float low, float high, const char* name) {
    if (!std::isfinite(value) || value < low || value > high)
      throw std::runtime_error(std::string("Invalid layer setting: ") + name);
  };
  range(c.height, 10, 100, "height_percent"); range(c.position, 0, 100, "position_percent");
  range(c.gap, 0, 80, "gap"); range(c.angle, -35, 35, "angle");
  range(c.radius, 0, 80, "corner_radius"); range(c.borderWidth, 0, 12, "border_width");
  for(std::size_t i=0;i<c.layouts.size();++i) {
    const auto& s=c.layouts[i];
    if(s.departureEffect!="default" && !supportsEffect(s.departureEffect,Departure) && s.departureEffect!="slide")throw std::runtime_error("Unknown layer departure effect");
    if(s.expansionEffect!="default" && !supportsEffect(s.expansionEffect,Expansion))throw std::runtime_error("Effect cannot expand a selection");
    range(s.expansionDuration,500,10000,"expansion duration");
    range(s.departureDuration,500,10000,"departure duration");range(s.fullscreenHold,0,3000,"fullscreen hold");
    range(s.height,10,100,"layout height");range(s.position,0,100,"layout position");
    range(s.cardWidth,10,90,"card width");range(s.cardHeight,10,i==7?250:100,"card height");
    range(s.previewWidth,10,90,"preview width");range(s.previewHeight,10,100,"preview height");
    if(s.previewAspect!="free" && s.previewAspect!="16:9" && s.previewAspect!="16:10" && s.previewAspect!="21:9" && s.previewAspect!="4:3" && s.previewAspect!="3:2" && s.previewAspect!="1:1" && s.previewAspect!="9:16" && s.previewAspect!="display")
      throw std::runtime_error("Unknown preview card aspect ratio");
    range(s.gap,0,160,"layout gap");range(s.angle,0,i==7?360:160,"layout angle");
    range(s.fanX,-100,200,"fan horizontal focus");range(s.fanY,-100,200,"fan vertical focus");
    range(s.fanSpread,30,360,"fan spread");range(s.fanGap,0,80,"fan gap");
    range(s.fanRotation,0,360,"fan rotation");
    range(s.fanOpening,0,50,"fan centre opening");range(s.fanCount,3,24,"fan wallpaper count");
    range(s.radius,0,80,"layout corners");range(s.borderWidth,0,12,"layout border");
    range(s.falloff,0,800,"depth falloff");range(s.ringWidth,10,90,"ring width");range(s.ringHeight,10,90,"ring height");
    range(s.columns,2,10,"grid columns");range(s.rows,2,8,"grid rows");
    if(!validHex(s.borderColor))throw std::runtime_error("Layout border colour must be #RRGGBB");
    if(!validBorderThemeRole(s.borderThemeRole))throw std::runtime_error("Unknown border theme colour");
    if(s.edge!="bottom" && s.edge!="top" && s.edge!="left" && s.edge!="right")throw std::runtime_error("Invalid Hand screen edge");
  }
  if (!validHex(c.borderColor)) throw std::runtime_error("Border colour must be #RRGGBB");
  if(!validBorderThemeRole(c.borderThemeRole))throw std::runtime_error("Unknown border theme colour");
  if (std::ranges::find(galleryIds, c.view) == galleryIds.end()) throw std::runtime_error("Unknown layer layout: " + c.view);
}
LayerConfig loadLayerConfig() {
  LayerConfig c;
  // Older profiles borrowed the app effect's duration. Preserve that pacing
  // until a departure duration is explicitly saved for this picker.
  int legacyGlobalDuration=300;
  try {legacyGlobalDuration=loadTransitionConfig().duration;}catch(const std::exception&){}
  for(auto& style:c.layouts)style.expansionDuration=style.departureDuration=std::max(style.departureDuration,legacyGlobalDuration);
  const auto path = layerConfigPath();
  if (!fs::exists(path)) return c;
  if (fs::file_size(path) > 65536) throw std::runtime_error("Layer settings file is too large");
  std::ifstream input(path); const auto json = Json::parse(input);
  if (json.value("version", 1) != 1) throw std::runtime_error("Unsupported layer settings version");
  c.height = json.value("height_percent", c.height); c.position = json.value("position_percent", c.position);
  c.gap = json.value("gap", c.gap); c.angle = json.value("angle", c.angle);
  c.radius = json.value("corner_radius", c.radius); c.borderWidth = json.value("border_width", c.borderWidth);
  c.borderColor = json.value("border_color", c.borderColor); c.directory = json.value("directory", c.directory);
  c.borderThemeRole=json.value("border_theme_role",std::string{});
  c.view = json.value("view", c.view);
  if(json.contains("layouts"))for(std::size_t i=0;i<c.layouts.size();++i) {
    const auto key=std::string(galleryIds[i]);if(!json["layouts"].contains(key))continue;
    const auto& j=json["layouts"][key];auto& s=c.layouts[i];
    s.height=j.value("height_percent",s.height);s.position=j.value("position_percent",s.position);
    s.cardWidth=j.value("card_width_percent",s.cardWidth);s.cardHeight=j.value("card_height_percent",s.cardHeight);
    s.independentCardSize=j.value("independent_card_size",false);
    s.separatePreview=j.value("separate_preview",false);
    s.previewWidth=j.value("preview_width_percent",s.previewWidth);s.previewHeight=j.value("preview_height_percent",s.previewHeight);
    s.previewAspect=j.value("preview_aspect",s.previewAspect);
    s.gap=j.value("gap",s.gap);s.angle=j.value("angle",s.angle);s.radius=j.value("corner_radius",s.radius);
    s.borderWidth=j.value("border_width",s.borderWidth);s.borderColor=j.value("border_color",s.borderColor);
    s.borderThemeRole=j.value("border_theme_role",std::string{});
    s.falloff=j.value("depth_falloff",s.falloff);s.ringWidth=j.value("ring_width_percent",s.ringWidth);s.ringHeight=j.value("ring_height_percent",s.ringHeight);
    s.columns=j.value("columns",s.columns);s.rows=j.value("rows",s.rows);s.edge=j.value("edge",s.edge);
    // Legacy taper/length/angle settings do not constrain the radial geometry.
    s.fanX=j.value("focus_x_percent",s.fanX);s.fanY=j.value("focus_y_percent",s.fanY);
    s.fanSpread=j.value("fan_spread_degrees",s.fanSpread);s.fanGap=j.value("fan_gap_px",s.fanGap);
    s.fanRotation=j.value("fan_rotation_degrees",0.F);
    s.fanOpening=j.value("fan_opening_percent",s.fanOpening);s.fanCount=j.value("fan_wallpaper_count",s.fanCount);
    s.departureEffect=j.value("departure_effect",s.departureEffect);
    const auto defaultDuration=defaultLayoutStyle(static_cast<GalleryView>(i)).departureDuration;
    s.departureDuration=j.value("departure_duration_ms",std::max(defaultDuration,j.value("transition",std::string("global"))=="global"?legacyGlobalDuration:j.value("transition_duration_ms",300)));
    s.fullscreenHold=j.value("fullscreen_hold_ms",s.fullscreenHold);
    const auto oldExpansion=s.departureEffect=="slide"?std::string("slide-apart"):s.departureEffect;
    s.expansionEffect=j.value("expansion_effect",oldExpansion=="default" || supportsEffect(oldExpansion,Expansion)?oldExpansion:std::string("unfold"));
    s.expansionDuration=j.value("expansion_duration_ms",s.departureDuration);
  }
  validateLayerConfig(c); return c;
}
void saveLayerConfig(const LayerConfig& c) {
  validateLayerConfig(c);
  Json layouts=Json::object();
  for(std::size_t i=0;i<c.layouts.size();++i) {
    const auto& s=c.layouts[i];
    layouts[std::string(galleryIds[i])]={{"height_percent",s.height},{"position_percent",s.position},
      {"card_width_percent",s.cardWidth},{"card_height_percent",s.cardHeight},{"gap",s.gap},{"angle",s.angle},
      {"independent_card_size",s.independentCardSize},{"separate_preview",s.separatePreview},{"preview_width_percent",s.previewWidth},
      {"preview_height_percent",s.previewHeight},{"preview_aspect",s.previewAspect},
      {"corner_radius",s.radius},{"border_width",s.borderWidth},{"border_color",s.borderColor},
      {"border_theme_role",s.borderThemeRole},
      {"depth_falloff",s.falloff},{"ring_width_percent",s.ringWidth},{"ring_height_percent",s.ringHeight},
      {"columns",s.columns},{"rows",s.rows},{"edge",s.edge},
      {"focus_x_percent",s.fanX},{"focus_y_percent",s.fanY},{"fan_spread_degrees",s.fanSpread},
      {"fan_rotation_degrees",s.fanRotation},
      {"fan_gap_px",s.fanGap},{"fan_opening_percent",s.fanOpening},{"fan_wallpaper_count",s.fanCount},
      {"departure_effect",s.departureEffect},{"departure_duration_ms",s.departureDuration},{"fullscreen_hold_ms",s.fullscreenHold},
      {"expansion_effect",s.expansionEffect},{"expansion_duration_ms",s.expansionDuration}};
  }
  writeState(layerConfigPath(), {{"version", 1}, {"height_percent", c.height}, {"position_percent", c.position},
    {"gap", c.gap}, {"angle", c.angle}, {"corner_radius", c.radius}, {"border_width", c.borderWidth},
    {"border_color", c.borderColor}, {"border_theme_role",c.borderThemeRole}, {"directory", c.directory}, {"view", c.view}, {"layouts", layouts}});
}
float sliceDistance(float x, float y, float width, float height, float slope, float radius) {
  // Round a sheared rectangle in perpendicular side-distance space. Shared with the shader for hit-testing.
  const float normal = std::sqrt(1 + slope * slope);
  const float r = std::min({radius, width / (2 * normal), height / 2});
  const float dx = (std::abs(x - slope * y) - width / 2) / normal + r;
  const float dy = std::abs(y) - height / 2 + r;
  return std::hypot(std::max(dx, 0.0F), std::max(dy, 0.0F)) + std::min(std::max(dx, dy), 0.0F) - r;
}
}
