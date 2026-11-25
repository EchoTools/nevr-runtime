#pragma once

// The game's addresses and prologues of the TEAM READY rows on Combat's game-mode script (script 6fa8cc9cd721a563), the pins of
// src/combat/team_ready/team_ready_rules.h's rows, read by the PC binding src/runtime/combat/bindings/team_ready.cpp. The values
// are the ones the module that registers the same rows today uses (the symbols kScript through kShouldExecutePrologue in
// src/runtime/combat/team_ready.h), copied, not
// re-derived; team_ready_targets_test.cpp compares each one with that header. That header's comment says how each was read from
// the script: the value expressions at RVA 0x26480 and 0x265D0, the shouldexecutes at 0x25730 and 0x2B150, the engine accessor
// slot at 0x33BC0, and the demo account's field id at 0x33968.

#include <cstdint>

namespace nevr_combat_team_ready {

inline constexpr std::uint64_t kScript = 0x6fa8cc9cd721a563ULL;
inline constexpr std::uint32_t kBlueValueRva = 0x26480;
inline constexpr std::uint32_t kRedValueRva = 0x265D0;
inline constexpr std::uint32_t kBlueShouldExecuteRva = 0x25730;
inline constexpr std::uint32_t kRedShouldExecuteRva = 0x2B150;
inline constexpr std::uint32_t kAccessorSlotRva = 0x33BC0;
inline constexpr std::uint32_t kDemoFieldIdRva = 0x33968;

// `sub rsp, 0x358; mov rax, imm64`: the start of both value expressions.
inline constexpr std::uint8_t kValuePrologue[] = {0x48, 0x81, 0xec, 0x58, 0x03, 0x00, 0x00, 0x48, 0xb8};
// `mov [rsp+8],rbx; mov [rsp+0x10],rsi; mov [rsp+0x18],rdi; push rbp`: the start of both shouldexecutes.
inline constexpr std::uint8_t kShouldExecutePrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                          0x24, 0x10, 0x48, 0x89, 0x7c, 0x24, 0x18, 0x55};

}  // namespace nevr_combat_team_ready
