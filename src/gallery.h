#pragma once
#include "gallery_layout.h"
#include "model.h"
#include "layer_config.h"
#include "transition_config.h"
#include "scroll_input.h"
#include "render/scene/custom_draw_node.h"
#include "render/core/async_texture_cache.h"
#include <map>
#include <set>
#include <functional>
namespace ballpaper {
class Gallery {
public:
  explicit Gallery(AsyncTextureCache& cache):cache(cache){}
  ~Gallery();
  void setItems(std::vector<Item> items);
  void select(std::size_t index,bool animate=true);
  // Pointer focus changes the chosen image without moving the carousel.
  void focus(std::size_t index);
  std::size_t navigationTarget(int step) const;
  void setView(GalleryView value);
  void setSize(float width,float height,float angle,float scale=1);
  bool advance(float milliseconds);
  bool moving() const { return grid()?gridMotion.moving(gridTarget):motion.moving(target); }
  bool grid() const {return view==GalleryView::Wall || view==GalleryView::Hex;}
  std::size_t scroll(int rows);
  std::size_t browseWheel(int direction);
  std::optional<std::size_t> hit(float x,float y) const;
  std::pair<float,float> verticalBounds() const;
  void setHover(std::optional<std::size_t> value) { if(hovered==value)return;hovered=value;if(changed)changed(); }
  void draw(RenderBackend&,const CustomDrawContext&) const;
  std::size_t repeatTarget(int step) const;
  std::size_t stopRepeating();
  GalleryView view=GalleryView::Slices;
  bool preview=false;
  bool selectionMode=false;
  std::set<std::string> checked;
  bool layer = false;
  bool allowOverflow = false; // A desktop picker can extend beyond its layout band.
  float displayAspect = 0;
  std::optional<LayoutStyle> style;
  int columns() const {return galleryColumns(view,width,style?&*style:nullptr,items.size());}
  int capacity() const {return galleryCapacity(view,width,height,style?&*style:nullptr,items.size());}
  bool ready() const;
  bool beginDeparture(float top, float screenHeight, TextureHandle texture);
  void setDepartureProgress(float progress, float expansion=-1);
  void cancelDeparture();
  std::function<void()> changed;
private:
  struct Asset {
    ImageDecodeRequest request;
    AsyncTextureCache::ReadySubscription subscription;
    TextureHandle texture;
    bool failed=false;
  };
  AsyncTextureCache& cache;
  std::vector<Item> items;
  std::map<std::size_t,std::unique_ptr<Asset>> assets;
  CarouselMotion motion,gridMotion;
  double gridTarget=0;
  int decodeSize=0,layoutColumns=0,layoutRows=0;
  float scale=1;
  long long target=0;
  std::size_t selected=0;
  std::optional<std::size_t> hovered;
  float width=1,height=1,angle=0;
  std::vector<GalleryCard> departureCards;
  std::size_t departureSelection=0;
  float departureProgress=0,expansionProgress=0,departureTop=0,departureHeight=0;
  TextureHandle departureTexture;
  void ensureSelectionVisible(bool animate);
  double maxScroll() const;
  void release();
  void prepare();
  std::vector<GalleryCard> layout() const;
};
class GalleryNode final : public CustomDrawNode {
public:
  explicit GalleryNode(Gallery& scene):scene(scene){}
  void draw(RenderBackend& backend,const CustomDrawContext& context) const override { scene.draw(backend,context); }
private: Gallery& scene;
};
}
