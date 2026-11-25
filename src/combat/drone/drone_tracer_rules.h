// drone_tracer_rules.h: the decision the drone's bullet tracer makes after the game's FireBullet spawn (seam D6, the DroneFix
// tracer). The port of dronefix.cpp AfterBulletSpawn (:1052-1069): a drone shot's bullet starts at the drone, so the shooter's
// velocity is zeroed and its position is set to the spawn pose. Pure: the caller reads the bullet record and the pose and hands
// the two facts in. drone_shot is the t_velocity fact of dronefix.cpp:999-1000, set only for a drone's own shot. Nothing is
// written and nothing is logged here.
//
// Inert: the filter is not registered on the bullet spawn detour (bullet_spawn_hook.cpp, which PowerBoost's drop filter shares).
// Registration belongs to the drone component's cutover seam.
#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace nevr_drone_tracer {

// Three axes: the pose's position and the velocity (dronefix.cpp:1061-1062).
inline constexpr std::size_t kAxes = 3;
using Vec3 = std::array<float, kAxes>;

// What the filter writes into the shooter's record: its velocity (record +0x11c) and its position (+0x128), dronefix.cpp:1061.
struct ShooterState {
  Vec3 velocity;
  Vec3 position;
};

// The filter's decision: nullopt when it writes nothing. A shot that is not a drone's, or a spawn whose pose was not read, is
// left as the game wrote it (dronefix.cpp:1057 returns when t_velocity or the pose is missing).
inline std::optional<ShooterState> DroneTracerFilter(bool drone_shot, const std::optional<Vec3>& spawn_pose) {
  if (!drone_shot || !spawn_pose) {
    return std::nullopt;
  }
  return ShooterState{Vec3{}, *spawn_pose};  // velocity zero; position is the spawn pose
}

}  // namespace nevr_drone_tracer
