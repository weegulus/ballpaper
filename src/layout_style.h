#pragma once
#include "effect_catalog.h"
#include <array>
#include <cmath>
#include <string>
#include <string_view>
namespace ballpaper {
enum class GalleryView { Slices, Depth, Wall, Hex, Sandy, Hand, Collection, Fan };
inline constexpr std::array<std::string_view,8> galleryNames{"Slices","Depth","Wall","Hex","Sandy","Hand","Collection","Fan"};
inline constexpr std::array<std::string_view,8> galleryIds{"slices","depth","wall","hex","sandy","hand","collection","fan"};
inline constexpr auto departureEffects=[] {
  constexpr auto count=[] {std::size_t n=1;for(const auto& e:builtinEffects)if(e.roles & Departure)++n;return n;}();
  std::array<std::string_view,count> ids{};ids[0]="default";std::size_t i=1;
  for(const auto& e:builtinEffects)if(e.roles & Departure)ids[i++]=e.id;
  return ids;
}();
// Explicit dispatch: effect identity is independent of picker enum order.
inline GalleryView departureMotion(std::string_view effect,GalleryView picker) {
  if(effect=="default")return picker;
  if(effect=="lift")return GalleryView::Depth;
  if(effect=="drop")return GalleryView::Wall;
  if(effect=="spin")return GalleryView::Hex;
  if(effect=="scatter")return GalleryView::Sandy;
  if(effect=="fold")return GalleryView::Hand;
  if(effect=="slide" || effect=="slide-apart")return GalleryView::Collection;
  if(effect=="peel")return GalleryView::Fan;
  return GalleryView::Slices;
}
inline std::string_view defaultMotion(GalleryView picker) {
  switch(picker) {
    case GalleryView::Depth:return "lift";
    case GalleryView::Wall:return "drop";
    case GalleryView::Hex:return "spin";
    case GalleryView::Sandy:return "scatter";
    case GalleryView::Hand:return "fold";
    case GalleryView::Collection:return "slide-apart";
    case GalleryView::Fan:return "peel";
    default:return "unfold";
  }
}
struct LayoutStyle {
  float height=100, position=50, cardWidth=32, cardHeight=66, gap=28, angle=10;
  float radius=16, borderWidth=0, falloff=280, ringWidth=66, ringHeight=40;
  float fanX=50, fanY=100, fanSpread=360, fanGap=0, fanOpening=0, fanRotation=0;
  int fanCount=12;
  int columns=6, rows=3;
  std::string borderColor="#ffffff", edge="bottom";
  std::string borderThemeRole;
  std::string departureEffect="default";
  int departureDuration=2200,fullscreenHold=300;
  std::string expansionEffect="default";
  int expansionDuration=2200;
  bool independentCardSize=false;
  bool separatePreview=false;
  float previewWidth=52, previewHeight=88;
  std::string previewAspect="free";
};
inline bool hasPreviewCard(GalleryView view) {
  return view==GalleryView::Depth || view==GalleryView::Sandy || view==GalleryView::Hand || view==GalleryView::Collection;
}
inline float fanBaseDegrees(const LayoutStyle& style) {
  return style.edge=="top"?180:style.edge=="left"?90:style.edge=="right"?270:0;
}
inline float fanDirectionDegrees(const LayoutStyle& style) {
  return std::fmod(fanBaseDegrees(style)+style.fanRotation,360.F);
}
inline LayoutStyle defaultLayoutStyle(GalleryView view) {
  LayoutStyle s;
  switch(view) {
    case GalleryView::Depth:s.cardWidth=52;s.cardHeight=88;s.gap=60;s.angle=28;s.radius=24;break;
    case GalleryView::Wall:s.gap=12;s.radius=12;break;
    case GalleryView::Hex:s.gap=8;s.radius=0;s.departureDuration=s.expansionDuration=2600;break;
    case GalleryView::Sandy:s.cardWidth=32;s.cardHeight=55;s.angle=9;s.radius=20;break;
    case GalleryView::Hand:s.cardWidth=28;s.cardHeight=65;s.gap=16;s.angle=70;s.radius=20;break;
    case GalleryView::Fan:s.radius=0;break;
    default:break;
  }
  return s;
}
inline std::array<LayoutStyle,galleryIds.size()> defaultLayoutStyles() {
  std::array<LayoutStyle,galleryIds.size()> result;
  for(int i=0;i<static_cast<int>(galleryIds.size());++i)result[i]=defaultLayoutStyle(static_cast<GalleryView>(i));
  return result;
}
}
