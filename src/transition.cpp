#include "transition.h"
#include "transition_shaders.h"
#include "studio_transition.h"
#include "community_transition.h"
#include "custom_transition.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
namespace ballpaper {
namespace {
class TransitionProgram final : public RenderExtension {
public:
  ShaderProgram shader;
  void destroy() override { shader.destroy(); }
  void abandon() noexcept override { shader.abandon(); }
  void initialize() {
    if (shader.isValid()) return;
    shader.create(transitionVertex, (std::string(transitionFragment) + R"(
void main() {
  float t = progress * progress * (3.0 - 2.0 * progress);
  vec4 next = incomingColor(uv);
  if (progress >= 1.0 || effect == 0) { gl_FragColor = transitionOutput(next); return; }
  vec4 old = fitted(outgoing, previous_size, previous_fit, uv);
  if (progress <= 0.0) { gl_FragColor = transitionOutput(old); return; }
  vec4 color = mix(old, next, t);
  if (effect == 2) {
    vec2 at = uv - direction * t;
    if (min(at.x,at.y) >= 0.0 && max(at.x,at.y) <= 1.0)
      color = fitted(outgoing, previous_size, previous_fit, at);
    else color = incomingColor(uv + direction * (1.0 - t));
  } else if (effect == 3) {
    float axis = direction.x < 0.0 ? 1.0 - uv.x : direction.x > 0.0 ? uv.x : direction.y < 0.0 ? 1.0 - uv.y : uv.y;
    color = mix(old, next, 1.0 - smoothstep(t - 0.003, t + 0.003, axis));
  } else if (effect == 4) {
    vec2 cell = floor(uv * vec2(160.0, 90.0));
    float noise = fract(sin(dot(cell, vec2(12.9898, 78.233))) * 43758.5453);
    color = mix(old, next, smoothstep(noise - 0.025, noise + 0.025, t));
  }
  gl_FragColor = transitionOutput(color);
})").c_str());
  }
};
int fitNumber(const std::string& fit) { return fit == "cover" ? 0 : fit == "contain" ? 1 : fit == "center" ? 3 : 2; }
}
void TransitionNode::draw(RenderBackend& backend, const CustomDrawContext& c) const {
  if (!current.valid() || c.width <= 0 || c.height <= 0) return;
  if (!config.shader.empty() && drawCustomTransition(*this,backend,c)) return;
  if (isStudioTransition(config.effect)) { drawStudioTransition(*this, backend, c); return; }
  if (communityTransitionIndex(config.effect) >= 0) { drawCommunityTransition(*this, backend, c); return; }
  auto& program = backend.extension<TransitionProgram>(); program.initialize();
  const auto id = program.shader.id();
  auto loc = [id](const char* name) { return glGetUniformLocation(id, name); };
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha); glUseProgram(id);
  glUniform2f(loc("surface_size"), c.surfaceWidth, c.surfaceHeight); glUniform2f(loc("size"), c.width, c.height);
  glUniformMatrix3fv(loc("transform"), 1, GL_FALSE, c.transform.m.data());
  const auto old = previous.valid() ? previous : current;
  glUniform2f(loc("current_size"), current.width, current.height); glUniform2f(loc("previous_size"), old.width, old.height);
  glUniform2f(loc("pixel_scale"), c.pixelScaleX, c.pixelScaleY);
  glUniform1i(loc("current_fit"), fitNumber(mode)); glUniform1i(loc("previous_fit"), fitNumber(previousMode));
  glUniform1f(loc("progress"), previous.valid() ? progress : 1); glUniform1f(loc("opacity"), c.opacity);
  glUniform1i(loc("opaque_stage"), opaqueStage);
  glUniform1i(loc("transparent_target"), transparentTarget);
  glUniform1i(loc("effect"), std::ranges::find(transitionEffects, config.effect) - transitionEffects.begin());
  const auto& d = config.direction;
  glUniform2f(loc("direction"), d == "left" ? -1 : d == "right" ? 1 : 0, d == "up" ? -1 : d == "down" ? 1 : 0);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, current.id.value()); glUniform1i(loc("incoming"), 0);
  glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, old.id.value()); glUniform1i(loc("outgoing"), 1);
  const GLfloat points[]{0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
  const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
  glBindBuffer(GL_ARRAY_BUFFER, 0); glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points); glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES, 0, 6); glDisableVertexAttribArray(attr); glActiveTexture(GL_TEXTURE0);
}
void TransitionPlayer::cancelPending() {
  subscription.disconnect();
  if (pending) { cache.release(*pending); pending.reset(); }
}
void TransitionPlayer::finish() {
  progress = 1; previous = {};
  if (previousRequest) { cache.release(*previousRequest); previousRequest.reset(); }
}
void TransitionPlayer::clear() {
  cancelPending(); finish();
  if (active) { cache.release(*active); active.reset(); }
  current = {};
}
void TransitionPlayer::configure(const TransitionConfig& settings) {
  config = resolveTransitionConfig(settings);
  if (config.effect == "instant") finish();
  if (changed) changed();
}
void TransitionPlayer::load(const std::string& path, const std::string& fit, const TransitionConfig& settings,
                            int decodeSize, std::function<void(bool)> completion) {
  cancelPending(); config = resolveTransitionConfig(settings);
  pending = ImageDecodeRequest{.path = path, .targetSize = decodeSize, .mipmap = true};
  pending->generation = cache.generation(path); cache.acquire(*pending);
  subscription = cache.subscribeReady(*pending, [this, fit, completion = std::move(completion)](TextureHandle texture) {
    if (!texture.valid()) {
      cache.release(*pending); pending.reset(); completion(false); return;
    }
    finish();
    previousRequest = active; previous = current; previousMode = mode;
    active = pending; pending.reset(); current = texture; mode = fit;
    progress = previous.valid() && config.effect != "instant" ? 0 : 1;
    if (progress == 1) finish();
    completion(true);
    if (changed) changed();
  });
}
void TransitionPlayer::advance(float milliseconds) {
  if (!animating()) return;
  progress = std::min(1.0F, progress + std::max(0.0F, milliseconds) / config.duration);
  if (progress == 1) finish();
  if (changed) changed();
}
void TransitionPlayer::paint(TransitionNode& node) const {
  node.current = current; node.previous = previous; node.mode = mode; node.previousMode = previousMode;
  node.config = config; node.progress = progress; node.markPaintDirty();
}
}
