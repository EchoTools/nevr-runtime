// equip_init.h: the platform half of the EquipInit observer (seam S52) on PC: the one detour on echovr.exe's EquipInit
// (equip_init_targets.h), installed through the runtime's one hook manager (PatchDetour, ADR 0034) after the prologue
// check, and the detour that runs the rule (equip_init_rules.h, ObserveCall) on each call.
//
// Installed by src/runtime/combat/bindings/equip_init.cpp (equip_init_bind::Install), which combat.cpp calls before veilnet::Start
// (#2876, B1). ADR 0039 gives one game function one owner, so nothing else may install a detour at this address; the overlap check
// below refuses a second one.
#pragma once

#include <cstdint>

#include "combat/equipment/equip_init_rules.h"

namespace nevr_combat_equipment::equip_init {

/// Installs the detour at gameBase + kEquipInitRva and hands each observed call's fact to `sink` (null: the detour only
/// calls through). It resolves the address (ResolveVA_Checked), compares the pinned prologue (ValidatePrologue), asks the
/// write gate whether the runtime already owns the bytes, and only then calls PatchDetour. Each refusal writes nothing to
/// the image and logs one Warning (`hook refused ... reason=<prologue_mismatch|unresolved|overlap|detour_failed>`); an
/// install logs one Info (`hook applied`). A call while the detour is in place changes nothing and returns true.
bool Install(std::uintptr_t gameBase, FactSink sink);

/// Removes the detour (PatchRetire) and logs the status. True when no detour is left in place.
bool Remove();

/// True while the detour is in place.
bool Installed();

}  // namespace nevr_combat_equipment::equip_init
