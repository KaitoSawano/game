#pragma once

#include <vector>

#include "Math3D.h"
#include "World.h"

// One character to draw (bots and remote players).
struct RenderPlayer {
  math::Vec3 position;  // Feet position.
  float yaw = 0.0f;
  int weaponId = 0;
  bool moving = false;
  float walkPhase = 0.0f;
  math::Vec3 teamColor;
};

// First-person weapon shown in front of the camera.
struct ViewModelState {
  bool visible = false;
  int weaponId = 0;
  float kick = 0.0f;       // 0..1 recoil animation.
  float flash = 0.0f;      // > 0 while the muzzle flash is visible.
  float bob = 0.0f;        // Walk bobbing phase.
  float bobAmount = 0.0f;  // 0 when standing, 1 when walking.
};

// Everything the renderer needs for one frame.
struct RenderScene {
  const World* world = nullptr;
  math::Vec3 cameraPosition;
  float cameraYaw = 0.0f;
  float cameraPitch = 0.0f;
  std::vector<RenderPlayer> players;
  ViewModelState viewModel;
};

// OpenGL ES 3.0 renderer. Draws everything from one lit-box mesh and one shader.
// GL handles are plain unsigned ints so this header needs no GL include.
class Renderer {
 public:
  // (Re)creates all GL objects. Must be called on the GL thread after the
  // context is created; previous handles died with the old context.
  bool init();
  void resize(int width, int height);
  void render(const RenderScene& scene);

 private:
  unsigned int compileShader(unsigned int type, const char* source);
  bool buildProgram();
  void buildCube();
  void drawCube(const math::Mat4& viewProj, const math::Mat4& model, const math::Vec3& color,
                float grid, float emissive);
  void drawPlayer(const math::Mat4& viewProj, const RenderPlayer& player);
  void drawViewModel(const ViewModelState& vm);

  int width_ = 1;
  int height_ = 1;

  unsigned int program_ = 0;
  unsigned int vao_ = 0;
  unsigned int vbo_ = 0;
  unsigned int ebo_ = 0;

  int locMvp_ = -1;
  int locModel_ = -1;
  int locColor_ = -1;
  int locLightDir_ = -1;
  int locCamPos_ = -1;
  int locFogColor_ = -1;
  int locFogAmount_ = -1;
  int locGrid_ = -1;
  int locEmissive_ = -1;
};
