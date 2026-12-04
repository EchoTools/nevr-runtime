#pragma once
// The drone's per-frame effects work on the follow update: the explosion replay, run before the update's body. Pure: the edge decides
// nothing here. The PC edge is runtime/combat/bindings/follow_player_update.cpp, the one full replacement of CR15NetFollowPlayerCS::Update
// (echovr.exe 0x140d65cb0, ReVault node 100895207, grade H): its FollowFrame runs these drivers after the drone's frame work and before
// the orbit target's refresh and the body. runtime/combat/bindings/drone_observers.cpp implements the drivers.
//
// No NEUTRON drain runs here, and no defer cell is written (#2998): on PC nothing reads the EC page's defer cell (rva 0x2104E20) and
// nothing fills its queue (rva 0x2104DA0). ReVault, project echovr: no instruction in any of the 1,041 binaries names an absolute
// address in 0x142104D00..0x142104FFF, and 0x142104DA0 lies in no mapped section of echovr.exe; in the tree, EnqueueWallFx
// (runtime/combat/wall_script.h) has test callers only. KNOWN-WRONG #2998: WallFxDue stays declared only because drone_observers.cpp's
// Drivers still overrides it; nothing calls it.
#include <stdint.h>

namespace nevr_drone_fx_drain {

class FollowFxDrivers {
 public:
  virtual ~FollowFxDrivers() = default;
  virtual void DeathFxDue() = 0;
  virtual void WallFxDue() = 0;
};

// The drivers the follow update runs before its body: the explosion replay.
inline void RunFollowFx(FollowFxDrivers& drivers) { drivers.DeathFxDue(); }

}  // namespace nevr_drone_fx_drain
