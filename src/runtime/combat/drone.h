#pragma once

// The DRONE ordnance on PC: what combat.cpp installs and what the drone_killed listener calls (combat_edge.h). Ported from he_is_the_cat's dronefix.cpp (read as text
// at 82ad7ba): the follow update's crash guard, the drone's death and expiry, its gun's parts, its muzzle, its tracer, its chase and
// its server hit sphere. The rules are pure headers under src/combat/drone/ and src/runtime/patch/ (dronekill_rules.h,
// dronemuzzle_rules.h, ecfx_rules.h); the game's side of them is two bindings:
//   - bindings/follow_player_update.cpp: CR15NetFollowPlayerCS::Update as its one full replacement (a per-frame function, ADR 0038),
//     with the guard. Installed always: it is a stock-game fix.
//   - bindings/drone_observers.cpp: the observers of the drone's component enables and disables, its death, its script's enable
//     nodes, its shots, its attack and its bullets' spawn, and the per-frame work the follow update runs. Installed with combat.drone.
// The death explosion's script row and stubs are bindings/drone_script.cpp (drone_script_surface.h).

#include <cstdint>

#include "combat/drone/drone_fx_drain_rules.h"

namespace nevr_combat::binding_follow_player_update {

/// The per-frame work combat.drone adds to the follow update, run before its body on every call: `before` (the frame clock and the
/// server's hit sphere) and then `fx` (the explosion replay, then NEUTRON's drain). Both null with combat.drone off.
struct FrameWork {
  void (*before)() = nullptr;
  nevr_drone_fx_drain::FollowFxDrivers* fx = nullptr;
};

/// Installs CR15NetFollowPlayerCS::Update's replacement at `gameBase` (its bytes and both of its call sites are checked first). True when
/// it is in place. With `work` set, the replacement runs it every frame, and on a client NEUTRON's effects are deferred to it
/// (FxDeferWrites). Once per process; a second call returns the first one's answer.
bool Install(std::uintptr_t gameBase, bool isServer, const FrameWork& work);

}  // namespace nevr_combat::binding_follow_player_update

namespace nevr_combat::drone {

/// Installs the drone's observers (combat.drone on). Each one that fails is a Warning and leaves its behaviour stock; the rest still go
/// in. Returns the follow update's per-frame work, which the caller hands to nevr_combat::binding_follow_player_update::Install.
nevr_combat::binding_follow_player_update::FrameWork Start(std::uintptr_t gameBase, bool isServer);

/// The observers are in place (Start ran and the death rule's two hooks went in): a drone the server reports killed can be shut down.
bool Started();

/// The server says the drone whose damageable index is `index` was killed (nevr_combat_drone_killed, combat_edge.h): it is shut down here.
void Killed(std::uint32_t index);

}  // namespace nevr_combat::drone
