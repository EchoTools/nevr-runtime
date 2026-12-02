#pragma once

// The one detour on the game's ovr_GetInputState wrapper (S56b, pins in input_filter_targets.h, rules in input_filter_rules.h).
// The detour calls the wrapper, and on a successful call runs the registered filters, in order, on the state it filled.
//
// Not wired into boot. The one caller is the scenario op press_buttons (scenario/scenario_control.cpp, mingw-scenario builds only),
// which installs the detour on its first use and registers its filter; a release build installs nothing, so the detour changes no
// byte the game reads. The poll that reaches the wrapper (fcn.14072eb50) is skipped when bit 20 or bit 28 of the game's flag word at
// pGame+0x7ae0 is set (CR15Game::ConfigureClocks 0x140127960, `TEST RAX,0x10100000; JNZ` at 0x140127975, read in ReVault), and a
// `-windowed` boot sets bit 20, so the detour sees no call through that path. Two data references to the same function
// (0x141f379d0, 0x14214a9a8) were not followed, so no other caller is ruled out.
//
// Frequency (ADR 0038 rule 2): one call per frame is INFERRED, not measured. The wrapper's one caller is the game's input
// poll (fcn.14072eb50, the call at 0x14072edf4), and a data reference at 0x14219f368 also holds the wrapper's address; a
// live measurement of the calls per frame is owed before a filter does more than a few stores per call.
//
// A filter runs with the list's lock held shared on the game's thread. Re-entrancy: RegisterFilter, UnregisterFilter,
// Install and Uninstall called from inside a filter would wait forever for the lock that same call holds, so each of them
// refuses on that thread, writes one Warning (reason=inside_filter) and does nothing (RegisterFilter returns kNoFilterId,
// the others false). Installed and FilterCount take the lock shared a second time; a filter must not call them, because a
// writer that queues between the two acquisitions deadlocks the thread. A filter that throws: see InputFilter
// (input_filter_rules.h); the detour logs the first throw of the process in one Warning and returns the game's result
// unchanged.

#include <cstddef>
#include <cstdint>

#include "runtime/patch/input_filter_rules.h"

namespace nevr_input::hook {

/// Checks the wrapper's prologue in the image at gameBase (the module base, so the wrapper is at gameBase + RVA) and
/// installs the detour through PatchDetour. A mismatch, an unmapped address or a failed attach installs nothing and says
/// why in one Warning. A second call while the detour is in place does nothing and returns true.
bool Install(std::uintptr_t gameBase);

/// Removes the detour and gives the game's bytes back. The registered filters stay registered. True when no detour is in
/// place afterwards.
bool Uninstall();

/// True while the detour is in place.
bool Installed();

/// Registers a filter at the end of the list. Returns kNoFilterId and logs a Warning when the filter is null or the list
/// is full. Filters may be registered before Install.
unsigned RegisterFilter(InputFilter filter);

/// Removes one filter by its id. False when no filter has that id.
bool UnregisterFilter(unsigned id);

/// The number of registered filters.
std::size_t FilterCount();

#ifdef NEVR_TEST_HOOKS
/// Lets the next filter that throws be logged again (the Warning is once per process).
void ResetThrowReportForTest();
#endif

}  // namespace nevr_input::hook
