#pragma once

// The decisions of the barrier copies: which value each copy's wall marker writes, what the priming hologram's show byte is set
// to, and the table of rows that puts each site under its copy (docs/adr/0050-combat-message-schema.md section 10). The addresses
// the rows name are in barrier_copies_targets.h.
//
// Origin: he_is_the_cat's tools/veil_fx.py at 82ad7ba, read as text. It writes three value sites into each copy: the param node's
// symbol (the imm32 of `mov qword [rbp-29h], -1` at 0x63FD, which becomes the copy's marker), and the two ShowModel nodes of the
// priming hologram (`mov byte [rsp+48h], 1` at 0x6668 and 0x74F8, set to 0 so no hologram shows while the tac mod is primed).
// Here each marker is a named constant and each row's bytes are built from the marker by a constexpr function, so a pair cannot
// be assembled by hand wrong. The rows are applied only through the script hook table (the check before any write, and Rule 6 on
// a refusal), never by a write at a fixed address at boot.
//
// The send rows (targets' kSendRva in each copy) are one per copy: the UMBRAL VEIL copy's counts a veil use in the EC page's veil
// cell, and the NEUTRON copy's counts a point use in the point cell (the item-use relay reads both, src/runtime/combat/bindings/
// item_use_relay.cpp; #2870). Two copies, two cells: a copy's send never writes the other copy's cell.
//
// Pure: std only. The binding that installs the rows is src/runtime/combat/bindings/barrier_copies.cpp.

#include <array>
#include <cstddef>
#include <cstdint>

#include "combat/barrier/barrier_copies_targets.h"

namespace nevr_combat::barrier_copies_rules {

namespace targets = nevr_combat::barrier_copies_targets;

/// The marker values (veil_fx.py's names are "SMOK" and "POIN"). Each is the VALUE that replaces the stock imm32 (FF FF FF FF) of
/// `mov qword [rbp-0x29], imm32` at 0x1800063FD: the imm32 is written little-endian, so SMOK's value 0x534D4F4B is the bytes
/// 4B 4F 4D 53 in memory. Both values are below 0x80000000, so the sign-extended imm32 is the value itself. The stock imm32 and
/// the disassembly that confirms it are in barrier_copies_targets.h.
inline constexpr std::uint32_t kSmokeMarker = 0x534D4F4BU;
inline constexpr std::uint32_t kPointMarker = 0x4E494F50U;
inline constexpr std::size_t kMarkerLen = 4;
inline constexpr std::size_t kOpcodeLen = 4;
inline constexpr unsigned kByteBits = 8;
inline constexpr std::uint32_t kByteMask = 0xFFU;

/// `mov byte ptr [rsp+48h], 1` (show) and `... 0` (hide), veil_fx.py.
inline constexpr std::size_t kShowLen = 5;
inline constexpr std::uint8_t kShowOn[kShowLen] = {0xc6, 0x44, 0x24, 0x48, 0x01};
inline constexpr std::uint8_t kShowOff[kShowLen] = {0xc6, 0x44, 0x24, 0x48, 0x00};

/// The param symbol with `marker` as its imm32, little-endian. The opcode is the stock symbol's first four bytes.
constexpr std::array<std::uint8_t, targets::kParamSymbolLen> ParamSymbolWith(std::uint32_t marker) {
  std::array<std::uint8_t, targets::kParamSymbolLen> out{};
  for (std::size_t i = 0; i < kOpcodeLen; ++i) out[i] = targets::kParamSymbolStock[i];
  for (std::size_t i = 0; i < kMarkerLen; ++i) {
    out[kOpcodeLen + i] = static_cast<std::uint8_t>((marker >> (kByteBits * i)) & kByteMask);
  }
  return out;
}

inline constexpr std::array<std::uint8_t, targets::kParamSymbolLen> kSmokeParamSymbol = ParamSymbolWith(kSmokeMarker);
inline constexpr std::array<std::uint8_t, targets::kParamSymbolLen> kPointParamSymbol = ParamSymbolWith(kPointMarker);

/// The site a row writes: a copy's marker (its param symbol) or the priming hologram's show byte.
enum class Site : std::uint8_t { kParamSmoke, kParamPoint, kPriming };

struct PatchRule {
  std::uint64_t script;
  std::uint32_t rva;
  Site site;
  const char* name;  // the Rule 6 name the row is logged under
};

/// The copies' value rows: two copies, three sites each (the param symbol and two priming shows).
inline constexpr std::size_t kRowCount = 6;
inline constexpr PatchRule kPatchRules[kRowCount] = {
    {targets::kSmokeScript, targets::kParamSymbolRva, Site::kParamSmoke,
     "BARRIER COPY: UMBRAL VEIL marker SMOK (param node symbol)"},
    {targets::kSmokeScript, targets::kPrimingShowRvaA, Site::kPriming,
     "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x6668)"},
    {targets::kSmokeScript, targets::kPrimingShowRvaB, Site::kPriming,
     "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x74F8)"},
    {targets::kPointScript, targets::kParamSymbolRva, Site::kParamPoint, "BARRIER COPY: NEUTRON marker POIN (param node symbol)"},
    {targets::kPointScript, targets::kPrimingShowRvaA, Site::kPriming,
     "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x6668)"},
    {targets::kPointScript, targets::kPrimingShowRvaB, Site::kPriming,
     "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x74F8)"},
};

/// A send row: which copy's send is hooked, and the EC page cell its detour counts one use in.
struct HookRule {
  std::uint64_t script;
  std::uint32_t useCounterRva;
  const char* name;  // the Rule 6 name the row is logged under
};

/// The send rows: one per copy, on its own use cell.
inline constexpr std::size_t kHookCount = 2;
inline constexpr HookRule kHookRules[kHookCount] = {
    {targets::kSmokeScript, targets::kVeilUseRva, "BARRIER COPY: UMBRAL VEIL use counter (SendCustomParams)"},
    {targets::kPointScript, targets::kPointUseRva, "BARRIER COPY: NEUTRON use counter (SendCustomParams)"},
};

}  // namespace nevr_combat::barrier_copies_rules
