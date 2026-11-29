#pragma once

// The clean exit of the EchoCombat port (bindings/clean_exit.cpp): Cat's TerminateProcess stub on the engine's teardown call.
// It is the switch combat.clean_exit, on by default; combat.cpp calls Start while it starts the combat groups.

namespace nevr_combat::clean_exit {

/// Installs the clean exit once. True when it is in place (the game's teardown call is replaced).
bool Start();

/// True when the clean exit is in place.
bool Installed();

}  // namespace nevr_combat::clean_exit
