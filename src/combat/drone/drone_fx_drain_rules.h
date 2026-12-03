#pragma once
// NEUTRON's effects on the follow update (the drain). Pure: the edge decides nothing
// here; it passes in whether the install succeeded, whether this process is the server and whether combat.drone is on.
//
// Ported from he_is_the_cat's dronefix.cpp install (the FX_DEFER write) and Hooked_FollowUpdate (read as text at 82ad7ba). The PC
// edge is runtime/combat/bindings/follow_player_update.cpp: its Install writes 1 to FX_DEFER after the replacement went in, by
// FxDeferWrites; its FollowFrame runs DeathFxDue (the explosion replay) then WallFxDue (the NEUTRON drain), both before the orbit target's refresh and the body;
// runtime/combat/bindings/drone_observers.cpp implements the two drivers. The drain's own
// rule (nevr_ecfx::Drain) and the queue's writer (runtime/combat/wall_script.cpp, EnqueueWallFx) are not repeated here.
#include <stdint.h>

namespace nevr_drone_fx_drain {

// The install writes FX_DEFER only when the hook went in, on a client, with combat.drone on: NEUTRON's wall node then queues its
// effects for the follow update instead of running them inside its own node.
inline bool FxDeferWrites(bool installOk, bool isServer, bool droneOn) {
  return installOk && !isServer && droneOn;
}

// The follow update's drivers, run before its own body: the explosion replay, then the drain. The body runs after both, as the
// original detour called the original update last.
class FollowFxDrivers {
 public:
  virtual ~FollowFxDrivers() = default;
  virtual void DeathFxDue() = 0;
  virtual void WallFxDue() = 0;
};

inline void RunFollowFx(FollowFxDrivers& drivers) {
  drivers.DeathFxDue();
  drivers.WallFxDue();
}

}  // namespace nevr_drone_fx_drain
