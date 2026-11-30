#pragma once

#include <algorithm>
#include <cmath>

// Small header-only math library: vectors, AABBs, ray tests and column-major
// 4x4 matrices (the layout OpenGL expects).
//
// Coordinate conventions used by the whole game:
//   * Y is up, the ground plane is XZ.
//   * Yaw 0 looks toward -Z; a positive yaw turns toward +X (to the right).
//   * Positive pitch looks up.
namespace math {

constexpr float kPi = 3.14159265358979f;
constexpr float kDegToRad = kPi / 180.0f;

struct Vec3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;

  Vec3() = default;
  Vec3(float px, float py, float pz) : x(px), y(py), z(pz) {}

  Vec3 operator+(const Vec3& o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
  Vec3 operator-(const Vec3& o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
  Vec3 operator*(float s) const { return Vec3(x * s, y * s, z * s); }
};

struct AABB {
  Vec3 min;
  Vec3 max;
};

struct Mat4 {
  float m[16];
};

inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3 cross(const Vec3& a, const Vec3& b) {
  return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }

inline Vec3 normalize(const Vec3& v) {
  const float len = length(v);
  if (len < 1e-6f) return Vec3(0.0f, 0.0f, 0.0f);
  return v * (1.0f / len);
}

inline float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// Wraps an angle in radians into the range [-pi, pi].
inline float wrapAngle(float a) {
  while (a > kPi) a -= 2.0f * kPi;
  while (a < -kPi) a += 2.0f * kPi;
  return a;
}

// Interpolates between two angles along the shortest arc.
inline float lerpAngle(float a, float b, float t) { return a + wrapAngle(b - a) * t; }

// Distance on the ground plane (ignores height).
inline float flatDistance(const Vec3& a, const Vec3& b) {
  const float dx = a.x - b.x;
  const float dz = a.z - b.z;
  return std::sqrt(dx * dx + dz * dz);
}

inline Vec3 forwardFromAngles(float yaw, float pitch) {
  const float cp = std::cos(pitch);
  return Vec3(cp * std::sin(yaw), std::sin(pitch), -cp * std::cos(yaw));
}

inline Vec3 rightFromYaw(float yaw) { return Vec3(std::cos(yaw), 0.0f, std::sin(yaw)); }

// Slab test of a ray against an AABB. On a hit within [0, maxDist] the entry
// distance is written to outDist.
inline bool rayIntersectsAABB(const Vec3& origin, const Vec3& dir, const AABB& box, float maxDist,
                              float& outDist) {
  float tMin = 0.0f;
  float tMax = maxDist;
  const float o[3] = {origin.x, origin.y, origin.z};
  const float d[3] = {dir.x, dir.y, dir.z};
  const float lo[3] = {box.min.x, box.min.y, box.min.z};
  const float hi[3] = {box.max.x, box.max.y, box.max.z};
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(d[i]) < 1e-8f) {
      if (o[i] < lo[i] || o[i] > hi[i]) return false;
    } else {
      const float inv = 1.0f / d[i];
      float t1 = (lo[i] - o[i]) * inv;
      float t2 = (hi[i] - o[i]) * inv;
      if (t1 > t2) std::swap(t1, t2);
      tMin = std::max(tMin, t1);
      tMax = std::min(tMax, t2);
      if (tMin > tMax) return false;
    }
  }
  outDist = tMin;
  return true;
}

inline Mat4 mat4Identity() {
  Mat4 r;
  for (float& v : r.m) v = 0.0f;
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
  return r;
}

// Returns a * b (column-major), i.e. b is applied first.
inline Mat4 mat4Multiply(const Mat4& a, const Mat4& b) {
  Mat4 r;
  for (int c = 0; c < 4; ++c) {
    for (int row = 0; row < 4; ++row) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[c * 4 + k];
      r.m[c * 4 + row] = sum;
    }
  }
  return r;
}

inline Mat4 mat4Translate(const Vec3& t) {
  Mat4 r = mat4Identity();
  r.m[12] = t.x;
  r.m[13] = t.y;
  r.m[14] = t.z;
  return r;
}

inline Mat4 mat4Scale(const Vec3& s) {
  Mat4 r = mat4Identity();
  r.m[0] = s.x;
  r.m[5] = s.y;
  r.m[10] = s.z;
  return r;
}

// Rotation about the Y axis; maps -Z to (-sin a, 0, -cos a).
inline Mat4 mat4RotateY(float angle) {
  Mat4 r = mat4Identity();
  const float c = std::cos(angle);
  const float s = std::sin(angle);
  r.m[0] = c;
  r.m[2] = -s;
  r.m[8] = s;
  r.m[10] = c;
  return r;
}

inline Mat4 mat4Perspective(float fovYRadians, float aspect, float nearPlane, float farPlane) {
  Mat4 r;
  for (float& v : r.m) v = 0.0f;
  const float f = 1.0f / std::tan(fovYRadians * 0.5f);
  r.m[0] = f / aspect;
  r.m[5] = f;
  r.m[10] = (farPlane + nearPlane) / (nearPlane - farPlane);
  r.m[11] = -1.0f;
  r.m[14] = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
  return r;
}

inline Mat4 mat4LookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
  const Vec3 f = normalize(center - eye);
  const Vec3 s = normalize(cross(f, up));
  const Vec3 u = cross(s, f);
  Mat4 r = mat4Identity();
  r.m[0] = s.x;
  r.m[4] = s.y;
  r.m[8] = s.z;
  r.m[1] = u.x;
  r.m[5] = u.y;
  r.m[9] = u.z;
  r.m[2] = -f.x;
  r.m[6] = -f.y;
  r.m[10] = -f.z;
  r.m[12] = -dot(s, eye);
  r.m[13] = -dot(u, eye);
  r.m[14] = dot(f, eye);
  return r;
}

}  // namespace math
