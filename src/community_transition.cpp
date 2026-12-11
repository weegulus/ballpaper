#include "community_transition.h"
#include "transition_shaders.h"
#include "community_shaders.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <map>
#include <algorithm>
namespace ballpaper {
namespace {
class CommunityProgram final : public RenderExtension {
public:
  std::map<std::string_view,ShaderProgram> shaders;
  void destroy() override { for (auto& [id,shader] : shaders) shader.destroy(); }
  void abandon() noexcept override { for (auto& [id,shader] : shaders) shader.abandon(); }
  GLuint initialize(std::string_view effect) {
    const auto source=std::ranges::find(community::sources,effect,[](const auto& pair){return pair.first;});
    if(source==community::sources.end())throw std::runtime_error("Missing community shader");
    auto& shader=shaders[source->first];
    if(shader.isValid())return shader.id();
    std::string fragment = transitionFragment;
    fragment += R"(
uniform float umbriel_clamped_progress, umbriel_linear_progress, umbriel_scale;
uniform vec2 umbriel_size;
// Stable event seed avoids noise swimming between frames or changing on redraw.
const vec4 umbriel_random_seed = vec4(0.31, 0.73, 0.47, 0.19);
const int umbriel_palette_count = 0;
vec4 umbriel_palette_at(float t) { return vec4(1.0); }
uniform float umbriel_time;
// The workspace API returns transparent outside a scene. Melt composites the
// incoming image through that alpha as the outgoing image falls off-screen.
bool outside_scene(vec2 at) { return min(at.x, at.y) < 0.0 || max(at.x, at.y) > 1.0; }
vec4 ballpaper_old(vec2 at) { return outside_scene(at) ? vec4(0.0) : fitted(outgoing, previous_size, previous_fit, at); }
vec4 umbriel_sample_incoming(vec2 at) { return outside_scene(at) ? vec4(0.0) : incomingColor(at); }
)";
    // VHS distorts a stationary blend, independent of workspace navigation.
    if (effect == "workspace-transation-vhs-ripple") fragment += R"(
vec4 umbriel_sample(vec2 at) {
  return mix(ballpaper_old(at), umbriel_sample_incoming(at), smoothstep(0.0, 1.0, progress));
}
)";
    else fragment += "vec4 umbriel_sample(vec2 at) { return ballpaper_old(at); }\n";
    fragment += source->second;
    fragment += R"(
void main() {
  vec4 color = progress <= 0.0 ? ballpaper_old(uv) : progress >= 1.0 ? umbriel_sample_incoming(uv) : animation(uv);
  gl_FragColor = transitionOutput(color);
}
)";
    shader.create(transitionVertex, fragment.c_str()); return shader.id();
  }
};
int fitNumber(const std::string& fit) { return fit == "cover" ? 0 : fit == "contain" ? 1 : fit == "center" ? 3 : 2; }
}
void drawCommunityTransition(const TransitionNode& node, RenderBackend& backend, const CustomDrawContext& c) {
  auto& program = backend.extension<CommunityProgram>();
  const auto id = program.initialize(node.config.effect);
  auto loc = [id](const char* name) { return glGetUniformLocation(id, name); };
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha); glUseProgram(id);
  glUniform2f(loc("surface_size"), c.surfaceWidth, c.surfaceHeight); glUniform2f(loc("size"), c.width, c.height);
  glUniformMatrix3fv(loc("transform"), 1, GL_FALSE, c.transform.m.data());
  const auto old = node.previous.valid() ? node.previous : node.current;
  glUniform2f(loc("current_size"), node.current.width, node.current.height); glUniform2f(loc("previous_size"), old.width, old.height);
  glUniform2f(loc("pixel_scale"), c.pixelScaleX, c.pixelScaleY);
  glUniform1i(loc("current_fit"), fitNumber(node.mode)); glUniform1i(loc("previous_fit"), fitNumber(node.previousMode));
  glUniform1f(loc("progress"), node.previous.valid() ? node.progress : 1); glUniform1f(loc("opacity"), c.opacity);
  glUniform1i(loc("opaque_stage"), node.opaqueStage);
  glUniform1i(loc("transparent_target"), node.transparentTarget);
  glUniform1f(loc("umbriel_clamped_progress"), node.progress);
  glUniform1f(loc("umbriel_linear_progress"), node.progress);
  glUniform1f(loc("umbriel_scale"), c.pixelScaleX);
  glUniform2f(loc("umbriel_size"), c.width, c.height);
  glUniform1f(loc("umbriel_time"), node.progress * node.config.duration / 1000.0F);
  const auto d = effectiveTransitionDirection(node.config.effect, node.config.direction);
  const float x = d == "left" ? -1 : d == "right" ? 1 : 0;
  const float y = d == "up" ? -1 : d == "down" ? 1 : 0;
  glUniform2f(loc("direction"), x, y);
  // Transporter defines positive navigation as beams growing upwards.
  glUniform2f(loc("umbriel_workspace_axis"), x, node.config.effect == "workspace-transporter" ? -y : y);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, node.current.id.value()); glUniform1i(loc("incoming"), 0);
  glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, old.id.value()); glUniform1i(loc("outgoing"), 1);

  const GLfloat points[]{0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
  const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
  glBindBuffer(GL_ARRAY_BUFFER, 0); glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points); glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES, 0, 6); glDisableVertexAttribArray(attr); glActiveTexture(GL_TEXTURE0);
}
}
