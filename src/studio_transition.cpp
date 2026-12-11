#include "studio_transition.h"
#include "transition_shaders.h"
#include "studio_shaders.h"
#include "render/backend/render_backend.h"
#include "render/core/shader_program.h"
#include <fstream>
#include <stdexcept>
namespace ballpaper {
namespace {
class StudioProgram final : public RenderExtension {
public:
  std::array<ShaderProgram, 3> shaders;
  GLuint environment = 0;
  void destroy() override {
    for (auto& shader : shaders) shader.destroy();
    if (environment) glDeleteTextures(1, &environment);
    environment = 0;
  }
  void abandon() noexcept override {
    for (auto& shader : shaders) shader.abandon();
    environment = 0;
  }
  void loadEnvironment() {
    if (environment) return;
    const auto base = fs::read_symlink("/proc/self/exe").parent_path().parent_path();
    fs::path path = base / "share/ballpaper/transitions/studio/environment.rgba";
    if (!fs::exists(path)) path = fs::path(BALLPAPER_INSTALL_TRANSITIONS) / "studio/environment.rgba";
    // Development binaries live in build/ beside the source tree.
    if (!fs::exists(path) && fs::exists(base / "meson.build")) path = base / "data/transitions/studio/environment.rgba";
    constexpr auto bytes = 1536 * 1024 * 4;
    if (!fs::exists(path) || fs::file_size(path) != bytes) throw std::runtime_error("Missing Ballpaper Studio lighting asset: " + path.string());
    std::vector<unsigned char> pixels(bytes);
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(pixels.data()), pixels.size())) throw std::runtime_error("Cannot read Studio lighting asset");
    glGenTextures(1, &environment); glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, environment);
    // Bytes encode half-float lighting values, not colour. Never filter or premultiply them.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1536, 1024, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glActiveTexture(GL_TEXTURE0);
  }
  GLuint initialize(int index) {
    auto& shader = shaders.at(index);
    if (shader.isValid()) return shader.id();
    std::string fragment = transitionFragment;
    fragment += R"(
#define u_res size
#define u_progress progress
#define v_uv uv
vec4 frag;
uniform bool selection_expansion;
vec4 expansion_image(vec2 at) {
  vec2 extent = current_size * max(size.x / current_size.x, size.y / current_size.y);
  return texture2D(incoming, (at - 0.5) * size / extent + 0.5);
}
vec4 ballpaper_old(vec2 at) { return selection_expansion ? expansion_image(at) : fitted(outgoing, previous_size, previous_fit, at); }
vec4 ballpaper_new(vec2 at) { return selection_expansion ? expansion_image(at) : incomingColor(at); }
mat3 studio_transpose(mat3 m) {
  return mat3(m[0][0],m[1][0],m[2][0],m[0][1],m[1][1],m[2][1],m[0][2],m[1][2],m[2][2]);
}
)";
    fragment += studio::common;
    if (index != 2) { fragment += studio::environment; fragment += studio::world; loadEnvironment(); }
    fragment += index == 0 ? studio::sunlit_arcade : index == 1 ? studio::slat_turn : studio::photo_cutout;
    fragment += R"(
void main() {
  // Exact endpoints also cover first assignment, restored wallpapers and still previews.
  if (progress <= 0.0) frag = ballpaper_old(uv);
  else if (progress >= 1.0) frag = ballpaper_new(uv);
  else studio_main();
  gl_FragColor = transitionOutput(frag);
}
)";
    shader.create(transitionVertex, fragment.c_str()); return shader.id();
  }
};
int fitNumber(const std::string& fit) { return fit == "cover" ? 0 : fit == "contain" ? 1 : fit == "center" ? 3 : 2; }
}
void drawStudioTransition(const TransitionNode& node, RenderBackend& backend, const CustomDrawContext& c) {
  auto& program = backend.extension<StudioProgram>();
  const int index = node.config.effect == "sunlit-arcade" ? 0 : node.config.effect == "slat-turn" ? 1 : 2;
  const auto id = program.initialize(index);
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
  glUniform1i(loc("selection_expansion"), node.selectionExpansion);
  // skwd's neutral Studio palette; the geometry and lighting remain the reference's originals.
  glUniform3f(loc("u_studio_surface"), 12/255.0F, 16/255.0F, 21/255.0F);
  glUniform3f(loc("u_studio_surface_variant"), 31/255.0F, 37/255.0F, 44/255.0F);
  glUniform3f(loc("u_studio_primary_container"), 181/255.0F, 191/255.0F, 203/255.0F);
  glUniform3f(loc("u_studio_secondary_container"), 70/255.0F, 73/255.0F, 78/255.0F);
  glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, node.current.id.value()); glUniform1i(loc("incoming"), 0);
  glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, old.id.value()); glUniform1i(loc("outgoing"), 1);
  if (index != 2) {
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, program.environment); glUniform1i(loc("u_studio_environment"), 2);
  }
  const GLfloat points[]{0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
  const auto attr = static_cast<GLuint>(glGetAttribLocation(id, "point"));
  glBindBuffer(GL_ARRAY_BUFFER, 0); glVertexAttribPointer(attr, 2, GL_FLOAT, GL_FALSE, 0, points); glEnableVertexAttribArray(attr);
  glDrawArrays(GL_TRIANGLES, 0, 6); glDisableVertexAttribArray(attr); glActiveTexture(GL_TEXTURE0);
}
}
