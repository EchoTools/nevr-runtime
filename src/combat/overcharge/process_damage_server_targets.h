// process_damage_server_targets.h: the PC address and row layout of ProcessDamageServer (row R1 of the combat port, the bind site of the
// OVERCHARGE damage reduction), read from echovr.exe in ReVault (project echovr, 1041 binaries) and pinned by
// process_damage_server_targets_test.cpp. Grades as src/runtime/compat/peer_message_targets.h: FACT = read in the disassembly or the
// bytes in this session; INFERRED = reasoned from reads, the basis is named; NOT ESTABLISHED = not read, so not in the table.
// PC VAs are image VAs (base 0x140000000). The Quest twin is not in the table (see "Quest").
//
// 1. kProcessDamageServer 0x140d29770, 1834 bytes: FACT. RET at 0x140d29e99 (bytes 5f 41 5e 41 5c 5f 5e 5b 5d c3 at 0x140d29e90, int3
//    padding after), so 0x140d29e9a - 0x140d29770 = 0x72a = 1834, which is ReVault's size field. revault_xrefs gives one call and three
//    data words (0x141f7bac0, 0x141f7bb48, 0x14217c8e0); the first and the third were read: each is the 4-byte word 70 97 d2 00 (RVA
//    0xd29770) followed by an RVA, the shape of unwind-table entries, not an 8-byte pointer a caller could use (INFERRED: unwind data). Its first 16 bytes (the last instruction, PUSH R15 = 41 57, is cut by
//    the window; everything before it is whole):
//      4c 8b dc         MOV R11,RSP
//      4d 89 4b 20      MOV qword ptr [R11+0x20],R9      (stores the fourth argument in its home slot)
//      55 / 53 / 56 / 57   PUSH RBP / RBX / RSI / RDI
//      41 54 / 41 56    PUSH R12 / PUSH R14
//      41               first byte of 41 57  PUSH R15
//    No RIP-relative operand and no relative branch in those bytes, so a detour copies them unchanged. The next instructions
//    (49 8d ab 28 ff ff ff LEA RBP,[R11-0xd8]; 48 81 ec a0 01 00 00 SUB RSP,0x1a0) address the frame off R11, so a detour must enter it
//    with the stack as the caller left it (a trampoline that runs the copied bytes and jumps to 0x140d29770 + 16, or a call).
//
// 2. Callers: exactly one call site, 0x140cc1272 in ApplyDamageAndNotify 0x140cc10b0 (bytes e8 f9 84 06 00; FACT: revault_search_instructions
//    "0x140d29770" searched all 1,041 binaries in project echovr: 1 hit; revault_xrefs: that call and three data words, above).
//    ApplyDamageAndNotify (reconstructed tier, grade M; it calls ComputeDamageMultiplier 0x140cb2c90 first and ProcessDamageServer
//    next) has three callers: fcn.140cae0f0, FUN_140cb5d50 and FUN_140d12730. INFERRED: ProcessDamageServer runs once per damage
//    application, never per frame (basis: its one caller is the damage pipeline, and the dead bit stops a second death); NOT
//    ESTABLISHED: a runtime count of damage applications per second, which ADR 0038 asks for before a hook on a hot path.
//
// 3. Arguments, FACT from the first 140 instructions: RCX = the damageable component `this`; EDX = the slot handle (the low 16 bits
//    index the table at [this+0xd0], 4 bytes per handle; MOVZX EDX,DX at 0x140d297a5); XMM2 = the damage, a float (MOVAPS XMM7,XMM2 at
//    0x140d297ad; XMM7 is the value subtracted from the pools at 0x140d298a8 and 0x140d29921); R9 = the fourth argument, a u64
//    (kept in RDI; it is the key of the per-source damage table). R8 and the stack are not read here: NOT ESTABLISHED. INFERRED:
//    R9 is the damage type, as the fourth parameter of the old unproven copy of process_damage_server.cpp (under nevr-giveyouup).
//
// 4. The row, FACT from the same instructions: row = [this+0x100] + u16Table[[this+0xd0] + (handle & 0xffff) * 4] * 0xb8; the row's u16
//    at +0 indexes the stats record, stats = [[this+0xc0]] + that * 0x38; the row byte at +2 holds the flags: bit 2 (mask 4) = dead
//    (tested at 0x140d297ce, the function returns when it is set), bit 1 (mask 2) = the first pool is spent (OR at 0x140d298c2), bit 0 is
//    cleared at the end (AND 0xfe at 0x140d29e7a). Two float pools: row+0x1c (spent first, capped at stats+0x20) and row+0x20 (reduced
//    next, capped at stats+0x24). When row+0x1c reaches 0 or less the function calls 0x140ccffa0 (0x140d298bd) and sets bit 1; when row+0x20
//    reaches 0 or less it calls kDeathNotify 0x140ccf3a0 (0x140d2995c, 0x140d29cc6) and sets bit 2: the death announcement of
//    src/combat/drone/drone_kill_targets.h. So the damage reaches the pools through the one float of the third argument, and an
//    OVERCHARGE reduction of that damage applies to XMM2 on entry, before 0x140d29892 (its first use, COMISS XMM7,XMM0). INFERRED (basis: the reads above);
//    what the game calls each pool (health, shield) is NOT ESTABLISHED: only the order was read, first-spent and second-spent.
//    The branch is chosen by 0x140d09db0 (call at 0x140d297f1, e8 ba 05 fe ff): a non-zero result takes the first branch (both pools,
//    two events 0x1405100a0, the kill notification 0x140c566c0, the per-source damage table at row+0x70), zero takes the second (only
//    row+0x20, no kill notification). ReVault names 0x140d09db0 IsPlayerInUnassignedWeaponState and its reconstructed body tests
//    `row+0x14 == -1` and a valid actor handle (not read in the disassembly by this seam): INFERRED that the first branch is the
//    player slot and the second the drone and other ordnance.
//
// 5. The first pool's event: the call 0x140ccffa0 is the twin of kDeathNotify (same bytes up to the symbol), and its symbol is read at
//    0x141ca6278 (80 6a dc ce d8 33 6e 05, little endian 0x056e33d8cedc6a80, FACT); the second pool's is delegate_OnDeath
//    0xa4c9beeed373373e (see drone_kill_targets.h).
//
// Does R1 belong in `overcharge`? INFERRED yes for its entry (the damage amount), and the death announcement inside it is R12's (drone).
//
// Mismatches between this reading and what the tree says (the old unproven copy of process_damage_server.cpp under nevr-giveyouup, ReVault's reconstructed row):
//  - The file calls row+0x1c `health` and row+0x20 `shield`. The disassembly has the pool at +0x1c spent first (bit 1, event 0x056e33d8...)
//    and the pool at +0x20 ending in the death (bit 2, OnDeath): the file's order of operations agrees. Those two names are not
//    established in the game (nothing read gives them), so they are not used here: S25 and S45 (and any importer) take
//    kRowFirstPool / kRowSecondPool and the grades of this table, not the file's health / shield. The file's player-branch conditions (`old+old <= damage` = `COMISS XMM7,2*pool; SETNC` at 0x140d29892) match.
//  - ReVault's reconstructed decompilation of 0x140d29770 (echovr-reconstruction) names the third parameter `unused` and a sixth
//    `deltaTime`, and the result of 0x140d09db0 `isServer`. The third parameter is the damage (XMM2, above); the result of 0x140d09db0 is
//    read by its own reconstructed body as a player-slot test, not a server test. The file's header names ReVault binary 576; the
//    search results name echovr.exe as binary 1 of project echovr (not reconciled: UNVERIFIABLE which is meant).
//
// Quest: the file's header records the Quest function at libr15.so VA 0x2239c1c; this seam did not read libr15.so, so no Quest value is
// in the table (NOT ESTABLISHED).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_overcharge {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::size_t kPrologueBytes = 16;
using Prologue = std::array<std::uint8_t, kPrologueBytes>;
inline constexpr std::size_t kCallInstructionBytes = 5;  // E8 rel32

struct CallSite {
  std::uint64_t va;  // the E8 byte
  std::uint64_t caller;
  std::uint64_t callee;
  std::int32_t rel32;  // the four bytes after E8, as read
  Grade grade;
};

inline constexpr std::uint64_t kProcessDamageServer = 0x140d29770;
inline constexpr std::uint32_t kProcessDamageServerSize = 1834;
inline constexpr Prologue kProcessDamageServerPrologue = {0x4c, 0x8b, 0xdc, 0x4d, 0x89, 0x4b, 0x20, 0x55,
                                                           0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41};

inline constexpr std::uint64_t kApplyDamageAndNotify = 0x140cc10b0;
// The 13 bytes at kApplyDamageAndNotify: movss [rsp+0x18],xmm2; mov [rsp+0x10],edx; push rbx; push rbp; push rsi. The existing apply binding's
// pin (powerboost.cpp:114 APPLY_BYTES) and the apply pass-through's. None is RIP-relative, so a trampoline copies them unchanged.
inline constexpr std::size_t kApplyPrologueBytes = 13;
inline constexpr std::array<std::uint8_t, kApplyPrologueBytes> kApplyDamageAndNotifyPrologue = {
    0xf3, 0x0f, 0x11, 0x54, 0x24, 0x18,  // movss [rsp+0x18], xmm2
    0x89, 0x54, 0x24, 0x10,              // mov [rsp+0x10], edx
    0x53, 0x55, 0x56};                   // push rbx; push rbp; push rsi

// CR15NetDamageableCS::OnEnabledAfterComponents (ReVault's twin plate on 0x140d19080 names it; vtable slot 15 of the class's vtable
// 0x141ca5f58, the word at 0x141ca5fd0). FACT, read in ReVault in the seam that adds it: MOV RDI,RCX at 0x140d1909a keeps `this`, and the
// branch taken when [this+0x158] is nonzero (JNZ 0x140d193f8 at 0x140d191b7) registers the "bullet collision" handler 0x140d12730 (LEA at
// 0x140d19418) and the "client damage cb" handler 0x140cb5d50 (LEA at 0x140d1954b) with RDI as the listener object ([RBP+0x80] and
// [RBP+0xc0], passed as R9 to CBroadcaster::Listen 0x140f80ed0). Each handler keeps its RCX in RDI and passes it as RCX to
// ApplyDamageAndNotify (0x140d128d9 then the call at 0x140d128e7; 0x140cb5efb then 0x140cb5f0f). INFERRED: the broadcaster calls a
// handler with the listener object as RCX (the dispatch thunk 0x140c85530 the registration stores ends in CALL [R10] with RCX untouched;
// the dispatch site that loads RCX was not read). So the `this` of this function is the damageable system ApplyDamageAndNotify takes
// as its first argument. Its only references are that vtable word and its unwind entry at 0x14217c130 (revault_xrefs: two data words; the
// entry reads 80 90 d1 00 / ff 97 d1 00, begin and end RVAs): no direct call, so it runs only through the vtable.
inline constexpr std::uint64_t kDamageableEnable = 0x140d19080;
// Its first 16 bytes (FACT, revault_read_memory 0x140d19080): push rbp; push rbx; push rsi; push rdi; push r12; push r14; push r15, and the
// first five bytes of LEA RBP,[RSP-0xe0] (48 8d ac 24 20 ff ff ff). No RIP-relative operand and no branch in the bytes a trampoline copies.
inline constexpr Prologue kDamageableEnablePrologue = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41,
                                                       0x56, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x20};
// CR15NetDamageableCS::OnDisabledBeforeComponents (ReVault's twin plate on 0x140d18790 names it; vtable slot 16, the word at 0x141ca5fd8,
// FACT: it reads 90 87 d1 40 01 00 00 00). FACT, read in ReVault: MOV RBX,RCX at 0x140d18796 keeps `this`, and it passes RBX as RDX to
// 0x140d60e50 (0x140d187ac) and to 0x140f8e150 on the broadcaster at [[this+0xb8]+0x28c8] (0x140d187e4, 0x140d187ee), the broadcaster
// OnEnabledAfterComponents registered the damage handlers on; INFERRED that this removes them. Its only references are that vtable word
// and its unwind entry at 0x14217c0c4 (revault_xrefs: two data words): no direct call.
inline constexpr std::uint64_t kDamageableDisable = 0x140d18790;
// Its first 16 bytes (FACT, revault_read_memory 0x140d18790), four whole instructions: push rbx (40 53); sub rsp,0x30 (48 83 ec 30);
// mov rbx,rcx (48 8b d9); mov rcx,[rcx+0x80] (48 8b 89 80 00 00 00). No RIP-relative operand and no branch.
inline constexpr Prologue kDamageableDisablePrologue = {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b,
                                                        0xd9, 0x48, 0x8b, 0x89, 0x80, 0x00, 0x00, 0x00};

// The shooter's lookup (Cat's SHOOTER_SLOT_RVA, powerboost.cpp:117): fcn.1401c9520(game, out, shooter) writes the shooter's slot to *out. It
// resolves the shooter's entity by component (CALL 0x140CE12B0 with game+0x2B08) and writes the handle through ResolveHandle (CALL
// 0x1401C92D0). FACT: the 16 bytes below are read at 0x1401C9520 (ReVault raw read) and equal Cat's SHOOTER_SLOT_BYTES.
inline constexpr std::uint64_t kShooterSlotFn = 0x1401c9520;
inline constexpr Prologue kShooterSlotPrologue = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40, 0x49, 0x8b, 0xc0, 0x48, 0x8b, 0xfa};
// The slot's actor (CPlayerSlot::GetPosition in ReVault, Cat's SLOT_ACTOR_RVA): fcn(game, out, value) copies the 16-byte record at
// game + value * 0x250 + 0x180 into out, and returns out. Cat takes the actor id from the record's upper 8 bytes. FACT: 13 bytes read at
// 0x1401C76B0 (ReVault raw read), equal to Cat's SLOT_ACTOR_BYTES.
inline constexpr std::uint64_t kSlotActorFn = 0x1401c76b0;
inline constexpr std::size_t kSlotActorPrologueBytes = 13;
inline constexpr std::array<std::uint8_t, kSlotActorPrologueBytes> kSlotActorPrologue = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x41,
                                                                                         0x0f, 0xb7, 0xc0, 0x48, 0x8b, 0xda};
// The player symbol is a data word (Cat's PLAYER_SYMBOL_RVA, powerboost.cpp:127). The value is read through the pointer at run time, as Cat
// does; the value itself is not pinned here. FACT: the word is mapped at 0x1416D9A58.
inline constexpr std::uint64_t kPlayerSymbolWord = 0x1416d9a58;
// The damageable system's virtual lookup from (actor, player symbol) to the damageable's handle: Cat calls the vtable slot at 0x1B0
// (powerboost.cpp SlotDamageable). NOT ESTABLISHED: the class's vtable is not read here; the offset is Cat's.
inline constexpr std::size_t kDamageableFindVtableOffset = 0x1b0;
inline constexpr std::uint64_t kIsPlayerSlot = 0x140d09db0;  // ReVault's IsPlayerInUnassignedWeaponState
inline constexpr std::uint64_t kFirstPoolBrokenNotify = 0x140ccffa0;
inline constexpr std::uint64_t kDeathNotify = 0x140ccf3a0;

// The one call into ProcessDamageServer, and the calls inside it that this seam read.
inline constexpr CallSite kCallerSite = {0x140cc1272, kApplyDamageAndNotify, kProcessDamageServer, 0x684f9, Grade::kFact};
inline constexpr CallSite kPlayerSlotTestSite = {0x140d297f1, kProcessDamageServer, kIsPlayerSlot, -0x1fa46, Grade::kFact};
inline constexpr CallSite kFirstPoolBrokenSite = {0x140d298bd, kProcessDamageServer, kFirstPoolBrokenNotify, -0x59922, Grade::kFact};
inline constexpr CallSite kDeathSiteFirstBranch = {0x140d2995c, kProcessDamageServer, kDeathNotify, -0x5a5c1, Grade::kFact};
inline constexpr CallSite kDeathSiteSecondBranch = {0x140d29cc6, kProcessDamageServer, kDeathNotify, -0x5a92b, Grade::kFact};

// The layout the function reads (FACT, items 3 and 4). Offsets in bytes.
inline constexpr std::size_t kThisStats = 0xc0;       // [this+0xc0] -> pointer to the stats array base
inline constexpr std::size_t kThisHandleTable = 0xd0; // [this+0xd0] -> u16 table, kHandleStride bytes per handle
inline constexpr std::size_t kThisRows = 0x100;       // [this+0x100] -> rows
// [this+0xB8] -> the game object the shooter lookup and SlotDamageable take (Cat's SlotDamageable reads it, powerboost.cpp:221). INFERRED:
// the function's own read of this offset is not among the items above.
inline constexpr std::size_t kThisGame = 0xb8;
inline constexpr std::size_t kHandleStride = 4;
inline constexpr std::size_t kRowStride = 0xb8;
inline constexpr std::size_t kStatsStride = 0x38;
inline constexpr std::size_t kRowStatsIndex = 0;      // u16
inline constexpr std::size_t kRowFlags = 2;           // u8
inline constexpr std::size_t kRowFirstPool = 0x1c;    // float, spent first
inline constexpr std::size_t kRowSecondPool = 0x20;   // float, its end is the death
inline constexpr std::size_t kStatsFirstPoolCap = 0x20;
inline constexpr std::size_t kStatsSecondPoolCap = 0x24;
inline constexpr std::uint8_t kFlagFirstPoolSpent = 2;
inline constexpr std::uint8_t kFlagDead = 4;

constexpr bool CallDecodes(const CallSite& site) {
  return static_cast<std::int64_t>(site.va) + static_cast<std::int64_t>(kCallInstructionBytes) + site.rel32 ==
         static_cast<std::int64_t>(site.callee);
}
constexpr bool InsideProcessDamageServer(std::uint64_t va) {
  return va >= kProcessDamageServer && va < kProcessDamageServer + kProcessDamageServerSize;
}

static_assert(kProcessDamageServer == 0x140d29770 && kProcessDamageServerSize == 1834, "R1: address and extent");
static_assert(CallDecodes(kCallerSite) && CallDecodes(kPlayerSlotTestSite) && CallDecodes(kFirstPoolBrokenSite) &&
                  CallDecodes(kDeathSiteFirstBranch) && CallDecodes(kDeathSiteSecondBranch),
              "each recorded call's rel32 reaches its callee");
static_assert(!InsideProcessDamageServer(kCallerSite.va), "the caller's site is outside the function");
static_assert(InsideProcessDamageServer(kPlayerSlotTestSite.va) && InsideProcessDamageServer(kFirstPoolBrokenSite.va) &&
                  InsideProcessDamageServer(kDeathSiteFirstBranch.va) && InsideProcessDamageServer(kDeathSiteSecondBranch.va),
              "the inner call sites are inside the function");

}  // namespace nevr_combat_overcharge
