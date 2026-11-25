// drone_hit_sphere_rules.h: the decisions of the drone's server hit sphere (seam D6; dronefix.cpp DroneHitsDue, :1437-1567).
// Pure: the caller reads the bullet records, the drone poses and the damage records from game memory and hands these functions
// the facts. Nothing is read from game memory here, nothing is written, and nothing is logged. The game call BULLET_DAMAGE is the
// binding's (src/runtime/combat/bindings/drone_hit_sphere.cpp); its damage arrives here as a value.
//
// The geometry and the layout are the port's, copied from dronefix.cpp: the sphere centre offset and radius (:1385-1386), the
// segment distance (:1428-1435), the drone's turn of the offset (:1421-1426), the bullet's "already hit" flag 8 (:1534), the
// damage record's dead flag 4 (:1552) and its health (:1553-1554). Team bits: bit 0 is team 0, bit 1 is team 1 (:1384).
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace nevr_drone_hit {

// Component indices, x y z w (dronefix.cpp:1421).
inline constexpr std::size_t kX = 0;
inline constexpr std::size_t kY = 1;
inline constexpr std::size_t kZ = 2;
inline constexpr std::size_t kW = 3;

inline constexpr std::size_t kAxes = 3;
inline constexpr std::size_t kQuatComponents = 4;
using Vec3 = std::array<float, kAxes>;
using Quat = std::array<float, kQuatComponents>;

// The sphere round the drone's body, in drone space (dronefix.cpp:1385-1386): the CubeSat's middle, and a radius that covers
// its 18 x 21 x 18 cm.
inline constexpr Vec3 kHitCentre = {0.064f, -0.024f, 0.039f};
inline constexpr float kHitRadius = 0.18f;

// The bullet record's "already hit" flag: bit 3 of the word at +0xb4 (dronefix.cpp:1534).
inline constexpr std::uint32_t kBulletHitFlag = 8u;
// The damage record's dead flag: bit 2 of the byte at +2 (dronefix.cpp:1552, 1559).
inline constexpr std::uint8_t kRecordDeadFlag = 4;

// Arithmetic constants of the port (dronefix.cpp:1422-1431).
inline constexpr float kTwo = 2.0f;
inline constexpr float kDegenerateLengthSq = 1e-8f;

// The distance from point c to the segment from a to b (dronefix.cpp:1428-1435). A degenerate segment is the point a.
inline float SegmentDistance(const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = {b[kX] - a[kX], b[kY] - a[kY], b[kZ] - a[kZ]};
  const Vec3 ac = {c[kX] - a[kX], c[kY] - a[kY], c[kZ] - a[kZ]};
  const float l2 = ab[kX] * ab[kX] + ab[kY] * ab[kY] + ab[kZ] * ab[kZ];
  float t = l2 > kDegenerateLengthSq ? (ac[kX] * ab[kX] + ac[kY] * ab[kY] + ac[kZ] * ab[kZ]) / l2 : 0.0f;
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  const Vec3 d = {ac[kX] - ab[kX] * t, ac[kY] - ab[kY] * t, ac[kZ] - ab[kZ] * t};
  return std::sqrt(d[kX] * d[kX] + d[kY] * d[kY] + d[kZ] * d[kZ]);
}

// A bullet's path since the last frame crosses the sphere when its closest point is within the radius: dronefix.cpp:1546 skips
// only a distance above the radius.
inline bool PathCrossesSphere(const Vec3& from, const Vec3& to, const Vec3& centre) {
  return SegmentDistance(from, to, centre) <= kHitRadius;
}

// q (x, y, z, w) applied to v (dronefix.cpp:1421-1426).
inline Vec3 RotateByQuat(const Quat& q, const Vec3& v) {
  const Vec3 t = {kTwo * (q[kY] * v[kZ] - q[kZ] * v[kY]), kTwo * (q[kZ] * v[kX] - q[kX] * v[kZ]),
                  kTwo * (q[kX] * v[kY] - q[kY] * v[kX])};
  return {v[kX] + q[kW] * t[kX] + (q[kY] * t[kZ] - q[kZ] * t[kY]),
          v[kY] + q[kW] * t[kY] + (q[kZ] * t[kX] - q[kX] * t[kZ]),
          v[kZ] + q[kW] * t[kZ] + (q[kX] * t[kY] - q[kY] * t[kX])};
}

// The sphere's centre for a drone at pose p and turn q (dronefix.cpp:1492-1493).
inline Vec3 DroneCentre(const Quat& q, const Vec3& pose) {
  const Vec3 offset = RotateByQuat(q, kHitCentre);
  return {pose[kX] + offset[kX], pose[kY] + offset[kY], pose[kZ] + offset[kZ]};
}

// Two parties share a side when they share a known team bit; an unknown team (0) shares nothing (dronefix.cpp:1545).
inline bool SameTeam(std::uint32_t team, std::uint32_t other) { return team != 0 && other != 0 && (team & other) != 0; }

// A bullet is tested for a hit only while it is fresh: not done, not a drone's own shot, not already hit, and with targets to
// test against (dronefix.cpp:1534 and the nt check above it).
inline bool BulletTestable(bool done, bool drone_shot, bool has_targets, std::uint32_t bullet_flags) {
  return !done && !drone_shot && has_targets && (bullet_flags & kBulletHitFlag) == 0;
}

// A dead damage record takes no hit (dronefix.cpp:1552).
inline bool RecordTakesHit(std::uint8_t record_flags) { return (record_flags & kRecordDeadFlag) == 0; }

enum class Outcome : std::uint8_t { kNoHit, kHitHealthLeft, kHitDied };

struct HitOutcome {
  Outcome outcome;
  float health;
};

// The damage a hit takes off the record's health (dronefix.cpp:1553-1554). A hit that brings health to zero or below is a
// death (dronefix.cpp:1558), and the health stays at zero, not below it.
inline HitOutcome TakeHit(std::uint8_t record_flags, float health, float damage) {
  if (!RecordTakesHit(record_flags)) {
    return {Outcome::kNoHit, health};
  }
  const float left = health - damage;
  if (left <= 0.0f) {
    return {Outcome::kHitDied, 0.0f};
  }
  return {Outcome::kHitHealthLeft, left};
}

}  // namespace nevr_drone_hit
