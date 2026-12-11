#include "layout_editor.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
#include <cmath>
namespace ballpaper {
LayoutStyle editorStyle(const LayerConfig& config, int index) {
  auto s = config.layouts.at(index);
  if (index == 0) {
    s.height=config.height; s.position=config.position; s.gap=config.gap;
    s.angle=config.angle; s.radius=config.radius; s.borderWidth=config.borderWidth; s.borderColor=config.borderColor;s.borderThemeRole=config.borderThemeRole;
  }
  return s;
}
PlacementRect editorBand(const LayerConfig& config, int index) {
  const auto s = editorStyle(config,index);
  return {0, (1-s.height/100)*s.position/100, 1, s.height/100};
}
void placeLayout(LayerConfig& config, int index, PlacementTool tool, float x, float y, float displayWidth, float displayHeight) {
  x=std::clamp(x,0.F,1.F); y=std::clamp(y,0.F,1.F);
  auto& s=config.layouts.at(index);
  auto& height=index==0?config.height:s.height;
  auto& position=index==0?config.position:s.position;
  const auto band=editorBand(config,index);
  float localY=std::clamp((y-band.y)/band.height,0.F,1.F);
  switch(tool) {
    case PlacementTool::Aim: {
      if(index!=7)return;
      const float dx=(x-s.fanX/100)*displayWidth;
      const float dy=(y-band.y-band.height*s.fanY/100)*displayHeight;
      if(std::hypot(dx,dy)<.001F)return;
      const float degrees=std::atan2(dx,-dy)*180/3.14159265359F;
      s.fanRotation=std::fmod(degrees-fanBaseDegrees(s)+720.F,360.F);
      break;
    }
    case PlacementTool::Move:
      if(index==7){s.fanX=x*100;s.fanY=localY*100;}
      else position=height>=99.99F?50:std::clamp((y-height/200)/(1-height/100)*100,0.F,100.F);
      break;
    case PlacementTool::Height: {
      // Resize symmetrically about the existing band's centre, then clamp to the screen.
      const float centre=band.y+band.height/2;
      height=std::clamp(2*std::abs(y-centre)*100,10.F,100.F);
      position=height>=99.99F?50:std::clamp((centre-height/200)/(1-height/100)*100,0.F,100.F);
      break;
    }
    case PlacementTool::Cards:
      // Hand width runs along its selected screen edge.
      if(index==5 && (s.edge=="left" || s.edge=="right"))std::swap(x,localY);
      if(s.independentCardSize) {
        s.cardWidth=std::clamp(2*std::abs(x-.5F)*100,10.F,90.F);
        s.cardHeight=std::clamp(2*std::abs(localY-.5F)*100,10.F,100.F);
      } else {
        const float ratio=s.cardHeight/s.cardWidth;
        s.cardWidth=std::clamp(2*std::max(std::abs(x-.5F),std::abs(localY-.5F)/ratio)*100,std::max(10.F,10.F/ratio),std::min(90.F,100.F/ratio));
        s.cardHeight=std::clamp(s.cardWidth*ratio,10.F,100.F);
      }
      break;
    case PlacementTool::Ring:
      s.ringWidth=std::clamp(std::abs(x-.5F)*100,10.F,90.F);
      s.ringHeight=std::clamp(std::abs(localY-.5F)*100,10.F,90.F);
      break;
    case PlacementTool::Angle: {
      auto& angle=index==0?config.angle:s.angle;
      // Horizontal drag uses an angle scale: left is minimum, right is maximum.
      if(index==7)s.fanSpread=30+x*330;
      else angle=index==0?-35+x*70:x*(index==1?75:index==5?160:45);
      break;
    }
  }
}
std::string_view layoutDescription(int index) {
  constexpr std::array descriptions{"Tall, sliding strips", "Cards stacked in perspective", "A clear, rectangular grid", "A honeycomb of images", "Cards around a floating ring", "Cards fanned from a screen edge", "An overlapping photo spread", "Wallpaper slices around a focal point"};
  return descriptions.at(index);
}
std::string_view placementHelp(int index, PlacementTool tool) {
  switch(tool) {
    case PlacementTool::Aim:return "Click or drag toward the place the fan should face. Use Fan opening to narrow its spread; a full circle has no outside edge.";
    case PlacementTool::Move:return index==7?"Drag the crosshair to place the fan's centre.":"Drag up or down to position the picker. Reduce its height to leave desktop space.";
    case PlacementTool::Height:return "Drag toward the centre for a shorter band; toward the top or bottom for a taller one.";
    case PlacementTool::Cards:return "Drag away from the centre to resize cards. Proportions stay locked unless independent sizing is selected.";
    case PlacementTool::Angle:return index==7?"Drag left for a narrow fan; right for a full circle.":"Drag horizontally to change the angle. The layout updates as you move.";
    case PlacementTool::Ring:return "Drag away from the centre to widen or deepen the orbit around the cards.";
  }
  return {};
}
std::string_view settingHelp(std::string_view label) {
  if(label=="Expansion")return "How the selected piece grows. Independent of the surrounding pieces' departure.";
  if(label=="Expansion duration")return "Time for the selected piece to grow to the wallpaper plane.";
  if(label=="Band height")return "How much of the display the picker occupies vertically.";
  if(label=="Band position")return "Where the band sits in the space left above and below it.";
  if(label=="Card sizing")return "Keep proportions locked, or adjust width and height independently.";
  if(label=="Card size")return "Relative card size; width and height change together.";
  if(label=="Card preview")return "Match the other cards, resize freely, or use a fixed aspect ratio.";
  if(label=="Aspect ratio")return "Keep the selected card in this shape as its size changes.";
  if(label=="Horizontal position" || label=="Vertical position")return "Position of the fan's focus relative to the picker band.";
  if(label=="Card width")return "Width of the unselected cards.";
  if(label=="Card height")return "Blue card height within the band; for Hand, distance inward from the edge.";
  if(label=="Preview size")return "Relative size of the selected card; its aspect ratio stays locked.";
  if(label=="Preview width")return "Selected card width; for Hand, along its screen edge.";
  if(label=="Preview height")return "Selected card height within the picker band.";
  if(label=="Preview aspect")return "Free uses both dimensions; 16:9 or Monitor keeps that shape inside the size limits.";
  if(label=="Ring width" || label=="Ring height")return "Radius of the orbit that carries the cards.";
  if(label=="Columns")return "How many wallpaper tiles fit across each row.";
  if(label=="Rows")return "How many rows remain visible at once.";
  if(label=="Screen edge")return "The screen edge from which the cards open.";
  if(label=="Spread")return "How far the fan opens. A full turn fills the screen.";
  if(label=="Aim angle")return "Where the fan points: 0° up, 90° right, 180° down, 270° left. Independent of its origin and opening.";
  if(label=="Wallpaper count")return "How many slices share the fan at once.";
  if(label=="Centre opening")return "Empty space around the point where the fan's slices meet.";
  if(label.starts_with("Distance from"))return "Location of the fan's focus; opposite distances move together.";
  if(label=="Depth falloff")return "How quickly neighbouring cards recede behind the selected card.";
  if(label=="Perspective angle")return "How far the stack turns away from you.";
  if(label=="Curve angle")return "How widely the hand of cards bends around its edge.";
  if(label=="Slice angle" || label=="Card tilt")return "The lean of the wallpaper cards.";
  if(label=="Corner radius")return "Round the corners; zero keeps them square.";
  if(label=="Border width")return "Outline thickness in display pixels; zero hides the outline.";
  if(label=="Border colour")return "Colour of the outline around each wallpaper.";
  if(label=="Departure effect")return "How the surrounding, unselected pieces leave. Runs alongside the selection expansion.";
  if(label=="Departure duration")return "Runs alongside expansion. The fullscreen hold waits for both to finish.";
  if(label=="Fullscreen hold")return "Starts after departure and expansion finish, before windows return.";
  return "Space between neighbouring wallpapers, in display pixels.";
}
namespace {
class DiagramProgram final:public RenderExtension {
public:
  ShaderProgram shader;
  void destroy() override {shader.destroy();}
  void abandon() noexcept override {shader.abandon();}
  void init() {
    if(shader.isValid())return;
    shader.create(R"(precision highp float; attribute vec2 point; uniform mat3 transform;
      uniform vec2 surface_size; void main(){vec2 p=(transform*vec3(point,1.)).xy/surface_size;
      gl_Position=vec4(p.x*2.-1.,1.-p.y*2.,0.,1.);})",
      R"(precision mediump float; uniform vec4 color; void main(){gl_FragColor=color;})");
  }
};
}
void LayoutDiagramNode::draw(RenderBackend& backend,const CustomDrawContext& c) const {
  auto& program=backend.extension<DiagramProgram>();program.init();const auto id=program.shader.id();
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);glUseProgram(id);
  glUniform2f(glGetUniformLocation(id,"surface_size"),c.surfaceWidth,c.surfaceHeight);
  glUniformMatrix3fv(glGetUniformLocation(id,"transform"),1,GL_FALSE,c.transform.m.data());
  const auto attr=static_cast<GLuint>(glGetAttribLocation(id,"point"));
  glBindBuffer(GL_ARRAY_BUFFER,0);glEnableVertexAttribArray(attr);
  auto draw=[&](const std::vector<float>& points,GLenum primitive,Color color){
    color.a*=c.opacity;glUniform4f(glGetUniformLocation(id,"color"),color.r*color.a,color.g*color.a,color.b*color.a,color.a);
    glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points.data());glDrawArrays(primitive,0,points.size()/2);
  };
  const auto band=editorBand(config,index); const auto s=editorStyle(config,index);
  const float sx=c.width/displayWidth,sy=c.height/displayHeight;
  for(int i=1;i<4;++i){
    draw({c.width*i/4,0,c.width*i/4,c.height},GL_LINES,rgba(.3,.4,.5,.3));
    draw({0,c.height*i/4,c.width,c.height*i/4},GL_LINES,rgba(.3,.4,.5,.3));
  }
  auto cards=galleryLayout(static_cast<GalleryView>(index),24,12,12,displayWidth,displayHeight*band.height,s.angle,false,&s);
  std::stable_sort(cards.begin(),cards.end(),[](const auto& a,const auto& b){return a.z<b.z;});
  for(const auto& card:cards){
    std::vector<float> points;
    auto point=[&](float u,float v){auto p=card.project(u,v);points.push_back(p.x*sx);points.push_back((p.y+band.y*displayHeight)*sy);};
    if(card.shape==5){
      const float middle=(card.radialMin+card.radialMax)/2;
      const float half=(card.radialMax-card.radialMin)/2;
      const float inner=std::max(card.radialInner,card.radialGap>0?card.radialGap/(2*std::max(.01F,std::sin(half))):0.F);
      for(int j=0;j<=24;++j)for(float radius:{inner,card.radialOuter}){
        const float inset=radius>0?std::asin(std::clamp(card.radialGap/(2*radius),0.F,1.F)):0;
        const float spread=std::max(0.F,half-inset),angle=middle-spread+2*spread*j/24;
        point(.5F+std::sin(angle)*radius/card.width,.5F+(card.radialCenter-std::cos(angle)*radius)/card.height);
      }
    } else if(card.shape==2){point(.25F,0);point(.75F,0);point(1,.5F);point(.75F,1);point(.25F,1);point(0,.5F);}
    else if(card.shape==1){
      const float d=card.slope*card.height/2;
      point(.5F+(-card.sliceWidth/2-d)/card.width,0);point(.5F+(card.sliceWidth/2-d)/card.width,0);
      point(.5F+(card.sliceWidth/2+d)/card.width,1);point(.5F+(-card.sliceWidth/2+d)/card.width,1);
    }else{point(0,0);point(1,0);point(1,1);point(0,1);}
    const float shade=(card.index%5)/5.F;
    draw(points,card.shape==5?GL_TRIANGLE_STRIP:GL_TRIANGLE_FAN,card.index==12?rgba(.82,.64,.43,.95):rgba(.23F+shade*.2F,.38F+shade*.15F,.52F+shade*.13F,.8));
    if(card.shape!=5)draw(points,GL_LINE_LOOP,rgba(.75,.83,.9,.65));
  }
  if(guides){
    const float top=band.y*c.height,bottom=(band.y+band.height)*c.height;
    draw({0,top,c.width,top,c.width,bottom,0,bottom},GL_LINE_LOOP,rgba(.92,.77,.6,1));
    float x=c.width/2,y=(top+bottom)/2;
    if(index==7){x=c.width*s.fanX/100;y=top+(bottom-top)*s.fanY/100;}
    draw({x-9,y,x+9,y,x,y-9,x,y+9},GL_LINES,rgba(1,.9,.75,1));
    if(index==7){
      const float angle=fanDirectionDegrees(s)*3.14159265359F/180;
      const float dx=std::sin(angle),dy=-std::cos(angle);
      // Clip the aim ray to the miniature, keeping its arrowhead on screen.
      float length=std::hypot(c.width,c.height);
      if(std::abs(dx)>.0001F)length=std::min(length,((dx>0?c.width:0)-x)/dx);
      if(std::abs(dy)>.0001F)length=std::min(length,((dy>0?c.height:0)-y)/dy);
      length=std::max(0.F,length-12);
      const float tx=x+dx*length,ty=y+dy*length;
      const auto color=tool==PlacementTool::Aim?rgba(1,.9,.55,1):rgba(1,.9,.75,.8);
      draw({x,y,tx,ty},GL_LINES,color);
      if(length>12)draw({tx,ty,tx-dx*10-dy*5,ty-dy*10+dx*5,tx-dx*10+dy*5,ty-dy*10-dx*5},GL_TRIANGLES,color);
    }
    if(tool==PlacementTool::Angle){
      const float fraction=index==7?(s.fanSpread-30)/330:index==0?(s.angle+35)/70:s.angle/(index==1?75:index==5?160:45);
      draw({0,c.height-12,c.width,c.height-12},GL_LINES,rgba(1,.9,.75,1));
      for(int tick=0;tick<=4;++tick)draw({c.width*tick/4,c.height-17,c.width*tick/4,c.height-7},GL_LINES,rgba(1,.9,.75,1));
      const float marker=c.width*fraction;
      draw({marker-5,c.height-25,marker+5,c.height-25,marker,c.height-16},GL_TRIANGLES,rgba(1,.9,.75,1));
    }
    if(tool==PlacementTool::Cards || tool==PlacementTool::Ring){
      const bool sideHand=index==5 && (s.edge=="left" || s.edge=="right");
      const float rw=c.width*(tool==PlacementTool::Ring?s.ringWidth*2:sideHand?s.cardHeight:s.cardWidth)/200;
      const float rh=(bottom-top)*(tool==PlacementTool::Ring?s.ringHeight*2:sideHand?s.cardWidth:s.cardHeight)/200;
      draw({c.width/2-rw,(top+bottom)/2-rh,c.width/2+rw,(top+bottom)/2-rh,c.width/2+rw,(top+bottom)/2+rh,c.width/2-rw,(top+bottom)/2+rh},GL_LINE_LOOP,rgba(1,.9,.75,1));
    }
  }
  glDisableVertexAttribArray(attr);
}
}
