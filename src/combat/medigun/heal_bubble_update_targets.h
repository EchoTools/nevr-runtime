// heal_bubble_update_targets.h: the PC address and call shape of NRadEngine::NRadGame::CR15NetHealBubbleCS::Update, read
// from echovr.exe before anything is built on it (S32e, "R9"). Each value says where it was read (ReVault project echovr,
// binary echovr.exe, image base 0x140000000) and its grade:
//   FACT: read directly from the bytes, the PE section table or the disassembly of the named address.
//   INFERRED: reasoned from reads; the basis is named.
//   NOT ESTABLISHED: not read; nothing may use it as a value until it is.
// The model is medigun_targets.h (S30). The Quest twin is named where it is cited; its body is not built in this slice.
//
// IDENTITY (SKILL nevr-reconstruct, step 2). The Quest body is src/reconstruction/r15/cr15_net_heal_bubble_cs_update.cpp at
// nevr-giveyouup b45e3bef18 (read whole, 260 lines). ReVault names the Quest function `Update`, demangled
// `NRadEngine::NRadGame::CR15NetHealBubbleCS::Update()`, 692 bytes at libr15.so 0x225a0e8 (FACT, revault_function). The PC
// function matches it on six independent points, each read in the PC disassembly (section "Matches" below): the loop over
// m_count (+0xf4) records of 0x6c0 bytes at +0xf8; the dirty flag at +0x660 sending the param update; the inlined IsBubbleDead
// (the virtual IsComponentValid at slot 0x1c8, which is 0x1d0 on Quest, and the record and owner flag tests); the status word
// at +0x54 gating the update; the ParamUpdate message field order (+0x48, +0x4c, +0x3c, +0x40, +0x30, +0x34, +0x38); and the
// three calls in order (UpdateActiveHealBubble with the handle and the clock delta, the current-timer add and compare against
// +0x34, and DeactivateHealBubbleLocally with send-event 1). The ReVault name of the PC function is `FUN_140d66310` (FACT);
// it is not renamed here (ReVault is read-only for this seam).
//
// INLINING (SKILL nevr-reconstruct, step 3). The Quest body is 692 bytes and the PC body 709 bytes. Both make the same six
// calls (GetNetGame, GetAuthorityPeer, Broadcast, GlobalClock, UpdateActiveHealBubble, DeactivateHealBubbleLocally) and inline
// IsBubbleDead the same way, so one PC function covers the whole body: no split is needed.
//
// The function is not called by any CALL instruction in the project. It is registered as a component's Update by
// FUN_140d32680 (section "Callers"). Its per-frame frequency is NOT ESTABLISHED: the registration proves it is an
// Update, not how the component system dispatches it. An ADR 0038 measurement is owed before any hook sits on it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_medigun {

// ---- Image and extent --------------------------------------------------------------------------------------------------
// FACT: echovr.exe image base (AGENTS.md; the RVA of every PC VA below is the VA minus this base).
inline constexpr std::uint64_t kImageBase = 0x140000000;
// FACT: the function start, RVA 0xd66310 = VA 0x140d66310 (revault_function, revault_read_memory, revault_disassemble).
inline constexpr std::uint64_t kHealBubbleUpdateRva = 0xd66310;
inline constexpr std::uint64_t kHealBubbleUpdateVa = kImageBase + kHealBubbleUpdateRva;
// FACT: ReVault's size (revault_function: "size: 709"). The PE exception table agrees with it (below), so the extent is proven
// by two sources, not only by ReVault's own reading of the listing.
inline constexpr std::size_t kHealBubbleUpdateSize = 709;
// FACT: the .pdata RUNTIME_FUNCTION entries of the function, read from the PE file at 0x14217e9a4..0x14217e9c8 (revault_read_memory;
// the image's exception directory). The function is three pieces, which tile [kHealBubbleUpdateRva, kPdataEndRva):
//   [0xd66310, 0xd66337) unwind 0x1f83a74; [0xd66337, 0xd665c8) unwind 0x1f83a84; [0xd665c8, 0xd665d5) unwind 0x1f83aac.
inline constexpr std::uint64_t kPdataSplitA = 0xd66337;
inline constexpr std::uint64_t kPdataSplitB = 0xd665c8;
inline constexpr std::uint64_t kPdataEndRva = 0xd665d5;
// FACT: the disassembly (revault_disassemble, 0x140d66310) has `0x140d66331: 0F 83 91 02 00 00 JNC 0x140d665c8`, six bytes. It
// ends at 0x140d66337 (kPdataSplitA) and jumps to 0x140d665c8 (kPdataSplitB): the split is the end of the jump that leaves piece 0.
inline constexpr std::uint64_t kSplitJncRva = 0xd66331;
inline constexpr std::uint8_t kSplitJncLength = 6;
inline constexpr std::uint64_t kSplitJncTargetRva = 0xd665c8;
// FACT: the RET is the last byte of the extent (revault_disassemble: `0x140d665d4: C3 RET`; 0xd665d4 is kPdataEndRva - 1).
inline constexpr std::uint64_t kRetRva = 0xd665d4;
inline constexpr std::uint8_t kRetOpcode = 0xc3;

// ---- Prologue ----------------------------------------------------------------------------------------------------------
// FACT: the first 16 bytes at 0x140d66310 (revault_read_memory; each instruction decodes as revault_disassemble lists it):
//   +0 48 8b c4 MOV RAX,RSP; +3 55 PUSH RBP; +4 41 54 PUSH R12; +6 41 56 PUSH R14; +8 48 81 ec a0 00 00 00 SUB RSP,0xa0;
//   +15 45 33 e4 XOR R12D,R12D (the 16th byte is the first byte of that instruction).
// No byte is a relative operand or an absolute address: all are register and [reg+disp] forms, so they are the same bytes in
// any copy of this build (the S48e reading of the same shape).
inline constexpr std::size_t kPrologueSize = 16;
// FACT: the instruction boundary the prologue can be cut at: SUB RSP,imm32 ends at +15 (0x140d6631f is XOR R12D). A hook that
// overwrites bytes must cut here, not at kPrologueSize, which would split the XOR.
inline constexpr std::size_t kPrologueBoundary = 15;
inline constexpr std::array<std::uint8_t, kPrologueSize> kPrologueBytes = {
    0x48, 0x8b, 0xc4, 0x55, 0x41, 0x54, 0x41, 0x56, 0x48, 0x81, 0xec, 0xa0, 0x00, 0x00, 0x00, 0x45,
};

// ---- The PC system, its records, and the CI layout the body reads --------------------------------------------------------
// The bubble system (this = rcx): FACT offsets read from the instructions named in "Field reads" below.
inline constexpr std::size_t kCsGameSpace = 0x80;         // MOV R9,[RBP+0x80]: m_gamespace (CncaGameSpace*)
inline constexpr std::size_t kCsOwners = 0xb8;            // MOV RAX,[RBP+0xb8]: pointer to a pointer to the owner table
inline constexpr std::size_t kCsCompactToSparse = 0xd8;   // MOV RAX,[RBP+0xd8]: u16 per compact index -> sparse index
inline constexpr std::size_t kCsCount = 0xf4;             // CMP R12W,[RCX+0xf4] at 0x140d66329: the record count (u16)
inline constexpr std::size_t kSystemHandleMap = 0xc8;     // the handle map (SHandleEntry: slot u16, generation u16); FACT on both systems
inline constexpr std::size_t kSystemRecords = 0xf8;       // the record array (the bubble CI, and the netactor system's records)
inline constexpr std::size_t kHandleEntrySize = 4;        // FACT: the map scale 4 (SIB 0x88 in MOVZX ECX,word [RAX+RCX*4])
inline constexpr std::size_t kCompactEntrySize = 2;       // FACT: the compact-to-sparse scale 2 (SIB 0x78 in MOVZX EDX,word [RAX+R15*2])
inline constexpr std::size_t kOwnerRecordStride = 0x48;   // FACT: LEA RDX,[RAX+RAX*8] then [RCX+RDX*8]: 9*8 = 0x48 (owner GUID at +0)

// The game space (the value at this+0x80): FACT offsets.
inline constexpr std::size_t kGameSpaceGame = 0x08;       // MOV RCX,[R9+0x8]: the game (CR15Game*) for GetNetGameFromContext
inline constexpr std::size_t kGameSpaceClock = 0x10;      // MOV RAX,[RCX+0x10]: the clock; null means GlobalClock() is called
inline constexpr std::size_t kGameSpaceId = 0x58;         // MOV RAX,[R9+0x58]: the gamespace id the message carries
inline constexpr std::size_t kClockTimedelta = 0x3c;      // MOVSS XMM6,[RAX+0x3c]: float timedelta

// The bubble record (CI), stride kCiStride (FACT: IMUL RSI,R15,0x6c0 at 0x140d66359; the size static_assert is in the Quest's
// comment and in sdk-free form in the test).
inline constexpr std::size_t kCiStride = 0x6c0;
inline constexpr std::size_t kCiNetActorSystem = 0x10;    // the netactor's system pointer (the handle view's cs)
inline constexpr std::size_t kCiNetActorHandle = 0x18;    // the netactor's handle index (u16)
inline constexpr std::size_t kCiDamageableSystem = 0x20;  // the damageable's system pointer
inline constexpr std::size_t kCiDamageableHandle = 0x28;  // the damageable's handle index (u16)
inline constexpr std::size_t kCiHealAmount = 0x30;        // MOVSS XMM0,[RSI+0x30]: healamount
inline constexpr std::size_t kCiHealDuration = 0x34;      // MOVSS XMM1,[RSI+0x34]: healduration; also the timer's compare
inline constexpr std::size_t kCiHealRadius = 0x38;        // healradius
inline constexpr std::size_t kCiSelfHealMult = 0x3c;      // selfhealmult
inline constexpr std::size_t kCiMaxHealAmount = 0x40;     // maxhealamount
inline constexpr std::size_t kCiMinHealAmount = 0x48;     // minhealamount
inline constexpr std::size_t kCiTimeToMaxHeal = 0x4c;     // timetomaxheal
inline constexpr std::size_t kCiCurrentTimer = 0x50;      // ADDSS XMM6,[RSI+0x50]; stored back at +0x50
inline constexpr std::size_t kCiStatus = 0x54;            // CMP dword [RSI+0x54],R12D: the active flag (0 = inactive)
inline constexpr std::size_t kCiParamsDirty = 0x660;      // CMP byte [RSI+0x660],R12B: the dirty flag, cleared before the send
inline constexpr std::size_t kCiOwner = 0x662;            // MOVZX EAX,word [RSI+0x662]: the owner index (u16)
inline constexpr std::uint64_t kHandleIndexNone = 0xffff; // FACT: MOV R13D,0xffff at 0x140d6633f (a row below); CMP AX,R13W at 0x140d663d0

// The netactor record (the netactor system's records): stride and the GUID offset, FACT from 0x140d663f8..0x140d663fc.
// The stride is the two SIB scales of those instructions: LEA RDX,[RCX+RCX*2] (3 units) then the load at scale 8: 3 * 8 = 0x18.
inline constexpr std::size_t kNetActorRecordStride = 0x18;
inline constexpr std::size_t kNetActorGuid = 0x08;          // the GUID the ParamUpdate's netactor field receives (the load's disp)
inline constexpr std::array<std::uint8_t, 4> kNetActorLea = {0x48, 0x8d, 0x14, 0x49};            // LEA RDX,[RCX+RCX*2] at 0x140d663f8
inline constexpr std::array<std::uint8_t, 5> kNetActorLoad = {0x48, 0x8b, 0x44, 0xd0, 0x08};    // MOV RAX,[RAX+RDX*8+8] at 0x140d663fc

// The damageable system (h.cs of the damageable handle, read in IsDead): FACT offsets.
inline constexpr std::size_t kDamOwners = 0xc0;             // MOV RDX,[RDX+0xc0]: its owner table pointer
// FACT: MOV RAX,[RDX+0xd0] at 0x140d664fb names the compact table; the table is read with SCALE 4 (MOVZX ECX,word [RAX+RCX*4] at
// 0x140d66502), so each entry is 4 bytes and the u16 index is read at the start of its entry.
inline constexpr std::size_t kDamCompact = 0xd0;
inline constexpr std::size_t kDamData = 0x100;              // ADD RAX,[RDX+0x100]: its record array
inline constexpr std::size_t kDamRecordStride = 0xb8;       // IMUL RAX,RCX,0xb8
inline constexpr std::size_t kDamRecordFlagsOffset = 0x02;  // TEST byte [RAX+2],4: the live flag byte
inline constexpr std::uint8_t kDamLiveMask = 0x04;          // the bit that must be set for IsDead to look further
inline constexpr std::size_t kDamOwnerStride = 0x38;        // IMUL RCX,RAX,0x38: its owner record stride
inline constexpr std::size_t kDamOwnerFlagOffset = 0x18;    // TEST byte [RAX+RCX+0x18],0x40: the owner's flag byte
inline constexpr std::uint8_t kDamOwnerFlagMask = 0x40;     // the bit that marks the owner alive (IsDead returns true when clear)
// The virtual IsComponentValid on the damageable system: CALL qword [RAX+0x1c8] at 0x140d664e9 (a row below). FACT slot; PC only.
inline constexpr std::size_t kVtableIsComponentValidSlot = 0x1c8;

// The message the update broadcasts: the stack layout is the caller's own frame, so the struct layout is INFERRED from the Quest
// SR15NetHealBubbleParamUpdate field order (minheal, timetomax, selfheal, maxheal, healamount, healduration, healradius).
// FACT: the bytes that the PC stores at [RSP+0x30]..[RSP+0x60] read the CI fields above in that order, and the gamespace id (+0x58)
// and owner (the owner table at +0xb8 indexed by the owner word) fill the first two words.

// ---- Callees (FACT: the CALL sites and their rel32; the names are INFERRED, see each grade) -------------------------------
inline constexpr std::uint64_t kCalleeGetNetGameFromContext = 0x140113a90;  // FACT: ReVault name GetNetGameFromContext
inline constexpr std::uint64_t kCalleeGetAuthorityPeer = 0x1401ab5c0;       // INFERRED: the netgame's peer accessor (the Quest
                                                                            // source's netgame->Server()); ReVault's name is GetAuthorityPeer
inline constexpr std::uint64_t kCalleeBroadcast = 0x140c5b510;              // INFERRED: netgame->Broadcast<ParamUpdate>(msg, null, 0, peer, flags)
                                                                            // (args: RCX netgame, RDX msg, R8 0, R9 0, [RSP+0x20] peer value, [RSP+0x28] flags)
inline constexpr std::uint64_t kCalleeGlobalClock = 0x1404f3950;            // INFERRED: CncaGameSpace::GlobalClock (ReVault name "get"), this = gamespace
inline constexpr std::uint64_t kCalleeUpdateActiveHealBubble = 0x140d6d1d0; // INFERRED: UpdateActiveHealBubble(this, handle, dt):
                                                                            // RCX this, EDX handle, XMM2 dt (ReVault name fcn.140d6d1d0)
inline constexpr std::uint64_t kCalleeDeactivateHealBubbleLocally = 0x140cc0d00;  // INFERRED: DeactivateHealBubbleLocally(this, handle,
                                                                            // sendevent): RCX this, EDX handle, R8 1. ReVault names it ProcessDamageEvent
                                                                            // (a reconstructed row, confidence M, description: a damage event). The body
                                                                            // writes status 0 to +0x54 (FACT, 0x140cc0d4b) and the Quest exports
                                                                            // CR15NetHealBubbleCS::DeactivateHealBubbleLocally(SCompactPoolHandle, unsigned int)
                                                                            // (libr15.so string 0xa92e33). The ReVault name is a finding, not a basis.

// The six CALL sites, in address order. FACT: each five-byte E8 rel32 was read; site + 5 + rel32 equals the callee (the test ties
// it). The bytes are the instruction as the PE file has it.
struct CallSite {
  std::uint64_t site;
  std::array<std::uint8_t, 5> bytes;
  std::uint64_t callee;
};
inline constexpr std::size_t kCallSiteCount = 6;
inline constexpr std::array<CallSite, kCallSiteCount> kCallSites = {{
    {0x140d66457, {0xe8, 0x34, 0xd6, 0x3a, 0xff}, kCalleeGetNetGameFromContext},
    {0x140d66471, {0xe8, 0x4a, 0x51, 0x44, 0xff}, kCalleeGetAuthorityPeer},
    {0x140d66491, {0xe8, 0x7a, 0x50, 0xef, 0xff}, kCalleeBroadcast},
    {0x140d6654b, {0xe8, 0x00, 0xd4, 0x78, 0xff}, kCalleeGlobalClock},
    {0x140d66564, {0xe8, 0x67, 0x6c, 0x00, 0x00}, kCalleeUpdateActiveHealBubble},
    {0x140d66584, {0xe8, 0x77, 0xa7, 0xf5, 0xff}, kCalleeDeactivateHealBubbleLocally},
}};

// ---- Callers (FACT: the project's instructions and xrefs, read in ReVault) -------------------------------------------------
// The function has NO direct CALL in the project: revault_search_instructions for 0x140d66310 over all 1,041 binaries returns one
// instruction, the registration LEA below; revault_xrefs 'to' returns six [data] references (four into the registration and
// pdata area, two more in the function-table area at 0x141f83aa0 and 0x141f83ab0 whose role is NOT ESTABLISHED).
// The registration: FUN_140d32680 (size 11033) looks up components by hash and registers Update functions with the component
// system (INFERRED from the call shape: fcn.140506810 with the string argument "CR15NetVarCS" for the Update it registers at
// the top of the function). Its registration of this component: LEA RCX,[rip+0x32f2f] at kRegistrationSite, and the class-name
// string 0x141cb9270 (CR15NetHealBubbleCS) is named by the LEA at kClassNameLeaSite.
// The reach of FUN_140d32680: a tail JMP (E9 rel32) at kCallerSite, 0x19 bytes into the function that starts at kRegistrarCaller
// (bytes 40 53 48 83 ec 20 read at 0x14011cba0). The JMP is a tail jump, not a CALL, so no return address is pushed for it.
// The start is INFERRED: ReVault names that function FUN_14011cba0, and the JMP's offset from it is the FACT the test pins.
inline constexpr std::uint64_t kRegistrationSite = 0x140d333da;
inline constexpr std::array<std::uint8_t, 7> kRegistrationLea = {0x48, 0x8d, 0x0d, 0x2f, 0x2f, 0x03, 0x00};
inline constexpr std::uint64_t kRegistrar = 0x140d32680;
inline constexpr std::size_t kRegistrarSize = 11033;
inline constexpr std::uint64_t kRegistrarCaller = 0x14011cba0;   // INFERRED start of the caller (see above)
inline constexpr std::uint64_t kCallerSite = 0x14011cbb9;         // FACT: the E9 below
inline constexpr std::array<std::uint8_t, 5> kCallerJmp = {0xe9, 0xc2, 0x5a, 0xc1, 0x00};  // JMP 0x140d32680 (rel32 0x00c15ac2)
inline constexpr std::uint64_t kClassNameLeaSite = 0x140d3341e;
inline constexpr std::array<std::uint8_t, 7> kClassNameLea = {0x48, 0x8d, 0x0d, 0x4b, 0x5e, 0xf8, 0x00};  // LEA RCX,[rip+disp32]
inline constexpr std::uint64_t kClassNameString = 0x141cb9270;

// The message's default literal and the Broadcast flags, each read by a RIP-relative load (FACT). The literal's 16 bytes at
// 0x1416cd9f0 are ff*16: MOVDQA XMM0 loads them at 0x140d6637b, and the MOVDQU store to [RSP+0x30] is at 0x140d663a1 (both halves
// are overwritten by the gamespace id and owner stores, so the literal reaches no field). The flags argument to Broadcast is the
// 8-byte value at 0x141ccfb90 (FACT: the file holds ff*8; the runtime value is NOT ESTABLISHED if the section is written at
// startup).
inline constexpr std::uint64_t kDefaultMessageLiteral = 0x1416cd9f0;
inline constexpr std::uint64_t kDefaultLoadSite = 0x140d6637b;
inline constexpr std::array<std::uint8_t, 8> kDefaultLoad = {0x66, 0x0f, 0x6f, 0x05, 0x6d, 0x76, 0x96, 0x00};  // MOVDQA XMM0,[rip+disp32]
inline constexpr std::uint64_t kBroadcastFlagsAddress = 0x141ccfb90;
inline constexpr std::uint64_t kBroadcastLoadSite = 0x140d6645c;
inline constexpr std::array<std::uint8_t, 7> kBroadcastLoad = {0x48, 0x8b, 0x1d, 0x2d, 0x97, 0xf6, 0x00};  // MOV RBX,[rip+disp32]

// The Quest twin (libr15.so 0x225a0e8, 692 bytes; ReVault `Update`) is recorded as prose only: ReVault holds its VA and size, and
// no file of this repository does, so no constant or test holds them. It is cited for the identity claim above.

// ---- Field reads --------------------------------------------------------------------------------------------------------
// Each row is one instruction the body executes, with the bytes read from the PE file, the position and width of the field the
// row reads (a displacement or an immediate), and the named constant the field must equal. A constant with no row is NOT an
// established value: every constant above graded FACT has a row, a RIP-relative tie, or a SIB tie. The longest row is the 8-byte
// CMP at 0x140d66329 (66 44 3b a1 disp32); the test pins kMaxInstructionBytes to it.
inline constexpr std::size_t kMaxInstructionBytes = 8;
struct FieldRead {
  std::uint64_t va;
  std::uint8_t length;
  std::array<std::uint8_t, kMaxInstructionBytes> bytes;
  std::uint8_t fieldAt;
  std::uint8_t fieldLength;
  std::uint64_t expected;
};
inline constexpr FieldRead kFieldReads[] = {
    {0x140d66329, 8, {0x66, 0x44, 0x3b, 0xa1, 0xf4, 0x00, 0x00, 0x00}, 4, 4, kCsCount},                // CMP R12W,[RCX+0xf4]
    {0x140d6633f, 6, {0x41, 0xbd, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00}, 2, 4, kHandleIndexNone},       // MOV R13D,0xffff
    {0x140d66359, 7, {0x49, 0x69, 0xf7, 0xc0, 0x06, 0x00, 0x00, 0x00}, 3, 4, kCiStride},               // IMUL RSI,R15,0x6c0
    {0x140d66360, 7, {0x48, 0x03, 0xb5, 0xf8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kSystemRecords},          // ADD RSI,[RBP+0xf8]
    {0x140d66367, 7, {0x44, 0x38, 0xa6, 0x60, 0x06, 0x00, 0x00, 0x00}, 3, 4, kCiParamsDirty},          // CMP [RSI+0x660],R12B
    {0x140d66374, 7, {0x0f, 0xb7, 0x86, 0x62, 0x06, 0x00, 0x00, 0x00}, 3, 4, kCiOwner},                // MOVZX EAX,[RSI+0x662]
    {0x140d6638a, 7, {0x4c, 0x8b, 0x8d, 0x80, 0x00, 0x00, 0x00, 0x00}, 3, 4, kCsGameSpace},            // MOV R9,[RBP+0x80]
    {0x140d66395, 7, {0x48, 0x8b, 0x85, 0xb8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kCsOwners},               // MOV RAX,[RBP+0xb8]
    {0x140d663ba, 4, {0x49, 0x8b, 0x41, 0x58, 0x00, 0x00, 0x00, 0x00}, 3, 1, kGameSpaceId},            // MOV RAX,[R9+0x58]
    {0x140d663cc, 4, {0x0f, 0xb7, 0x46, 0x18, 0x00, 0x00, 0x00, 0x00}, 3, 1, kCiNetActorHandle},       // MOVZX EAX,[RSI+0x18]
    {0x140d663df, 4, {0x4c, 0x8b, 0x46, 0x10, 0x00, 0x00, 0x00, 0x00}, 3, 1, kCiNetActorSystem},       // MOV R8,[RSI+0x10]
    {0x140d663e6, 7, {0x49, 0x8b, 0x80, 0xc8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kSystemHandleMap},        // MOV RAX,[R8+0xc8]
    {0x140d663f1, 7, {0x49, 0x8b, 0x80, 0xf8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kSystemRecords},          // MOV RAX,[R8+0xf8]
    {0x140d663fc, 5, {0x48, 0x8b, 0x44, 0xd0, 0x08, 0x00, 0x00, 0x00}, 4, 1, kNetActorGuid},           // MOV RAX,[RAX+RDX*8+8]
    {0x140d66401, 5, {0xf3, 0x0f, 0x10, 0x46, 0x48, 0x00, 0x00, 0x00}, 4, 1, kCiMinHealAmount},        // MOVSS XMM0,[RSI+0x48]
    {0x140d66406, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x4c, 0x00, 0x00, 0x00}, 4, 1, kCiTimeToMaxHeal},        // MOVSS XMM1,[RSI+0x4c]
    {0x140d66411, 5, {0xf3, 0x0f, 0x10, 0x46, 0x3c, 0x00, 0x00, 0x00}, 4, 1, kCiSelfHealMult},         // MOVSS XMM0,[RSI+0x3c]
    {0x140d6641c, 5, {0xf3, 0x0f, 0x10, 0x46, 0x30, 0x00, 0x00, 0x00}, 4, 1, kCiHealAmount},           // MOVSS XMM0,[RSI+0x30]
    {0x140d66427, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x40, 0x00, 0x00, 0x00}, 4, 1, kCiMaxHealAmount},        // MOVSS XMM1,[RSI+0x40]
    {0x140d66432, 5, {0xf3, 0x0f, 0x10, 0x46, 0x38, 0x00, 0x00, 0x00}, 4, 1, kCiHealRadius},           // MOVSS XMM0,[RSI+0x38]
    {0x140d6643d, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x34, 0x00, 0x00, 0x00}, 4, 1, kCiHealDuration},         // MOVSS XMM1,[RSI+0x34]
    {0x140d66453, 4, {0x49, 0x8b, 0x49, 0x08, 0x00, 0x00, 0x00, 0x00}, 3, 1, kGameSpaceGame},          // MOV RCX,[R9+0x8]
    {0x140d66496, 4, {0x44, 0x39, 0x66, 0x54, 0x00, 0x00, 0x00, 0x00}, 3, 1, kCiStatus},               // CMP [RSI+0x54],R12D
    {0x140d664a0, 7, {0x48, 0x8b, 0x85, 0xd8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kCsCompactToSparse},      // MOV RAX,[RBP+0xd8]
    {0x140d664a7, 7, {0x48, 0x8b, 0x8d, 0xc8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kSystemHandleMap},        // MOV RCX,[RBP+0xc8]
    {0x140d664da, 4, {0x48, 0x8b, 0x4b, 0x20, 0x00, 0x00, 0x00, 0x00}, 3, 1, kCiDamageableSystem},     // MOV RCX,[RBX+0x20]
    {0x140d664e6, 3, {0x8b, 0x53, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00}, 2, 1, kCiDamageableHandle},     // MOV EDX,[RBX+0x28]
    {0x140d664e9, 6, {0xff, 0x90, 0xc8, 0x01, 0x00, 0x00, 0x00, 0x00}, 2, 4, kVtableIsComponentValidSlot},  // CALL [RAX+0x1c8]
    {0x140d664fb, 7, {0x48, 0x8b, 0x82, 0xd0, 0x00, 0x00, 0x00, 0x00}, 3, 4, kDamCompact},             // MOV RAX,[RDX+0xd0]
    {0x140d66506, 7, {0x48, 0x69, 0xc1, 0xb8, 0x00, 0x00, 0x00, 0x00}, 3, 4, kDamRecordStride},        // IMUL RAX,RCX,0xb8
    {0x140d6650d, 7, {0x48, 0x03, 0x82, 0x00, 0x01, 0x00, 0x00, 0x00}, 3, 4, kDamData},                // ADD RAX,[RDX+0x100]
    {0x140d66514, 4, {0xf6, 0x40, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00}, 2, 1, kDamRecordFlagsOffset},   // TEST byte [RAX+2],4
    {0x140d66514, 4, {0xf6, 0x40, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00}, 3, 1, kDamLiveMask},            // TEST byte [RAX+2],4 (mask)
    {0x140d6651d, 7, {0x48, 0x8b, 0x92, 0xc0, 0x00, 0x00, 0x00, 0x00}, 3, 4, kDamOwners},              // MOV RDX,[RDX+0xc0]
    {0x140d66524, 4, {0x48, 0x6b, 0xc8, 0x38, 0x00, 0x00, 0x00, 0x00}, 3, 1, kDamOwnerStride},         // IMUL RCX,RAX,0x38
    {0x140d6652b, 5, {0xf6, 0x44, 0x08, 0x18, 0x40, 0x00, 0x00, 0x00}, 3, 1, kDamOwnerFlagOffset},     // TEST byte [RAX+RCX+0x18],0x40
    {0x140d6652b, 5, {0xf6, 0x44, 0x08, 0x18, 0x40, 0x00, 0x00, 0x00}, 4, 1, kDamOwnerFlagMask},       // TEST byte [RAX+RCX+0x18],0x40 (mask)
    {0x140d66542, 4, {0x48, 0x8b, 0x41, 0x10, 0x00, 0x00, 0x00, 0x00}, 3, 1, kGameSpaceClock},         // MOV RAX,[RCX+0x10]
    {0x140d66550, 5, {0xf3, 0x0f, 0x10, 0x70, 0x3c, 0x00, 0x00, 0x00}, 4, 1, kClockTimedelta},         // MOVSS XMM6,[RAX+0x3c]
    {0x140d66569, 5, {0xf3, 0x0f, 0x58, 0x76, 0x50, 0x00, 0x00, 0x00}, 4, 1, kCiCurrentTimer},         // ADDSS XMM6,[RSI+0x50]
    {0x140d6656e, 4, {0x0f, 0x2f, 0x76, 0x34, 0x00, 0x00, 0x00, 0x00}, 3, 1, kCiHealDuration},         // COMISS XMM6,[RSI+0x34]
};

// The owner-table and handle-map scales, FACT from the SIB bytes: LEA RDX,[RAX+RAX*8] (0x140d66391: 48 8d 14 c0) and
// MOVZX ECX,word [RAX+RCX*4] (0x140d664bb: 0f b7 0c 88) read the strides kOwnerRecordStride and kHandleEntrySize. The whole
// LEA is pinned, not only its SIB byte.
inline constexpr std::array<std::uint8_t, 4> kOwnerStrideLea = {0x48, 0x8d, 0x14, 0xc0};

}  // namespace nevr_combat_medigun
