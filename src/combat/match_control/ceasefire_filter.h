// ceasefire_filter.h: the platform half of the PAUSE cease-fire filter on PC (brief 19 step A4b, #2869): the one detour on echovr.exe's
// DispatchComponentEvent (ceasefire_filter_targets.h), installed through the runtime's one hook manager (PatchDetour, ADR 0034) after the
// prologue check and the write gate, and the detour that runs the decision (ceasefire_filter_rules.h, Decide) on each call.
//
// INERT. Nothing in the runtime calls Install, and nothing but its own test compiles ceasefire_filter.cpp. src/runtime/combat/veilnet.cpp
// already detours this address (HookedDCE), and ADR 0039 gives one game function one owner, so this binding is installed only by brief 19
// step B2, in the same change that removes HookedDCE; the write gate would refuse it beside HookedDCE in any case.
//
// WHAT THE DETOUR DOES. For each call it reads the PAUSE byte of the RULES mailbox and asks Decide. A drop returns without calling the game's
// function, counts itself, and logs one Debug line; every other call goes to the game's function with the arguments it was given, nothing
// read, nothing changed. The own-raise scope of the A4 piece is OwnRaise (ceasefire_filter_rules.h).
//
// HOT OR NOT (ADR 0038 decision 2, ADR 0051 rule 3). NOT ESTABLISHED. DispatchComponentEvent carries every component event, and no
// measurement build has counted its calls per frame, so it is not known whether it is hot. This binding is the wrapper form: it calls the
// game's function from the detour. If B2's measurement records one or more calls per frame, ADR 0051 rule 3 forbids the wrapper and the
// function is rebuilt as one full replacement; the commit that adds this file carries the debt row (ADR 0051 rule 5) that says so. Until B2
// installs it, nothing is added to any frame.
#pragma once

#include <cstdint>

namespace nevr_combat::match_control::ceasefire_filter {

/// Installs the detour at gameBase + kDispatchRva. `mailbox` is the RULES mailbox (gameBase + nevr_combat::rules::kMailboxRva in the
/// game; null reads as PAUSE off, so nothing is dropped). It resolves the address (ResolveVA_Checked), compares the pinned prologue
/// (ValidatePrologue), asks the write gate whether the runtime already owns the bytes, and only then calls PatchDetour. Each refusal
/// writes nothing to the image and logs one Warning (`hook refused ... reason=<prologue_mismatch|unresolved|overlap|detour_failed>`);
/// an install logs one Info (`hook applied`). A call while the detour is in place changes nothing and returns true.
bool Install(std::uintptr_t gameBase, volatile std::uint8_t* mailbox);

/// Removes the detour (PatchRetire), logs the status and the drop summary. True when no detour is left in place.
bool Remove();

/// True while the detour is in place.
bool Installed();

/// The events dropped since the last Install.
std::uint64_t DropCount();

/// Logs the drop summary at Info (Rule 13): one line, the count. Remove calls it; B2 also calls it when a match ends.
void LogSummary();

}  // namespace nevr_combat::match_control::ceasefire_filter
