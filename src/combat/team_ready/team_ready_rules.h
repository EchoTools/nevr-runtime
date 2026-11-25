#pragma once

// The decisions of TEAM READY on Combat's game-mode script (script 6fa8cc9cd721a563), the rows the PC binding
// (src/runtime/combat/bindings/team_ready.cpp) builds from the pins of src/combat/team_ready/team_ready_targets.h.
// Pure: no game memory, no OS call, no log. The module these decisions replace is src/runtime/combat/team_ready.cpp, which
// keeps running until the cutover that installs the binding.
//
// 1. Each value expression of nevt_blue_team_ready / nevt_red_team_ready answers true: the team's flag is set, not flipped.
//    Every delivery of the event used to flip it, so with more than one client the match waited in pre_match_wait_for_ready.
// 2. Inside a shouldexecute, a read of the demo account's field answers "not a demo" (0), for that field only. A demo account
//    can then ready its team; every other read is the engine's.

#include <cstdint>

namespace nevr_combat_team_ready {

// The value both value expressions answer.
inline constexpr bool TeamFlagValue() noexcept { return true; }

// True when a field read must answer "not a demo": the read is inside a shouldexecute (`in_should_execute`), the field's
// low dword (the script loads the demo field id as a dword, so only its low 32 bits are its id) is the demo field's id
// (`demo_field`), and there is an output to write (`has_output`). The caller writes 0 to the output when this is true.
inline constexpr bool MasksDemoRead(bool in_should_execute, std::uint32_t demo_field, std::uint64_t field,
                                    bool has_output) noexcept {
  return in_should_execute && has_output && static_cast<std::uint32_t>(field) == demo_field;
}

}  // namespace nevr_combat_team_ready
