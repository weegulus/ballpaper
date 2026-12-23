// Deterministic frames through the real renderer, under the private compositor
// launched by studio_effects.py. No wall-clock animation timing assumptions.
#include "runtime.h"
#include "transition.h"
#include "render/backend/render_backend.h"
#include <GLES2/gl2.h>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <cmath>
#include <set>
using namespace ballpaper;
using Pixels = std::vector<unsigned char>;
void require(bool ok,const char* message) { if(!ok)throw std::runtime_error(message); }
TextureHandle image(bool incoming,bool asymmetric=false) {
  Pixels pixels(64*64*4);
  for(int y=0;y<64;++y)for(int x=0;x<64;++x) {
    const bool mark=asymmetric ? (x>5 && x<24 && y>12 && y<52) : incoming ? (x>42 && x<56 && y>36 && y<52) : (x>8 && x<22 && y>10 && y<26);
    const std::array<unsigned char,3> colour=mark?(incoming?std::array<unsigned char,3>{65,235,255}:std::array<unsigned char,3>{255,195,55}):
      incoming?std::array<unsigned char,3>{15,35,85}:std::array<unsigned char,3>{80,30,20};
    for(int c=0;c<3;++c)pixels[(y*64+x)*4+c]=colour[c];
    pixels[(y*64+x)*4+3]=255;
  }
  GLuint id;glGenTextures(1,&id);glBindTexture(GL_TEXTURE_2D,id);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
  return {TextureId(id),64,64};
}
double difference(const Pixels& a,const Pixels& b) {
  double total=0;for(std::size_t i=0;i<a.size();++i)total+=std::abs(int(a[i])-int(b[i]));return total/a.size();
}
int main(int argc,char** argv) {
  try {
    require(argc==2,"Expected artifact directory");fs::path directory=argv[1];fs::create_directories(directory);
    Runtime runtime;auto& backend=runtime.renderer.backend();require(backend.makeCurrentNoSurface(),"No rendering context");
    TransitionNode node;node.previous=image(false);node.current=image(true);node.mode=node.previousMode="stretch";
    for(const auto& dimensions:{std::pair{640,360},std::pair{240,480}}) {
      const auto [width,height]=dimensions;
      const auto rowBytes=static_cast<std::size_t>(width)*4;
      auto target=backend.createFramebuffer(width,height);require(target->valid(),"No frame target");
      CustomDrawContext context;context.width=context.surfaceWidth=width;context.height=context.surfaceHeight=height;
      context.pixelScaleX=context.pixelScaleY=1;context.transform=Mat3::identity();
      const std::string suffix=width>height?"-wide":"-portrait";
      auto render=[&](float progress,const std::string& name) {
        backend.bindFramebuffer(*target);backend.setViewport(width,height);backend.disableScissor();backend.clear(rgba(0,0,0,0));
        node.progress=progress;node.draw(backend,context);
        Pixels pixels(rowBytes*height);glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        require(glGetError()==GL_NO_ERROR,"GL error rendering effect");
        if(!name.empty()) {
          std::ofstream output(directory/(name+suffix+".ppm"),std::ios::binary);output<<"P6\n"<<width<<' '<<height<<"\n255\n";
          for(int y=height-1;y>=0;--y)for(int x=0;x<width;++x)output.write(reinterpret_cast<char*>(&pixels[y*rowBytes+x*4]),3);
        }
        return pixels;
      };
      node.config.effect="crossfade";const auto before=render(0,"before"),after=render(1,"after");
      for(const char* effect:{"slat-turn","photo-cutout","particle-swarm"}) {
        node.config.effect=effect;
        require(render(0,"")==before && render(1,"")==after,"Effect endpoints changed images");
        for(float t:{.15F,.35F,.5F,.65F,.85F,.94F})render(t,std::string(effect)+"-"+std::to_string(int(t*100)));
      }
      node.config.effect="particle-swarm";
      const auto early=render(.35F,""),late=render(.65F,"");
      auto warmCount=[](const Pixels& p){int count=0;for(std::size_t i=0;i<p.size();i+=4)if(p[i]>150 && p[i+1]>90 && p[i+2]<110)++count;return count;};
      auto coolCount=[](const Pixels& p){int count=0;for(std::size_t i=0;i<p.size();i+=4)if(p[i+2]>150 && p[i+1]>130 && p[i]<140)++count;return count;};
      require(warmCount(early)>500 && coolCount(late)>500,"Swarm did not carry the old accent into the incoming highlight colour");
      const auto emission=render(.12F,"swarm-emission");
      int changed=0,distant=0;
      for(int y=0;y<height;++y)for(int x=0;x<width;++x) {
        const int i=(y*width+x)*4;
        if(std::abs(int(emission[i])-int(before[i]))+std::abs(int(emission[i+1])-int(before[i+1]))+std::abs(int(emission[i+2])-int(before[i+2]))<12)continue;
        ++changed;
        const float u=float(x)/width,v=1.F-float(y)/height;
        if(u>.55F || v>.6F)++distant;
      }
      require(changed>100 && distant<width*height*.005,"Particles emitted across the page instead of the concentrated source highlight");
      require(warmCount(early)>warmCount(emission)*3,"The initial flock did not multiply and spread");
      for(float phase:{.49F,.60F,.67F}) {
        const auto storm=render(phase,"swarm-cover-"+std::to_string(int(phase*100)));
        // Check every part of the page, including its edges, rather than
        // accepting a dense cloud that leaves the photograph visible around it.
        for(int row=0;row<4;++row)for(int column=0;column<4;++column) {
          int covered=0,total=0;
          for(int y=row*height/4;y<(row+1)*height/4;++y)for(int x=column*width/4;x<(column+1)*width/4;++x) {
            const int i=(y*width+x)*4;++total;
            if(storm[i+1]>100 && std::max(storm[i],storm[i+2])>125)++covered;
          }
          require(covered>total*.95,"The storm leaves part of the page exposed during the image exchange");
        }
      }
      const auto landing=render(.75F,"swarm-landing");
      const int destination=(int(height*(1-.69F))*width+int(width*.76F))*4;
      require(landing[destination+2]>150 && landing[destination+1]>130,"Incoming image did not coalesce at its highlight");
      const auto clearing=render(.97F,"swarm-clearing");
      require(clearing[0]==after[0] && clearing[1]==after[1] && clearing[2]==after[2],"The new paper was not revealed as the storm coalesced");
      require(difference(render(.5F,""),render(.52F,""))>1,"Swarm is not moving");
      require(render(.5F,"")==render(.5F,""),"Particle positions flicker");
      require(difference(before,render(.0001F,"swarm-start"))<.5,"Particles jump away from the starting image");
      require(difference(after,render(.9999F,"swarm-settled"))<.5,"Particles disappear before reaching the incoming image");
      if(width>height && std::getenv("BALLPAPER_STUDIO_SEQUENCE")) {
        for(const char* effect:{"particle-swarm","slat-turn"}) {
          node.config.effect=effect;
          for(int frame=0;frame<=120;++frame) {
            const auto number=std::to_string(1000+frame).substr(1);
            render(frame/120.F,std::string(effect)+"-frame-"+number);
          }
        }
      }
      node.config.effect="photo-cutout";
      std::vector<Pixels> shapes;
      for(auto shape:cutoutShapes) {
        node.config.cutoutShape=shape;const auto frame=render(.25F,"cutout-"+std::string(shape));
        for(const auto& other:shapes)require(difference(frame,other)>.5,"Cutout shape control has no visible effect");
        shapes.push_back(frame);
      }
      for(auto shape:{"polygon","star"}) {
        node.config.cutoutShape=shape;node.config.cutoutSides=3;const auto triangle=render(.25F,std::string(shape)+"-3");
        node.config.cutoutSides=12;require(difference(triangle,render(.25F,std::string(shape)+"-12"))>1,"Side control has no visible effect");
      }
      node.config.effect="slat-turn";node.selectionExpansion=true;
      const auto a=render(.88F,"slats-expansion-88"),b=render(.93F,"slats-expansion-93");
      require(difference(a,b)>5,"Slats stopped spinning before growth ended");
      require(difference(b,render(1,"slats-expansion-100"))>5,"Late slats are already flat");
      node.selectionExpansion=false;
      const auto original=node.current;node.current=image(true,true);
      const auto upright=render(1,"");
      Pixels previousTurns;
      for(int turns=0;turns<=maxSlatPageTurns;++turns) {
        node.config.slatPageTurns=turns;
        require(difference(render(.99999F,""),upright)<1,"Odd page turns finish mirrored or reordered");
        const auto frame=render(.37F,"slats-turns-"+std::to_string(turns));
        if(!previousTurns.empty())require(difference(previousTurns,frame)>5,"Changing page turns has no visible effect");
        previousTurns=frame;
        node.selectionExpansion=true;
        require(difference(render(.99999F,""),render(1,""))<1,"Picker turn count has a mirrored endpoint");
        node.selectionExpansion=false;
      }
      const GLuint asymmetricTexture=node.current.id.value();glDeleteTextures(1,&asymmetricTexture);
      node.current=original;node.config.slatPageTurns=defaultSlatPageTurns;
    }
    GLuint ids[]{node.previous.id.value(),node.current.id.value()};glDeleteTextures(2,ids);
    std::cout<<"Studio endpoints, shapes, colour transfer and late slat motion passed\n";
  } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
