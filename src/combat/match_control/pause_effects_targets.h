#pragma once

// pause_effects_targets.h: the PC addresses and layouts the PAUSE effects use (docs/quest/combat/pause_effects.md), read from echovr.exe
// (image base 0x140000000) with the PE section table and objdump, in this session, and pinned by pause_effects_targets_test.cpp. The
// component's decisions are pause_effects_rules.h; nothing here is logic.
//
// Grades (as src/combat/drone/drone_kill_targets.h): FACT = read in the PC binary's bytes or disassembly; INFERRED = reasoned from reads,
// the basis is named; CAT = a claim of EchoCombat's veilnet.cpp this seam did not confirm in the binary: unconfirmed, and the
// component builds nothing on its meaning beyond what veilnet.cpp itself does with it.
//
// Searched: echovr.exe only. The other binaries of the game (pnsrad*.dll, the script DLLs, libr15.so) were not searched, so this table
// says nothing about a second copy of any function in it, and the disassembler of the project (ReVault) was not available to this
// seam: the callers and callees of each function were not enumerated.
//
// 1. kDispatchEvent 0x1401a9fe0, CR15NetGame::DispatchEventToSession (the name is the runtime's own, runtime/patch/party_invite_gate.h).
//    FACT (first 16 bytes and the instructions below), read from the file at 0x1a93e0:
//      48 89 5c 24 10   MOV [RSP+0x10],RBX     48 89 74 24 18   MOV [RSP+0x18],RSI     57   PUSH RDI     48 83 ec 30   SUB RSP,0x30
//      48 8b f1         MOV RSI,RCX            48 8b da         MOV RBX,RDX            48 8b 89 10 2b 00 00   MOV RCX,[RCX+0x2b10]
//    INFERENCE (from these bytes and veilnet.cpp's typedef): the function takes two arguments, the net game in RCX and the event symbol in RDX,
//    and returns nothing the caller reads.
//    FACT: no RIP-relative operand and no relative branch in the first 15 bytes.
// 2. kCaptureReset 0x140d3f520, FUN_140d3f520 in veilnet.cpp ("capture point neutral again"). FACT, read from the file at 0xd3e920:
//      48 89 5c 24 18   MOV [RSP+0x18],RBX     89 54 24 10      MOV [RSP+0x10],EDX     57   PUSH RDI     48 83 ec 40   SUB RSP,0x40
//      48 8b 81 d0 00 00 00   MOV RAX,[RCX+0xd0]    0f b7 d2   MOVZX EDX,DX    0f b7 14 90   MOVZX EDX,WORD [RAX+RDX*4]
//      48 8d 14 92 LEA RDX,[RDX+RDX*4]   48 c1 e2 04 SHL RDX,4   48 03 91 00 01 00 00   ADD RDX,[RCX+0x100]   e8 48 f4 ff ff  CALL 0x140d3e9a0
//    INFERENCE (from these bytes and veilnet.cpp's typedef): the function takes the capture system in RCX and a component handle in EDX: the handle's low 16 bits index the sparse table at
//    [system+0xd0] (4-byte entries, the first u16 the dense index), and the dense index times 0x50 plus [system+0x100] is the volume.
//    FACT for the two offsets and the 0x50 stride (the bytes above); what the function does with the volume (possession none, claims
//    cleared, OnReset raised, the reset replicated) is CAT, from veilnet.cpp's comment, not read here.
// 3. kDispatchComponent 0x140510060, DispatchComponentEvent (named as src/combat/drone/drone_kill_targets.h kDispatchComponentEvent).
//    FACT, read from the file at 0x50f460: SUB RSP,0x58; MOV RAX,[RCX+0x58]; MOV [RSP+0x20],RDX; MOV [RSP+0x30],R8; MOV R8D,[RSP+0x80];
//    MOV [RSP+0x38],R9; CALL 0x14050fed0. INFERENCE (from these bytes and veilnet.cpp's typedef): it takes five arguments: the game space in RCX, the event symbol in RDX, a link in R8, a
//    parameter in R9 and the flags as a 32-bit stack argument ([RSP+0x80] after SUB 0x58 is the fifth argument's slot).
// 4. kSetText 0x14037d470, CCanvasUICS::SetText (the name is the runtime's own, runtime/patch/canvas_set_text.h). FACT, read from the
//    file at 0x37c870: PUSH RBX; SUB RSP,0x40; MOV RBX,R9; TEST R9,R9; JE; MOV R9,R8; MOV R8D,EDX. INFERENCE (from these bytes and veilnet.cpp's typedef): it takes four arguments: the canvas
//    system in RCX, a handle in EDX, the element key in R8 and a text pointer in R9, which it tests for null.
//
// What the callers read at each prologue is FACT; what an argument MEANS beyond its use in those bytes (the canvas, the element key, the
// link and parameter of a component event) is CAT.
//
// The three that the runtime or VeilNet detour (1, 3 and 4) have an entry that is a 5-byte jump when their owner's hook is installed
// (the one hook manager, ADR 0034, or Detours for 3): kAfterJump is the first instruction boundary at or after byte 5, from which the
// stock bytes stay in place under either, so a caller accepts the stock bytes or a jump followed by them.

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat::match_control::pause_effects {

inline constexpr std::uint64_t kImageBase = 0x140000000;

/// The bytes of a prologue a target is checked by: the first kPrologueBytes bytes of the function in the PE file.
inline constexpr std::size_t kPrologueBytes = 16;

inline constexpr std::uint8_t kJmpRel32Opcode = 0xE9;
inline constexpr std::size_t kJmpRel32Bytes = 5;

enum class Grade : std::uint8_t { kFact, kInferred, kCat };

struct Target {
  const char* name;
  std::uint64_t va;
  std::array<std::uint8_t, kPrologueBytes> prologue;
  std::size_t afterJump;  // the first instruction boundary at or after kJmpRel32Bytes: bytes from here on are never overwritten by a hook
};

inline constexpr Target kDispatchEvent = {
    "DispatchEventToSession",
    0x1401a9fe0,
    {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0x48},
    5,  // MOV [RSP+0x10],RBX is 5 bytes
};
inline constexpr Target kCaptureReset = {
    "CaptureReset",
    0x140d3f520,
    {0x48, 0x89, 0x5c, 0x24, 0x18, 0x89, 0x54, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b},
    5,  // MOV [RSP+0x18],RBX is 5 bytes
};
inline constexpr Target kDispatchComponent = {
    "DispatchComponentEvent",
    0x140510060,
    {0x48, 0x83, 0xec, 0x58, 0x48, 0x8b, 0x41, 0x58, 0x48, 0x89, 0x54, 0x24, 0x20, 0x48, 0x8d, 0x54},
    8,  // SUB RSP,0x58 (4 bytes) and MOV RAX,[RCX+0x58] (4 bytes): a Detours jump pads to byte 8
};
inline constexpr Target kSetText = {
    "CanvasSetText",
    0x14037d470,
    {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x49, 0x8b, 0xd9, 0x4d, 0x85, 0xc9, 0x74, 0x3f, 0x4d, 0x8b},
    6,  // PUSH RBX (2 bytes, with its REX prefix) and SUB RSP,0x40 (4 bytes)
};
inline constexpr std::array<Target, 4> kTargets = {kDispatchEvent, kCaptureReset, kDispatchComponent, kSetText};

// The capture system the capture tick keeps (veilnet.cpp g_capture_tick), read for each capture point. The first two are FACT (item 2
// above); the last three are CAT: veilnet.cpp ForEachCapturePoint reads them and this seam did not find them in the binary.
inline constexpr std::uint32_t kCaptureSparseTable = 0xd0;    // FACT: sparse table, 4-byte entries
inline constexpr std::uint32_t kCaptureVolumes = 0x100;       // FACT: the volume array, 0x50 bytes each
inline constexpr std::uint32_t kCaptureVolumeBytes = 0x50;      // FACT: LEA RDX,[RDX+RDX*4]; SHL RDX,4
inline constexpr std::uint32_t kCaptureDenseToSparse = 0xe0;  // CAT: u16 sparse index of each dense volume
inline constexpr std::uint32_t kCaptureCount = 0xfc;          // CAT: u16 count of volumes
inline constexpr std::uint32_t kCaptureGameSpace = 0x80;      // CAT: the game space DispatchComponentEvent is called with
inline constexpr std::uint32_t kCaptureComponentRefSlot = 0x1d8;  // CAT: vtable slot (system, out[2], handle) -> out
inline constexpr std::size_t kCaptureComponentRefWords = 2;   // CAT: the out array's length: {link, param}
inline constexpr std::uint32_t kSparseEntryBytes = 4;         // FACT: [RAX+RDX*4]
inline constexpr std::uint32_t kSparseGenerationOffset = 2;   // CAT: the u16 after the dense index; handle = sparse | generation << 16
inline constexpr std::uint32_t kHandleGenerationShift = 16;   // CAT
/// At most this many capture points are visited (veilnet.cpp `i < 16`): a limit of the port, not a record of the game (AGENTS.md
/// "Limit source": the reconstruction gives no value for it).
inline constexpr std::uint16_t kMaxCapturePoints = 16;

}  // namespace nevr_combat::match_control::pause_effects
