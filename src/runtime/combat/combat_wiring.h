#pragma once

// The combat module's wiring to the ported EchoCombat files: how they reach each other. As plugins they found each other with GetModuleHandle and
// GetProcAddress ("VeilNet.dll", ...); compiled into the runtime they call these. Each file's Started() says whether it
// installed, which is what finding the DLL said before. The drone takes nothing from here: a drone killed on the server
// reaches the clients as nevr_combat_drone_killed through runtime/combat/combat_edge.h.

#include <cstdint>

#include "combat/match_control/payload_facts.h"

namespace nevr_combat::veilnet {
/// UMBRAL VEIL and the combat net; the match control terminals with `match_control`; the server's MEDIGUN answer is
/// `medigun_server`.
bool Start(bool is_server, bool match_control, bool medigun_server);
void Stop();
bool MatchControlStarted();
/// The event dispatch hooks (stations redraw, PAUSE, the map buttons) are in place.
bool EventDispatchHooked();
/// The payload's facts for the rules path (combat/match_control/payload_facts.h), from VeilNet's payload state: the map
/// (g_payload_map), whether a pause waits for a checkpoint (payload_speed::PauseWaitsForCheckpoint over the moved flag and
/// the payload's flags) and whether the server is driving the payload to a checkpoint (g_skipping). B4 stage 2: the typed
/// rules path takes them through this seam instead of reading VeilNet's globals.
nevr_combat::match_control::PayloadFacts PayloadFactsForRules();
/// The rules effects applied from the game-loop frame: the LOADOUTS and SERIES-10 ONLY rules, PAUSE (with the map switch
/// ApplyPause carries), the payload rules and the station cells. The frame calls this once per frame on the game thread;
/// it is empty until VeilNet's hooks are installed. B4 stage 1: these used to run from the receive hook, which is their
/// only home and which B4 removes.
void ApplyRulesEffects();
void Medigun(std::uint32_t id);
int MedigunAllowed();

/// The LOADOUTS half of one slot-setter call, kept in veilnet.cpp behind this seam: the swap ClassicSwap decides (its
/// "not a gun -> PULSAR" branch included), the `g_asked` bookkeeping when `local` (this machine's own player), and the
/// "slot set to" line. The pick's filter (runtime/combat/tac_pick.h) calls it as an input (ADR 0039 decision 2). Returns the
/// swap: 0 keeps the item.
std::uint64_t LoadoutFilter(int slot, std::uint32_t handle, std::uint64_t item, bool local);

/// The LOADOUTS half of one observed EquipInit call that filled this machine's own player, kept in veilnet.cpp behind this
/// seam: the `g_asked` reset, the `g_classic_applied` reset and the "LOADOUTS: own equipment" line. The pick's observer
/// (runtime/combat/tac_pick.h) calls it when the call is this machine's own record.
void OnLocalEquipInit(std::uint32_t index, std::uint8_t* entry) noexcept;
}  // namespace nevr_combat::veilnet

namespace nevr_combat::equip_init_bind {
/// Installs the port's EquipInit binding once, with the tac pick's observer as its sink (combat.equip_init and
/// combat.veil; the binding rides the combat net's start). True when it is bound.
bool Install(std::uintptr_t gameBase);
/// True when the binding is installed.
bool Bound();
/// Removes the binding. True when no detour is left in place.
bool Remove();
}  // namespace nevr_combat::equip_init_bind
