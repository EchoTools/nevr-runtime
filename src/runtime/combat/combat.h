#pragma once

// The combat module: he_is_the_cat's EchoCombat (heisthecat31/EchoCombat, nevr-pack c3ff4b54) built into
// nevr-runtime.dll for PC, two of his three plugins (powerboost and veilnet) ported nearly as he wrote them; the third, DroneFix, is the drone code (drone.h).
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

/// The OVERCHARGE (POWER BOOST) start from the ported path (combat.cpp, the OVERCHARGE block): the pass-throughs are installed at
/// boot, and the rules and the messages are wired from the frame.
namespace overcharge_cutover {

/// Sets the heal route's seam and the declined-marker sinks, then installs at boot, in order: the shooter lookup and the apply pass-through
/// (server only), the process-damage pass-through, which runs before the heal entry so its first hook call already has the lookup, and the
/// heal entry (the damageable subsystem's HealServer entry: markers to their input, every other heal to the reconstructed body or the stock
/// function). The heal entry installs whether or not the damage hook did; a refused damage install turns the marker input off, so no marker
/// is swallowed with nothing wired. Each install checks its pinned bytes and logs its own refusal (Rule 6). Returns true when the heal entry
/// and the process-damage pass-through are installed; OVERCHARGE is on only then. The damage path reads no rules until OnFrame wires them,
/// so until then it runs the stock function for every hit.
bool Start(bool isServer, std::uintptr_t imageBase);

/// Installs the observer of the game's ability cooldown node on a client, the one owner of that node (ADR 0039): it reads this client's own
/// use of POWER BOOST, UMBRAL VEIL and POINT. Called once at boot when any of the three runs; a server installs nothing. A refusal logs its
/// reason (cooldown_node_use_rules.h) and leaves the uses unseen.
void StartLocalUse(bool isServer, std::uintptr_t imageBase);

/// Once per frame on the game-loop thread, after the edge's own frame (frame/tick.cpp). Until the edge's messages exist it asks
/// the edge to register them; when they are registered it points the process-damage pass-through at their rules and at the
/// messages' clock, and after that it ends the rules' windows each frame (OverchargeRules::Tick, through the messages). A
/// refusal the edge reports for good turns OVERCHARGE off; the damage path then keeps running the stock function. The edge's
/// release clears the rules pointer it owns (combat_edge.cpp).
void OnFrame();

}  // namespace overcharge_cutover

/// The item-use relay's start (combat.cpp, the item-use block; runtime/combat/item_use_relay.h): the UMBRAL VEIL, POINT, TRANSLOCATOR
/// and OVERCHARGE tokens travel as ADR 0050's item-use messages (rows 1 to 5) on the game's broadcaster, not as VeilNet's datagrams.
/// Armed at boot, installed and run from the frame, as the OVERCHARGE messages are.
namespace item_use_cutover {

/// Arms the relay when `wanted` (combat.veil on and the cells gate passed: its use counters and token blocks are in the cells region),
/// for a server or a client. Writes one Info record when armed. Answers `wanted`: the relay is armed then, and the translocator fix's
/// network half (its token) rides it.
bool Start(bool wanted, bool isServer);

/// The tac mods whose own use the cooldown node hands the relay.
enum class LocalUse { kVeil, kPoint };

/// This client's own use of the veil or the point (the cooldown node observer's decision): one local token and one item_use request to the
/// authority. False, with nothing done, when the relay is not installed yet. Game-loop thread only.
bool NoteLocalUse(LocalUse use);

/// Once per frame on the game-loop thread, after the edge's own frame (frame/tick.cpp). Until the edge has a host it does nothing; on
/// the first frame with one it installs the relay on it, with the server's match peers from nevr_peer_message::MatchPeers, and writes
/// one record of the result; after that it runs the relay's frame (a client's watch of the teleport counter and its request). Once the edge is released it
/// drops the relay (the edge removed its listeners first) and runs nothing more. Does nothing when Start did not arm it.
void OnFrame();

}  // namespace item_use_cutover

}  // namespace nevr_combat
