// drone_hit_sphere_rules.h: the decisions of the drone's server hit sphere (seam D6), checked against the game's own bullet hit and
// damage code in echovr.exe (ReVault project echovr, binary echovr.exe).
// Pure: the caller (DroneHitsDue in src/runtime/combat/bindings/drone_observers.cpp) reads the bullet records, the drone poses, the
// teams and the damage records from game memory and hands these functions the facts. Nothing is read from game memory here, nothing
// is written, and nothing is logged.
//
// The game functions the decisions rest on (each read in its listing; node = the reconstruction, grade H/M/L):
//   ApplyWeaponDamageToTarget 0x140ceb2d0, node 100895254 (claude-sonnet-5-5, M): a bullet whose record has bit 3 (0x8) of the dword
//     at +0xb4 set is skipped (0x140ceb378), the bit is set (0x140ceb3b7), and a target whose damage record has bit 2 (0x4) of the
//     byte at +2 set takes nothing (0x140ceb3be). The damage it sends is BULLET_DAMAGE's value, unmultiplied (0x140ceb445; the
//     weapon multiplier at 0x140ceb652 picks only the hit-feedback symbol). kBulletHitFlag and kRecordDeadFlag below.
//   ProcessDamageServer 0x140d29770, node 100895203 (claude-sonnet-5-5, M): returns at once on a dead record (0x140d297ce); on its
//     health-only path (0x140d29ca0) health -= damage, and when !(health > 0) (COMISS then JA, 0x140d29caf) it sets the dead bit
//     (0x140d29cbb) and then calls the death announcement (0x140d29cc6), and stores health clamped to [0, full health]. TakeHit.
//   The death announcement 0x140ccf3a0, node 100895252 (claude-sonnet-5-5, H): the call the caller makes on kHitDied, after it
//     sets the dead bit, in the game's order.
//   BULLET_DAMAGE 0x140cc02f0, node 100895245 (M): the damage TakeHit takes, read by the caller (drone_observer_targets.h).
//   CTransformCS get 0x1403c4470, node 100895257 (claude-sonnet-5-5, M): the 32-byte transform the caller copies into Quat and Vec3;
//     the rotation at +0x00 (x, y, z, w) and the position at +0x10. That the first 16 bytes are a quaternion is INFERRED from its
//     consumers; get only copies them.
//
// The inputs, and where each comes from:
//   bullet_flags: the bullet record's dword at +0xb4 (caller reads it; layout from node 100895254).
//   record_flags, health: the damage record's byte at +2 and float at +0x20 (caller reads them; nodes 100895254, 100895203).
//   damage: BULLET_DAMAGE's return (caller calls it; node 100895245).
//   the drone's pose (Quat, Vec3) and the bullet's positions: get's output (caller calls it; node 100895257).
//   team, other: the team record's flags, bit 0 team 0, bit 1 team 1, all ones read as unknown (caller reads them). INFERRED: no
//     game function that reads these bits as teams was read for this header.
//   done, drone_shot, has_targets: the runtime's own bookkeeping in the caller, not game state.
//   kHitCentre, kHitRadius: INFERRED. The game has no drone hit sphere; the sphere is nEVR's server-side hitbox, sized to cover
//     the drone's 18 x 21 x 18 cm body, and SegmentDistance, RotateByQuat and SameTeam are its own geometry.
//
// Where the rule differs from ProcessDamageServer (KNOWN-WRONG #2999): TakeHit takes only the health-only path and does not clamp
// health to the record's full health (class row +0x24, 0x140d29cd6), so a negative damage would leave health above full.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace nevr_drone_hit {

// Component indices, x y z w.
inline constexpr std::size_t kX = 0;
inline constexpr std::size_t kY = 1;
inline constexpr std::size_t kZ = 2;
inline constexpr std::size_t kW = 3;

inline constexpr std::size_t kAxes = 3;
inline constexpr std::size_t kQuatComponents = 4;
using Vec3 = std::array<float, kAxes>;
using Quat = std::array<float, kQuatComponents>;

// The sphere round the drone's body, in drone space (INFERRED, see above): the body's middle, and a radius that covers its
// 18 x 21 x 18 cm.
inline constexpr Vec3 kHitCentre = {0.064f, -0.024f, 0.039f};
inline constexpr float kHitRadius = 0.18f;

// ---- the instructions the flags and the death test are read from ------------------------------------------------------------
// Each array is the instruction's bytes as the listing shows them; the static_asserts below tie each constant to its byte.
inline constexpr std::uint64_t kBulletHitTestVa = 0x140ceb378;  // TEST byte [rdx+rax+0xb4], 0x8 (ApplyWeaponDamageToTarget)
inline constexpr std::array<std::uint8_t, 8> kBulletHitTest = {0xf6, 0x84, 0x02, 0xb4, 0x00, 0x00, 0x00, 0x08};
inline constexpr std::uint64_t kBulletHitSetVa = 0x140ceb3b7;   // OR dword [rax+0xb4], 0x8
inline constexpr std::array<std::uint8_t, 7> kBulletHitSet = {0x83, 0x88, 0xb4, 0x00, 0x00, 0x00, 0x08};
inline constexpr std::uint64_t kRecordDeadTestVa = 0x140ceb3be; // TEST byte [r14+0x2], 0x4
inline constexpr std::array<std::uint8_t, 5> kRecordDeadTest = {0x41, 0xf6, 0x46, 0x02, 0x04};
inline constexpr std::uint64_t kRecordDeadSetVa = 0x140d29cbb;  // OR byte [r14+r15+0x2], 0x4 (ProcessDamageServer)
inline constexpr std::array<std::uint8_t, 6> kRecordDeadSet = {0x43, 0x80, 0x4c, 0x3e, 0x02, 0x04};
inline constexpr std::uint64_t kHealthLoadVa = 0x140d29ca0;     // MOVSS xmm0, [r14+r15+0x20]
inline constexpr std::array<std::uint8_t, 7> kHealthLoad = {0xf3, 0x43, 0x0f, 0x10, 0x44, 0x3e, 0x20};
inline constexpr std::uint64_t kDeathCompareVa = 0x140d29caf;   // COMISS xmm0, xmm6 (xmm6 is 0.0)
inline constexpr std::array<std::uint8_t, 3> kDeathCompare = {0x0f, 0x2f, 0xc6};
inline constexpr std::uint64_t kDeathBranchVa = 0x140d29cb9;    // JA 0x140d29cd2, past the dead bit and the death call
inline constexpr std::array<std::uint8_t, 2> kDeathBranch = {0x77, 0x17};
inline constexpr std::uint64_t kDeathCallVa = 0x140d29cc6;      // CALL the death announcement
inline constexpr std::array<std::uint8_t, 5> kDeathCall = {0xe8, 0xd5, 0x56, 0xfa, 0xff};
inline constexpr std::uint64_t kDeathAnnounceVa = 0x140ccf3a0;

// Byte positions inside those instructions.
inline constexpr std::size_t kBulletHitTestDisp = 3;  // disp32, low byte
inline constexpr std::size_t kBulletHitTestImm = 7;
inline constexpr std::size_t kBulletHitSetDisp = 2;   // disp32, low byte
inline constexpr std::size_t kBulletHitSetImm = 6;
inline constexpr std::size_t kRecordDeadTestDisp = 3;
inline constexpr std::size_t kRecordDeadTestImm = 4;
inline constexpr std::size_t kRecordDeadSetDisp = 4;
inline constexpr std::size_t kRecordDeadSetImm = 5;
inline constexpr std::size_t kHealthLoadDisp = 6;
inline constexpr std::size_t kOpcode = 0;
inline constexpr std::uint8_t kOpcodeJa = 0x77;       // jump when above: CF = 0 and ZF = 0, so an unordered (NaN) result falls through
inline constexpr std::size_t kRel32 = 1;
inline constexpr std::size_t kRel32Bytes = 4;
inline constexpr unsigned kBitsPerByte = 8;

// The record fields the caller reads (drone_observers.cpp keeps its own copies of these offsets).
inline constexpr std::size_t kBulletFlagsOffset = 0xb4;
inline constexpr std::size_t kRecordFlagsOffset = 2;
inline constexpr std::size_t kRecordHealthOffset = 0x20;

// The bullet record's "already hit" flag: bit 3 of the dword at +0xb4.
inline constexpr std::uint32_t kBulletHitFlag = 0x8u;
// The damage record's dead flag: bit 2 of the byte at +2.
inline constexpr std::uint8_t kRecordDeadFlag = 0x4;

static_assert(kBulletHitTest[kBulletHitTestImm] == kBulletHitFlag && kBulletHitSet[kBulletHitSetImm] == kBulletHitFlag,
              "the hit flag is the immediate the game tests and sets (0x140ceb378, 0x140ceb3b7)");
static_assert(kBulletHitTest[kBulletHitTestDisp] == kBulletFlagsOffset && kBulletHitSet[kBulletHitSetDisp] == kBulletFlagsOffset,
              "the bullet flags are the dword at +0xb4");
static_assert(kRecordDeadTest[kRecordDeadTestImm] == kRecordDeadFlag && kRecordDeadSet[kRecordDeadSetImm] == kRecordDeadFlag,
              "the dead flag is the immediate the game tests and sets (0x140ceb3be, 0x140d29cbb)");
static_assert(kRecordDeadTest[kRecordDeadTestDisp] == kRecordFlagsOffset && kRecordDeadSet[kRecordDeadSetDisp] == kRecordFlagsOffset,
              "the record flags are the byte at +2");
static_assert(kHealthLoad[kHealthLoadDisp] == kRecordHealthOffset, "the health is the float at +0x20 (0x140d29ca0)");
static_assert(kDeathBranch[kOpcode] == kOpcodeJa, "the death path runs unless health is above zero (0x140d29cb9)");

// The target of a CALL rel32 at va.
constexpr std::uint64_t CallTarget(std::uint64_t va, const std::array<std::uint8_t, kRel32 + kRel32Bytes>& insn) {
  std::uint32_t rel = 0;
  for (std::size_t i = 0; i < kRel32Bytes; ++i) {
    rel |= static_cast<std::uint32_t>(insn[kRel32 + i]) << (kBitsPerByte * i);
  }
  const std::uint64_t next = va + kRel32 + kRel32Bytes;
  return next + static_cast<std::uint64_t>(static_cast<std::int64_t>(static_cast<std::int32_t>(rel)));
}
static_assert(CallTarget(kDeathCallVa, kDeathCall) == kDeathAnnounceVa, "0x140d29cc6 calls the death announcement 0x140ccf3a0");

// Arithmetic constants of the geometry.
inline constexpr float kTwo = 2.0f;
inline constexpr float kDegenerateLengthSq = 1e-8f;

// The distance from point c to the segment from a to b. A degenerate segment is the point a.
inline float SegmentDistance(const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = {b[kX] - a[kX], b[kY] - a[kY], b[kZ] - a[kZ]};
  const Vec3 ac = {c[kX] - a[kX], c[kY] - a[kY], c[kZ] - a[kZ]};
  const float l2 = ab[kX] * ab[kX] + ab[kY] * ab[kY] + ab[kZ] * ab[kZ];
  float t = l2 > kDegenerateLengthSq ? (ac[kX] * ab[kX] + ac[kY] * ab[kY] + ac[kZ] * ab[kZ]) / l2 : 0.0f;
  t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  const Vec3 d = {ac[kX] - ab[kX] * t, ac[kY] - ab[kY] * t, ac[kZ] - ab[kZ] * t};
  return std::sqrt(d[kX] * d[kX] + d[kY] * d[kY] + d[kZ] * d[kZ]);
}

// A bullet's path since the last frame crosses the sphere when its closest point is within the radius.
inline bool PathCrossesSphere(const Vec3& from, const Vec3& to, const Vec3& centre) {
  return SegmentDistance(from, to, centre) <= kHitRadius;
}

// q (x, y, z, w) applied to v.
inline Vec3 RotateByQuat(const Quat& q, const Vec3& v) {
  const Vec3 t = {kTwo * (q[kY] * v[kZ] - q[kZ] * v[kY]), kTwo * (q[kZ] * v[kX] - q[kX] * v[kZ]),
                  kTwo * (q[kX] * v[kY] - q[kY] * v[kX])};
  return {v[kX] + q[kW] * t[kX] + (q[kY] * t[kZ] - q[kZ] * t[kY]),
          v[kY] + q[kW] * t[kY] + (q[kZ] * t[kX] - q[kX] * t[kZ]),
          v[kZ] + q[kW] * t[kZ] + (q[kX] * t[kY] - q[kY] * t[kX])};
}

// The sphere's centre for a drone at pose p and turn q.
inline Vec3 DroneCentre(const Quat& q, const Vec3& pose) {
  const Vec3 offset = RotateByQuat(q, kHitCentre);
  return {pose[kX] + offset[kX], pose[kY] + offset[kY], pose[kZ] + offset[kZ]};
}

// Two parties share a side when they share a team bit. An unknown team (0) has no bit, so it shares nothing.
inline bool SameTeam(std::uint32_t team, std::uint32_t other) { return (team & other) != 0; }

// A bullet is tested for a hit only while it is fresh: not done, not a drone's own shot, not already hit (the game's own skip,
// 0x140ceb378), and with targets to test against.
inline bool BulletTestable(bool done, bool drone_shot, bool has_targets, std::uint32_t bullet_flags) {
  return !done && !drone_shot && has_targets && (bullet_flags & kBulletHitFlag) == 0;
}

// A dead damage record takes no hit (0x140ceb3be, 0x140d297ce).
inline bool RecordTakesHit(std::uint8_t record_flags) { return (record_flags & kRecordDeadFlag) == 0; }

enum class Outcome : std::uint8_t { kNoHit, kHitHealthLeft, kHitDied };

struct HitOutcome {
  Outcome outcome;
  float health;
};

// ProcessDamageServer's health-only path (0x140d29ca0): the damage comes off the health, and a health that is not above zero is a
// death (COMISS then JA, so a NaN health is a death too) whose health is stored as zero (MAXSS with 0.0, which gives 0.0 for NaN).
inline HitOutcome TakeHit(std::uint8_t record_flags, float health, float damage) {
  if (!RecordTakesHit(record_flags)) {
    return {Outcome::kNoHit, health};
  }
  const float left = health - damage;
  if (!(left > 0.0f)) {
    return {Outcome::kHitDied, 0.0f};
  }
  return {Outcome::kHitHealthLeft, left};
}

}  // namespace nevr_drone_hit
