// medigun_targets.h: what the MEDIGUN reconstruction needs from the game's equipment component, read before anything is built on
// it (S30, "R8 GetWeaponSlot"). Each value says where it was read (ReVault project echovr) and its grade:
//   FACT: read directly in the disassembly or the bytes of the named function.
//   INFERRED: reasoned from reads; the basis is named.
//   NOT ESTABLISHED: not read; nothing may use it until it is.
// PC VAs are echovr.exe image VAs (base 0x140000000). Quest VAs are ReVault's for libr15.so. The model is
// runtime/compat/peer_message_targets.h. The Quest half is not built in this slice: it is recorded so the Quest port uses this
// table and not a copy.
//
// WHAT R8 IS. The seam text named 0x140cea200, which ReVault calls `GetField_Small_I`, "a reconstructed row", and doubted it
// against the name "GetWeaponSlot". Read result: 0x140cea200 IS the function Cat's MEDIGUN code means by GetWeaponSlot
// (src/runtime/combat/powerboost.cpp, `SLOT_RVA = 0xcea200`, hooked as `Real_Slot`), and its right name is
// `NRadEngine::NRadGame::CR15NetPlayerEquipmentCS::GetWeaponSlot`. The PC build carries no symbol for it; ReVault's
// `GetField_Small_I` is a placeholder from the reconstruction's batch naming, not a second function. Three reads settle it:
//   1. The body (all 42 bytes, below) returns the u64 at +0x18 of a 0x58-byte record picked through a u16 table at cs+0xc8 and
//      a record array at cs+0xf8 by a u16 handle. PC `CR15NetPlayerEquipmentCS::SetWeaponSlot` 0x140d498e0 (named in ReVault)
//      writes the same record's +0x18 with the same two-step index, then calls HandleWeaponChange 0x140cec740: the setter and
//      this getter are one slot.
//   2. Quest `NRadEngine::NRadGame::CR15NetPlayerEquipmentCS::GetWeaponSlot(SCompactPoolHandle) const` 0x227d0d8 (the name is
//      the binary's own symbol, string 0x4e6e3e) has the same body in A64: ldr x8,[x0,#0xc8]; ldrh by handle&0xffff *4;
//      madd by 0x58 onto [x0,#0xf8]; ldr x0,[x8,#0x18].
//   3. Cat's hook is the same function: his byte check (13 bytes at +0xcea200) equals the first 13 bytes read here, and his
//      MANAGER_RET_RVA 0xf0dc45 is the return address of the call at 0x140f0dc40 below.
// Search coverage of the name: `revault_search_code` "GetWeaponSlot" and `revault_search_strings` "GetWeaponSlot", both over all
// 1041 of 1041 binaries of project echovr (echovr.exe, pnsrad*.dll, pnsovr.dll, the script DLLs, libr15.so and the Quest
// libraries): the code hits in echovr.exe are three differently named functions and two of their callers (below, not this one); the
// function itself exists by name only in libr15.so (the string 0x4e6e3e is the only string hit). Other PC functions whose names contain the words are NOT this one:
// GetWeaponSlotName 0x140f50f50 (a short name for a slot index), GetWeaponSlotFlags 0x140f84830 (flags of an equip pool),
// GetWeaponSlotField_0x38 0x140d8a560 (u16 at stride 0x48, offset +0x38: another table).
//
// Call sites: `revault_search_instructions` "0x140cea200" over all 1041 binaries returns 6 call sites, all in echovr.exe, equal
// to `revault_xrefs` to 0x140cea200 (6, all calls; no pointer or vtable reference): the six in kPcCallers below.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_medigun {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::size_t kPrologueSize = 16;      // the bytes a prologue check compares
inline constexpr std::size_t kWeaponSlotGetterSize = 42;
inline constexpr std::size_t kCallInstructionSize = 5;  // E8 rel32: the call's size, so the target is site + 5 + rel32
inline constexpr std::uint8_t kCallOpcode = 0xE8;

// CR15NetPlayerEquipmentCS::GetWeaponSlot, PC. The PC binary names no symbol: the name is INFERRED from reads 1 and 2 above.
// FACT: VA, size (ReVault function size 42; the last byte 0xC3 is at +41, followed by int3 padding, read at 0x140cea22a), the
// bytes, the layout and the argument and result shape (below). Decoded (revault_disassemble, each instruction matches its bytes):
//   +0x00 48 8b 81 c8 00 00 00   mov rax, [rcx+0xc8]        ; rcx = the component: its u16 table of record indices
//   +0x07 4c 8b d1               mov r10, rcx
//   +0x0a 45 0f b7 c8            movzx r9d, r8w             ; r8w = the handle, low 16 bits (the slot number)
//   +0x0e 46 0f b7 04 88         movzx r8d, word [rax+r9*4] ; the record's index: 4 bytes per handle slot, index in the first u16
//   +0x13 49 8b 82 f8 00 00 00   mov rax, [r10+0xf8]        ; the record array
//   +0x1a 49 6b c8 58            imul rcx, r8, 0x58         ; 0x58 bytes a record
//   +0x1e 48 8b 4c 01 18         mov rcx, [rcx+rax+0x18]    ; the record's slot at +0x18: a u64 (the weapon's symbol)
//   +0x23 48 8b c2               mov rax, rdx               ; rdx = out
//   +0x26 48 89 0a               mov [rdx], rcx             ; *out = the slot
//   +0x29 c3                     ret                        ; returns out in rax
inline constexpr std::uint64_t kPcWeaponSlotGetter = 0x140cea200;

inline constexpr std::array<std::uint8_t, kWeaponSlotGetterSize> kPcWeaponSlotGetterBody = {
    0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0xd1, 0x45, 0x0f, 0xb7, 0xc8, 0x46, 0x0f, 0xb7, 0x04, 0x88, 0x49, 0x8b, 0x82,
    0xf8, 0x00, 0x00, 0x00, 0x49, 0x6b, 0xc8, 0x58, 0x48, 0x8b, 0x4c, 0x01, 0x18, 0x48, 0x8b, 0xc2, 0x48, 0x89, 0x0a, 0xc3,
};

// The first kPrologueSize bytes of the body, what a hook or a call checks before it acts (AGENTS.md "Guardrails": never blind).
// They contain no relocation or absolute address, so they are the same bytes in any copy of this build. Cat's own check is the
// first 13 of them (powerboost.cpp SLOT_BYTES).
inline constexpr std::array<std::uint8_t, kPrologueSize> kPcWeaponSlotGetterPrologue = {
    0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0xd1, 0x45, 0x0f, 0xb7, 0xc8, 0x46, 0x0f,
};

// Argument and result, PC (FACT from the decode above). Microsoft x64: `u64* GetWeaponSlot(const void* cs, u64* out, u16 handle)`:
// rcx = the CR15NetPlayerEquipmentCS, rdx = where the result goes, r8w = the handle (only the low 16 bits are read; Cat's hook
// takes a u32 and the upper bits are ignored). It writes the slot to *out and returns out. It reads and calls nothing else: no
// lock, no check that the handle is live; a handle whose index is stale reads whatever record the table names.
// The Quest twin differs in calling shape: A64, `u64 GetWeaponSlot(const cs*, SCompactPoolHandle)` returns the slot in x0 and
// takes the handle in x1 (FACT, 0x227d0d8 above). A caller above the hook is written once per shape, not once.
inline constexpr std::size_t kEquipmentCsIndexTable = 0xc8;    // FACT: u16 per 4-byte entry, indexed by handle & 0xffff
inline constexpr std::size_t kEquipmentCsIndexEntrySize = 4;   // FACT: scale 4 in the movzx at +0x0e (SIB byte 0x88)
inline constexpr std::size_t kEquipmentCsRecords = 0xf8;       // FACT: pointer to the record array
inline constexpr std::size_t kEquipmentRecordSize = 0x58;      // FACT: imul at +0x1a; the setter's imul is the same (0x140d49902)
inline constexpr std::size_t kEquipmentRecordWeaponSlot = 0x18;  // FACT: this function's read; SetWeaponSlot 0x140d498e0 writes it

// Other record fields the same component's getters and its weapon setter read, for the MEDIGUN code that reads them through
// Cat's offsets. FACT: that a getter or the setter reads that offset; what the field means is the grade beside it.
//   +0x10 dword: read by SetWeaponSlot (0x140d498e0: cmp dword [rdi+0x10], 0 then +0x14 decides whether it broadcasts the
//         update). INFERRED: "this machine's player" (Cat's reading in Hooked_Slot; the decision that a nonzero +0x10 or +0x14
//         makes SetWeaponSlot call BroadcastPlayerEquipmentUpdate 0x140d43d90 fits an owner flag, but the field is not named).
//   +0x30 dword: GetField_Small_H 0x140cea1d0 returns it. INFERRED: the weapon arm (the Quest names a GetWeaponArm; Cat's
//         `g_local_arm`); the PC getter is unnamed and its body is 7 instructions with the same index step.
//   +0x38 16 bytes: GetField_Small_G 0x140cea1a0 copies them out (movups). INFERRED: the weapon actor pair (Cat reads +0x38 and
//         +0x40 as w0, w1).
inline constexpr std::size_t kEquipmentRecordLocalFlag = 0x10;
inline constexpr std::size_t kEquipmentRecordWeaponArm = 0x30;
inline constexpr std::size_t kEquipmentRecordWeaponActors = 0x38;
inline constexpr std::uint64_t kPcWeaponArmGetter = 0x140cea1d0;     // GetField_Small_H: dword, FACT body; role INFERRED
inline constexpr std::uint64_t kPcWeaponActorsGetter = 0x140cea1a0;  // GetField_Small_G: 16 bytes, FACT body; role INFERRED

// Where the weapon slot is written, so a writer and a reader are one slot (FACT, 0x140d498e0 decode): PC SetWeaponSlot
// `(cs, handle u32, value u64)` writes +0x18 only when it changed, then calls HandleWeaponChange 0x140cec740 (ReVault names).
inline constexpr std::uint64_t kPcSetWeaponSlot = 0x140d498e0;

// The six call sites (FACT: each is `call 0x140cea200`; the E8 rel32 bytes are read and site + 5 + rel32 equals the getter).
// `role` is what the function does with the slot; its grade says how the role was read.
enum class CallerRole : std::uint8_t {
  kStateExporter,          // Execute 0x14015c290: copies the loadout into the serialized state
  kWeaponChangeCallback,   // 0x140186db0: stores the slot in a user-stat record
  kUserLoadoutSnapshot,    // 0x1401add80: the weapon, ordnance and tactical-mod slots of one user into a snapshot
  kLookupExpression,       // 0x140f0acb0 CR15NetPlayerEquipmentLookupExpression: script expression, by equipment type
  kLookupFromUserId,       // 0x140f0b7e0 CR15NetPlayerEquipmentLookupFromUserIDExpression: the same, by user id
  kWeaponSlotExpression,   // 0x140f0d220 R15NetPlayerEquipmentWeaponSlotExpression: script expression for the weapon slot only
};

struct Caller {
  std::uint64_t function;
  std::uint64_t site;                                           // the call instruction's VA
  std::array<std::uint8_t, kCallInstructionSize> bytes;         // E8 rel32, as read
  CallerRole role;
  Grade roleGrade;
};

// Roles, as read:
//  - kLookupExpression, kLookupFromUserId, kWeaponSlotExpression: FACT. The function names are the literals each body passes to
//    its error report (ScriptComponentError / CString::Format): "CR15NetPlayerEquipmentLookupExpression", "...LookupFromUserID
//    Expression", and for 0x140f0d220 "R15NetPlayerEquipmentWeaponSlotExpression" (the literal as ReVault shows it). The first
//    two compare the equipment-type symbol of their node and call this getter for 0x41d2d0381b330810, the +0x28 getter
//    0x140ce7eb0 for 0x2fd09d9a5075538f and the +0x20 getter 0x140ce5d20 for 0x2fd68d96527d4393; any other symbol is the
//    error "Invalid equipment type %s". The third calls this getter with no symbol test: it is the weapon-only expression. Cat's comment
//    calls its caller "the gun enable manager's weapon slot expression": the return address matches (0x140f0dc45 is the E8 at
//    0x140f0dc40 plus 5, and his MANAGER_CALL_BYTES at MANAGER_RET_RVA - 5 are those 5 bytes, FACT); that the caller up the stack
//    is the gun enable manager is his statement and NOT ESTABLISHED here.
//  - kStateExporter: FACT that it calls the getter, then the arm getter 0x140cea1d0, then the +0x20 and +0x28 getters, and writes
//    serialized keys through 0x1405fdb30 with the format "teams[%hu]|players[%hu]|Ordnance" (read). INFERRED that this getter's
//    result goes to the Weapon key (the Weapon format string was not read; a comment on the function says it is a state exporter).
//  - kWeaponChangeCallback: INFERRED. The body stores the result at [record+0x418], increments [record+0x420] and passes it to
//    0x1401cc460; the Quest OnWeaponChangeCB 0x13a82f8 (symbol) does the same store at +0x418 with GetWeaponSlot: the PC function
//    is its twin by that match, not by a name.
//  - kUserLoadoutSnapshot: FACT body (weapon through this getter, then the +0x28 and +0x20 getters, into three fields of one
//    structure, then 0x1401cc460 for 0, 1 and 2); called from UserSpawned 0x1401cac00 and 0x1401a6230 (callers read in ReVault).
inline constexpr std::array<Caller, 6> kPcCallers = {{
    {0x14015c290, 0x14015c539, {0xe8, 0xc2, 0xdc, 0xb8, 0x00}, CallerRole::kStateExporter, Grade::kInferred},
    {0x140186db0, 0x14018705e, {0xe8, 0x9d, 0x31, 0xb6, 0x00}, CallerRole::kWeaponChangeCallback, Grade::kInferred},
    {0x1401add80, 0x1401aded5, {0xe8, 0x26, 0xc3, 0xb3, 0x00}, CallerRole::kUserLoadoutSnapshot, Grade::kFact},
    {0x140f0acb0, 0x140f0b679, {0xe8, 0x82, 0xeb, 0xdd, 0xff}, CallerRole::kLookupExpression, Grade::kFact},
    {0x140f0b7e0, 0x140f0bac0, {0xe8, 0x3b, 0xe7, 0xdd, 0xff}, CallerRole::kLookupFromUserId, Grade::kFact},
    {0x140f0d220, 0x140f0dc40, {0xe8, 0xbb, 0xc5, 0xdd, 0xff}, CallerRole::kWeaponSlotExpression, Grade::kFact},
}};

inline constexpr std::uint64_t kPcWeaponSlotExpressionReturn = 0x140f0dc45;  // FACT: Cat's MANAGER_RET_RVA 0xf0dc45 + the image base
inline constexpr std::uint64_t kImageBase = 0x140000000;                    // FACT (AGENTS.md; echovr.exe)
inline constexpr std::uint64_t kEquipmentTypeWeaponSymbol = 0x41d2d0381b330810;  // FACT as a compared constant; its name is NOT ESTABLISHED

// Quest twin (libr15.so, ReVault VAs). FACT: the function and its name (the binary's own symbol) and its body. ReVault's
// thunk_FUN_0227d0d8 at 0xfd2df0 has one callee edge, to the function (an indirect call); a hook belongs on the function. The Quest prologue bytes are NOT recorded here: the A64 build is not hooked by this slice.
inline constexpr std::uint64_t kQuestWeaponSlotGetter = 0x227d0d8;
inline constexpr std::uint64_t kQuestSetWeaponSlot = 0x227ca84;  // FACT as the binary's symbol `CR15NetPlayerEquipmentCS::SetWeaponSlot`; its body is not read here
inline constexpr std::uint64_t kQuestWeaponSlotThunk = 0xfd2df0;

}  // namespace nevr_combat_medigun
