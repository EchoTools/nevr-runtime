// heal_bubble_activate.h: the platform half of the heal-bubble activation observer on PC: the one detour on echovr.exe's activation
// (heal_bubble_activate_targets.h), installed through the runtime's one hook manager (PatchDetour, ADR 0034) after the prologue check,
// and the detour that runs the rule (heal_bubble_activate_rules.h, ObserveCall) on each call.
//
// Installed by src/runtime/combat/bindings/heal_bubble_activate.cpp, which combat.cpp calls on a client when OVERCHARGE starts. ADR 0039
// gives one game function one owner, so nothing else may install a detour at this address; the overlap check refuses a second one.
// The activation runs on the machine of the player who used the ability, so the server never installs it.
#pragma once

#include <cstdint>

#include "combat/medigun/heal_bubble_activate_rules.h"

namespace nevr_combat_medigun::heal_bubble_activate {

/// Installs the detour at gameBase + kHealBubbleActivateRva and hands each activation's decision to `sink` (null: the detour only
/// calls through). It resolves the address (ResolveVA_Checked), compares the pinned prologue (ValidatePrologue), asks the write gate
/// whether the runtime already owns the bytes, and only then calls PatchDetour. Each refusal writes nothing to the image and logs one
/// Warning (`hook refused ... reason=<prologue_mismatch|unresolved|overlap|detour_failed>`); an install logs one Info (`hook
/// applied`). A call while the detour is in place changes nothing and returns true. `localIndex` returns this machine's player index.
bool Install(std::uintptr_t gameBase, UseSink sink, std::uint32_t (*localIndex)() noexcept);

/// Removes the detour (PatchRetire) and logs the status. True when no detour is left in place.
bool Remove();

/// True while the detour is in place.
bool Installed();

}  // namespace nevr_combat_medigun::heal_bubble_activate
