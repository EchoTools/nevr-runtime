// drone_follow_targets.h: the PC address and call shape of NRadEngine::NRadGame::CR15NetFollowPlayerCS::Update (R3, the drone
// follow update), read from echovr.exe before anything is built on it (S20). Each value says where it was read (ReVault project
// echovr, binary echovr.exe, image base 0x140000000) and its grade:
//   FACT: read directly from the bytes, the PE section table or the disassembly of the named address.
//   INFERRED: reasoned from reads; the basis is named.
//   NOT ESTABLISHED: not read; nothing may use it as a value until it is.
// The models are medigun/heal_bubble_update_targets.h and item_use/load_and_apply_item_targets.h. The ReVault names of the
// functions are FUN_140d65cb0 (this function), FUN_140d32680 (its registrar) and FUN_14011cba0 (the registrar's caller).
// The reconstructions this table rests on (ReVault project echovr, binary echovr.exe, node id and grade):
//   0x140d65cb0 CR15NetFollowPlayerCS::Update   node 100895207, H (claude-opus-5-5)
//   0x1404f3950 CncaGameSpace::GlobalClock      node 100895248, H (claude-sonnet-5-5): the clock fallback
//   0x140ce4f10 CR15NetFollowPlayerCS::Follow   node 100895250, M (claude-sonnet-5-5): the per-follower step
//   0x140105510 the space's hash lookup         node 100895249, H (claude-sonnet-5-5): the orbit target's refresh
//
// IDENTITY. That 0x140d65cb0 is CR15NetFollowPlayerCS::Update is FACT, read in the registrar FUN_140d32680 (11033 bytes), which
// registers each component's callbacks by name. The registration of this one is the run of instructions 0x140d33bf3..0x140d33c58
// (bytes read with revault_read_memory, and the rel32 of each LEA and of the CALL recomputed in the test):
//   0x140d33bf3  LEA RCX,[0x140d65cb0]            the callback (revault_search_instructions over all 1,041 binaries: this one LEA)
//   0x140d33c27  MOV ECX,0x7ffe ; MOV [RSP+0x30],CX    the seventh argument, the last phase
//   0x140d33c31  MOV [RSP+0x28],SI                the sixth argument, the first phase (SI is 0x6000, set by MOV ESI,0x6000 at 0x140d33a69)
//   0x140d33c36  LEA RCX,[0x141cb93f0]            the string "CR15NetFollowPlayerCS" (read: 43 52 31 35 ... 43 53 00)
//   0x140d33c3d  MOV [RSP+0x20],RCX               the fifth argument
//   0x140d33c42  LEA R9,[0x141713b20]             the string "Update" (read), the fourth argument
//   0x140d33c53  CALL 0x140506810                  FUN_140506810(game, lookup, &record, "Update", "CR15NetFollowPlayerCS", 0x6000, 0x7ffe, 0, 0)
//   The call shape on that line is INFERRED: the CALL, its target and the stores of the fourth to seventh arguments are read,
//   but the argument names and the two trailing zeros are not (they are R15, stored at [RSP+0x38] and [RSP+0x40] at
//   0x140d33c22 and 0x140d33c1c, and R15's value is not in the bytes read).
// The function is registered by name, so the class's vtable does not hold it. It is the only one of its kind: no other
// instruction in the project names it (section "Callers").
//
// INLINING. The body is 135 bytes with one loop and two calls: no split is needed. The PE exception table (.pdata) agrees with the
// extent (below), so the extent has two sources.
//
// FREQUENCY (ADR 0038). NOT ESTABLISHED. The registration proves an Update; it does not say how the component system dispatches
// the phase range. The tree's own comments (src/runtime/patch/dronemuzzle_rules.h) say "once a frame"; that is a statement of
// that file and is not measured here. A measurement is owed before any new hook sits on it.
//
// OWNER (ADR 0039): src/runtime/combat/bindings/follow_player_update.cpp, the function's one full replacement. Its install compares
// kPrologueBytes to kPrologueBoundary and both kCallSites before it writes, and takes the address from this table; combat.cpp logs
// the same address from kFollowUpdateRva. A second hook of this function would take the owner's: the owner is decided under ADR 0039,
// not by this table.
//
// THE QUEST TWIN (libr15.so 0x22496d4, read with revault_disassemble) was read for the names of the two callees (section
// "Callees") and compared for its read offsets (follow_player_update.cpp); this table holds no Quest value.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_drone {

// ---- Image and extent --------------------------------------------------------------------------------------------------
// FACT: echovr.exe image base.
inline constexpr std::uint64_t kFollowImageBase = 0x140000000;
// FACT: the function start, RVA 0xd65cb0 = VA 0x140d65cb0 (revault_function, revault_read_memory, revault_disassemble).
inline constexpr std::uint64_t kFollowUpdateRva = 0xd65cb0;
inline constexpr std::uint64_t kFollowUpdateVa = kFollowImageBase + kFollowUpdateRva;
// FACT: ReVault's size ("size: 135", 32 instructions).
inline constexpr std::size_t kFollowUpdateSize = 135;
// FACT: the one .pdata RUNTIME_FUNCTION entry, read at 0x14217e950 (revault_read_memory: b0 5c d6 00 | 37 5d d6 00 | 98 57 eb 01):
// begin RVA 0xd65cb0, end RVA 0xd65d37, unwind RVA 0x1eb5798. It is the one [data] xref to the function that is not code.
inline constexpr std::uint64_t kPdataEntryVa = 0x14217e950;
inline constexpr std::uint64_t kPdataEndRva = 0xd65d37;
inline constexpr std::uint64_t kPdataUnwindRva = 0x1eb5798;
// FACT: the RET is the last byte (revault_disassemble: `0x140d65d36: C3 RET`; 0xd65d36 is kPdataEndRva - 1).
inline constexpr std::uint64_t kRetRva = 0xd65d36;
inline constexpr std::uint8_t kRetOpcode = 0xc3;

// ---- Prologue ----------------------------------------------------------------------------------------------------------
// FACT: the first 16 bytes at 0x140d65cb0 (revault_read_memory), decoded against revault_disassemble:
//   +0 48 89 5c 24 10 MOV [RSP+0x10],RBX; +5 57 PUSH RDI; +6 48 83 ec 20 SUB RSP,0x20; +10 48 8b d9 MOV RBX,RCX;
//   +13 48 8b 89 80 00 00 00 MOV RCX,[RCX+0x80] (7 bytes, ends at +20: the 16th byte cuts it).
// No byte is a relative operand or an absolute address: all are register and [reg+disp] forms.
inline constexpr std::size_t kPrologueSize = 16;
// FACT: the instruction boundary a hook can cut at: MOV RBX,RCX ends at +13. A hook that overwrites bytes cuts here, not at
// kPrologueSize, which would split the MOV RCX,[RCX+0x80]. The 13 bytes are the four whole instructions of node 100895207's
// listing before that MOV (revault_disassemble of 0x140d65cb0: 0x140d65cb0, 0x140d65cb5, 0x140d65cb6, 0x140d65cba).
inline constexpr std::size_t kPrologueBoundary = 13;
inline constexpr std::array<std::uint8_t, kPrologueSize> kPrologueBytes = {
    0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x89,
};

// ---- Offsets the body reads (FACT: each is a displacement or SIB scale in a row of "Field reads" below) -------------------
// The component (this = RCX, kept in RBX).
inline constexpr std::size_t kSelfClockHolder = 0x80;       // MOV RCX,[RCX+0x80]: pointer to an object; that object's type is NOT ESTABLISHED
inline constexpr std::size_t kHolderClock = 0x10;           // MOV RAX,[RCX+0x10]: the clock pointer; null means the fallback callee is called
inline constexpr std::size_t kClockTime = 0x3c;             // MOV EAX,[RAX+0x3c]: a dword; its unit is NOT ESTABLISHED
inline constexpr std::size_t kSelfTimeStamp = 0x198;        // MOV [RBX+0x198],EAX: written on every call, before the loop
inline constexpr std::size_t kSelfCount = 0xf4;             // CMP DI,[RBX+0xf4]: the u16 loop bound (read twice: loop head and loop tail)
inline constexpr std::size_t kSelfCompactToSparse = 0xd8;   // MOV RAX,[RBX+0xd8]: u16 per compact index
inline constexpr std::size_t kSelfHandleMap = 0xc8;         // MOV RAX,[RBX+0xc8]: records indexed by that u16
inline constexpr std::size_t kCompactEntrySize = 2;         // the SIB scale 2 of MOVZX EDX,word [RAX+RCX*2]
inline constexpr std::size_t kHandleEntrySize = 4;          // the SIB scale 4 of MOVZX ECX,word [RAX+RDX*4+2]
inline constexpr std::size_t kHandleEntrySecondField = 2;   // the disp8 of that load: the u16 at +2 of a handle entry
// The 32-bit value passed to the per-follower step in EDX: two u16 stored on the stack.
inline constexpr std::size_t kPairFirstLocal = 0x30;        // MOV [RSP+0x30],DX: the compact index
inline constexpr std::size_t kPairSecondLocal = 0x32;       // MOV [RSP+0x32],CX: the u16 at +2 of its handle entry
// INFERRED (the loop body is the per-follower step and the bound is the count of follow components): kSelfCount counts followers.

// ---- Callees (FACT: the CALL sites and their rel32; the roles are graded on each) ---------------------------------------------
// The clock fallback, NRadEngine::CncaGameSpace::GlobalClock (ReVault node 100895248, grade H). FACT: `MOV RAX,[0x1420a00e8] ; RET`
// (8 bytes, 48 8b 05 91 c7 ba 01 c3, revault_read_memory; the RIP target is recomputed below and in the test). It does not read RCX.
// The name is INFERRED: the Quest twin of the update (libr15.so 0x22496d4, read with revault_disassemble) makes its fallback call at
// 0x2249704 to the PLT stub 0xfd4860, whose dynamic symbol is NRadEngine::CncaGameSpace::GlobalClock, after the same [this+0x80]+0x10
// null test; the PC update's fallback call (0x140d65ccd) is the same call. FACT: the global's address is in no mapped section of
// the file (revault_read_memory refuses it: .bss), so its value is set at run time and NOT ESTABLISHED.
inline constexpr std::uint64_t kCalleeClockFallback = 0x1404f3950;
inline constexpr std::uint64_t kClockFallbackGlobal = 0x1420a00e8;
inline constexpr std::size_t kClockFallbackSize = 8;
inline constexpr std::array<std::uint8_t, kClockFallbackSize> kCalleeClockFallbackBytes = {
    0x48, 0x8b, 0x05, 0x91, 0xc7, 0xba, 0x01,  // MOV RAX,qword ptr [rip+0x01bac791]
    0xc3,                                      // RET
};
// The per-follower step, NRadEngine::NRadGame::CR15NetFollowPlayerCS::Follow (ReVault node 100895250, grade M: every read, call and
// branch of its 210-instruction listing, the float order transcribed). FACT: called once per loop turn as (RCX this, EDX the pair),
// and it uses only DX (0x140ce4f41 MOVZX R8D,DX); 955 bytes; its one call site in the project (revault_search_instructions over
// all 1,041 binaries: this CALL; revault_xrefs adds one [data] row at 0x142179e44, INFERRED to be its .pdata entry). The name is
// INFERRED: the Quest twin's one loop call (libr15.so 0x2249744) goes to the PLT stub 0x1033660, whose dynamic symbol is
// NRadEngine::NRadGame::CR15NetFollowPlayerCS::Follow. ReVault's name BuildEntityCreatePacket has no support in the body.
inline constexpr std::uint64_t kCalleePerFollowerStep = 0x140ce4f10;
inline constexpr std::size_t kPerFollowerStepSize = 955;
// FACT (revault_read_memory of 0x140ce4f10, decoded against revault_disassemble): the first 16 bytes are five whole instructions,
// MOV RAX,RSP (3) ; MOV [RAX+0x8],RBX (4) ; MOV [RAX+0x10],RSI (4) ; MOV [RAX+0x18],RDI (4) ; PUSH RBP (1). The install checks them.
inline constexpr std::array<std::uint8_t, kPrologueSize> kCalleePerFollowerStepPrologue = {
    0x48, 0x8b, 0xc4,        // MOV RAX,RSP
    0x48, 0x89, 0x58, 0x08,  // MOV qword ptr [RAX+0x8],RBX
    0x48, 0x89, 0x70, 0x10,  // MOV qword ptr [RAX+0x10],RSI
    0x48, 0x89, 0x78, 0x18,  // MOV qword ptr [RAX+0x18],RDI
    0x55,                    // PUSH RBP
};

// The checks of the two callee tables, made by the compiler on every build that includes this header.
inline constexpr std::size_t kRipMovLength = 7;  // REX.W 8B /r with a disp32: 3 bytes of opcode and ModRM, 4 of displacement
inline constexpr std::size_t kRipDispAt = 3;
inline constexpr unsigned kBitsPerByte = 8;
constexpr std::uint64_t RipMovTarget(std::uint64_t at, const std::array<std::uint8_t, kClockFallbackSize>& bytes) {
  std::uint32_t disp = 0;
  for (std::size_t i = 0; i < sizeof disp; ++i) disp |= std::uint32_t{bytes[kRipDispAt + i]} << (kBitsPerByte * i);
  return at + kRipMovLength + static_cast<std::int32_t>(disp);
}
static_assert(RipMovTarget(kCalleeClockFallback, kCalleeClockFallbackBytes) == kClockFallbackGlobal,
              "GlobalClock's RIP-relative load names the global the table records");
static_assert(kCalleeClockFallbackBytes[kRipMovLength] == kRetOpcode, "GlobalClock returns right after its one load");
// The step's prologue: each instruction starts where the one before it ends, and the last ends at kPrologueSize.
inline constexpr std::size_t kStepSaveRbxAt = 3;
inline constexpr std::size_t kStepSaveRsiAt = 7;
inline constexpr std::size_t kStepSaveRdiAt = 11;
inline constexpr std::size_t kStepPushRbpAt = 15;
inline constexpr std::uint8_t kRexW = 0x48;
inline constexpr std::uint8_t kMovStoreOpcode = 0x89;
inline constexpr std::uint8_t kPushRbpOpcode = 0x55;
inline constexpr std::uint8_t kMovLoadOpcode = 0x8b;
inline constexpr std::uint8_t kModRmRaxRsp = 0xc4;  // mod 11, reg RAX, r/m RSP
static_assert(kCalleePerFollowerStepPrologue[0] == kRexW && kCalleePerFollowerStepPrologue[1] == kMovLoadOpcode &&
                  kCalleePerFollowerStepPrologue[2] == kModRmRaxRsp,
              "the step starts MOV RAX,RSP");
static_assert(kCalleePerFollowerStepPrologue[kStepSaveRbxAt] == kRexW &&
                  kCalleePerFollowerStepPrologue[kStepSaveRbxAt + 1] == kMovStoreOpcode &&
                  kCalleePerFollowerStepPrologue[kStepSaveRsiAt] == kRexW &&
                  kCalleePerFollowerStepPrologue[kStepSaveRsiAt + 1] == kMovStoreOpcode &&
                  kCalleePerFollowerStepPrologue[kStepSaveRdiAt] == kRexW &&
                  kCalleePerFollowerStepPrologue[kStepSaveRdiAt + 1] == kMovStoreOpcode,
              "the three saves are REX.W MOV stores at their starts");
static_assert(kCalleePerFollowerStepPrologue[kStepPushRbpAt] == kPushRbpOpcode && kStepPushRbpAt + 1 == kPrologueSize,
              "PUSH RBP is the last whole instruction of the 16 bytes");
// Each save is MOV [RAX+disp8],reg: ModRM mod 01 (a disp8 follows), r/m RAX, reg the register saved (RBX 3, RSI 6, RDI 7), and the
// disp8 its 8-byte home slot above the return address (slots 1, 2, 3). The ModRM and the disp8 are encoded here from those fields.
inline constexpr unsigned kModDisp8 = 1;
inline constexpr unsigned kModShift = 6;
inline constexpr unsigned kRegShift = 3;
inline constexpr unsigned kRmRax = 0;
inline constexpr unsigned kRegRbx = 3;
inline constexpr unsigned kRegRsi = 6;
inline constexpr unsigned kRegRdi = 7;
inline constexpr unsigned kHomeSlotBytes = 8;
inline constexpr std::size_t kSaveModRmOffset = 2;  // REX.W, opcode, ModRM, disp8
inline constexpr std::size_t kSaveDispOffset = 3;
constexpr bool IsHomeSave(std::size_t at, unsigned reg, unsigned slot) {
  return kCalleePerFollowerStepPrologue[at + kSaveModRmOffset] == ((kModDisp8 << kModShift) | (reg << kRegShift) | kRmRax) &&
         kCalleePerFollowerStepPrologue[at + kSaveDispOffset] == slot * kHomeSlotBytes;
}
inline constexpr unsigned kSlotRbx = 1;
inline constexpr unsigned kSlotRsi = 2;
inline constexpr unsigned kSlotRdi = 3;
static_assert(IsHomeSave(kStepSaveRbxAt, kRegRbx, kSlotRbx) && IsHomeSave(kStepSaveRsiAt, kRegRsi, kSlotRsi) &&
                  IsHomeSave(kStepSaveRdiAt, kRegRdi, kSlotRdi),
              "the three saves store RBX, RSI and RDI to the home slots at RAX+0x8, +0x10 and +0x18");

// The orbit target the per-follower step reads with no check. FACT (revault_disassemble of 0x140ce4f10, R15 = this): 0x140ce4f83
// `49 8b 9f 40 01 00 00` MOV RBX,[R15+0x140], then 0x140ce4f9d MOV RCX,RBX and 0x140ce4fa0 CALL 0x140742aa0 (ReVault's
// GetCurrentTransform), with R8D = [R15+0x190] (0x140ce4f92). Nothing between the load and the call tests RBX, and RBX is
// callee-saved across the CNodeRef::Lock call between them (0x140ce4f8d). FACT (revault_disassemble and revault_read_memory of
// 0x140742aa0): its first three instructions touch only RSP, RBX and RDI, and its fourth, 0x140742aaa `48 8b 81 c8 00 00 00`
// MOV RAX,[RCX+0xc8], is its first read through RCX. So a null +0x140 faults at echovr+0x742aaa reading address 0xc8. A stale
// non-null +0x140 is read at +0xc8 there too, and faults there only if that page is unmapped; the listing alone cannot tell the two
// apart (a dump's access address can: 0xc8 is the null case). The step reads +0x140 again at 0x140ce4fa5 and dereferences it at
// 0x140ce501c (MOV RAX,[RBX+0xc8]), also unchecked (node 100895250). The replacement (bindings/follow_player_update.cpp) refreshes
// the target every frame from the lookup below and skips the step while it is 0: that removes the null case. Whether it removes a
// stale case rests on the space's table dropping a nav's entry when the nav goes, which is NOT ESTABLISHED (not read).
// INFERRED: +0x140 is a body system and +0x190 the followed player's index; only the read is FACT.
inline constexpr std::size_t kSelfTargetBodySystem = 0x140;
inline constexpr std::size_t kSelfTargetIndex = 0x190;
inline constexpr std::uint64_t kTargetBodySystemReadSite = 0x140ce4f83;
inline constexpr std::array<std::uint8_t, 7> kTargetBodySystemRead = {0x49, 0x8b, 0x9f, 0x40, 0x01, 0x00, 0x00};  // MOV RBX,[R15+0x140]

// ---- The orbit target's lookup (defect 14, #2978) ----------------------------------------------------------------------------------
// FACT (revault_disassemble of FUN_140d00130, the component's init): 0x140d00146 MOV RCX,[RBX+0x80] takes the space from the
// component; 0x140d0014d-0x140d00158 read the hash from the 8-byte cell kPlayerNavHashCell (LEA RDX,[0x1416d0e6f] ; AND RDX,-8 ;
// MOV RDX,[RDX]); 0x140d0015b CALLs kCalleeLookup; 0x140d0016e MOV [RBX+0x140],RAX stores the result, unchecked. Nothing in the
// update (kFollowUpdateVa) writes kSelfTargetBodySystem: it is written once, here, and the replacement refreshes it every frame.
inline constexpr std::uint64_t kInitLookupCallSite = 0x140d0015b;
inline constexpr std::uint64_t kPlayerNavHashCell = 0x1416d0e68;
// FACT (revault_disassemble of 0x140105510, 48 instructions; ReVault node 100895249, grade H): RCX = the space (MOV RDI,RCX), RDX = the
// hash (MOV RBX,RDX). The table is 16-byte (key, value) pairs at [space+0x420], its count at [space+0x450]. When bit 0 of
// [space+0x458] is set the lookup first sorts the table (CALL 0x1400d1660, ReVault's CSortedArray::Sort) and clears the bit, so a
// call can write the space. A signed binary search by the hash returns the value stored after the matched key (MOV RAX,[R10+RAX*8+8]
// at 0x1401055ad); a count of 0 or no match falls to 0x140105598, XOR EAX,EAX, and returns 0. The prologue below is checked at
// install.
inline constexpr std::uint64_t kCalleeLookup = 0x140105510;
inline constexpr std::array<std::uint8_t, kPrologueSize> kCalleeLookupPrologue = {
    0x48, 0x89, 0x5c, 0x24, 0x10,  // MOV qword ptr [RSP+0x10],RBX
    0x57,                          // PUSH RDI
    0x48, 0x83, 0xec, 0x20,        // SUB RSP,0x20
    0x48, 0x8b, 0xda,              // MOV RBX,RDX
    0x48, 0x8b, 0xf9,              // MOV RDI,RCX
};

// The two CALL sites. FACT: each five-byte E8 rel32 was read; site + 5 + rel32 equals the callee (the test recomputes it).
struct CallSite {
  std::uint64_t site;
  std::array<std::uint8_t, 5> bytes;
  std::uint64_t callee;
};
inline constexpr std::size_t kCallSiteCount = 2;
inline constexpr std::array<CallSite, kCallSiteCount> kCallSites = {{
    {0x140d65ccd, {0xe8, 0x7e, 0xdc, 0x78, 0xff}, kCalleeClockFallback},
    {0x140d65d1b, {0xe8, 0xf0, 0xf1, 0xf7, 0xff}, kCalleePerFollowerStep},
}};

// ---- Callers (FACT: the project's instructions and xrefs, read in ReVault) ----------------------------------------------------
// No CALL reaches the function: revault_search_instructions for 0x140d65cb0 over all 1,041 binaries returns one instruction, the
// registration LEA. revault_xrefs 'to' returns four [data] rows: 0x140d33bf3 (that LEA), 0x14217e950 (.pdata) and two at
// 0x140d33bfa and 0x140d33c0e, which lie inside the stores that follow the LEA (not instruction starts of an LEA): their role is
// NOT ESTABLISHED and no value rests on them.
inline constexpr std::uint64_t kRegistrationLeaSite = 0x140d33bf3;
inline constexpr std::array<std::uint8_t, 7> kRegistrationLea = {0x48, 0x8d, 0x0d, 0xb6, 0x20, 0x03, 0x00};  // LEA RCX,[rip+0x320b6]
inline constexpr std::uint64_t kClassNameLeaSite = 0x140d33c36;
inline constexpr std::array<std::uint8_t, 7> kClassNameLea = {0x48, 0x8d, 0x0d, 0xb3, 0x57, 0xf8, 0x00};    // LEA RCX,[rip+0xf857b3]
inline constexpr std::uint64_t kClassNameString = 0x141cb93f0;
inline constexpr std::uint64_t kUpdateNameLeaSite = 0x140d33c42;
inline constexpr std::array<std::uint8_t, 7> kUpdateNameLea = {0x4c, 0x8d, 0x0d, 0xd7, 0xfe, 0x9d, 0x00};   // LEA R9,[rip+0x9dfed7]
inline constexpr std::uint64_t kUpdateNameString = 0x141713b20;
inline constexpr std::uint64_t kRegistrar = 0x140d32680;       // ReVault FUN_140d32680, 11033 bytes
inline constexpr std::uint64_t kRegisterCallSite = 0x140d33c53;
inline constexpr std::array<std::uint8_t, 5> kRegisterCall = {0xe8, 0xb8, 0x2b, 0x7d, 0xff};               // CALL 0x140506810
inline constexpr std::uint64_t kRegisterFunction = 0x140506810;
inline constexpr std::uint64_t kLastPhaseSite = 0x140d33c27;
inline constexpr std::array<std::uint8_t, 5> kLastPhaseMov = {0xb9, 0xfe, 0x7f, 0x00, 0x00};               // MOV ECX,0x7ffe
inline constexpr std::uint16_t kRegistrationLastPhase = 0x7ffe;
inline constexpr std::uint16_t kRegistrationFirstPhase = 0x6000;  // INFERRED: SI at 0x140d33c31 holds the value of MOV ESI,0x6000 at 0x140d33a69 and the decompilation reads it as the sixth argument; not a per-instruction proof
// The registrar's one caller (revault_callers): FUN_14011cba0, whose last instruction is a tail JMP to the registrar.
inline constexpr std::uint64_t kRegistrarCaller = 0x14011cba0;
inline constexpr std::uint64_t kRegistrarJmpSite = 0x14011cbb9;
inline constexpr std::array<std::uint8_t, 5> kRegistrarJmp = {0xe9, 0xc2, 0x5a, 0xc1, 0x00};              // JMP 0x140d32680

// ---- Field reads ---------------------------------------------------------------------------------------------------------------
// Each row is one instruction the body executes: its bytes as the PE file holds them, the position and width of the field the row
// reads (a displacement or an immediate), and the named constant the field must equal. The longest row is 7 bytes.
inline constexpr std::size_t kMaxInstructionBytes = 7;
struct FieldRead {
  std::uint64_t va;
  std::uint8_t length;
  std::array<std::uint8_t, kMaxInstructionBytes> bytes;
  std::uint8_t fieldAt;
  std::uint8_t fieldLength;
  std::uint64_t expected;
};
inline constexpr std::size_t kFieldReadCount = 12;
inline constexpr std::array<FieldRead, kFieldReadCount> kFieldReads = {{
    {0x140d65cbd, 7, {0x48, 0x8b, 0x89, 0x80, 0x00, 0x00, 0x00}, 3, 4, kSelfClockHolder},     // MOV RCX,[RCX+0x80]
    {0x140d65cc4, 4, {0x48, 0x8b, 0x41, 0x10, 0x00, 0x00, 0x00}, 3, 1, kHolderClock},        // MOV RAX,[RCX+0x10]
    {0x140d65cd2, 3, {0x8b, 0x40, 0x3c, 0x00, 0x00, 0x00, 0x00}, 2, 1, kClockTime},           // MOV EAX,[RAX+0x3c]
    {0x140d65cd7, 6, {0x89, 0x83, 0x98, 0x01, 0x00, 0x00, 0x00}, 2, 4, kSelfTimeStamp},       // MOV [RBX+0x198],EAX
    {0x140d65cdd, 7, {0x66, 0x3b, 0xbb, 0xf4, 0x00, 0x00, 0x00}, 3, 4, kSelfCount},           // CMP DI,[RBX+0xf4]
    {0x140d65cf0, 7, {0x48, 0x8b, 0x83, 0xd8, 0x00, 0x00, 0x00}, 3, 4, kSelfCompactToSparse}, // MOV RAX,[RBX+0xd8]
    {0x140d65cfe, 7, {0x48, 0x8b, 0x83, 0xc8, 0x00, 0x00, 0x00}, 3, 4, kSelfHandleMap},       // MOV RAX,[RBX+0xc8]
    {0x140d65d05, 5, {0x66, 0x89, 0x54, 0x24, 0x30, 0x00, 0x00}, 4, 1, kPairFirstLocal},      // MOV [RSP+0x30],DX
    {0x140d65d0a, 5, {0x0f, 0xb7, 0x4c, 0x90, 0x02, 0x00, 0x00}, 4, 1, kHandleEntrySecondField},  // MOVZX ECX,word [RAX+RDX*4+2]
    {0x140d65d0f, 5, {0x66, 0x89, 0x4c, 0x24, 0x32, 0x00, 0x00}, 4, 1, kPairSecondLocal},     // MOV [RSP+0x32],CX
    {0x140d65d17, 4, {0x8b, 0x54, 0x24, 0x30, 0x00, 0x00, 0x00}, 3, 1, kPairFirstLocal},      // MOV EDX,[RSP+0x30]
    {0x140d65d23, 7, {0x66, 0x3b, 0xbb, 0xf4, 0x00, 0x00, 0x00}, 3, 4, kSelfCount},           // CMP DI,[RBX+0xf4] (loop tail)
}};

// The two SIB scales. FACT: the scale is the top two bits of the SIB byte at sibAt (scale = 1 << (byte >> 6)).
struct ScaleRead {
  std::uint64_t va;
  std::uint8_t length;
  std::array<std::uint8_t, kMaxInstructionBytes> bytes;
  std::uint8_t sibAt;
  std::uint64_t expectedScale;
};
inline constexpr std::size_t kScaleReadCount = 2;
inline constexpr std::array<ScaleRead, kScaleReadCount> kScaleReads = {{
    {0x140d65cfa, 4, {0x0f, 0xb7, 0x14, 0x48, 0x00, 0x00, 0x00}, 3, kCompactEntrySize},  // MOVZX EDX,word [RAX+RCX*2]
    {0x140d65d0a, 5, {0x0f, 0xb7, 0x4c, 0x90, 0x02, 0x00, 0x00}, 3, kHandleEntrySize},   // MOVZX ECX,word [RAX+RDX*4+2]
}};

}  // namespace nevr_combat_drone
