#include "gallery.h"
#include "selection_effect.h"
#include "colour_picker.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <set>
#include <algorithm>
#include <cmath>
#include <cairo.h>
#include <pango/pangocairo.h>
namespace ballpaper {
namespace {
class GalleryProgram final:public RenderExtension {
public:
  ShaderProgram shader;
  GLuint badges=0;
  void destroy() override { shader.destroy();if(badges)glDeleteTextures(1,&badges);badges=0; }
  void abandon() noexcept override { shader.abandon();badges=0; }
  void initialize() {
    if(shader.isValid())return;
    shader.create(R"(
precision highp float;
attribute vec3 point;
attribute vec2 texcoord;
uniform vec2 surface_size;
uniform mat3 transform;
varying vec2 uv;
void main(){
  uv=texcoord;
  vec2 screen=(transform*vec3(point.xy,1.0)).xy/surface_size;
  gl_Position=vec4(vec2(screen.x*2.0-1.0,1.0-screen.y*2.0)*point.z,0.0,point.z);
})",R"(
precision highp float;
uniform sampler2D image,badges,secondary_image;
uniform vec2 secondary_size;
uniform float secondary_mix, selection_effect;
uniform vec2 image_size,card_size,canvas_size,origin,pixel_scale,surface_size;
uniform float opacity,ready,failed,chosen,hovered,video,slope,slice_width;
uniform int shape;
uniform float chrome,corner_radius,border_width,unfold,selection_mode,checked;
uniform vec2 vertical_clip;
uniform vec2 ring_size;
uniform vec3 radial_size;
uniform vec3 radial_angles;
uniform vec3 border_color;
varying vec2 uv;
float hash(vec2 p){return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453);}
float box(vec2 p,vec2 halfsize,float r){vec2 q=abs(p)-halfsize+r;return length(max(q,0.0))+min(max(q.x,q.y),0.0)-r;}
float segment(vec2 p,vec2 a,vec2 b){vec2 v=b-a;return length(p-a-v*clamp(dot(p-a,v)/dot(v,v),0.0,1.0));}
void main(){
  vec2 screen=vec2(gl_FragCoord.x/pixel_scale.x,surface_size.y-gl_FragCoord.y/pixel_scale.y)-origin;
  if(screen.x<0.0 || screen.x>canvas_size.x || screen.y<vertical_clip.x || screen.y>vertical_clip.y)discard;
  vec3 gold=vec3(.918,.773,.608);
  if(shape==3){
    vec2 cell=floor(uv*canvas_size/2.5);
    vec2 at=(cell+.5)*2.5/canvas_size;
    float ring=length((at-.5)/ring_size);
    float dust=exp(-pow((ring-1.0)*9.0,2.0));
    float random=hash(cell);
    float speck=step(.58,random)*(1.0-smoothstep(.05,.50,length(fract(uv*canvas_size/2.5)-.5)));
    float a=dust*speck*(.16+.34*random)*opacity;
    gl_FragColor=vec4(mix(gold,vec3(.48,.66,.78),random)*a,a);return;
  }
  vec2 p=(uv-.5)*card_size;
  float distance=box(p,card_size*.5,min(corner_radius,min(card_size.x,card_size.y)*.5));
  if(shape==1){
    float normal=sqrt(1.0+slope*slope);
    vec2 q=vec2((abs(p.x-slope*p.y)-slice_width*.5)/normal,abs(p.y)-card_size.y*.5)+6.0;
    distance=length(max(q,0.0))+min(max(q.x,q.y),0.0)-6.0;
  }
  if(shape==2)distance=max(abs(p.y)-card_size.y*.5,(abs(p.x)+abs(p.y)*card_size.x/(2.0*card_size.y)-card_size.x*.5)/1.1547);
  float aa=1.0/max(pixel_scale.x,.1);
  if(shape==5){
    vec2 q=vec2(p.x,radial_size.z-p.y);
    float r=length(q),angle=r>.00001?atan(q.x,q.y):0.0;
    float middle=(radial_angles.x+radial_angles.y)*.5,halfspan=(radial_angles.y-radial_angles.x)*.5;
    float side=r*sin(clamp(abs(angle-middle)-halfspan,-1.57079632679,1.57079632679));
    // Tiny coverage overlap prevents antialiasing from exposing a hairline seam.
    side+=radial_angles.z>0.0?radial_angles.z*.5:-aa*.75;
    distance=max(max(radial_size.x-r,r-radial_size.y),side);
  }
  distance=mix(distance,box(p,card_size*.5,0.0),unfold);
  float coverage=clamp(.5-distance/aa,0.0,1.0);
  float shadow=shape==5?0.0:exp(-max(distance,0.0)/5.0)*.32;
  if(distance>18.0)discard;
  vec2 crop=vec2(1.0);
  float ratio=(card_size.x/card_size.y)/(image_size.x/image_size.y);
  if(ratio<1.0)crop.x=ratio;else crop.y=1.0/ratio;
  vec3 color=vec3(.13,.16,.20)+.025*step(.5,fract((p.x+p.y)/24.0));
  vec4 source=vec4(color,1.0);
  if(ready>.5){
    source=texture2D(image,.5+(uv-.5)*crop);
    if(secondary_mix>0.0){
      float other_ratio=(card_size.x/card_size.y)/(secondary_size.x/secondary_size.y);
      vec2 other_crop=other_ratio<1.0?vec2(other_ratio,1.0):vec2(1.0,1.0/other_ratio);
      source=mix(source,texture2D(secondary_image,.5+(uv-.5)*other_crop),secondary_mix);
    }
    color=mix(vec3(.06,.07,.09),source.rgb,source.a);
  }
  color*=1.0-chrome*.28*smoothstep(.65,1.0,uv.y);
  float border=1.0-smoothstep(chosen>.5?2.5:1.0,chosen>.5?3.5:2.0,-distance);
  color=mix(color,failed>.5?vec3(.84,.36,.34):chosen>.5?gold:vec3(.60,.64,.70),border*(chosen>.5?.95:.45));
  if(chrome<.5){
    color=ready>.5?source.rgb*mix(1.0,source.a,unfold):color;
  }
  float rim=border_width>0.0?1.0-smoothstep(border_width,border_width+aa,-distance):0.0;
  color=mix(color,border_color,rim*(1.0-unfold));
  if(chrome<.5 && shape==5 && hovered>.5)color=mix(color,gold,(1.0-smoothstep(1.0,2.0,-distance))*.85*(1.0-unfold));
  // Type badge, selection mark and video play indicator live inside the card mask.
  vec2 pixel=uv*card_size;
  if(chrome>.5 && card_size.x>100.0 && card_size.y>70.0){
    vec2 badge=pixel-vec2(card_size.x*.5-30.0,12.0);
    if(badge.x>=0.0 && badge.x<60.0 && badge.y>=0.0 && badge.y<20.0){
      color=mix(color,vec3(.04,.05,.07),.78);
      color=mix(color,vec3(.94,.94,.92),texture2D(badges,vec2(badge.x/60.0,(badge.y+video*20.0)/40.0)).a);
    }
    if(chosen>.5 && selection_mode<.5){
      vec2 mark=pixel-vec2(card_size.x*.5,46.0);
      float circle=1.0-smoothstep(8.0,9.0,length(mark));color=mix(color,gold,circle);
      float tick=min(segment(mark,vec2(-4.0,0.0),vec2(-1.0,3.0)),segment(mark,vec2(-1.0,3.0),vec2(4.0,-3.0)));
      color=mix(color,vec3(.08,.10,.12),(1.0-smoothstep(.7,1.6,tick))*circle);
    }
    if(hovered>.5 && ready>.5){
      vec2 sw=pixel-vec2(card_size.x*.5-40.0,card_size.y-20.0);
      float slot=floor(sw.x/16.0);float dot=length(vec2(mod(sw.x,16.0)-8.0,sw.y));
      if(slot>=0.0 && slot<5.0 && dot<6.0)color=mix(vec3(.96),texture2D(image,vec2(.12+slot*.19,.5)).rgb,step(dot,4.7));
    }
  }
  if(selection_mode>.5 && chrome>.5){
    vec2 mark=pixel-vec2(25.0,25.0);
    float square=1.0-smoothstep(-.5,.5,box(mark,vec2(11.0),3.0));
    float inset=1.0-smoothstep(-.5,.5,box(mark,vec2(9.0),2.0));
    color=mix(color,vec3(.94),square);
    color=mix(color,checked>.5?gold:vec3(.08,.10,.12),inset);
    float tick=min(segment(mark,vec2(-5.0,0.0),vec2(-1.0,4.0)),segment(mark,vec2(-1.0,4.0),vec2(6.0,-4.0)));
    if(checked>.5)color=mix(color,vec3(.08,.10,.12),(1.0-smoothstep(.8,1.8,tick))*square);
  }
  if(chrome>.5 && video>.5){
    vec2 q=(uv-.5)*card_size;
    float circle=1.0-smoothstep(20.0,21.0,length(q));color=mix(color,vec3(.03,.04,.06),circle*.65);
    float play=step(-5.0,q.x)*step(q.x,9.0)*step(abs(q.y),(.9-q.x/14.0)*9.0);
    color=mix(color,vec3(.97),play*circle);
  }
  if(chrome>.5 && failed>.5){vec2 q=(uv-.5)*card_size;float cross=min(segment(q,vec2(-10,-10),vec2(10,10)),segment(q,vec2(-10,10),vec2(10,-10)));color=mix(color,vec3(.9,.4,.35),1.0-smoothstep(1.0,2.0,cross));}
  float a=coverage+(1.0-coverage)*shadow;
  if(selection_effect>.5)gl_FragColor=source*coverage*opacity;
  else gl_FragColor=vec4(color*coverage,a)*opacity;
})");
    // Render the tiny badge atlas once with the same native font stack as the UI.
    auto* surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,120,80);
    auto* cr=cairo_create(surface);cairo_set_source_rgba(cr,1,1,1,1);
    auto* layout=pango_cairo_create_layout(cr);
    auto* font=pango_font_description_from_string("Sans Bold");pango_font_description_set_absolute_size(font,20*PANGO_SCALE);
    pango_layout_set_font_description(layout,font);
    for(int i=0;i<2;++i){
      pango_layout_set_text(layout,i?"VIDEO":"PHOTO",-1);int w,h;pango_layout_get_pixel_size(layout,&w,&h);
      cairo_move_to(cr,(120-w)/2.F,i*40+(40-h)/2.F);pango_cairo_show_layout(cr,layout);
    }
    cairo_surface_flush(surface);
    std::array<unsigned char,120*80*4> pixels{};
    const auto* argb=reinterpret_cast<const std::uint32_t*>(cairo_image_surface_get_data(surface));
    for(std::size_t i=0;i<120*80;++i){pixels[i*4]=pixels[i*4+1]=pixels[i*4+2]=255;pixels[i*4+3]=argb[i]>>24;}
    glGenTextures(1,&badges);glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,badges);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,120,80,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glActiveTexture(GL_TEXTURE0);pango_font_description_free(font);g_object_unref(layout);cairo_destroy(cr);cairo_surface_destroy(surface);
  }
};
}
Gallery::~Gallery(){release();}
void Gallery::release(){for(auto& [i,a]:assets){a->subscription.disconnect();cache.release(a->request);}assets.clear();}
void Gallery::setItems(std::vector<Item> value){release();items=std::move(value);selected=0;target=0;motion={};gridMotion={};gridTarget=0;hovered.reset();prepare();}
void Gallery::focus(std::size_t index) {
  if(index>=items.size() || index==selected)return;
  selected=index;if(changed)changed();
}
std::size_t Gallery::navigationTarget(int step) const {
  if(items.empty())return 0;
  const auto count=static_cast<long long>(items.size());
  const auto base=view==GalleryView::Fan && !preview?target:static_cast<long long>(selected);
  return ((base+step)%count+count)%count;
}
void Gallery::select(std::size_t index,bool animate){
  if(index>=items.size())return;
  selected=index;target=static_cast<long long>(index);
  if(animate && view!=GalleryView::Wall && view!=GalleryView::Hex) {
    const auto count=static_cast<long long>(items.size());
    target+=static_cast<long long>(std::round((motion.position-target)/count))*count;
  }
  if(!animate || view==GalleryView::Wall || view==GalleryView::Hex)motion={static_cast<double>(target),0};
  if(grid())ensureSelectionVisible(animate);
  prepare();if(changed)changed();
}
double Gallery::maxScroll() const {return items.empty()?0:std::max(0,static_cast<int>((items.size()+columns()-1)/columns())-capacity()/columns());}
void Gallery::ensureSelectionVisible(bool animate) {
  const int row=selected/columns(),rows=capacity()/columns();
  if(row<gridTarget)gridTarget=row;
  else if(row>=gridTarget+rows)gridTarget=row-rows+1;
  gridTarget=std::clamp(gridTarget,0.0,maxScroll());
  if(!animate)gridMotion={gridTarget,0};
}
std::size_t Gallery::scroll(int rows) {
  if(!grid() || items.empty() || rows==0)return selected;
  const double old=gridTarget;
  if((gridTarget-gridMotion.position)*rows<0){gridTarget=gridMotion.position;gridMotion.velocity=0;}
  gridTarget=std::clamp(gridTarget+rows,std::max(0.0,gridMotion.position-3),std::min(maxScroll(),gridMotion.position+3));
  const auto moved=static_cast<long long>(std::round(gridTarget)-std::round(old));
  selected=std::clamp(static_cast<long long>(selected)+moved*columns(),0LL,static_cast<long long>(items.size())-1);
  target=selected;motion={static_cast<double>(selected),0};
  prepare();if(changed)changed();return selected;
}
std::size_t Gallery::browseWheel(int direction) {
  if(!direction || items.empty())return selected;
  if(grid())return scroll(direction);
  if(motion.velocity*direction<0)motion.velocity=0;
  select(repeatTarget(direction>0?1:-1));
  return selected;
}
void Gallery::setView(GalleryView value){view=value;motion={static_cast<double>(selected),0};target=selected;gridTarget=0;gridMotion={};if(grid())ensureSelectionVisible(false);hovered.reset();prepare();}
void Gallery::setSize(float w,float h,float a,float pixelScale){width=w;height=h;angle=a;scale=pixelScale;if(grid()){
  if(layoutColumns!=columns() || layoutRows!=capacity()/columns()) {
    layoutColumns=columns();layoutRows=capacity()/columns();ensureSelectionVisible(false);
  }
  gridTarget=std::clamp(gridTarget,0.0,maxScroll());gridMotion.position=std::clamp(gridMotion.position,0.0,maxScroll());}prepare();}
bool Gallery::advance(float dt){if(!moving())return false;if(grid())gridMotion.advance(gridTarget,dt);else motion.advance(target,dt);prepare();return true;}
std::vector<GalleryCard> Gallery::layout()const{
  auto cards=galleryLayout(view,items.size(),selected,motion.position,width,height,angle,preview,style?&*style:nullptr,grid()&&!preview?gridMotion.position:-1,displayAspect);
  if((preview || (items.size()==1 && view!=GalleryView::Fan)) && !cards.empty()) {
    auto found=assets.find(selected);
    if(found!=assets.end() && found->second->texture.valid()) {
      const auto& t=found->second->texture;const float ratio=static_cast<float>(t.width)/t.height;
      cards[0].width=std::min(width*.94F,height*.94F*ratio);cards[0].height=cards[0].width/ratio;
    }
  }
  return cards;
}
bool Gallery::ready()const{
  if(items.empty())return false;
  for(const auto& card:layout()) {
    if(grid() && (card.y+card.height/2<=0 || card.y-card.height/2>=height))continue;
    auto found=assets.find(card.index);
    if(found==assets.end() || (!found->second->texture.valid() && !found->second->failed))return false;
    if(card.secondaryIndex && card.secondaryMix>0) {
      auto other=assets.find(*card.secondaryIndex);
      if(other==assets.end() || (!other->second->texture.valid() && !other->second->failed))return false;
    }
  }
  return true;
}
void Gallery::prepare(){
  if(width<=1 || height<=1 || items.empty())return;
  const float cell=grid()&&!preview?std::max(width/columns(),height/(capacity()/columns()))*scale*1.3F:1024;
  const int size=cell<=256?256:cell<=512?512:cell<=768?768:1024;
  if(decodeSize!=size){release();decodeSize=size;}
  std::set<std::size_t> needed;
  std::vector<std::size_t> priority;
  auto need=[&](std::size_t i){if(needed.insert(i).second)priority.push_back(i);};
  const auto cards=layout();
  // Visible cards first; speculative rows must never delay the viewport.
  for(const auto& c:cards)if(!grid() || (c.y+c.height/2>0 && c.y-c.height/2<height))need(c.index);
  if(selected<items.size())need(selected);
  for(const auto& c:cards)need(c.index);
  for(const auto& c:cards)if(c.secondaryIndex)need(*c.secondaryIndex);
  if(grid() && !preview) {
    const int cols=columns(),rows=capacity()/cols;
    const int first=std::max(0,static_cast<int>(std::floor(std::min(gridMotion.position,gridTarget)))-2)*cols;
    const int last=std::min(static_cast<int>(items.size()),(static_cast<int>(std::ceil(std::max(gridMotion.position,gridTarget)))+rows+2)*cols);
    for(int i=first;i<last;++i)need(i);
  }
  for(auto i:priority)if(!assets.contains(i)){
    auto a=std::make_unique<Asset>();auto* stable=a.get();const auto& item=items[i];
    a->request={.path=(item.preview.empty() || fs::exists(item.path))?item.path:item.preview,.targetSize=size,.mipmap=true};
    a->request.generation=cache.generation(a->request.path);
    cache.acquire(a->request);assets.emplace(i,std::move(a));
    stable->subscription=cache.subscribeReady(stable->request,[this,stable](TextureHandle t){stable->texture=t;stable->failed=!t.valid();if(changed)changed();});
  }
  std::erase_if(assets,[&](auto& entry){if(needed.contains(entry.first))return false;entry.second->subscription.disconnect();cache.release(entry.second->request);return true;});
  cache.trimUnused(grid()?48:8);
}
std::optional<std::size_t> Gallery::hit(float x,float y)const{
  if(x<0 || x>=width || ((!allowOverflow || grid()) && (y<0 || y>=height)))return {};
  auto cards=layout();for(auto i=cards.rbegin();i!=cards.rend();++i)if(i->alpha>.05F && i->hit(x,y)) {
    if(i->secondaryIndex) {
      auto primary=assets.find(i->index),other=assets.find(*i->secondaryIndex);
      if((primary==assets.end() || !primary->second->texture.valid()) && other!=assets.end() && other->second->texture.valid())return *i->secondaryIndex;
    }
    return i->index;
  }return {};
}
std::pair<float,float> Gallery::verticalBounds() const {
  float top=0,bottom=height;
  if(allowOverflow && !grid())for(const auto& card:layout()) {
    if(card.alpha<=.05F)continue;
    for(float u:{0.F,1.F})for(float v:{0.F,1.F}) {
      const auto point=card.project(u,v);
      top=std::min(top,point.y);bottom=std::max(bottom,point.y);
    }
  }
  return {top,bottom};
}
std::size_t Gallery::repeatTarget(int step)const{
  if(items.empty())return 0;
  auto base=static_cast<long long>(std::round(motion.position));
  if(grid()) {
    auto first=static_cast<long long>(std::round(gridMotion.position))*columns();
    base=std::clamp(static_cast<long long>(selected),first,first+capacity()-1);
  }
  auto count=static_cast<long long>(items.size());
  return static_cast<std::size_t>(((base+step)%count+count)%count);
}
std::size_t Gallery::stopRepeating(){if(grid()) {
  gridTarget=std::clamp(static_cast<double>(gridMotion.stopRepeating()),0.0,maxScroll());
  const int cols=columns(),first=static_cast<int>(gridTarget)*cols;
  selected=std::clamp(static_cast<int>(selected),first,std::min(static_cast<int>(items.size())-1,first+capacity()-1));
  target=selected;motion={static_cast<double>(selected),0};return selected;
}target=motion.stopRepeating();auto count=static_cast<long long>(items.size());selected=count?((target%count+count)%count):0;return selected;}
bool Gallery::beginDeparture(float top,float screenHeight,TextureHandle texture) {
  auto cards=layout();
  auto chosen=std::find_if(cards.rbegin(),cards.rend(),[this](const auto& c){return c.index==selected;});
  if(chosen==cards.rend()) {
    // Fan hit testing can select the visible fallback of an unreadable sector.
    chosen=std::find_if(cards.rbegin(),cards.rend(),[this](const auto& c){
      const auto primary=assets.find(c.index);
      return c.secondaryIndex==selected && (primary==assets.end() || !primary->second->texture.valid());
    });
    if(chosen!=cards.rend()){chosen->index=selected;chosen->secondaryIndex.reset();chosen->secondaryMix=0;}
  }
  if(chosen==cards.rend())return false;
  departureSelection=cards.rend()-chosen-1;
  for(auto& card:cards)card.y+=top;
  departureCards=std::move(cards);departureTop=top;departureHeight=screenHeight;
  departureProgress=expansionProgress=0;departureTexture=texture;
  return true;
}
void Gallery::setDepartureProgress(float progress,float expansion){departureProgress=progress;expansionProgress=expansion<0?progress:expansion;if(changed)changed();}
void Gallery::cancelDeparture(){departureCards.clear();departureTexture={};if(changed)changed();}
void Gallery::draw(RenderBackend& backend,const CustomDrawContext& c)const{
  const bool departing=!departureCards.empty();
  const auto settings=style?*style:defaultLayoutStyle(view);
  const auto expansion=settings.expansionEffect=="default"?std::string(defaultMotion(view)):settings.expansionEffect;
  GalleryCard selectedCard;
  TextureHandle processed;
  if(departing) {
    selectedCard=departingCard(departureCards[departureSelection],departureMotion(expansion,view),true,expansionProgress,width,departureHeight);
    if(expansion=="slat-turn") {
      const auto slats=slatExpansionTexture(backend,processed.valid()?processed:departureTexture,expansionProgress,selectedCard.width,selectedCard.height,c.pixelScaleX);
      if(slats.valid())processed=slats;
    }
  }
  auto& program=backend.extension<GalleryProgram>();program.initialize();auto id=program.shader.id();
  auto loc=[id](const char* name){return glGetUniformLocation(id,name);};
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);glUseProgram(id);
  glUniform2f(loc("surface_size"),c.surfaceWidth,c.surfaceHeight);glUniform2f(loc("canvas_size"),width,height);
  const float opening=expansionProgress*expansionProgress*(3-2*expansionProgress);
  if(allowOverflow && !grid())
    glUniform2f(loc("vertical_clip"),-c.transform.m[7],c.surfaceHeight-c.transform.m[7]);
  else glUniform2f(loc("vertical_clip"),departing?departureTop*(1-opening):0,
    departing?std::lerp(departureTop+height,departureHeight,opening):height);
  glUniform2f(loc("pixel_scale"),c.pixelScaleX,c.pixelScaleY);glUniform2f(loc("origin"),c.transform.m[6],c.transform.m[7]);
  glUniformMatrix3fv(loc("transform"),1,GL_FALSE,c.transform.m.data());
  glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,program.badges);glUniform1i(loc("badges"),1);
  glActiveTexture(GL_TEXTURE0);glUniform1i(loc("image"),0);
  glUniform1i(loc("secondary_image"),2);
  glUniform1f(loc("chrome"),!layer);
  glUniform1f(loc("selection_mode"),selectionMode);
  glUniform2f(loc("ring_size"),settings.ringWidth/200,settings.ringHeight/200);
  glUniform1f(loc("border_width"),style?style->borderWidth:0);
  const auto border=style?std::stoul(resolvedBorderColour(style->borderColor,style->borderThemeRole).substr(1),nullptr,16):0xffffff;
  glUniform3f(loc("border_color"),((border>>16)&255)/255.F,((border>>8)&255)/255.F,(border&255)/255.F);
  auto draw=[&](const GalleryCard& card,bool particles,bool chosenDeparture=false){
    const auto found=assets.find(card.index);const Asset* a=found==assets.end()?nullptr:found->second.get();
    const auto other=card.secondaryIndex?assets.find(*card.secondaryIndex):assets.end();
    const Asset* b=other==assets.end()?nullptr:other->second.get();
    if((!a || !a->texture.valid()) && b && b->texture.valid())a=b;
    const bool blend=!chosenDeparture && a && a!=b && a->texture.valid() && b && b->texture.valid();
    glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,blend?b->texture.id.value():0);
    glUniform2f(loc("secondary_size"),blend?b->texture.width:1,blend?b->texture.height:1);
    glUniform1f(loc("secondary_mix"),blend?card.secondaryMix:0);
    glActiveTexture(GL_TEXTURE0);
    const auto imageTexture=chosenDeparture?(processed.valid()?processed:departureTexture):a?a->texture:TextureHandle{};
    glUniform1f(loc("selection_effect"),chosenDeparture && processed.valid());
    bool valid=imageTexture.valid();
    glBindTexture(GL_TEXTURE_2D,valid?imageTexture.id.value():0);
    glUniform2f(loc("image_size"),valid?imageTexture.width:1,valid?imageTexture.height:1);
    glUniform1f(loc("unfold"),card.unfold);
    glUniform1f(loc("checked"),card.index<items.size() && checked.contains(items[card.index].path));
    glUniform1f(loc("corner_radius"),card.radius);glUniform2f(loc("card_size"),card.width,card.height);glUniform1f(loc("ready"),valid);
    glUniform1f(loc("failed"),a && a->failed);glUniform1f(loc("chosen"),card.index==selected);
    glUniform1f(loc("hovered"),hovered && *hovered==card.index);glUniform1f(loc("video"),!particles && card.index<items.size() && isVideo(items[card.index].path));
    glUniform1f(loc("slope"),card.slope);glUniform1f(loc("slice_width"),card.sliceWidth);
    glUniform3f(loc("radial_size"),card.radialInner,card.radialOuter,card.radialCenter);
    glUniform3f(loc("radial_angles"),card.radialMin,card.radialMax,card.radialGap);
    glUniform1i(loc("shape"),particles?3:card.shape);glUniform1f(loc("opacity"),card.alpha*c.opacity);
    float pad=particles?0:.08F;
    const auto vertices=cardMesh(card,chosenDeparture && expansion=="slat-turn"?0:pad);
    auto point=static_cast<GLuint>(glGetAttribLocation(id,"point")),texture=static_cast<GLuint>(glGetAttribLocation(id,"texcoord"));
    glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(point,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data());glVertexAttribPointer(texture,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data()+3);
    glEnableVertexAttribArray(point);glEnableVertexAttribArray(texture);glDrawArrays(GL_TRIANGLES,0,vertices.size()/5);glDisableVertexAttribArray(point);glDisableVertexAttribArray(texture);
  };
  if(view==GalleryView::Sandy && !preview) {
    GalleryCard dust{0,width/2,height/2+(departing?departureTop:0),width,height};
    dust.alpha=departing?1-std::min(1.F,departureProgress*3):1;draw(dust,true);
  }
  if(departing) {
    for(std::size_t i=0;i<departureCards.size();++i)if(i!=departureSelection)
      draw(departingEffectCard(departureCards[i],settings.departureEffect,view,departureProgress,width,departureHeight),false);
    draw(selectedCard,false,true);
  } else for(const auto& card:layout())draw(card,false);
}
}
