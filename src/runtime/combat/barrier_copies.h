#pragma once

// NAMED DEBT (PLAN-v7 section 16): reconstruct through nevr-giveyouup after the release.
// KNOWN-WRONG #2760: the named debt above is open and tracked by #2760.
//
// The two barrier copies behind EchoCombat's UMBRAL VEIL (mp_combat_ability_smoke, 94ba7ca09dcf7b0b, from the stock
// barrier b87ba2039b049d5e; his fix_smoke.py) and NEUTRON (mp_combat_ability_point, 94ba7ca39fc97e1a,
// fix_point.py). The stock barrier, the energy barrier, is never touched here.
//
// Origin: he_is_the_cat's tools/veil_fx.py at 82ad7ba, read as text. It writes three value sites into each copy:
//   1. the param node's symbol, `mov qword [rbp-29h], -1` at 0x63FD (veil_fx.py): the imm32 becomes the copy's
//      marker, "SMOK" 0x534D4F4B for UMBRAL VEIL and "POIN" 0x4E494F50 for NEUTRON (veil_fx.py, fix_point.py).
//      The node (FUN_1800063D0, 0x63D0..0x6520) sends the marker as the wall's symbol param, which Cat's tool notes is
//      harmless (veil_fx.py).
//   2 and 3. the copy's two ShowModel nodes of the priming hologram, `mov byte [rsp+48h], 1` at 0x6668 (FUN_1800065F0,
//      0x65F0..0x66F0) and 0x74F8 (FUN_180007480, 0x7480..0x7580), set to 0 so no hologram shows while the tac mod is
//      primed (veil_fx.py).
//
// Smells in Cat's version, and what this one does instead: his writes are byte literals and the marker is a bare
// number inside the patch text (veil_fx.py); here each site's expected and replacement bytes are named constants
// with their source file named, and the patched bytes are built from the marker by a constexpr function, so the pair cannot be
// assembled by hand wrong. The patch is applied only through the script hook table (the owner rule, the check before any
// write, Rule 6 on a refusal), never by a write at a fixed address at boot.
//
// The use counter (PLAN-v7 section 16, row "b87ba203 copies 0x64F1"; B008 7ak): Cat's stub replaces the body's call
// `call 0x22A0` at 0x64F1 (veil_fx.py, checked there) and bumps the record VeilNet watches (the EC page's kVeilUse,
// 0x2104F00 from echovr.exe's base, the cell veilnet.cpp's USE_COUNTER_RVA names; veil_fx.py gives it as 0x2104D00 +
// 0x200). Cat's stub has to run from executable memory outside the copy's image (a code cave), and no checked-patch pattern
// covers one. This tree does not add a cave: it hooks the send itself, through the script hook table (kSendRva below), so
// the count is made in the send's detour. The send is the body's only call of 0x1800022A0 (the stock listing has one call
// of that address, at 0x1800064F1), and that call comes after both of the body's abort tests, so an aborted use is not
// counted. Each copy's send is counted in its own cell: the UMBRAL VEIL copy's in the veil cell and the NEUTRON copy's in
// the point cell (kPointUseRva, 0x2104F80), the two cells the item-use relay reads (runtime/combat/bindings/item_use_relay.cpp;
// #2870).
//
// Hot path (ADR 0038 rule 3): each site is an immediate or a flag byte inside a node that runs per node execution. A
// checked patch adds no instruction and no call, so it adds nothing to any call the game makes; the added time is 0 by
// construction, and no call-rate measurement was taken for it (the run of this change is unit tests only).
// The send's row (kSendRva) is a detour: it adds one call and one atomic increment to each send of the UMBRAL VEIL copy.
// The send is reached from the body's dispatch for node type 0xD11498F0, once per execution of that node. Whether that
// node runs per frame or once per use is NOT MEASURED (no live run; B008 7ap). This is debt, not a gate: it ends when the call
// frequency is measured (owner: the numbers from Andrew's live run with the perf probe). If the send runs one or more times
// per frame, this detour becomes the send's one full replacement under ADR 0038.
//
// Registration: Register() adds the six value rows (two copies, three sites each) and the send's one hook row (the
// UMBRAL VEIL copy) to the script hook table at boot; the table applies a copy's rows when that copy loads, after its
// setup_bindings and only when every row's bytes are the ones above (nevr_script_hooks::OnLoaded). combat.cpp calls
// Register once, in the veil group (W-REG owns that call). A copy that is freed has its hooks removed; its patches are not
// put back (the image goes with the copy).

#include <array>
#include <cstddef>
#include <cstdint>

#include "runtime/patch/ec_rules.h"

namespace nevr_combat::barrier_copies {

/// The two copies (the device's copies of the stock barrier, made by R12; their hashes are the copies' names).
inline constexpr std::uint64_t kSmokeScript = 0x94ba7ca09dcf7b0bULL;  // mp_combat_ability_smoke: UMBRAL VEIL
inline constexpr std::uint64_t kPointScript = 0x94ba7ca39fc97e1aULL;  // mp_combat_ability_point: NEUTRON

/// The three sites, from the DLL's base (veil_fx.py).
inline constexpr std::uint32_t kParamSymbolRva = 0x63FD;
inline constexpr std::uint32_t kPrimingShowRvaA = 0x6668;  // ShowModel node execute_node_b8a054bc (FUN_1800065F0)
inline constexpr std::uint32_t kPrimingShowRvaB = 0x74F8;  // ShowModel node execute_node_367b0674 (FUN_180007480)

/// The markers (veil_fx.py, "SMOK" and "POIN"), as the little-endian imm32 the param node sends.
inline constexpr std::uint32_t kSmokeMarker = 0x534D4F4BU;
inline constexpr std::uint32_t kPointMarker = 0x4E494F50U;

/// `mov qword [rbp-29h], imm32` (48 c7 45 d7 + imm32); the stock imm32 is -1 (veil_fx.py).
inline constexpr std::uint8_t kParamSymbolOpcode[4] = {0x48, 0xc7, 0x45, 0xd7};
inline constexpr std::uint8_t kParamSymbolStock[8] = {0x48, 0xc7, 0x45, 0xd7, 0xff, 0xff, 0xff, 0xff};

/// `mov byte ptr [rsp+48h], 1` (show) and `... 0` (hide), veil_fx.py.
inline constexpr std::uint8_t kShowOn[5] = {0xc6, 0x44, 0x24, 0x48, 0x01};
inline constexpr std::uint8_t kShowOff[5] = {0xc6, 0x44, 0x24, 0x48, 0x00};

/// The param symbol's length, its opcode's length, the marker's length and a byte's bits and mask.
inline constexpr std::size_t kParamSymbolLen = 8;
inline constexpr std::size_t kParamOpcodeLen = 4;
inline constexpr std::size_t kMarkerLen = 4;
inline constexpr unsigned kByteBits = 8;
inline constexpr std::uint32_t kByteMask = 0xFFU;

/// The param symbol's bytes with `marker` as its imm32, little-endian.
constexpr std::array<std::uint8_t, kParamSymbolLen> ParamSymbolWith(std::uint32_t marker) {
  std::array<std::uint8_t, kParamSymbolLen> out{};
  for (std::size_t i = 0; i < kParamOpcodeLen; ++i) out[i] = kParamSymbolOpcode[i];
  for (std::size_t i = 0; i < kMarkerLen; ++i) {
    out[kParamOpcodeLen + i] = static_cast<std::uint8_t>((marker >> (kByteBits * i)) & kByteMask);
  }
  return out;
}

inline constexpr std::array<std::uint8_t, kParamSymbolLen> kSmokeParamSymbol = ParamSymbolWith(kSmokeMarker);
inline constexpr std::array<std::uint8_t, kParamSymbolLen> kPointParamSymbol = ParamSymbolWith(kPointMarker);

/// The six rows' count (two copies x three sites).
inline constexpr std::size_t kRowCount = 6;

/// The send (SendCustomParams): the stock DLL's function at 0x1800022A0 (`int64 (CustomParamBlock* p, Node* node)`, the
/// body's one call, NOTES.md "Callee"). kSendBytes are its first 18 bytes, 0x1800022A0..0x1800022B1, read from the shipped
/// stock DLL (sha256 c24170ec292ae30d8d8923348b2dbbf9bd4db4bf79d3f922623bb0d2e1129a2b); the row is refused if the copy's
/// bytes differ. The copy's bytes are not read on a device (the copies are made there).
inline constexpr std::uint32_t kSendRva = 0x22A0;
inline constexpr std::uint8_t kSendBytes[18] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20,
                                                0x48, 0x83, 0x7a, 0x18, 0x00, 0x48, 0x8b, 0xda};

/// The veil use counter: the EC page's kVeilUse, a LONG (veilnet.cpp USE_COUNTER_RVA, its static_assert 0x2104f00).
inline constexpr std::uint32_t kVeilUseRva = nevr_ec::kPageRva + nevr_ec::kVeilUse;
/// The point use counter: the EC page's kPointUse, the cell the item-use relay reads for POINT/NEUTRON (#2870).
inline constexpr std::uint32_t kPointUseRva = nevr_ec::kPageRva + nevr_ec::kPointUse;

/// The send's type: the block and the node are passed through unchanged.
using SendFn = std::int64_t (*)(void* block, void* node);

/// One veil use: adds one to the counter at `counter` (an atomic increment), then calls `original` with the block and node it
/// was given and returns its result. The send's detour is this, with the game's counter and the trampoline.
std::int64_t CountedSend(volatile std::int32_t* counter, SendFn original, void* block, void* node);

/// The number of hook rows Register adds: one send per copy, each counted in its own cell.
inline constexpr std::size_t kHookCount = 2;

/// Adds the two hook rows and the six value rows to the script hook table. Once per process: a second call does nothing.
void Register();

#ifdef NEVR_TEST_HOOKS
void ResetForTest();
/// Tests only: runs the UMBRAL VEIL send's installed detour with `counter` and `original` in place of the game's, and returns
/// its result.
std::int64_t CallUseHookForTest(volatile std::int32_t* counter, SendFn original, void* block, void* node);
/// Tests only: runs the NEUTRON send's installed detour with `counter` and `original` in place of the game's, and returns its
/// result.
std::int64_t CallPointUseHookForTest(volatile std::int32_t* counter, SendFn original, void* block, void* node);
/// Tests only: the counters the detours bump, as Register set them.
volatile std::int32_t* UseCounterForTest();
volatile std::int32_t* PointUseCounterForTest();
#endif

}  // namespace nevr_combat::barrier_copies
