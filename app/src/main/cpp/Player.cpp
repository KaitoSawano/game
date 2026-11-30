#include "Player.h"

#include <algorithm>
#include <cmath>

using math::Vec3;

Player::Player(uint32_t playerId, bool local, bool bot)
    : id(playerId), isLocal(local), isBot(bot) {}

Vec3 Player::eyePosition() const { return Vec3(position.x, position.y + kEyeHeight, position.z); }

Vec3 Player::forwardVector() const { return math::forwardFromAngles(yaw, pitch); }

math::AABB Player::bounds() const {
  math::AABB box;
  box.min = Vec3(position.x - kHalfWidth, position.y, position.z - kHalfWidth);
  box.max = Vec3(position.x + kHalfWidth, position.y + kHeight, position.z + kHalfWidth);
  return box;
}

void Player::rotate(float deltaYaw, float deltaPitch) {
  yaw = math::wrapAngle(yaw + deltaYaw);
  pitch = math::clampf(pitch + deltaPitch, -kMaxPitch, kMaxPitch);
}

void Player::move(float strafe, float forward, float speedScale, float dt, const World& world) {
  const Vec3 flatForward(std::sin(yaw), 0.0f, -std::cos(yaw));
  const Vec3 right = math::rightFromYaw(yaw);

  Vec3 wish = right * strafe + flatForward * forward;
  const float len = math::length(wish);
  if (len < 0.05f) {
    isMoving = false;
    return;
  }
  if (len > 1.0f) wish = wish * (1.0f / len);

  const float step = moveSpeed * speedScale * dt;
  const Vec3 before = position;
  position = world.moveWithCollision(position, position + wish * step, kRadius);

  // Count as moving only if the player really changed position (not pushing a wall).
  isMoving = math::flatDistance(before, position) > step * 0.25f;
  if (isMoving) walkPhase += dt * 8.0f * speedScale;
}

void Player::takeDamage(int amount) {
  if (!isAlive || amount <= 0) return;
  hp = std::max(0, hp - amount);
  if (hp == 0) {
    isAlive = false;
    isMoving = false;
  }
}

void Player::respawn(const Vec3& spawn, float facingYaw) {
  position = spawn;
  targetPosition = spawn;
  yaw = facingYaw;
  targetYaw = facingYaw;
  pitch = 0.0f;
  targetPitch = 0.0f;
  hp = kMaxHp;
  isAlive = true;
  isMoving = false;
  weapons.reset();
}

void Player::updateRemote(float dt) {
  // Teleport on large errors (e.g. respawn), otherwise exponential smoothing.
  if (math::flatDistance(position, targetPosition) > 5.0f) {
    position = targetPosition;
  } else {
    const float k = 1.0f - std::exp(-12.0f * dt);
    position.x = math::lerp(position.x, targetPosition.x, k);
    position.y = math::lerp(position.y, targetPosition.y, k);
    position.z = math::lerp(position.z, targetPosition.z, k);
    yaw = math::lerpAngle(yaw, targetYaw, k);
    pitch = math::lerp(pitch, targetPitch, k);
  }
  if (isMoving) walkPhase += dt * 8.0f;
}

HitResult Player::castRay(const Vec3& origin, const Vec3& dir, float maxDist, const World& world,
                          const std::vector<Player*>& targets, uint32_t shooterId) {
  HitResult result;

  float worldDist = maxDist;
  const bool worldHit = world.raycast(origin, dir, maxDist, worldDist);
  float bestDist = worldHit ? worldDist : maxDist;

  Player* bestTarget = nullptr;
  for (Player* target : targets) {
    if (target == nullptr || !target->isAlive || target->id == shooterId) continue;
    float d = 0.0f;
    if (math::rayIntersectsAABB(origin, dir, target->bounds(), bestDist, d) && d < bestDist) {
      bestDist = d;
      bestTarget = target;
    }
  }

  if (bestTarget != nullptr) {
    result.hit = true;
    result.playerId = bestTarget->id;
    result.distance = bestDist;
    result.point = origin + dir * bestDist;
    result.headshot = (result.point.y - bestTarget->position.y) > kHeadStart;
  } else if (worldHit) {
    result.hitWorld = true;
    result.distance = worldDist;
    result.point = origin + dir * worldDist;
  }
  return result;
}
