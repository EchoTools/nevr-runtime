#pragma once

// One owner of the EquipInit tac mod pick on PC (ADR 0039): the EquipInit binding's sink and the slot-setter filter
// (patch/equipment_refire.h SetSlotFilter). Re-expressed from veilnet.cpp's PickTacMod, OnEquipInit, FilterSlot,
// HookClassicSlots and EquipInitObserved, read, not copied. The decisions are combat/equipment/equip_init_rules.h. The
// LOADOUTS swap and its bookkeeping stay in veilnet.cpp behind two seams (combat_wiring.h), which this component calls as inputs
// (ADR 0039 decision 2: the owner combines the inputs and applies one value).

#include <cstdint>

#include "combat/equipment/equip_init.h"

namespace nevr_combat::tac_pick {

/// One-time set-up of the EC page the pick reads (g_base + ecr::kPageRva), after the EquipInit binding is installed. The page
/// pointers are published to the observer's thread by the release store here, and the observer loads the flag with acquire
/// before it reads them (the batch 364 review N1 fix). A call in the window before this store is not observed. Idempotent.
bool Install(std::uintptr_t gameBase);

/// Installs the slot-setter filter (patch/equipment_refire.h SetSlotFilter) when the setters are hooked. The one owner of the
/// filter; the pick and LOADOUTS both ride it. True when the filter is in place.
bool InstallSlots();

/// The slot filter is in place: the one state combat.cpp reads to decide whether the EquipInit binding stays, and the state
/// MatchControlStarted reads for LOADOUTS.
bool SlotFilterInstalled();

/// The EquipInit binding's sink (bindings/equip_init.cpp hands each call's fact here). Runs on the game's thread inside the
/// detour; noexcept, and nothing unwinds out of it.
void EquipInitObserved(const nevr_combat_equipment::equip_init::Fact& fact) noexcept;

/// The slot-setter filter (patch/equipment_refire.h SlotFilter): the local tac mod pick, with the LOADOUTS swap as an input.
/// Returns the value the setter is called with.
std::uint64_t SlotFilter(int slot, void* component, std::uint32_t handle, std::uint64_t item);

/// The selected tac mod the pick recorded since the last call, cleared by the call. veilnet's tick thread polls it and writes
/// the "tac mod picked" line, so the hook itself never logs (one producer, one consumer).
std::uint64_t TakeSelected();

/// The local player's equipment system, as the observer last saw it (0 before any observed call), raw and uncontained: the
/// caller (LOADOUTS's EnforceLocal) reads the entry itself and contains the read. The pick owns this state (ADR 0039).
std::uint64_t LocalEquipSystem();

/// Forgets the kept system, for the caller whose contained read faulted (LOADOUTS's EnforceLocal on the NEVR_FAULT_EXCEPT): the
/// component is gone, so a later read must not point at it again; the observer sets a fresh one on the next EquipInit. Runs on
/// the game's thread (the one that faulted), as the parent's `g_equip_cs = 0` did.
void ClearLocalEquipSystem() noexcept;

}  // namespace nevr_combat::tac_pick
