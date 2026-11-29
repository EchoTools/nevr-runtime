#pragma once

// The combat module: he_is_the_cat's EchoCombat (heisthecat31/EchoCombat, nevr-pack c3ff4b54) built into
// nevr-runtime.dll for PC, two of his three plugins (powerboost.cpp, veilnet.cpp) ported nearly as he wrote them; the third, DroneFix, is the drone code (drone.h).
// Which groups run is config.yaml's `combat` section (combat_settings.h has the table and the defaults). Every write the
// module makes to the game passes write_gate.h first: one that overlaps a range the runtime hooked or wrote is refused
// and its feature stays off. Logs under [NEVR.COMBAT] (docs/reference/logs/nevr-combat.md).

#include <cstdint>
#include <string>
#include <vector>

namespace nevr_combat {

/// Reads the settings and starts the groups they turn on. Call once, after the runtime's own hooks are installed and
/// config.yaml can be read (boot.cpp, before the plugin pass). One Info line per group (enabled, off, or refused with
/// the reason), one per group that is never on, and a summary.
void Install(std::uintptr_t gameBase, bool isServer);

/// Registers the balance values' transform of the stock mp_weapon_settings (balance_merge.h). Call where the resource
/// transforms register (after InstallResourceOverride). It reads combat.balance at the first load it is asked about.
void RegisterBalance();

/// The features this process states to the clients that join it (runtime/compat/server_features.h, #2333): EchoCombat
/// when VeilNet started and the server holds a whole EchoCombat set (server_features.h CombatFeatures). MEDIGUN is not stated in this
/// release, since it does not run here. Empty before Install and when nothing
/// started. A server puts them in its ServerDB registration and in the lobby settings document it gives the game.
std::vector<std::string> ServerFeatures();

/// The OVERCHARGE (POWER BOOST) cutover from the ported path (combat.cpp, the OVERCHARGE block): the pass-throughs replace
/// powerboost::Start, and the rules and the messages are wired from the frame.
namespace overcharge_cutover {

/// Sets the heal route's seam, then installs the pass-throughs at boot, in order: the shooter lookup and the apply pass-through (server
/// only), then the process-damage pass-through, which runs before the heal pass-through so its first hook call already has the lookup;
/// the heal pass-through installs only once the process-damage one has (a refused damage install leaves no marker route). Each
/// install checks its pinned bytes and logs its own refusal (Rule 6). Returns true when the heal and the process-damage
/// pass-throughs are installed; OVERCHARGE is on only then. The damage path reads no rules until OnFrame wires them, so until
/// then it runs the stock function for every hit.
bool Start(bool isServer, std::uintptr_t imageBase);

/// Once per frame on the game-loop thread, after the edge's own frame (frame/tick.cpp). Until the edge's messages exist it asks
/// the edge to register them; when they are registered it points the process-damage pass-through at their rules and at the
/// messages' clock, and after that it ends the rules' windows each frame (OverchargeRules::Tick, through the messages). A
/// refusal the edge reports for good turns OVERCHARGE off; the damage path then keeps running the stock function. The edge's
/// release clears the rules pointer it owns (combat_edge.cpp).
void OnFrame();

}  // namespace overcharge_cutover

}  // namespace nevr_combat
