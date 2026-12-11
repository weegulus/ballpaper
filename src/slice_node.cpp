#include "slice_node.h"
#include "selection_effect.h"
#include "gallery_layout.h"
#include "colour_picker.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <algorithm>
namespace ballpaper {
namespace {
class SliceProgram final : public RenderExtension {
public:
  ShaderProgram shader;
  void destroy() override { shader.destroy(); }
  void abandon() noexcept override { shader.abandon(); }
  void initialize() {
    if (shader.isValid()) return;
    shader.create(R"(
precision highp float;
attribute vec3 point;
attribute vec2 texcoord;
uniform vec2 surface_size, size;
uniform float yaw, depth;
uniform mat3 transform;
varying vec2 local;
void main() {
  local = texcoord * size;
  vec2 screen = (transform * vec3(point.xy, 1.0)).xy / surface_size;
  gl_Position = vec4(vec2(screen.x * 2.0 - 1.0, 1.0 - screen.y * 2.0)*point.z, 0.0, point.z);
})", R"(
precision highp float;
uniform sampler2D image;
uniform vec2 size, image_size;
uniform float slice_width, slope, radius, border_width, aa, opacity, flatten;
uniform vec4 border_color;
uniform bool selection_effect;
varying vec2 local;
void main() {
  vec2 p = local - size * 0.5;
  float normal = sqrt(1.0 + slope * slope);
  float r = min(radius, min(slice_width / (2.0 * normal), size.y * 0.5));
  vec2 d = vec2((abs(p.x - slope * p.y) - slice_width * 0.5) / normal, abs(p.y) - size.y * 0.5) + r;
  float distance = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
  float coverage = clamp(0.5 - distance / aa, 0.0, 1.0);
  if (abs(slope) < 0.0001 && r == 0.0) coverage = distance <= 0.0 ? 1.0 : 0.0;
  if (coverage <= 0.0) discard;
  vec2 uv_scale = vec2(1.0);
  float ratio = (size.x / size.y) / (image_size.x / image_size.y);
  if (ratio < 1.0) uv_scale.x = ratio; else uv_scale.y = 1.0 / ratio;
  vec2 uv = vec2(0.5) + (local / size - 0.5) * uv_scale;
  vec4 fill = texture2D(image, uv);
  float edge = border_width > 0.0 ? clamp(0.5 + (distance + border_width) / aa, 0.0, 1.0) : 0.0;
  float border_alpha = border_color.a * edge;
  vec3 rgb = border_color.rgb * border_alpha + fill.rgb * fill.a * (1.0 - border_alpha);
  float alpha = border_alpha + fill.a * (1.0 - border_alpha);
  gl_FragColor = (selection_effect ? fill : vec4(rgb, mix(alpha,1.0,flatten))) * coverage * opacity;
})");
  }
};
}
void SliceNode::draw(RenderBackend& backend, const CustomDrawContext& c) const {
  if (!texture.valid() || c.width <= 0 || c.height <= 0) return;
  TextureHandle processed;
  if(expansionEffect=="slat-turn") {
    const auto slats=slatExpansionTexture(backend,processed.valid()?processed:texture,expansionProgress,c.width,c.height,c.pixelScaleX);
    if(slats.valid())processed=slats;
  }
  const auto image=processed.valid()?processed:texture;
  auto& program = backend.extension<SliceProgram>(); program.initialize();
  const auto id = program.shader.id();
  auto location = [id](const char* name) { return glGetUniformLocation(id, name); };
  backend.setBlendMode(RenderBlendMode::PremultipliedAlpha);
  glUseProgram(id);
  glUniform2f(location("surface_size"), c.surfaceWidth, c.surfaceHeight);
  glUniform2f(location("size"), c.width, c.height);
  glUniform2f(location("image_size"), image.width, image.height);
  glUniformMatrix3fv(location("transform"), 1, GL_FALSE, c.transform.m.data());
  glUniform1f(location("slice_width"), sliceWidth); glUniform1f(location("slope"), slope);
  glUniform1f(location("flatten"), flatten);glUniform1i(location("selection_effect"),processed.valid());
  glUniform1f(location("yaw"), yaw);glUniform1f(location("depth"), depth);
  glUniform1f(location("radius"), style.radius); glUniform1f(location("border_width"), style.borderWidth);
  glUniform1f(location("aa"), 1 / std::max(c.pixelScaleX, 0.1F)); glUniform1f(location("opacity"), c.opacity);
  const auto color = rgbHex(std::stoul(resolvedBorderColour(style.borderColor,style.borderThemeRole).substr(1), nullptr, 16));
  glUniform4f(location("border_color"), color.r, color.g, color.b, color.a);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, image.id.value()); glUniform1i(location("image"), 0);
  GalleryCard card;card.x=c.width/2;card.y=c.height/2;card.width=c.width;card.height=c.height;card.yaw=yaw;card.depth=depth;
  const auto vertices=cardMesh(card);
  const auto attr=static_cast<GLuint>(glGetAttribLocation(id,"point")),uv=static_cast<GLuint>(glGetAttribLocation(id,"texcoord"));
  glBindBuffer(GL_ARRAY_BUFFER,0);
  glVertexAttribPointer(attr,3,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data());
  glVertexAttribPointer(uv,2,GL_FLOAT,GL_FALSE,5*sizeof(float),vertices.data()+3);
  glEnableVertexAttribArray(attr);glEnableVertexAttribArray(uv);
  glDrawArrays(GL_TRIANGLES,0,vertices.size()/5);
  glDisableVertexAttribArray(attr);glDisableVertexAttribArray(uv);
}
}
