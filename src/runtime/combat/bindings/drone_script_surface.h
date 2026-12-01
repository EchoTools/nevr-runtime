#pragma once

// What other code calls of the drone script binding (bindings/drone_script.cpp): its install, and the detonator's spawn and sound
// nodes that the drone's death and the translocator's burst and teleport sound run. The values are
// combat/drone/drone_script_rules.h; the binding defines the functions declared here.
//
// The behaviour is DetonatorFor, SpawnEffect, PlaySoundEffect, ContextEnabled and SpawnSpec of the binding; this header names it,
// it copies no code.

#include <cstdint>

#include "combat/drone/drone_script_rules.h"

namespace nevr_combat::binding_drone_script {

/// What a spawn node asks the particle effect for (asset, particle life, size, seconds before the kill).
using SpawnSpec = ::nevr_drone_script::SpawnSpec;

/// Whether the detonator's nodes run for a context: its disabled byte is 0 (false for a null context).
using ::nevr_drone_script::ContextEnabled;

/// The detonator's base when a particle effect can run for node context `ctx`: the context is enabled, the detonator script is
/// loaded and its four node functions are the pinned bytes. Null otherwise; a loaded detonator that is not the pinned build is logged
/// once. A caller that must not spend a resource unless the effect runs checks this first.
const std::uint8_t* DetonatorFor(const void* ctx);

/// Runs the detonator's spawn node on `ctx` with `spec`: the stock constructor, the rule's fields, the context's state cleared, then
/// the stock Execute. Does nothing unless DetonatorFor(ctx) is non-null.
void SpawnEffect(void* ctx, const SpawnSpec& spec);

/// Runs the detonator's sound node on `ctx` with `event`: the stock constructor, the actor and event the rule writes, the context's
/// state cleared, then the stock Execute. Does nothing unless DetonatorFor(ctx) is non-null. The event must exist in a loaded sound
/// bank to be heard (an event no loaded bank defines plays nothing; no bank was read to check the translocator's).
void PlaySoundEffect(void* ctx, std::uint32_t event);

/// Adds the dispatcher row to the script hook table (the table checks the stock bytes before it writes).
void RegisterHooks();

/// Writes the two stub addresses into the exe's death token and adds the row. combat.cpp calls it with the drone's death rule.
void Register();

}  // namespace nevr_combat::binding_drone_script
