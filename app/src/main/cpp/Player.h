#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Math3D.h"
#include "Weapon.h"
#include "World.h"

// Outcome of a hitscan shot.
struct HitResult {
  bool hit = false;       // A player was hit.
  bool hitWorld = false;  // A wall or crate stopped the bullet.
  bool headshot = false;
  uint32_t playerId = 0;
  float distance = 0.0f;
  math::Vec3 point;
};

// State of one character: the local player, a bot or a remote network player.
class Player {
 public:
  static constexpr float kRadius = 0.35f;
  static constexpr float kHalfWidth = 0.3f;
  static constexpr float kHeight = 1.8f;
  static constexpr float kEyeHeight = 1.65f;
  static constexpr float kHeadStart = 1.45f;  // Hits above this height count as headshots.
  static constexpr float kMaxPitch = 1.45f;
  static constexpr int kMaxHp = 100;

  Player(uint32_t playerId, bool local, bool bot);

  uint32_t id;
  std::string name;
  math::Vec3 position;  // Feet position.
  float yaw = 0.0f;
  float pitch = 0.0f;
  float moveSpeed = 5.0f;  // Meters per second.
  int hp = kMaxHp;
  bool isAlive = true;
  bool isMoving = false;
  bool isLocal;
  bool isBot;
  WeaponSystem weapons;

  // Remote players are smoothed toward the last received network state.
  math::Vec3 targetPosition;
  float targetYaw = 0.0f;
  float targetPitch = 0.0f;

  // Advances while walking; drives leg swing and view bobbing.
  float walkPhase = 0.0f;

  math::Vec3 eyePosition() const;
  math::Vec3 forwardVector() const;
  math::AABB bounds() const;

  // Turns the view; pitch is clamped.
  void rotate(float deltaYaw, float deltaPitch);

  // Moves relative to the facing direction. strafe: +right, forward: +ahead (both -1..1).
  void move(float strafe, float forward, float speedScale, float dt, const World& world);

  void takeDamage(int amount);
  void respawn(const math::Vec3& spawn, float facingYaw);

  // Smooths a remote player toward its target state.
  void updateRemote(float dt);

  // Hitscan against the world and the given targets. The shooter is never hit.
  static HitResult castRay(const math::Vec3& origin, const math::Vec3& dir, float maxDist,
                           const World& world, const std::vector<Player*>& targets,
                           uint32_t shooterId);
};
