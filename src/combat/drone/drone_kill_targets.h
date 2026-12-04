// drone_kill_targets.h: the PC addresses of the drone-kill path (row R12 of the combat port). Each function of the table rests on a
// ReVault reconstruction (project echovr, binary echovr.exe), named by node id and graded by its submission's confidence in kNodes
// below, and is pinned by drone_kill_targets_test.cpp against the bytes revault_read_memory returns. Nothing may be built on an
// address of this table that is graded below FACT for what the use needs (AGENTS.md "Reverse engineering", "Guardrails": prologue
// validation before any patch).
//
// The nodes: kDeathNotify 100895209 (H); kDeferredComponentCall 100895212 (M); kEnableTail 100895256 (H); ProcessDamageServer
// 100895203 (M); kSlotPoolsWriter 100895258 (M); kDispatchComponentEvent 100895264 (H).
//
// Grades (as src/runtime/compat/peer_message_targets.h): FACT = read in the disassembly or the bytes, in this session; INFERRED =
// reasoned from reads, the basis is named; NOT ESTABLISHED = not read, so not in the table. PC VAs are image VAs (base 0x140000000).
// The Quest twin is not in this table: the Quest half of R12 is not read here (see "Quest" at the end).
//
// What was read (ReVault echovr.exe, revault_disassemble / revault_read_memory / revault_search_instructions over all 1041 binaries):
//
// 1. kDeathNotify 0x140ccf3a0 (node 100895209, grade H), 130 bytes (0x140ccf3a0..0x140ccf421 RET, int3 padding after; the .pdata entry at 0x142178d04 holds the
//    RVAs begin 0xccf3a0 end 0xccf422): FACT. It is `void (void* damageable, u32 slot)`. It reads the game space `[this+0x80]`, calls
//    the virtual at vtable+0x1d8 twice with (this, &out, slot) (the slot's actor record), and calls DispatchComponentEvent
//    0x140510060 (node 100895264, grade H: a forwarder that builds a 0x28-byte event of the symbol, the space's +0x58 word, the key,
//    the value and -1, and calls 0x14050fed0 with the flags; call at 0x140ccf408) as (gameSpace, 0xa4c9beeed373373e, key = the second call's record +0, value = the first call's record +8, flags 1). The event symbol is read
//    from the bytes at 0x141ca62a8 (3e 37 73 d3 ee be c9 a4, little endian), reached by `LEA RDX,[0x141ca62af]; AND RDX,-8` at
//    0x140ccf3e9. INFERRED: that symbol is "delegate_OnDeath" (src/runtime/log/symcache_data.cpp, the repo's symbol corpus; not read
//    from the binary). So the function announces a slot's death to the component system; it does not itself switch a component off.
//    Its first 16 bytes decode to (whole instructions):
//      48 89 5c 24 08   MOV qword ptr [RSP+0x8],RBX
//      48 89 6c 24 10   MOV qword ptr [RSP+0x10],RBP
//      48 89 74 24 18   MOV qword ptr [RSP+0x18],RSI
//      57               PUSH RDI
//    No RIP-relative operand and no relative branch in those bytes, so a detour copies them unchanged.
//
// 2. Callers of kDeathNotify: three direct call sites in two functions, and no other (revault_search_instructions "0x140ccf3a0",
//    searched all 1,041 binaries in project echovr: 3 hits; revault_xrefs: the same three calls and one data reference, which is the
//    4-byte RVA in the .pdata entry above, not a pointer a caller could use). FACT:
//      0x140d2995c  in ProcessDamageServer (R1), the PLAYER branch: the second pool (row+0x20) is reduced once the first pool (row+0x1c)
//                   is spent (or bit 1 of the row byte is set) and reaches 0 or less; the call is followed by
//                   `OR byte [row+2],4` at 0x140d29961 (the dead bit: set AFTER the call).
//      0x140d29cc6  in ProcessDamageServer, the OTHER branch (taken when 0x140d09db0 returns 0, see below): row+0x20 -= damage; when it
//                   is 0 or less the dead bit is set (`OR byte [row+2],4`, 6 bytes at 0x140d29cbb, set BEFORE the call) and then the call.
//      0x140d29499  in fcn.140d29390 (node 100895258, grade M), the function that writes a slot's two pools and a flag from its arguments (the replicated-state
//                   apply, callers 0x140d12db0 and 0x140d374e0); the call is made when row+0x20 was above 0 and is now exactly 0, and
//                   is followed by `OR byte [row+2],4` at 0x140d2949e (set AFTER the call).
//    ProcessDamageServer (node 100895203, grade M) returns before any of these when the dead bit (mask 4 of row byte +2) is already set (0x140d297ce TEST byte
//    ptr [..+2],4 / JNZ 0x140d29e80, FACT). INFERRED: the branch of 0x140d29cc6 is the non-player slot (the drone and other ordnance):
//    0x140d09db0 (ReVault name IsPlayerInUnassignedWeaponState, reconstructed tier, grade M, read as `row+0x14 == -1 and the actor's
//    handle valid`) decides it; node 100895203 reads the same split (the branch at 0x140d29cc6 sends the same OnDeath event as the
//    player branch). So the drone's death, when its damageable runs out, is this call. The existing PC drone code hooks the same
//    function and cites it as the death routine (src/runtime/combat/bindings/drone_observers.cpp DEATH_RVA 0xccf3a0, bytes 48 89 5c 24 08 48 89 6c 24
//    10, which equal the first ten bytes here).
//
// 3. Frequency (ADR 0038): the three sites are each behind "the dead bit is not set yet" (ProcessDamageServer's early return;
//    fcn.140d29390's >0-to-0 test) and set that bit (after the call at 0x140d29499 and 0x140d2995c, before it at 0x140d29cc6), so INFERRED: the function runs once per slot per death, not per frame.
//    Its only route in the call graph is ApplyDamageAndNotify 0x140cc10b0 (the single call to ProcessDamageServer, 0x140cc1272, FACT:
//    search over all 1,041 binaries, one hit) from three callers (fcn.140cae0f0, FUN_140cb5d50, FUN_140d12730), a per-damage path
//    (it calls ComputeDamageMultiplier). NOT ESTABLISHED: a runtime count of kills per second; no call in ReVault ties it to a tick.
//
// 4. kDeferredComponentCall 0x140160070 (node 100895212, grade M), 302 bytes by the bytes (RET at 0x14016019d, int3, the next function at 0x1401601a0; ReVault's
//    own size field says 297, which stops before the four epilogue pops: DRIFT, the bytes win): FACT. It is the drone observers'
//    "enable component" (src/runtime/combat/bindings/drone_observers.cpp ENABLE_COMP_RVA 0x160070, bytes 48 89 5c 24 20 55 56 41 56, equal to the
//    first nine bytes here). What it does, read: `(system, u32 index, u16 flag)`; with `*[ [system+0x80] +0x368 ] == 0` it queues a
//    0x30-byte record on the game space's CDeferredMethodQueue (vtable 0x140176a60, the callee 0x14014fcd0, the system, the index and
//    the flag) and returns; with it non-zero it tail-jumps to 0x14014fcd0 (0x1401600b9 JMP), which is
//    `MOV RAX,[RCX]; JMP qword ptr [RAX+0x200]` (kEnableTail, node 100895256, grade H; bytes 48 8b 01 ff a0 00 02 00 00 read at 0x14014fcd0): the system's virtual at
//    vtable+0x200 called with the same (index, flag). A full queue logs "CDeferredMethodQueue buffer is out of space" and INT3. So it
//    calls the virtual at +0x200 of a component system now or later; INFERRED that the virtual is "enable component"
//    (basis: CEnableComponentNode::Enter, node 100895210, calls it when the node's enable word is non-zero and Component_Disable
//    0x1409cb780 when it is zero, and CR15NetSpectatorCameraCS::EnableSystem is one of its callers; the virtual's
//    implementations are not read here). It is NOT the death path: nothing in kDeathNotify or in its callers reaches it, and it has 24 addressed call
//    sites in 16 functions (revault_search_instructions "0x140160070", searched all 1,041 binaries: 23 CALL and 1 JMP at 0x140a48157;
//    revault_callers lists 38 edges, 14 of them unaddressed rizin duplicates, plus one rizin-only caller, fcn.140bbf630), such as UserParticipate, CR15NetSpectatorCameraCS::Initialize and EnableSystem and
//    fcn.1412478d0 (CEnableComponentNode::Enter): a script/component-init path, INFERRED to run per enable event, not per frame
//    (NOT ESTABLISHED by a count). The drone code uses it to learn which components a drone turned on, so it can turn them off at the death.
//    Its first 16 bytes (the last instruction is cut by the 16-byte window, its remaining bytes are 80 00 00 00):
//      48 89 5c 24 20   MOV qword ptr [RSP+0x20],RBX
//      55               PUSH RBP
//      56               PUSH RSI
//      41 56            PUSH R14
//      48 83 ec 40      SUB RSP,0x40
//      48 8b b1         MOV RSI,qword ptr [RCX+0x80]   (cut: disp32 80 00 00 00 follows)
//
// Quest: the Quest twin is not read for this table, so no Quest value is in it (NOT ESTABLISHED; PC work only while
// AGENTS.local.md L5 stands). docs/quest/combat/dronekill.md names the Quest enable/disable virtuals at vtable +0x208 / +0x210, which are not
// the PC's +0x200: do not carry a slot number across.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_drone_kill {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::size_t kPrologueBytes = 16;
using Prologue = std::array<std::uint8_t, kPrologueBytes>;

inline constexpr std::uint64_t kImageBase = 0x140000000;
inline constexpr std::size_t kCallInstructionBytes = 5;  // E8 rel32

struct Function {
  std::uint64_t va;
  std::uint32_t size;  // bytes from the first instruction to the last (RET) inclusive
  Prologue prologue;   // the first kPrologueBytes bytes of the function, as revault_read_memory returns them
  Grade extent;        // grade of va, size and prologue
  Grade role;          // grade of what the function is for (the comment above)
};

struct CallSite {
  std::uint64_t va;      // the E8 byte
  std::uint64_t caller;  // the function holding it
  std::uint64_t callee;
  std::int32_t rel32;    // the four bytes after E8, as read
  Grade grade;
};

// CR15NetDamageableCS's death announcement: dispatches the OnDeath component event for one slot.
inline constexpr Function kDeathNotify = {
    0x140ccf3a0, 130,
    {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57},
    Grade::kFact, Grade::kInferred};

// The component system's "call virtual +0x200 (index, flag) now or on the deferred queue", the drone observers' enable.
inline constexpr Function kDeferredComponentCall = {
    0x140160070, 302,
    {0x48, 0x89, 0x5c, 0x24, 0x20, 0x55, 0x56, 0x41, 0x56, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0xb1},
    Grade::kFact, Grade::kInferred};

// The callers of kDeathNotify (all of them: three sites in two functions) and ProcessDamageServer, which holds two.
inline constexpr std::uint64_t kProcessDamageServer = 0x140d29770;
inline constexpr std::uint64_t kSlotPoolsWriter = 0x140d29390;
inline constexpr std::array<CallSite, 3> kDeathNotifySites = {{
    {0x140d29499, kSlotPoolsWriter, kDeathNotify.va, -0x5a0fe, Grade::kFact},
    {0x140d2995c, kProcessDamageServer, kDeathNotify.va, -0x5a5c1, Grade::kFact},
    {0x140d29cc6, kProcessDamageServer, kDeathNotify.va, -0x5a92b, Grade::kFact},
}};

// kDeathNotify's call of DispatchComponentEvent(gameSpace, eventSymbol, key, param, flags), and its facts.
inline constexpr std::uint64_t kDispatchComponentEvent = 0x140510060;
inline constexpr CallSite kDeathNotifyDispatch = {0x140ccf408, kDeathNotify.va, kDispatchComponentEvent, -0x7bf3ad, Grade::kFact};
inline constexpr std::uint64_t kDeathEventSymbol = 0xa4c9beeed373373e;  // FACT (bytes); its name delegate_OnDeath: INFERRED (symbol corpus)
inline constexpr std::uint64_t kDeathEventSymbolVa = 0x141ca62a8;       // where the 8 bytes sit, LEA RDX,[0x141ca62af]; AND RDX,-8
inline constexpr std::array<std::uint8_t, 8> kDeathEventSymbolBytes = {0x3e, 0x37, 0x73, 0xd3, 0xee, 0xbe, 0xc9, 0xa4};
inline constexpr std::uint32_t kDeathEventFlags = 1;  // the fifth argument: MOV dword ptr [RSP+0x20],1 at 0x140ccf3f0
// The vtable slots kDeathNotify and kDeferredComponentCall read: 0x1d8 (the slot's actor record, called twice) and 0x200 (the enable).
inline constexpr std::uint32_t kActorRecordVtableOffset = 0x1d8;
inline constexpr std::uint32_t kEnableVtableOffset = 0x200;  // the virtual behind 0x14014fcd0; "enable" is INFERRED
inline constexpr std::uint64_t kEnableTail = 0x14014fcd0;    // MOV RAX,[RCX]; JMP [RAX+0x200]

// The ReVault reconstruction each function of the table rests on: the node id as revault_reconstruction_nodes lists it, and its
// grade, the submission's confidence (H, M or L).
struct RevaultNode {
  std::uint64_t va;
  std::uint64_t id;
  char grade;
};
inline constexpr std::array<RevaultNode, 6> kNodes = {{
    {kDeathNotify.va, 100895209, 'H'},
    {kDeferredComponentCall.va, 100895212, 'M'},
    {kEnableTail, 100895256, 'H'},
    {kProcessDamageServer, 100895203, 'M'},
    {kSlotPoolsWriter, 100895258, 'M'},
    {kDispatchComponentEvent, 100895264, 'H'},
}};

constexpr bool CallDecodes(const CallSite& site) {
  return static_cast<std::int64_t>(site.va) + static_cast<std::int64_t>(kCallInstructionBytes) + site.rel32 ==
         static_cast<std::int64_t>(site.callee);
}
template <std::size_t N>
constexpr bool AllReachDeathNotify(const std::array<CallSite, N>& sites) {
  for (const CallSite& site : sites) {
    if (!CallDecodes(site) || site.callee != kDeathNotify.va) return false;
  }
  return true;
}
constexpr bool Inside(const Function& fn, std::uint64_t va) { return va >= fn.va && va < fn.va + fn.size; }

static_assert(kDeathNotify.va == 0x140ccf3a0 && kDeathNotify.size == 130, "R12 death announcement: address and extent");
static_assert(kDeferredComponentCall.va == 0x140160070 && kDeferredComponentCall.size == 302, "R12 deferred component call");
static_assert(AllReachDeathNotify(kDeathNotifySites), "each recorded call's rel32 reaches kDeathNotify");
static_assert(CallDecodes(kDeathNotifyDispatch) && Inside(kDeathNotify, kDeathNotifyDispatch.va),
              "kDeathNotify's call reaches DispatchComponentEvent and sits inside it");

}  // namespace nevr_combat_drone_kill
