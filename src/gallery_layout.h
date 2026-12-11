#pragma once
#include "carousel.h"
#include "layout_style.h"
#include <array>
#include <vector>
#include <string_view>
#include <optional>
namespace ballpaper {
struct GalleryPoint { float x,y,w=1; };
struct GalleryCard {
  std::size_t index=0;
  float x=0,y=0,width=0,height=0,rotation=0,yaw=0,depth=0,alpha=1,z=0;
  int shape=0; // Rounded rectangle, slice, hexagon; 5 is a radial sector.
  float slope=0,sliceWidth=0;
  float radius=14;
  float radialInner=0,radialOuter=0,radialCenter=0,radialMin=0,radialMax=0,radialGap=0;
  std::optional<std::size_t> secondaryIndex;
  float secondaryMix=0;
  float unfold=0; // Morph the picker mask into a fullscreen rectangle.
  GalleryPoint project(float u,float v) const;
  std::optional<std::array<float,2>> hit(float px,float py) const;
};
float departureExpansion(float progress);
GalleryCard departingCard(const GalleryCard&, GalleryView, bool chosen, float progress, float width, float height);
GalleryCard departingEffectCard(const GalleryCard&, std::string_view effect, GalleryView picker, float progress, float width, float height);
// Interleaved screen x/y/w and original card u/v. Exact endpoints retain the picker mask.
std::vector<float> cardMesh(const GalleryCard&, float padding=0);
int galleryColumns(GalleryView view,float width,const LayoutStyle* style=nullptr,std::size_t count=0);
int galleryCapacity(GalleryView view,float width,float height,const LayoutStyle* style=nullptr,std::size_t count=0);
std::vector<GalleryCard> galleryLayout(GalleryView view,std::size_t count,std::size_t selected,double position,
                                     float width,float height,float angle=0,bool preview=false,const LayoutStyle* style=nullptr,double scrollRow=-1,float displayAspect=0);
}
