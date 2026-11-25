// load_and_apply_item_targets.h: the PC address, extent, prologue, call sites and layout reads of
// CR15NetCustomizationCS::LoadAndApplyItem (the item-use area's R7), read from echovr.exe in ReVault (project echovr, 1041 binaries)
// and pinned by load_and_apply_item_targets_test.cpp. Grades as src/combat/overcharge/process_damage_server_targets.h: FACT = read in
// the disassembly or the bytes in this session; INFERRED = reasoned from reads, the basis is named; NOT ESTABLISHED = not read, so not
// in the table. PC VAs are image VAs (base 0x140000000). The Quest twin is the source of the body, not a table here: nevr-giveyouup at
// 6fb7f50f65, the old unproven copy of cr15_net_customization_cs_load_and_apply_item.cpp (Quest libr15.so VA 0x222f3c4, verdict REVIEW).
//
// 1. kLoadAndApplyItem 0x140d0d170: FACT. ReVault names it CR15NetCustomizationCS::LoadAndApplyItem and sizes it 2640 bytes. The bytes
//    say 2647: the stored size stops before the epilogue (ADD RSP; POP R15, R14, R13, R12, RDI, RSI, RBX, RBP; RET at 0x140d0dbc6), seven
//    bytes that ReVault's size does not cover (read: 41 5c 5f 5e 5b 5d c3 at 0x140d0dbc0). So the extent is 0x140d0d170 .. 0x140d0dbc6
//    inclusive, kLoadAndApplyItemSize = 2647 = 0xa57. The bytes after the RET are int3 padding.
//
// 2. Prologue, FACT (the first 16 bytes of the PE file, ReVault revault_read_memory at 0x140d0d170):
//      48 8b c4                 MOV RAX,RSP
//      4c 89 48 20              MOV qword ptr [RAX+0x20],R9   (the fourth argument's home slot: slot)
//      4c 89 40 18              MOV qword ptr [RAX+0x18],R8   (the third: item)
//      89 50 10                 MOV dword ptr [RAX+0x10],EDX  (the second: handle)
//      48 89                    first two bytes of MOV qword ptr [RAX+8],RCX (this), cut at 16 bytes
//    The instruction boundary is 0x140d0d182 (PUSH RBP), so a detour copies 18 bytes: kInstructionBoundary. No RIP-relative operand and
//    no relative branch in those 18 bytes, so the copy is position independent. The body addresses its frame off R11-free RBP =
//    RAX-0xc8 (LEA RBP,[RAX-0xc8] at 0x140d0d18e), so a trampoline must enter with the stack as the caller left it.
//
// 3. Arguments, FACT from the prologue: RCX = this (CR15NetCustomizationCS), EDX = the handle (kept in ESI), R8 = item (a CSymbol64,
//    stored at [rbp+0xe0]), R9 = slot (a CSymbol64, stored at [rbp+0xe8]), and the fifth, instant, at [rsp+0x28] on entry (read as
//    [rbp+0xf0] in the body: MOV EBX,[RBP+0xf0] at 0x140d0d3c1). Windows x64 convention; the stack argument is read, not its address.
//
// 4. Callers, FACT: a search of every binary of the project for a CALL that decodes to this VA returned six direct sites (searched
//    all 1,041 binaries in project echovr; each site's E8 rel32 read from the PE file and decoded to this VA in the test). The six
//    direct callers (ReVault's names): ApplyLoadoutItems 0x140154c00, fcn.140cab3b0, FUN_140d0a190, FUN_140d0a900, FUN_140d0d150,
//    fcn.140d23dc0. revault_xrefs 'to' 0x140d0d170 lists ten references: those six calls; three data references, the two address
//    takings below (0x140155161 and 0x140d7cb31) and 0x140155168, the store after the first, which ReVault records as a reference of
//    its own; and the .pdata entry at 0x14217b500 (the unwind table's begin address, not code).
//    - 0x140155161, FACT: LEA RAX,[0x140d0d170] (48 8d 05 08 80 bb 00) in ApplyLoadoutItems. The next instruction, MOV [R15+0x10],RAX
//      at 0x140155168, stores the address in a queued record (ReVault's second data reference is that store). ApplyLoadoutItems calls
//      the function directly only when [space+0x368] != 0 (CMP at 0x140155080, JBE 0x1401550a8 taken when it is 0); otherwise it queues.
//    - 0x140d7cb31, FACT: LEA R8,[0x140d0d170] (4c 8d 05 38 06 f9 ff) in FUN_140d7c7d0, the argument of the call at 0x140d7cb3b to
//      0x1401990d0. FUN_140d7c7d0's loop is NOT re-read in this commit. Its only ReVault caller edges are three indirect call sites in
//      FUN_140d32680 (0x140d3405c, 0x140d34063, 0x140d34077; origin synth-xref-nonflow): INFERRED that the caller is FUN_140d32680, and
//      the edge is not established as a direct call.
//    - Through the thunk, FACT: fcn.1401601a0 reaches the function by a tail JMP (e9 7b cf ba 00 at 0x1401601d0) to FUN_140d0d150
//      (ReVault edge, site 0x1401601d0, origin ghidra-callgraph). That JMP is taken when [space+0x368] != 0. Its queue path (from
//      0x1401601d5) stores the THUNK's address 0x140d0d150, not this function's (LEA RAX,[0x140d0d150] at 0x140160282; MOV
//      [R14+0x10],RAX at 0x140160289). The thunk (5 instructions, 0x140d0d150..0x140d0d165) writes 1 to its fifth argument and CALLs
//      this function at 0x140d0d15c, one of the six direct sites; so a queued record of that family runs with instant = 1.
//    Frequency, NOT ESTABLISHED for the indirect invocations. Known: the six direct callers (loadout and customization paths, INFERRED
//    from their names), the 0x368 gate that chooses between a direct call and a queue, and the thunk's instant = 1. Not known: who
//    drains the queues and how often, and whether FUN_140d32680 runs per frame. So no per-frame claim is made here. ADR 0038 owes a
//    runtime call count, per path (direct and queued), before any hook on this function.
//
// 5. Inlining, FACT: the Quest body inlines CTable::Find as a binary search. On PC the two table lookups are CALLs, not inlined:
//    kFindSlotCallSite 0x140d0d346 calls 0x140c68210 (the slot table, LEA RCX,[RBX+0x170]); kFindItemCallSite 0x140d0d280 calls
//    0x140c682f0 (the reward-item table, key by address). The FindItem table walk after its call is inline, FACT: LEA RDX,[RAX+RAX*2]
//    at 0x140d0d28b, then MOV RDI,[RCX+RDX*8+8] at 0x140d0d299 (a row of 0x18 bytes). There is no SHL in that walk. The five SHL-by-5
//    sites in the extent (0x140d0d474, 0x140d0d8b5, 0x140d0d949, 0x140d0da89, 0x140d0dae0) belong to other records.
//    The reward-item archive functions are CALLs (section 6).
//    So the PC body is 2647 bytes with these calls; the difference from the Quest body's instruction count (the source's own figure,
//    not re-measured here) is the call sites, not a missing body: INFERRED from the listing. The extent holds 596 instruction mnemonics
//    (objdump -d over 0x140d0d170..0x140d0dbc6 of a local test copy of echovr.exe, not the owner's install; no duplicate addresses; the
//    596 includes the int3 at 0x140d0d1c2 inside the body). The copy's bytes at 0x140d0d170 and 0x140d0dbc6 agree with ReVault's; only
//    those two addresses were compared. ReVault's listing of its 2640 bytes reports 589.
//
// 6. Inner calls, FACT (site, callee, and the callee's ReVault name where it disagrees with the Quest body's name):
//    kFlagCallSite 0x140d0d1f4 -> 0x140ce4460: the net_standard_chassis flag test (CR15NetVarCS::Flag in the Quest body; its argument is
//      the tagged literal below). ReVault names 0x140ce4460 ProcessEntityStateUpdate: DISAGREES. INFERRED identity from the argument and
//      the JZ that follows (TEST EAX,EAX; JZ 0x140d0d255).
//    kFindItemCallSite 0x140d0d280 -> 0x140c682f0: CTable::Find of the reward-item table (returns -1 when not found, then the "Unknown
//      item" path). ReVault names it SerializeInt32: DISAGREES. INFERRED from the -1 test and the 0x18 entry stride.
//    kFindSlotCallSite 0x140d0d346 -> 0x140c68210: CTable<TSlotRow>::Find (args: this+0x170 table, &slot key, &index; returns zero when
//      not found, which is the "Unknown item slot" path). ReVault names it SerializeSmallBlock: DISAGREES. INFERRED.
//    kLoadAndApplyLogSite 0x140d0d51b -> 0x1400ebe50: NWriteLog::WriteLog at level 2 (ECX = 2), the "[NETGAME] Load and apply %s for user
//      %s" line of the body-part branch. ReVault name WriteLog agrees.
//    kLocalUserCallSite 0x140d0d614 -> 0x140d09cd0: the first-person test (the owner's GUID to a user, IsLocalUser). ReVault names it
//      LookupPlayerWeaponHandle: DISAGREES. INFERRED from the call's use in the branch that picks the first-person archive.
//    kRewardFirstPersonCallSite 0x140d0d646 -> 0x140d3f9c0: CR15NetRewardItemCS::RewardFirstPersonArchive. ReVault name agrees.
//
// 7. Identity, FACT: the PC function is the Quest body, by independent matches, each read in the disassembly and the Quest source:
//    (a) the memory-context assert first (MOV RBX,[0x142098f38]; TEST; JNZ; WriteLog at level 8, then INT3), as the Quest body's
//        __builtin_debugtrap() after "Trying to use memory context before it's initialized!";
//    (b) the net_standard_chassis tagged literal, the only xref to 0x141cb3427 in the project (revault_xrefs: one reader, 0x140d0d1df);
//    (c) the slot compares in the Quest's order: slot == [2] -> item [14]; slot == [1] -> [15]; slot == [0] -> [13] (the three CMP/MOV
//        pairs at 0x140d0d204 .. 0x140d0d244);
//    (d) "[NETGAME] Load and apply %s for user %s" at 0x141cb3448, the only xref to it (revault_xrefs: one reader, 0x140d0d50f); and
//    (e) "[NETGAME] Unknown item slot %s" at 0x1416e0b88, read at 0x140d0d34f before the slot-table failure path;
//    (f) the record stride 0x1c0 (IMUL at 0x140d0d320) and the offsets read in section 8 match the Quest's record and table layout.
//    The string searches cover all 1,041 binaries (revault_search_strings, "net_standard_chassis", "Unknown item slot",
//    "Load and apply": hits in echovr.exe and libr15.so only). Inlining does not change identity: the callees of section 6 are the
//    Quest's callees in the Quest's order.
//
// 8. Struct offsets the body reads, FACT (each from the instruction named; a name the Quest body uses is in parentheses):
//    this: space +0x80 (m_space, 0x140d0d53a); owner +0xb8 (m_ownerB8, the net game, 0x140d0d1ed); resource +0xc0 (m_resource,
//    0x140d0d55d); handle table +0xd0 (m_handles, 0x140d0d315); pool +0x100 (m_pool, 0x140d0d327).
//    space: clock pointer +0x10 (0x140d0da20); flags +0xc40 with bit 0 = no fade-in delay (TEST byte [R8+0xc40],1 at 0x140d0d544).
//    clock: microseconds +0x28 (0x140d0da2e).
//    record (stride 0x1c0 at 0x140d0d320): data row u16 +0x40 (0x140d0d564); bracer A +0x70 and bracer B +0x80, each a component
//    reference (0x140d0d58a, 0x140d0d59b); loader +0xe8 (0x140d0d6c4); slot table +0x170 (0x140d0d33f).
//    slot row (stride 0x30 at 0x140d0d36b: LEA R15,[RAX+RAX*2]; SHL R15,4): key at +0; flags u32 at +8 (0x140d0d3bc); body type u16 at
//    +0xc (0x140d0d384); current symbol at +0x10 (0x140d0d3a2); previous at +0x18 (0x140d0d441); pending at +0x20 (0x140d0d3b3);
//    delay f32 at +0x28 (0x140d0d57a); start time f32 at +0x2c (0x140d0da5e).
//    slot flags: bit 0 = loading (0x140d0d413, 0x140d0d609), bit 1 = waiting (0x140d0db4c), bit 3 = instant (OR 8 at 0x140d0d3cc),
//    and the instant clear mask 0xc (AND 0xfffffff3 at 0x140d0d45b).
//    reward-item entry (stride 0x298, IMUL at 0x140d0d489; the entry is read through the resource pointer): type +0x68 (0x140d0d493),
//    base material +0x140 (0x140d0d8d4), texture array +0x1b0 (0x140d0d978), texture count +0x1e0 (0x140d0d96f).
//    customization data row (stride 0x80, SHL RCX,7 at 0x140d0d568): delay f32 +0x44 (0x140d0d56f).
//    Each of these is the Quest body's struct field at the same offset (INFERRED: the names come from the Quest, the offsets from PC).
//
// 9. Literals, FACT (addresses read in the instructions): kLiteralNetStandardChassis 0x141cb3427 (LEA at 0x140d0d1df; the tagged
//    symbol's hash word is the aligned eight bytes below it: AND RDX,-8 gives kLiteralHashWordNetStandardChassis 0x141cb3420);
//    kLiteralLoadAndApply 0x141cb3448 (0x140d0d50f); kLiteralUnknownSlot 0x1416e0b88 (0x140d0d34f).
//    Slot symbol globals, FACT as addresses the compares read: index 0 (chassis) 0x1420d37d8, 1 (bracer) 0x1420d3678, 2 (booster)
//    0x1420d3530, 12 (goal FX) 0x1420d39f8; standard items 13 0x1420d3548, 14 0x1420d3a38, 15 0x1420d3690. The index of each address is
//    INFERRED from the Quest body's compare order. They are seven separate globals, not one array: NOT ESTABLISHED as a Quest array.
//
// 10. EquipChassisCheck, FACT: the JZ at 0x140d0d1fb (bytes 74 58) is the one sdk/include/nevr/pc/address_registry.h names as
//    VA_EQUIP_CHASSIS_CHECK = 0x140D0D1FB ("Patch JZ (0x74) -> JMP (0xEB)"). Its skip target 0x140d0d255 is the MOV RAX,[RBP+0xe0] of
//    the no-standard-chassis path. This table records it (kEquipChassisJz) and does not patch it. Owner conflict: a byte patch at that
//    VA is already owned by the SDK's address registry. ADR 0039 (one owner per hooked function): a whole-function hook here would
//    take the JZ's owner; the owner must be decided before any hook is installed (not decided by this seam).
//
// 11. Existing owners, FACT (read this session; ADR 0039). The tree already hooks this function and its flag callee:
//    src/runtime/combat/veilnet.cpp: LOAD_APPLY_RVA and kLoadApplyHead (the first 14 bytes); HookApplyItem() checks those bytes
//    and detours the function, DetourAttach(&g_real_load_apply, HookedLoadApply). It also detours the flag callee kNetFlagRva
//    0xCE4460 through HookedNetFlag when its bytes and call site match (g_real_net_flag, attached in the same HookApplyItem
//    transaction). HookApplyItem is called only from Install, on a client with g_match_control. src/combat/legacy_wire/send_gate_rules.h
//    (namespace nevr_combat::gate) holds kNetFlagRva 0xCE4460 and
//    kLoadApplyFlagRetRva 0xD0D1F9. No code in this tree applies VA_EQUIP_CHASSIS_CHECK 0x140D0D1FB (git grep for the name and the
//    address: sdk/include/nevr/pc/address_registry.h, this table and its test). A whole-function hook of 0x140d0d170 would therefore share the
//    function with VeilNet's detour; which owner holds it is decided under ADR 0039, not by this table.
//
// Not established: the Quest VA of this function's byte pattern beyond the source's own claim; any Quest byte; who drains the queues
// (ApplyLoadoutItems' and fcn.1401601a0's) and whether FUN_140d32680 runs per frame; what the slot symbols' values are; the runtime
// call frequency (ADR 0038).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_item_use {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::size_t kPrologueBytes = 16;
static_assert(kPrologueBytes == 16, "R7: the prologue is sixteen bytes as read (PrologueSixteenBytesAreTheDecodedInstructions)");
using Prologue = std::array<std::uint8_t, kPrologueBytes>;
inline constexpr std::size_t kInstructionBoundary = 18;  // whole instructions at the detour's copy: up to 0x140d0d182 (PUSH RBP)
inline constexpr std::size_t kCallInstructionBytes = 5;  // E8 rel32

inline constexpr std::uint64_t kLoadAndApplyItem = 0x140d0d170;
inline constexpr std::uint32_t kReVaultSizeField = 2640;  // ReVault's stored size, which stops before the epilogue
inline constexpr std::size_t kEpilogueBytes = 7;
inline constexpr std::uint32_t kLoadAndApplyItemSize = 2647;  // kReVaultSizeField + kEpilogueBytes; the RET is the last byte
inline constexpr std::array<std::uint8_t, kEpilogueBytes> kEpilogueTail = {0x41, 0x5c, 0x5f, 0x5e, 0x5b, 0x5d, 0xc3};

inline constexpr Prologue kLoadAndApplyItemPrologue = {0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x48, 0x20, 0x4c,
                                                       0x89, 0x40, 0x18, 0x89, 0x50, 0x10, 0x48, 0x89};

struct CallSite {
  std::uint64_t va;  // the E8 byte
  std::uint64_t caller;
  std::uint64_t callee;
  std::int32_t rel32;  // the four bytes after E8, as read
  Grade grade;
};

// The six sites that call the function (section 4). Each caller is the function that holds the site.
inline constexpr std::uint64_t kApplyLoadoutItems = 0x140154c00;     // ReVault: ApplyLoadoutItems
inline constexpr std::uint64_t kCallerCab3b0 = 0x140cab3b0;          // ReVault: fcn.140cab3b0
inline constexpr std::uint64_t kCallerA190 = 0x140d0a190;            // ReVault: FUN_140d0a190
inline constexpr std::uint64_t kCallerA900 = 0x140d0a900;            // ReVault: FUN_140d0a900
inline constexpr std::uint64_t kCallerD150 = 0x140d0d150;            // ReVault: FUN_140d0d150
inline constexpr std::uint64_t kCaller23dc0 = 0x140d23dc0;           // ReVault: fcn.140d23dc0
inline constexpr std::array<CallSite, 6> kCallerSites = {{
    {0x14015509e, kApplyLoadoutItems, kLoadAndApplyItem, 12288205, Grade::kFact},
    {0x140cab627, kCallerCab3b0, kLoadAndApplyItem, 400196, Grade::kFact},
    {0x140d0a4af, kCallerA190, kLoadAndApplyItem, 11452, Grade::kFact},
    {0x140d0b0b6, kCallerA900, kLoadAndApplyItem, 8373, Grade::kFact},
    {0x140d0d15c, kCallerD150, kLoadAndApplyItem, 15, Grade::kFact},
    {0x140d23ed0, kCaller23dc0, kLoadAndApplyItem, -93541, Grade::kFact},
}};

// The calls the body makes that section 6 names. The callee names are ReVault's, with the disagreements there.
inline constexpr std::uint64_t kCalleeFlag = 0x140ce4460;
inline constexpr std::uint64_t kCalleeFindItem = 0x140c682f0;
inline constexpr std::uint64_t kCalleeFindSlot = 0x140c68210;
inline constexpr std::uint64_t kCalleeWriteLog = 0x1400ebe50;
inline constexpr std::uint64_t kCalleeLocalUser = 0x140d09cd0;
inline constexpr std::uint64_t kCalleeRewardFirstPerson = 0x140d3f9c0;
inline constexpr CallSite kFlagCallSite = {0x140d0d1f4, kLoadAndApplyItem, kCalleeFlag, -167321, Grade::kInferred};
inline constexpr CallSite kFindItemCallSite = {0x140d0d280, kLoadAndApplyItem, kCalleeFindItem, -675733, Grade::kInferred};
inline constexpr CallSite kFindSlotCallSite = {0x140d0d346, kLoadAndApplyItem, kCalleeFindSlot, -676155, Grade::kInferred};
inline constexpr CallSite kLoadAndApplyLogSite = {0x140d0d51b, kLoadAndApplyItem, kCalleeWriteLog, -12719824, Grade::kFact};
inline constexpr CallSite kLocalUserCallSite = {0x140d0d614, kLoadAndApplyItem, kCalleeLocalUser, -14665, Grade::kInferred};
inline constexpr CallSite kRewardFirstPersonCallSite = {0x140d0d646, kLoadAndApplyItem, kCalleeRewardFirstPerson, 205685, Grade::kFact};
inline constexpr std::array<CallSite, 6> kInnerCallSites = {{kFlagCallSite, kFindItemCallSite, kFindSlotCallSite, kLoadAndApplyLogSite,
                                                             kLocalUserCallSite, kRewardFirstPersonCallSite}};

// The object and the record (section 8). Offsets in bytes; each is FACT at the instruction named in the header.
inline constexpr std::size_t kThisSpace = 0x80;
inline constexpr std::size_t kThisOwner = 0xb8;
inline constexpr std::size_t kThisResource = 0xc0;
inline constexpr std::size_t kThisHandleTable = 0xd0;
inline constexpr std::size_t kThisPool = 0x100;
inline constexpr std::size_t kSpaceClock = 0x10;
inline constexpr std::size_t kSpaceFlags = 0xc40;
inline constexpr std::size_t kClockMicroseconds = 0x28;
inline constexpr std::size_t kRecordStride = 0x1c0;
inline constexpr std::size_t kRecordDataRow = 0x40;
inline constexpr std::size_t kRecordBracerA = 0x70;
inline constexpr std::size_t kRecordBracerB = 0x80;
inline constexpr std::size_t kRecordLoader = 0xe8;
inline constexpr std::size_t kRecordSlots = 0x170;
inline constexpr std::size_t kSlotStride = 0x30;
inline constexpr std::size_t kSlotFlags = 0x8;
inline constexpr std::size_t kSlotBodyType = 0xc;
inline constexpr std::size_t kSlotCurrent = 0x10;
inline constexpr std::size_t kSlotPrevious = 0x18;
inline constexpr std::size_t kSlotPending = 0x20;
inline constexpr std::size_t kSlotDelay = 0x28;
inline constexpr std::size_t kSlotStartTime = 0x2c;
inline constexpr std::uint32_t kSlotFlagLoading = 0x1;
inline constexpr std::uint32_t kSlotFlagWaiting = 0x2;
inline constexpr std::uint32_t kSlotFlagInstant = 0x8;
inline constexpr std::uint32_t kSlotFlagInstantClear = 0xc;
inline constexpr std::size_t kRewardEntryStride = 0x298;
inline constexpr std::size_t kRewardType = 0x68;
inline constexpr std::size_t kRewardBaseMaterial = 0x140;
inline constexpr std::size_t kRewardTextures = 0x1b0;
inline constexpr std::size_t kRewardTextureCount = 0x1e0;
inline constexpr std::size_t kDataRowStride = 0x80;
inline constexpr std::size_t kDataDelay = 0x44;

// The tagged literals and the slot symbol globals (section 9).
inline constexpr std::uint64_t kLiteralNetStandardChassis = 0x141cb3427;
inline constexpr std::uint64_t kLiteralHashWordNetStandardChassis = 0x141cb3420;
inline constexpr std::uint64_t kLiteralLoadAndApply = 0x141cb3448;
inline constexpr std::uint64_t kLiteralUnknownSlot = 0x1416e0b88;
inline constexpr std::uint64_t kSymbolChassisSlot = 0x1420d37d8;
inline constexpr std::uint64_t kSymbolBracerSlot = 0x1420d3678;
inline constexpr std::uint64_t kSymbolBoosterSlot = 0x1420d3530;

// The EquipChassisCheck JZ (section 10). Owned by sdk/include/nevr/pc/address_registry.h; recorded here, not patched.
inline constexpr std::uint64_t kEquipChassisJz = 0x140d0d1fb;
inline constexpr std::uint8_t kEquipChassisJzOpcode = 0x74;
inline constexpr std::int32_t kEquipChassisRel8 = 0x58;

// The body's instruction boundary and the RET (sections 2 and 3).
inline constexpr std::uint64_t kInstructionBoundaryVa = kLoadAndApplyItem + kInstructionBoundary;

constexpr bool CallDecodes(const CallSite& site) {
  return static_cast<std::int64_t>(site.va) + static_cast<std::int64_t>(kCallInstructionBytes) + site.rel32 ==
         static_cast<std::int64_t>(site.callee);
}
constexpr bool InsideLoadAndApplyItem(std::uint64_t va) {
  return va >= kLoadAndApplyItem && va < kLoadAndApplyItem + kLoadAndApplyItemSize;
}

static_assert(kLoadAndApplyItem == 0x140d0d170 && kLoadAndApplyItemSize == 2647, "R7: address and extent");
static_assert(kReVaultSizeField + kEpilogueBytes == kLoadAndApplyItemSize, "the stored size plus the epilogue is the extent");
static_assert(kInstructionBoundary > kPrologueBytes, "the copy reaches past the sixteen bytes read");

}  // namespace nevr_combat_item_use
