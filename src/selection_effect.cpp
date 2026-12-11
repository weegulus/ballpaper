#include "selection_effect.h"
#include "render/backend/render_backend.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <iostream>
namespace ballpaper {
namespace {
class SelectionTarget final:public RenderExtension {
public:
  GLuint texture=0,framebuffer=0;
  int width=0,height=0;
  bool reported=false;
  void destroy() override {
    if(texture)glDeleteTextures(1,&texture);
    if(framebuffer)glDeleteFramebuffers(1,&framebuffer);
    abandon();
  }
  void abandon() noexcept override {texture=framebuffer=0;width=height=0;}
  void prepare(int w,int h) {
    if(!texture)glGenTextures(1,&texture);
    if(!framebuffer)glGenFramebuffers(1,&framebuffer);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,texture);
    if(width!=w || height!=h) {
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
      glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
      width=w;height=h;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("Selection effect framebuffer unavailable");
  }
};
struct RestoreTarget {
  GLint framebuffer=0,viewport[4]{};
  GLfloat clear[4]{};
  GLboolean scissor;
  RestoreTarget() {
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);glGetIntegerv(GL_VIEWPORT,viewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);scissor=glIsEnabled(GL_SCISSOR_TEST);
  }
  ~RestoreTarget() {
    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    glClearColor(clear[0],clear[1],clear[2],clear[3]);if(scissor)glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE0);
  }
};
}
TextureHandle effectTexture(RenderBackend& backend,TextureHandle image,const TransitionConfig& effect,
                               float progress,float width,float height,float scale) {
  if(!image.valid() || width<=0 || height<=0)return {};
  auto& target=backend.extension<SelectionTarget>();
  RestoreTarget restore;
  try {
    // Bucket allocations to avoid reallocating storage for every expansion frame.
    GLint limit=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&limit);
    auto extent=[&](float v){return std::clamp(static_cast<int>(std::ceil(v*scale/128))*128,128,std::min(2048,limit));};
    const int w=extent(width),h=extent(height);
    target.prepare(w,h);glDisable(GL_SCISSOR_TEST);glViewport(0,0,w,h);
    glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
    TransitionNode node;node.current=node.previous=image;node.config=effect;
    node.progress=std::clamp(progress,0.F,1.F);node.selectionExpansion=true;
    CustomDrawContext context;context.width=context.surfaceWidth=width;context.height=context.surfaceHeight=height;
    context.pixelScaleX=w/width;context.pixelScaleY=h/height;
    // Match decoded textures' top-first convention when the FBO is sampled later.
    context.transform=Mat3::translation(0,height)*Mat3::scale(1,-1);
    node.draw(backend,context);
    // Width/height describe the fitted content's aspect, independently of allocated storage.
    return {TextureId(target.texture),std::max(1,int(width)),std::max(1,int(height))};
  } catch(const std::exception& e) {
    if(!target.reported){std::cerr<<"ballpaper: "<<e.what()<<"; using plain selection\n";target.reported=true;}
    return {};
  }
}
TextureHandle slatExpansionTexture(RenderBackend& backend,TextureHandle image,float progress,float width,float height,float scale) {
  TransitionConfig effect;effect.effect="slat-turn";
  return effectTexture(backend,image,effect,progress,width,height,scale);
}
}
