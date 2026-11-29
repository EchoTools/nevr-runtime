#pragma once

// What other code calls of the drone script binding (bindings/drone_script.cpp): its install, and the detonator's spawn node that
// the drone's death and the translocator's burst both run. The values are combat/drone/drone_script_rules.h; the binding defines the
// two functions declared here.
//
// The behaviour is the one the deleted module runtime/combat/drone_script.cpp had (its DetonatorFor, SpawnEffect, ContextEnabled and
// SpawnSpec, the last at the line that declared SpawnSpec); this header names it, it copies no code of it.

#include <cstdint>

#include "combat/drone/drone_script_rules.h"

namespace binding_drone_script {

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

/// Adds the dispatcher row to the script hook table (the table checks the stock bytes before it writes).
void RegisterHooks();

/// Writes the two stub addresses into the exe's death token and adds the row. combat.cpp calls it with the drone's death rule.
void Register();

}  // namespace binding_drone_script
