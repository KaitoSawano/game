#include "Renderer.h"

#include <GLES3/gl3.h>

#include <algorithm>
#include <cmath>

#include "Log.h"
#include "Weapon.h"

using math::Mat4;
using math::Vec3;

namespace {

const Vec3 kSkyColor(0.62f, 0.74f, 0.88f);
const float kGunLength[kWeaponCount] = {0.30f, 0.45f, 0.70f, 0.95f};

const char* kVertexShader = R"GLSL(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uMvp;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vWorld;
void main() {
  vec4 world = uModel * vec4(aPos, 1.0);
  vWorld = world.xyz;
  vNormal = mat3(uModel) * aNormal;
  gl_Position = uMvp * vec4(aPos, 1.0);
}
)GLSL";

const char* kFragmentShader = R"GLSL(#version 300 es
precision highp float;
in vec3 vNormal;
in vec3 vWorld;
uniform vec3 uColor;
uniform vec3 uLightDir;
uniform vec3 uCamPos;
uniform vec3 uFogColor;
uniform float uFogAmount;
uniform float uGrid;
uniform float uEmissive;
out vec4 fragColor;
void main() {
  vec3 n = normalize(vNormal);
  float diffuse = max(dot(n, normalize(-uLightDir)), 0.0);
  vec3 color = uColor * (0.45 + 0.55 * diffuse);
  if (uGrid > 0.0) {
    vec2 c = abs(fract(vWorld.xz / uGrid) - 0.5);
    float edge = max(c.x, c.y);
    color *= 1.0 - 0.35 * smoothstep(0.46, 0.5, edge);
  }
  color = mix(color, uColor, uEmissive);
  float fog = clamp(length(vWorld - uCamPos) / 70.0, 0.0, 1.0) * uFogAmount;
  color = mix(color, uFogColor, fog * fog);
  fragColor = vec4(color, 1.0);
}
)GLSL";

// Unit cube centered at the origin: 24 vertices (position + normal), 6 faces.
const float kCubeVertices[] = {
    // +X
    0.5f, -0.5f, -0.5f, 1, 0, 0, 0.5f, 0.5f, -0.5f, 1, 0, 0, 0.5f, 0.5f, 0.5f, 1, 0, 0, 0.5f, -0.5f, 0.5f, 1, 0, 0,
    // -X
    -0.5f, -0.5f, 0.5f, -1, 0, 0, -0.5f, 0.5f, 0.5f, -1, 0, 0, -0.5f, 0.5f, -0.5f, -1, 0, 0, -0.5f, -0.5f, -0.5f, -1, 0, 0,
    // +Y
    -0.5f, 0.5f, -0.5f, 0, 1, 0, -0.5f, 0.5f, 0.5f, 0, 1, 0, 0.5f, 0.5f, 0.5f, 0, 1, 0, 0.5f, 0.5f, -0.5f, 0, 1, 0,
    // -Y
    -0.5f, -0.5f, 0.5f, 0, -1, 0, -0.5f, -0.5f, -0.5f, 0, -1, 0, 0.5f, -0.5f, -0.5f, 0, -1, 0, 0.5f, -0.5f, 0.5f, 0, -1, 0,
    // +Z
    -0.5f, -0.5f, 0.5f, 0, 0, 1, 0.5f, -0.5f, 0.5f, 0, 0, 1, 0.5f, 0.5f, 0.5f, 0, 0, 1, -0.5f, 0.5f, 0.5f, 0, 0, 1,
    // -Z
    0.5f, -0.5f, -0.5f, 0, 0, -1, -0.5f, -0.5f, -0.5f, 0, 0, -1, -0.5f, 0.5f, -0.5f, 0, 0, -1, 0.5f, 0.5f, -0.5f, 0, 0, -1,
};

Mat4 boxModel(const Vec3& center, const Vec3& size) {
  return math::mat4Multiply(math::mat4Translate(center), math::mat4Scale(size));
}

}  // namespace

unsigned int Renderer::compileShader(unsigned int type, const char* source) {
  const GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &source, nullptr);
  glCompileShader(shader);

  GLint status = GL_FALSE;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
  if (status != GL_TRUE) {
    char log[1024] = {0};
    glGetShaderInfoLog(shader, sizeof(log) - 1, nullptr, log);
    LOGE("Shader compile error: %s", log);
    glDeleteShader(shader);
    return 0;
  }
  return shader;
}

bool Renderer::buildProgram() {
  const GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShader);
  const GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShader);
  if (vs == 0 || fs == 0) return false;

  program_ = glCreateProgram();
  glAttachShader(program_, vs);
  glAttachShader(program_, fs);
  glLinkProgram(program_);
  glDeleteShader(vs);
  glDeleteShader(fs);

  GLint status = GL_FALSE;
  glGetProgramiv(program_, GL_LINK_STATUS, &status);
  if (status != GL_TRUE) {
    char log[1024] = {0};
    glGetProgramInfoLog(program_, sizeof(log) - 1, nullptr, log);
    LOGE("Program link error: %s", log);
    program_ = 0;
    return false;
  }

  locMvp_ = glGetUniformLocation(program_, "uMvp");
  locModel_ = glGetUniformLocation(program_, "uModel");
  locColor_ = glGetUniformLocation(program_, "uColor");
  locLightDir_ = glGetUniformLocation(program_, "uLightDir");
  locCamPos_ = glGetUniformLocation(program_, "uCamPos");
  locFogColor_ = glGetUniformLocation(program_, "uFogColor");
  locFogAmount_ = glGetUniformLocation(program_, "uFogAmount");
  locGrid_ = glGetUniformLocation(program_, "uGrid");
  locEmissive_ = glGetUniformLocation(program_, "uEmissive");
  return true;
}

void Renderer::buildCube() {
  GLushort indices[36];
  for (int face = 0; face < 6; ++face) {
    const GLushort base = static_cast<GLushort>(face * 4);
    GLushort* out = indices + face * 6;
    out[0] = base;
    out[1] = static_cast<GLushort>(base + 1);
    out[2] = static_cast<GLushort>(base + 2);
    out[3] = base;
    out[4] = static_cast<GLushort>(base + 2);
    out[5] = static_cast<GLushort>(base + 3);
  }

  glGenVertexArrays(1, &vao_);
  glBindVertexArray(vao_);

  glGenBuffers(1, &vbo_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(kCubeVertices), kCubeVertices, GL_STATIC_DRAW);

  glGenBuffers(1, &ebo_);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

  const GLsizei stride = 6 * sizeof(float);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(0));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                        reinterpret_cast<const void*>(3 * sizeof(float)));

  glBindVertexArray(0);
}

bool Renderer::init() {
  // Handles from a previous context are already invalid, so just start over.
  program_ = 0;
  vao_ = vbo_ = ebo_ = 0;

  if (!buildProgram()) return false;
  buildCube();

  glEnable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);  // Boxes are cheap; skipping culling avoids winding pitfalls.
  return true;
}

void Renderer::resize(int width, int height) {
  width_ = std::max(1, width);
  height_ = std::max(1, height);
}

void Renderer::drawCube(const Mat4& viewProj, const Mat4& model, const Vec3& color, float grid,
                        float emissive) {
  const Mat4 mvp = math::mat4Multiply(viewProj, model);
  glUniformMatrix4fv(locMvp_, 1, GL_FALSE, mvp.m);
  glUniformMatrix4fv(locModel_, 1, GL_FALSE, model.m);
  glUniform3f(locColor_, color.x, color.y, color.z);
  glUniform1f(locGrid_, grid);
  glUniform1f(locEmissive_, emissive);
  glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
}

void Renderer::drawPlayer(const Mat4& viewProj, const RenderPlayer& p) {
  // Models face -Z; rotating by -yaw makes them face the player's heading.
  const Mat4 base = math::mat4Multiply(math::mat4Translate(p.position), math::mat4RotateY(-p.yaw));

  auto part = [&](const Vec3& offset, const Vec3& size, const Vec3& color) {
    drawCube(viewProj, math::mat4Multiply(base, boxModel(offset, size)), color, 0.0f, 0.0f);
  };

  const float swing = p.moving ? std::sin(p.walkPhase) * 0.18f : 0.0f;
  const Vec3 pants(0.2f, 0.22f, 0.3f);
  const Vec3 skin(0.9f, 0.74f, 0.6f);
  const Vec3 metal(0.12f, 0.12f, 0.14f);

  part(Vec3(-0.14f, 0.4f, swing), Vec3(0.22f, 0.8f, 0.26f), pants);   // left leg
  part(Vec3(0.14f, 0.4f, -swing), Vec3(0.22f, 0.8f, 0.26f), pants);   // right leg
  part(Vec3(0.0f, 1.15f, 0.0f), Vec3(0.55f, 0.7f, 0.3f), p.teamColor);  // torso
  part(Vec3(0.0f, 1.65f, 0.0f), Vec3(0.3f, 0.3f, 0.3f), skin);          // head

  const int idx = std::max(0, std::min(p.weaponId, kWeaponCount - 1));
  const float len = kGunLength[idx];
  part(Vec3(0.34f, 1.2f, -0.2f), Vec3(0.12f, 0.12f, 0.45f), skin);  // arm
  part(Vec3(0.34f, 1.22f, -0.15f - len * 0.5f), Vec3(0.08f, 0.1f, len), metal);  // gun
}

void Renderer::drawViewModel(const ViewModelState& vm) {
  // Clear depth so the weapon never clips into walls, then draw with its own projection.
  glClear(GL_DEPTH_BUFFER_BIT);
  const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
  const Mat4 proj = math::mat4Perspective(60.0f * math::kDegToRad, aspect, 0.05f, 10.0f);

  glUniform1f(locFogAmount_, 0.0f);

  const int idx = std::max(0, std::min(vm.weaponId, kWeaponCount - 1));
  const float len = kGunLength[idx];
  const float bobX = std::sin(vm.bob) * 0.012f * vm.bobAmount;
  const float bobY = std::fabs(std::sin(vm.bob)) * 0.014f * vm.bobAmount;
  const Vec3 anchor(0.22f + bobX, -0.22f + bobY, -0.5f + vm.kick * 0.06f);

  const Vec3 metal(0.16f, 0.16f, 0.19f);
  const Vec3 skin(0.9f, 0.74f, 0.6f);
  drawCube(proj, boxModel(anchor + Vec3(0.0f, 0.0f, -len * 0.5f), Vec3(0.06f, 0.08f, len)), metal,
           0.0f, 0.0f);
  drawCube(proj, boxModel(anchor + Vec3(0.0f, -0.07f, -0.05f), Vec3(0.08f, 0.1f, 0.12f)), skin,
           0.0f, 0.0f);
  if (vm.flash > 0.0f) {
    drawCube(proj, boxModel(anchor + Vec3(0.0f, 0.0f, -len - 0.04f), Vec3(0.07f, 0.07f, 0.07f)),
             Vec3(1.0f, 0.85f, 0.35f), 0.0f, 1.0f);
  }
}

void Renderer::render(const RenderScene& scene) {
  if (program_ == 0 || scene.world == nullptr) return;

  glViewport(0, 0, width_, height_);
  glClearColor(kSkyColor.x, kSkyColor.y, kSkyColor.z, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glEnable(GL_DEPTH_TEST);

  glUseProgram(program_);
  glBindVertexArray(vao_);

  const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
  const Vec3 eye = scene.cameraPosition;
  const Vec3 forward = math::forwardFromAngles(scene.cameraYaw, scene.cameraPitch);
  const Mat4 proj = math::mat4Perspective(75.0f * math::kDegToRad, aspect, 0.1f, 150.0f);
  const Mat4 view = math::mat4LookAt(eye, eye + forward, Vec3(0.0f, 1.0f, 0.0f));
  const Mat4 viewProj = math::mat4Multiply(proj, view);

  glUniform3f(locLightDir_, -0.4f, -1.0f, -0.3f);
  glUniform3f(locCamPos_, eye.x, eye.y, eye.z);
  glUniform3f(locFogColor_, kSkyColor.x, kSkyColor.y, kSkyColor.z);
  glUniform1f(locFogAmount_, 1.0f);

  // Floor with a faint 2 m grid so movement is easy to read.
  const float edge = scene.world->halfSize() * 2.0f;
  drawCube(viewProj, boxModel(Vec3(0.0f, -0.1f, 0.0f), Vec3(edge, 0.2f, edge)),
           Vec3(0.42f, 0.47f, 0.40f), 2.0f, 0.0f);

  for (const WorldBox& box : scene.world->solids()) {
    const Vec3 center((box.bounds.min.x + box.bounds.max.x) * 0.5f,
                      (box.bounds.min.y + box.bounds.max.y) * 0.5f,
                      (box.bounds.min.z + box.bounds.max.z) * 0.5f);
    const Vec3 size(box.bounds.max.x - box.bounds.min.x, box.bounds.max.y - box.bounds.min.y,
                    box.bounds.max.z - box.bounds.min.z);
    drawCube(viewProj, boxModel(center, size), box.color, 0.0f, 0.0f);
  }

  for (const RenderPlayer& player : scene.players) drawPlayer(viewProj, player);

  if (scene.viewModel.visible) drawViewModel(scene.viewModel);

  glBindVertexArray(0);
}
