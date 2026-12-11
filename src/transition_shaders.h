#pragma once
namespace ballpaper {
inline constexpr const char* transitionVertex = R"(
precision highp float;
attribute vec2 point;
uniform vec2 surface_size, size;
uniform mat3 transform;
varying vec2 uv;
void main() {
  uv = point;
  vec2 screen = (transform * vec3(point * size, 1.0)).xy / surface_size;
  gl_Position = vec4(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0, 0.0, 1.0);
})";
inline constexpr const char* transitionFragment = R"(
precision highp float;
uniform sampler2D incoming, outgoing;
uniform vec2 size, current_size, previous_size, pixel_scale, direction;
uniform float progress, opacity;
uniform bool opaque_stage, transparent_target;
uniform int effect, current_fit, previous_fit;
varying vec2 uv;
vec4 transitionOutput(vec4 color) {
  return vec4(color.rgb, opaque_stage ? 1.0 : color.a) * opacity;
}
vec4 fitted(sampler2D image, vec2 image_size, int fit, vec2 at) {
  vec2 extent = size;
  if (fit == 0) extent = image_size * max(size.x / image_size.x, size.y / image_size.y);
  if (fit == 1) extent = image_size * min(size.x / image_size.x, size.y / image_size.y);
  if (fit == 3) extent = image_size / pixel_scale;
  vec2 sample_uv = (at - 0.5) * size / extent + 0.5;
  vec4 bg = vec4(16.0/255.0, 18.0/255.0, 24.0/255.0, 1.0);
  if (min(sample_uv.x, sample_uv.y) < 0.0 || max(sample_uv.x, sample_uv.y) > 1.0) return bg;
  vec4 color = texture2D(image, sample_uv);
  return vec4(mix(bg.rgb, color.rgb, color.a), 1.0);
}
vec4 incomingColor(vec2 at) {
  return transparent_target ? vec4(0.0) : fitted(incoming, current_size, current_fit, at);
}
)";
}
