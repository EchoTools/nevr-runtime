#pragma once

// How the EchoCombat files reach each other. As plugins they found each other with GetModuleHandle and
// GetProcAddress ("VeilNet.dll", ...); compiled into the runtime they call these. Each file's Started() says whether it
// installed, which is what finding the DLL said before. The drone takes nothing from here: a drone killed on the server
// reaches the clients as nevr_combat_drone_killed through runtime/combat/combat_edge.h.

#include <cstdint>

#include "combat/equipment/equip_init.h"

namespace nevr_combat::veilnet {
/// UMBRAL VEIL and the combat net; the match control terminals with `match_control`; the server's MEDIGUN answer is
/// `medigun_server`; `equip_init_ready` is true when combat.equip_init is off or its binding is bound (equip_init_bind::Install).
bool Start(bool is_server, bool match_control, bool medigun_server, bool equip_init_ready);
void Stop();
bool MatchControlStarted();
/// The slot filter (LOADOUTS) is in place: the one state combat.cpp reads to decide whether the EquipInit binding stays.
bool SlotFilterInstalled();
/// The EquipInit binding's observer: the sink equip_init_bind::Install hands each call's fact to.
void EquipInitObserved(const nevr_combat_equipment::equip_init::Fact &fact) noexcept;
/// The event dispatch hooks (stations redraw, PAUSE, the map buttons) are in place.
bool EventDispatchHooked();
void Medigun(std::uint32_t id);
int MedigunAllowed();
}  // namespace nevr_combat::veilnet

namespace nevr_combat::equip_init_bind {
/// Installs the port's EquipInit binding once, with the veilnet observer as its sink (combat.equip_init, with the match
/// control). True when it is bound.
bool Install(std::uintptr_t gameBase);
/// True when the binding is installed.
bool Bound();
/// Removes the binding. True when no detour is left in place.
bool Remove();
}  // namespace nevr_combat::equip_init_bind
