#pragma once

// The game addresses and bytes of the shared magazine script's frisbee condition (#600; he_is_the_cat's fix_shared_frisbee.py,
// read as text, reconstructed as hooks on the shared magazine script, 190ed14fe6c74dd3). ADR 0050 section 10: the targets of the
// component whose decisions are shared_magazine_rules.h; the PC binding that installs them is
// src/runtime/combat/bindings/shared_magazine.cpp.
//
// The condition (expression_93def80d_condition, RVA 0x1F290, `bool (thread)`) reads the type through the engine's field accessor
// the script calls at slot RVA 0x2BD60 (`call [rip]` at 0x1F2EF), for the field id at 0x2B194, loaded as a dword (`mov edx, dword
// [rip]`, 8b 15, at 0x1F2DC), into a qword it compares in full (`cmp [rsp+0x28], rax` at 0x1F2FF). The accessor's other callers
// (19 more: 20 `call [rip+0x2BD60]` in the script, the condition's among them) are untouched: the replaced slot records only inside
// a condition. The condition's first 14 bytes are kConditionPrologue; the executor's condition twin (the rules header's
// kExplodedConditionRva) starts with the same bytes.

#include <cstddef>
#include <cstdint>

namespace nevr_combat::shared_magazine {

/// The script's hash: scripts\190ed14fe6c74dd3.dll.
inline constexpr std::uint64_t kScript = 0x190ed14fe6c74dd3ULL;
inline constexpr std::uint32_t kConditionRva = 0x1F290;
inline constexpr std::uint32_t kAccessorSlotRva = 0x2BD60;
inline constexpr std::uint32_t kTypeFieldIdRva = 0x2B194;

// `sub rsp, 0x388; mov rax, [rcx]; movdqa xmm0, [rip+...]`: the condition's first bytes.
inline constexpr std::uint8_t kConditionPrologue[] = {0x48, 0x81, 0xec, 0x88, 0x03, 0x00, 0x00,
                                                      0x48, 0x8b, 0x01, 0x66, 0x0f, 0x6f, 0x05};

}  // namespace nevr_combat::shared_magazine
