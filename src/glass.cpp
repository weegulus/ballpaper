#include "glass.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
#include <cmath>
namespace ballpaper {
namespace {
class GlassProgram final : public RenderExtension {
public:
  ShaderProgram shader;
  GLuint snapshot = 0;
  void destroy() override { shader.destroy(); if (snapshot) glDeleteTextures(1, &snapshot); snapshot = 0; }
  void abandon() noexcept override { shader.abandon(); snapshot = 0; }
  void initialize() {
    if (shader.isValid()) return;
    shader.create(R"(
precision highp float;
attribute vec2 point;
uniform vec2 surface_size, size;
uniform mat3 transform;
varying vec2 local;
void main() {
  local = point * size;
  vec2 screen = (transform * vec3(local, 1.0)).xy / surface_size;
  gl_Position = vec4(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0, 0.0, 1.0);
})", R"(
precision highp float;
uniform sampler2D image;
uniform vec2 size, capture_origin, capture_size, pixel_scale;
uniform float frost, glass, selected, hovered, pressed, opacity, tint_fallback;
uniform float surface, surface_opacity, corner_radius;
uniform vec3 tint, base, sheen;
varying vec2 local;
float roundedDistance(vec2 p) {
  float radius = min(corner_radius, min(size.x, size.y) * 0.5);
  vec2 q = abs(p - size * 0.5) - size * 0.5 + radius;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}
vec4 sampleAt(vec2 pixel) {
  return texture2D(image, clamp((pixel - capture_origin) / capture_size,
    0.5 / capture_size, 1.0 - 0.5 / capture_size));
}
void main() {
  float distance = roundedDistance(local);
  float coverage = clamp(0.5 - distance * min(pixel_scale.x, pixel_scale.y), 0.0, 1.0);
  if (coverage <= 0.0) discard;
  vec4 original = sampleAt(gl_FragCoord.xy);
  if (surface > 0.5) {
    gl_FragColor = mix(original, vec4(base * surface_opacity, surface_opacity), coverage * opacity);
    return;
  }
  vec4 material;
  if (glass < 0.5) {
    material = vec4(mix(mix(base, sheen, hovered * 0.06), tint, selected), 1.0);
  } else {
    // Rounded lens bends most near the rim, including the curved corners.
    vec2 normal = vec2(roundedDistance(local + vec2(0.5,0.0)) - roundedDistance(local - vec2(0.5,0.0)),
                       roundedDistance(local + vec2(0.0,0.5)) - roundedDistance(local - vec2(0.0,0.5)));
    float lens = 5.0 * exp(distance / 6.0);
    vec2 pixel = gl_FragCoord.xy - normal * vec2(1.0,-1.0) * pixel_scale * lens;
    vec4 blurred = vec4(0.0);
    float weight = 0.0;
    // Fixed Gaussian kernel: frosting controls its spread, not surface opacity.
    for (int y = -4; y <= 4; ++y) {
      for (int x = -4; x <= 4; ++x) {
        vec2 tap = vec2(float(x), float(y));
        float w = exp(-dot(tap,tap) * 0.125);
        blurred += sampleAt(pixel + tap * pixel_scale * frost * 2.5) * w;
        weight += w;
      }
    }
    material = blurred / weight;
    float veil = 0.045 + frost * 0.10 + selected * 0.10 + hovered * 0.035;
    vec3 color = mix(sheen, tint, 0.22 + selected * 0.35);
    // Without compositor blur the desktop is not in this framebuffer. A darker
    // tint keeps controls readable instead of pretending to blur unseen pixels.
    float fallback = tint_fallback * frost;
    veil = mix(veil, 0.88, fallback);
    color = mix(color, mix(base, tint, selected * 0.18), fallback);
    material = vec4(color * veil, veil) + material * (1.0 - veil);
    float rim = 1.0 - smoothstep(0.4, 1.4, -distance);
    float light = 0.12 + 0.20 * (1.0 - local.y / size.y);
    float reflection = (0.025 + 0.045 * hovered) * pow(1.0 - local.y / size.y, 3.0);
    float shine = clamp(rim * light + reflection, 0.0, 1.0);
    material = vec4(tint * shine, shine) + material * (1.0 - shine);
    material.rgb *= 1.0 - pressed * 0.12;
  }
  // Replace the sampled pixels: source-over would count the backdrop alpha twice.
  gl_FragColor = mix(original, material, coverage * opacity);
})");
    glGenTextures(1, &snapshot);
  }
};
}
void GlassNode::draw(RenderBackend& backend, const CustomDrawContext& c) const {
  if (c.width <= 0 || c.height <= 0) return;
  auto& p = backend.extension<GlassProgram>(); p.initialize();
  GLint viewport[4]; glGetIntegerv(GL_VIEWPORT, viewport);
  const auto origin = c.transform.transformPoint(0, 0);
  const auto end = c.transform.transformPoint(c.width, c.height);
  // Surfaces are axis aligned. Only glass controls need padding for the lens/kernel.
  const int padding = surface ? 0 : 18;
  const int x = std::max(viewport[0], int(std::floor(origin.x * c.pixelScaleX)) + viewport[0] - int(padding * c.pixelScaleX));
  const int y = std::max(viewport[1], viewport[1] + viewport[3] - int(std::ceil(end.y * c.pixelScaleY)) - int(padding * c.pixelScaleY));
  const int right = std::min(viewport[0] + viewport[2], viewport[0] + int(std::ceil(end.x * c.pixelScaleX)) + int(padding * c.pixelScaleX));
  const int top = std::min(viewport[1] + viewport[3], viewport[1] + viewport[3] - int(std::floor(origin.y * c.pixelScaleY)) + int(padding * c.pixelScaleY));
  if (right <= x || top <= y) return;
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, p.snapshot);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, x, y, right-x, top-y, 0);
  const auto id = p.shader.id();
  auto loc = [id](const char* name) { return glGetUniformLocation(id, name); };
  backend.setBlendMode(RenderBlendMode::Disabled); glUseProgram(id);
  glUniform2f(loc("surface_size"), c.surfaceWidth, c.surfaceHeight);
  glUniform2f(loc("size"), c.width, c.height);
  glUniformMatrix3fv(loc("transform"), 1, GL_FALSE, c.transform.m.data());
  glUniform2f(loc("capture_origin"), x, y); glUniform2f(loc("capture_size"), right-x, top-y);
  glUniform2f(loc("pixel_scale"), c.pixelScaleX, c.pixelScaleY);
  glUniform1f(loc("frost"), std::clamp(frosting / 100, 0.0F, 1.0F));
  glUniform1f(loc("glass"), glass); glUniform1f(loc("selected"), selected);
  glUniform1f(loc("tint_fallback"), tintFallback);
  glUniform1f(loc("hovered"), hovered); glUniform1f(loc("pressed"), pressed);
  glUniform1f(loc("opacity"), c.opacity);
  glUniform1f(loc("surface"), surface);
  glUniform1f(loc("surface_opacity"), std::clamp(surfaceOpacity, 0.0F, 1.0F));
  glUniform1f(loc("corner_radius"), cornerRadius);
  const auto tint=destructive?error:accent;
  glUniform3f(loc("tint"), tint.r,tint.g,tint.b);
  glUniform3f(loc("base"),base.r,base.g,base.b);
  glUniform3f(loc("sheen"),sheen.r,sheen.g,sheen.b);
  glUniform1i(loc("image"), 0);
  const GLfloat points[]{0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
  const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points); glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES, 0, 6); glDisableVertexAttribArray(attr);
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
}
}
