#include "World.h"

using math::Vec3;

World::World() {
  const Vec3 wallColor(0.34f, 0.36f, 0.42f);
  const Vec3 crateColor(0.58f, 0.40f, 0.22f);
  const Vec3 concreteColor(0.55f, 0.55f, 0.52f);

  // Perimeter walls (4 m high, 1 m thick) surrounding the 40 x 40 m floor.
  addBox(-21.0f, 0.0f, -21.0f, 21.0f, 4.0f, -20.0f, wallColor);  // north
  addBox(-21.0f, 0.0f, 20.0f, 21.0f, 4.0f, 21.0f, wallColor);    // south
  addBox(-21.0f, 0.0f, -20.0f, -20.0f, 4.0f, 20.0f, wallColor);  // west
  addBox(20.0f, 0.0f, -20.0f, 21.0f, 4.0f, 20.0f, wallColor);    // east

  // Central block and cover.
  addBox(-2.5f, 0.0f, -2.5f, 2.5f, 2.5f, 2.5f, concreteColor);
  addBox(-12.0f, 0.0f, -9.0f, -9.0f, 2.0f, -6.0f, crateColor);
  addBox(9.0f, 0.0f, 6.0f, 12.0f, 2.0f, 9.0f, crateColor);
  addBox(-14.0f, 0.0f, 5.0f, -6.0f, 3.0f, 6.0f, concreteColor);
  addBox(6.0f, 0.0f, -6.0f, 14.0f, 3.0f, -5.0f, concreteColor);
  addBox(-6.0f, 0.0f, 10.0f, -3.0f, 1.5f, 13.0f, crateColor);
  addBox(3.0f, 0.0f, -13.0f, 6.0f, 1.5f, -10.0f, crateColor);
  addBox(11.0f, 0.0f, -14.0f, 12.5f, 3.5f, -12.5f, concreteColor);
  addBox(-12.5f, 0.0f, 12.5f, -11.0f, 3.5f, 14.0f, concreteColor);

  // Spawn points are kept clear of every solid above.
  spawnPoints_ = {
      Vec3(16.0f, 0.0f, 16.0f),  Vec3(-16.0f, 0.0f, 16.0f), Vec3(16.0f, 0.0f, -16.0f),
      Vec3(-16.0f, 0.0f, -16.0f), Vec3(0.0f, 0.0f, 17.0f),   Vec3(0.0f, 0.0f, -17.0f),
      Vec3(17.0f, 0.0f, 0.0f),   Vec3(-17.0f, 0.0f, 0.0f),
  };
}

void World::addBox(float minX, float minY, float minZ, float maxX, float maxY, float maxZ,
                   const Vec3& color) {
  WorldBox box;
  box.bounds.min = Vec3(minX, minY, minZ);
  box.bounds.max = Vec3(maxX, maxY, maxZ);
  box.color = color;
  solids_.push_back(box);
}

bool World::isBlocked(const Vec3& position, float radius) const {
  for (const WorldBox& box : solids_) {
    // Closest point of the box to the circle center on the ground plane.
    const float cx = math::clampf(position.x, box.bounds.min.x, box.bounds.max.x);
    const float cz = math::clampf(position.z, box.bounds.min.z, box.bounds.max.z);
    const float dx = position.x - cx;
    const float dz = position.z - cz;
    if (dx * dx + dz * dz < radius * radius) return true;
  }
  return false;
}

Vec3 World::moveWithCollision(const Vec3& from, const Vec3& to, float radius) const {
  Vec3 result = from;
  // Resolve the axes separately so the player slides along walls.
  if (!isBlocked(Vec3(to.x, from.y, from.z), radius)) result.x = to.x;
  if (!isBlocked(Vec3(result.x, from.y, to.z), radius)) result.z = to.z;
  result.y = to.y;
  return result;
}

bool World::raycast(const Vec3& origin, const Vec3& dir, float maxDist, float& outDist) const {
  bool hit = false;
  float best = maxDist;
  for (const WorldBox& box : solids_) {
    float t = 0.0f;
    if (math::rayIntersectsAABB(origin, dir, box.bounds, best, t) && t < best) {
      best = t;
      hit = true;
    }
  }
  if (hit) outDist = best;
  return hit;
}
