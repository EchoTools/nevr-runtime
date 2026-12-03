#pragma once

// The combat module's wiring to the ported EchoCombat files: how they reach each other. As plugins they found each other with GetModuleHandle and
// GetProcAddress ("VeilNet.dll", ...); compiled into the runtime they call these. Each file's Started() says whether it
// installed, which is what finding the DLL said before. The drone takes nothing from here: a drone killed on the server
// reaches the clients as nevr_combat_drone_killed through runtime/combat/combat_edge.h.

#include <cstdint>

#include "combat/match_control/payload_facts.h"

#include "combat/medigun/heal_bubble_activate_rules.h"

namespace nevr_combat::heal_bubble_activate_bind {
/// Installs the port's heal-bubble activation observer once (a client, when OVERCHARGE starts), with `sink` taking each activation's
/// decision. True when it is bound.
bool Install(std::uintptr_t gameBase, nevr_combat_medigun::heal_bubble_activate::UseSink sink);
/// True when the binding is installed.
bool Bound();
/// Removes the binding. True when no detour is left in place.
bool Remove();
}  // namespace nevr_combat::heal_bubble_activate_bind

namespace nevr_combat::equip_init_bind {
/// Installs the port's EquipInit binding once, with the tac pick's observer as its sink (combat.equip_init and
/// combat.veil; the binding rides the combat net's start). True when it is bound.
bool Install(std::uintptr_t gameBase);
/// True when the binding is installed.
bool Bound();
/// Removes the binding. True when no detour is left in place.
bool Remove();
}  // namespace nevr_combat::equip_init_bind
