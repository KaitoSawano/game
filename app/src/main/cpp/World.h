#pragma once

#include <vector>

#include "Math3D.h"

// One solid axis-aligned block of the arena together with its render color.
struct WorldBox {
  math::AABB bounds;
  math::Vec3 color;
};

// The static arena: a square floor, perimeter walls, cover blocks and spawn
// points. Provides collision for movement and ray queries for shooting.
class World {
 public:
  World();

  const std::vector<WorldBox>& solids() const { return solids_; }
  const std::vector<math::Vec3>& spawnPoints() const { return spawnPoints_; }

  // Half of the floor edge length (the floor spans [-half, +half] on X and Z).
  float halfSize() const { return kHalfSize; }

  // True if a vertical cylinder of the given radius at position overlaps any solid.
  bool isBlocked(const math::Vec3& position, float radius) const;

  // Moves from "from" toward "to" and slides along solids axis by axis.
  math::Vec3 moveWithCollision(const math::Vec3& from, const math::Vec3& to, float radius) const;

  // Nearest solid hit along a ray. Returns false if nothing is hit within maxDist.
  bool raycast(const math::Vec3& origin, const math::Vec3& dir, float maxDist, float& outDist) const;

 private:
  void addBox(float minX, float minY, float minZ, float maxX, float maxY, float maxZ,
              const math::Vec3& color);

  static constexpr float kHalfSize = 20.0f;

  std::vector<WorldBox> solids_;
  std::vector<math::Vec3> spawnPoints_;
};
