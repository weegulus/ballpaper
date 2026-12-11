#include "custom_transition.h"
#include "transition_shaders.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <map>
#include <iostream>
namespace ballpaper {
std::string customTransitionFragment(const std::string& source){
  return std::string(transitionFragment)+R"(
uniform float ratio;
vec4 getFromColor(vec2 p){return fitted(outgoing,previous_size,previous_fit,p);}
vec4 getToColor(vec2 p){return incomingColor(p);}
)"+source+R"(
void main(){gl_FragColor=transitionOutput(progress<=0.?getFromColor(uv):progress>=1.?getToColor(uv):transition(uv));}
)";
}
namespace {
class CustomPrograms final:public RenderExtension {
public:
  struct Entry{ShaderProgram shader;bool failed=false;};
  std::map<std::string,Entry> entries;
  void destroy() override{entries.clear();}
  void abandon() noexcept override{for(auto& [id,e]:entries)e.shader.abandon();entries.clear();}
};
int fitNumber(const std::string& fit){return fit=="cover"?0:fit=="contain"?1:fit=="center"?3:2;}
}
bool drawCustomTransition(const TransitionNode& node,RenderBackend& backend,const CustomDrawContext& c){
  auto& entry=backend.extension<CustomPrograms>().entries[node.config.effect];
  if(entry.failed)return false;
  if(!entry.shader.isValid())try{entry.shader.create(transitionVertex,customTransitionFragment(node.config.shader).c_str());}
  catch(const std::exception& e){entry.failed=true;std::cerr<<"ballpaper: custom effect: "<<e.what()<<"; using crossfade\n";return false;}
  const auto id=entry.shader.id();auto loc=[id](const char* name){return glGetUniformLocation(id,name);};
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);glUseProgram(id);
  glUniform2f(loc("surface_size"),c.surfaceWidth,c.surfaceHeight);glUniform2f(loc("size"),c.width,c.height);
  glUniformMatrix3fv(loc("transform"),1,GL_FALSE,c.transform.m.data());
  const auto old=node.previous.valid()?node.previous:node.current;
  glUniform2f(loc("current_size"),node.current.width,node.current.height);glUniform2f(loc("previous_size"),old.width,old.height);
  glUniform2f(loc("pixel_scale"),c.pixelScaleX,c.pixelScaleY);
  glUniform1i(loc("current_fit"),fitNumber(node.mode));glUniform1i(loc("previous_fit"),fitNumber(node.previousMode));
  glUniform1f(loc("progress"),node.previous.valid()?node.progress:1);glUniform1f(loc("opacity"),c.opacity);
  glUniform1i(loc("opaque_stage"),node.opaqueStage);glUniform1i(loc("transparent_target"),node.transparentTarget);glUniform1f(loc("ratio"),c.width/c.height);
  const auto& d=node.config.direction;glUniform2f(loc("direction"),d=="left"?-1:d=="right"?1:0,d=="up"?-1:d=="down"?1:0);
  glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,node.current.id.value());glUniform1i(loc("incoming"),0);
  glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,old.id.value());glUniform1i(loc("outgoing"),1);
  const GLfloat points[]{0,0,1,0,0,1,0,1,1,0,1,1};const auto attr=static_cast<GLuint>(glGetAttribLocation(id,"point"));
  glBindBuffer(GL_ARRAY_BUFFER,0);glVertexAttribPointer(attr,2,GL_FLOAT,GL_FALSE,0,points);glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(attr);glActiveTexture(GL_TEXTURE0);return true;
}
}
