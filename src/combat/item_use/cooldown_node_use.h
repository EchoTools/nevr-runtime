// cooldown_node_use.h: the platform half of the cooldown-node observer on PC: the one detour on echovr.exe's
// R15NetAbilityCooldownNode::Enter (cooldown_node_use_targets.h), installed through the runtime's one hook manager (PatchDetour, ADR
// 0034) after the prologue check. The detour runs the body (cooldown_node_enter.h) in the game's place and the observer (cooldown_node_use_rules.h, ObserveCall) on each call.
//
// Installed by src/runtime/combat/bindings/cooldown_node_use.cpp, which combat.cpp calls on a client when OVERCHARGE starts. ADR 0039
// gives one game function one owner, so nothing else may install a detour at this address; the overlap check refuses a second one.
// The node runs on the machine of the player who used the ability, so the server never installs it.
#pragma once

#include <cstdint>

#include "combat/item_use/cooldown_node_use_rules.h"

namespace nevr_combat_item_use::cooldown_node {

/// The function the binding gives the detour to read this machine's own player with. noexcept: it runs inside the game's call.
using LocalFactsFn = LocalFacts (*)() noexcept;

/// Installs the detour at gameBase + kEnterRva: the detour runs the body in the game's place and hands each send-state call's decision
/// to `sink` (null: nothing is handed on). It resolves the address and each game call the body makes (ResolveVA_Checked), compares the
/// pinned prologue (ValidatePrologue), asks the write gate whether the runtime already owns the bytes, and only then calls PatchDetour.
/// Each refusal writes nothing to the image and logs one Warning
/// (`hook refused ... reason=<prologue_mismatch|unresolved|overlap|detour_failed>`); an install logs one Info (`hook applied`). A call
/// while the detour is in place changes nothing and returns true.
bool Install(std::uintptr_t gameBase, UseSink sink, LocalFactsFn localFacts);

/// Removes the detour (PatchRetire) and logs the status. True when no detour is left in place.
bool Remove();

/// True while the detour is in place.
bool Installed();

}  // namespace nevr_combat_item_use::cooldown_node
