// drone_tracer_rules.h: the decision the drone's bullet tracer makes after the game's FireBullet spawn (seam D6). Pure: the caller
// reads the bullet record and the pose and hands the two facts in. Nothing is written and nothing is logged here.
//
// Reconstruction: ReVault project echovr, echovr.exe, CR15NetBulletCS::FireBullet at 0x140CE2020, node 100895201 (decompiler
// claude-sonnet-5-5, confidence M; parent raw node 100085617). What that read shows, and what this rule rests on:
//   - FireBullet writes the bullet record's shooter velocity (+0x11C..+0x124, MOVSD at 0x140CE215B, MOV at 0x140CE2164) and its
//     shooter position (+0x128..+0x130, MOVSD at 0x140CE21BF, MOV at 0x140CE21CB). With remote == 0 both come from the node the
//     bullet system names at +0x1A0 / +0x1A8 (Node_GetVelocity 0x14073A2A0, GetCurrentTransform 0x140742AA0 +0x10); with
//     remote != 0 both are the vec3 at 0x1420A27C0. Neither comes from the call's pose or velocity.
//   - FireBullet has no branch that tests for a drone. A drone's shot is the call CR15NetAutoTargetCS::FireBulletLocal
//     (0x140CE2550) makes at 0x140CE286A. That call passes remote = 0 (XOR EAX,EAX at 0x140CE2848, MOV [RSP+0x30],EAX at
//     0x140CE2858), so on every auto-target shot FireBullet writes the +0x1A0 node's velocity and position, not the drone's. Its
//     pose argument is the CTransformCS::get output of 0x140CE27E3 for the auto-target record's transform: rotation at +0x00,
//     position at +0x10, the position this rule writes.
//   - drone_shot is that call path: the caller sets it only inside FireBulletLocal (runtime/combat/bindings/drone_observers.cpp,
//     FireLocalHook). That every CR15NetAutoTargetCS shot is a drone's is INFERRED from the component's name, not read.
// The rule overrides the shooter fields so the tracer starts at the drone: velocity zero, position the spawn pose's position. The
// byte checks of these facts are in tests/drone_tracer_rules_test.cpp.
//
// The filter runs on the bullet spawn detour (runtime/combat/bullet_spawn_hook.cpp), set by the drone chase install
// (drone_observers.cpp, InstallChase, bullet_spawn::SetAfter).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace nevr_drone_tracer {

// Three axes: a position or a velocity.
inline constexpr std::size_t kAxes = 3;
using Vec3 = std::array<float, kAxes>;

// FireBullet and the record offsets it writes (node 100895201).
inline constexpr std::uint64_t kFireBulletVa = 0x140CE2020;
inline constexpr std::size_t kShooterVelocityOffset = 0x11C;
inline constexpr std::size_t kShooterPositionOffset = 0x128;
// The call that makes a drone's shot: CR15NetAutoTargetCS::FireBulletLocal's call of FireBullet (it passes remote 0).
inline constexpr std::uint64_t kAutoTargetFireBulletCall = 0x140CE286A;

// The two shooter fields are adjacent vec3s of floats, as FireBullet stores them (8 bytes then 4, each).
static_assert(kShooterPositionOffset - kShooterVelocityOffset == sizeof(Vec3), "the position follows the velocity in the record");

// What the filter writes into the shooter's record: its velocity (record +0x11C) and its position (+0x128).
struct ShooterState {
  Vec3 velocity;
  Vec3 position;
};

// The filter's decision: nullopt when it writes nothing. A shot that is not a drone's (FireBullet called from anywhere but
// kAutoTargetFireBulletCall), or a spawn whose pose was not read, is left as the game wrote it.
inline std::optional<ShooterState> DroneTracerFilter(bool drone_shot, const std::optional<Vec3>& spawn_pose) {
  if (!drone_shot || !spawn_pose) {
    return std::nullopt;
  }
  return ShooterState{Vec3{}, *spawn_pose};  // velocity zero; position is the spawn pose
}

}  // namespace nevr_drone_tracer
