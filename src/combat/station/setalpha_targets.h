// setalpha_targets.h: what the station-icon observer (S51) needs from the game's canvas component, read before anything is built on
// it. This header only establishes the pin. It binds no hook: an installer is refused for this function until a measured call
// frequency is recorded (docs/adr/0038-hot-path-rule.md), and until the one owner of the behaviour is settled (see DECISIONS).
// Each value carries its grade:
//   FACT: read in ReVault (project echovr, binary echovr.exe) by revault_read_memory and revault_disassemble at the VA below.
//   INFERRED: reasoned from reads; the basis is named.
//   NOT ESTABLISHED: not read; nothing may use it until it is.
//
// NAME. ReVault has no name for the function (it lists it as fcn.14037b2d0 @ 0x14037b2d0, size 161, source: imported). The name
// CCanvasUICS::SetAlpha comes from src/runtime/combat/veilnet.cpp's comment and is INFERRED from it; no symbol in the binary
// confirms it. The function calls CCanvasUICS::FindPrimitiveID (0x1403037c0) and three unnamed functions, which is the shape the
// comment's (system, component index, element key, alpha) signature describes, but that shape is INFERRED too.
//
// Signature. INFERRED from the decompilation (ReVault, raw tier): void f(longlong cs, ulonglong index, longlong key, undefined4 alpha).
// The first branch compares the key with 0x41d2c43c1435060d; the other path calls FindPrimitiveID with the index and the key.
//
// Bytes. FACT: the 32 bytes at 0x14037b2d0 (revault_read_memory) decode, by revault_disassemble, to 7 whole instructions
// (at +0x00, +0x04, +0x0b, +0x10, +0x14, +0x17, +0x1a of the body) plus the first 4 bytes of an 8th that runs past the 32
// bytes read. The pinned prologue is the 28 bytes of the 7 whole instructions. A hook that overwrites them overwrites
// whole instructions only.
//
// Callers. FACT (revault_callers, measured call graph): 36 call edges from 4 distinct callers: fcn.140a4d3d0 (26 ghidra sites and
// 1 rizin edge), fcn.140a4d190 (2 ghidra sites and 1 rizin edge), FUN_140cf5190 (4 ghidra sites), fcn.1412928b0 (1 ghidra site and
// 1 rizin edge). 26 + 1 + 2 + 1 + 4 + 1 + 1 = 36.
//
// Frequency. NOT ESTABLISHED. The callers are many and one of them makes 26 call sites, so docs/adr/0038-hot-path-rule.md requires a
// measured cost per frame before any hook is chosen. No measurement exists in the tree (git grep for the VA and the name finds only
// the veilnet comment and code described below), so no installer is written here.
//
// DECISIONS. Two facts block an installer and are recorded, not resolved here:
//   1. ADR 0038: the frequency above is not measured.
//   2. ADR 0039 rule 1: VeilNet is the owner (it rewrites alpha). src/runtime/combat/veilnet.cpp already detours this
//      address (HookDispatch() calls the `DetourAttach` macro on g_real_setalpha with HookedSetAlpha on a client,
//      if (!g_server) ...; veilnet::Start in src/runtime/combat/combat.cpp reaches HookDispatch). That macro
//      (cat_compat.h) resolves to cat::Attach, which installs through PatchDetour and registers with HookGuard
//      (cat_compat.cpp, patching.h). ADR 0039 rule 2 and its O1 would allow a second observer to join the manager's
//      own chain, but the PC manager (ADR 0034, still "proposed") installs at most one MinHook detour per target and
//      has no chain built yet, so there is nothing to join. The cutover that moves the hide into the core, when it
//      happens, is the one that owns it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_station {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::uintptr_t kGameImageBase = 0x140000000;  // echovr.exe's ImageBase (AGENTS.md "Reverse engineering")

// FACT: the RVA from ReVault's VA 0x14037b2d0 minus the image base. The same RVA is veilnet.cpp's SET_ALPHA_RVA.
inline constexpr std::uintptr_t kSetAlphaRva = 0x37B2D0;
inline constexpr std::uintptr_t kSetAlphaVa = kGameImageBase + kSetAlphaRva;

// FACT: the prologue the hook checks and overwrites: 28 bytes, the whole instructions at kSetAlphaBoundaries.
inline constexpr std::size_t kSetAlphaPrologueSize = 28;
inline constexpr std::array<std::uint8_t, kSetAlphaPrologueSize> kSetAlphaPrologue = {
    0x48, 0x83, 0xec, 0x58,                          // sub rsp, 0x58
    0x48, 0x8d, 0x05, 0x6c, 0x65, 0x37, 0x01,        // lea rax, [rip+0x137656c]
    0x0f, 0x29, 0x74, 0x24, 0x40,                    // movaps [rsp+0x40], xmm6
    0x48, 0x83, 0xe0, 0xf8,                          // and rax, -0x8
    0x0f, 0x28, 0xf3,                                // movaps xmm6, xmm3
    0x4c, 0x3b, 0x00,                                // cmp r8, [rax]
    0x75, 0x38,                                      // jnz +0x38
};

// FACT: the offsets, inside the prologue, where each instruction starts (the decode above), and the length of each one.
inline constexpr std::array<std::size_t, 7> kSetAlphaBoundaries = {0, 4, 11, 16, 20, 23, 26};
inline constexpr std::array<std::size_t, 7> kSetAlphaInstructionSizes = {4, 7, 5, 4, 3, 3, 2};

// FACT (the first seven bytes): the bytes veilnet.cpp's kSetAlphaHead compares before it detours the function. That is a second
// copy of this pin, held by a copy and not by a machine tie: the test compares its literal with this table.
inline constexpr std::size_t kVeilNetHeadSize = 7;

}  // namespace nevr_combat_station
