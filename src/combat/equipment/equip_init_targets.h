// equip_init_targets.h: what the EquipInit observer (seam S52) needs from echovr.exe, pinned before anything is hooked.
// Each value says where it was read and its grade:
//   FACT: read in the ReVault raw disassembly of echovr.exe (project echovr, binary echovr.exe), instruction by
//     instruction, with revault_function (reconstruction_packet) on 2026-11-23. The same 24 bytes are the check the
//     existing owner of this VA makes (src/runtime/combat/veilnet.cpp, kEquipInitHead, EQUIP_INIT_RVA).
//   INFERRED: reasoned from reads; the basis is named beside the value.
//   NOT ESTABLISHED: not read. Nothing may use it until it is. The PE file itself was not read (no game install in this
//     tree), so the bytes are FACT from ReVault's copy of the binary, not from the PE file on disk.
// The model is src/combat/medigun/medigun_targets.h: the pins hold addresses and bytes, never logic.
//
// THE FUNCTION. EquipInit is ReVault's FUN_140cf5e60 (size 966, one raw decompilation, name not reconstructed). It takes
// (component cs, entry, data, ref, index). It does not look the record up: the pool driver 0x140C78B50 finds it through the
// u16 map at cs+0xC8 and the 0x58-byte entries at cs+0xF8 (the release's kIndexTableOffset and kRecordsOffset) and passes it
// as `entry`, the second argument (a) high confidence, nevr-giveyouup answer 2a.md. EquipInit's CSortedMap::Find on cs+0x80
// keys R14PlayerNav and decides only whether that record is local. What the driver passes as `index` (the fifth argument,
// its high word included) is NOT ESTABLISHED here: 2a.md does not give the driver's computation of it. Then fills the
// record's three slots (weapon +0x18, tac mod +0x20, ordnance +0x28) from the client profile through CJson lookups, and,
// when the record is the local player's (the decompiled `*(int *)(param_1 + 0x130) = param_5`), writes this machine's index
// at cs+0x130. veilnet.cpp reads that same field as this machine's player index (LocalEntry), so FACT: cs+0x130 is the
// local player's index, and FFFFh is no player.
//
// CALLERS. FACT: ReVault's raw decompilation of FUN_140d02390 (VA 0x140d02390, the name the tree's sdk registry gives
// VA_EQUIPMENT_INIT in sdk/include/nevr/pc/address_registry.h) passes 0x140cf5e60 as the callback argument of
// fcn.140c78b50 (0x140c78b50, 1716 bytes), which runs a loop over the component's 0x40-byte records (param_2[6] entries).
// INFERRED: EquipInit runs once per equipment record on the equipment-init event, not per frame: FUN_140d02390 is reached
// from FUN_140d2daf0 through five data references and from one table entry at 0x14217af60 (revault_xrefs), so its
// dispatcher is not a per-frame loop as far as ReVault's graph shows. NOT ESTABLISHED: the call count per second, per frame
// or per match. No measurement build has counted it (ADR 0038 section 2), so the hot-path form is not chosen here.
//
// NAMES. Every name here is ours. The game binary has none for EquipInit; "EquipInit" is the seam's name, and the
// veilnet.cpp comment calls it "its init".
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_equipment {

// The image base of echovr.exe (AGENTS.md "Reverse engineering": ImageBase 0x140000000). FACT.
inline constexpr std::uint64_t kImageBase = 0x140000000;

// EquipInit's RVA. FACT: ReVault VA 0x140cf5e60 = base + 0xcf5e60; the same constant is veilnet.cpp's EQUIP_INIT_RVA.
inline constexpr std::uint64_t kEquipInitRva = 0xCF5E60;
inline constexpr std::uint64_t kEquipInitVa = kImageBase + kEquipInitRva;

// The bytes a hook overwrites are the first kEquipInitPrologueSize bytes: nine whole instructions, ending before the
// instruction at 0x140cf5e78 (XOR EAX,EAX). FACT: ReVault's per-instruction listing of 0x140cf5e60..0x140cf5e77.
inline constexpr std::size_t kEquipInitPrologueSize = 24;
inline constexpr std::uint64_t kPrologueEndRva = 0xCF5E78;  // FACT: the first byte after the pinned bytes

static_assert(kPrologueEndRva - kEquipInitRva == kEquipInitPrologueSize,
              "the pinned prologue must end on an instruction boundary: the next instruction starts at kPrologueEndRva");

inline constexpr std::array<std::uint8_t, kEquipInitPrologueSize> kEquipInitPrologue = {
    0x48, 0x89, 0x4C, 0x24, 0x08,  // MOV [RSP+8],RCX
    0x55,                          // PUSH RBP
    0x53,                          // PUSH RBX
    0x56,                          // PUSH RSI
    0x57,                          // PUSH RDI
    0x41, 0x54,                    // PUSH R12
    0x41, 0x55,                    // PUSH R13
    0x41, 0x56,                    // PUSH R14
    0x41, 0x57,                    // PUSH R15
    0x48, 0x8B, 0xEC,              // MOV RBP,RSP
    0x48, 0x83, 0xEC, 0x58,        // SUB RSP,0x58
};

// The offset of the local player's index in the component (cs), written from the call's fifth argument. FACT: the
// decompilation's `*(int *)(param_1 + 0x130) = param_5`, read by veilnet.cpp's LocalEntry as cs + 0x130.
inline constexpr std::uint64_t kEquipInitLocalIndexOffset = 0x130;
// The value that means no player. FACT as the tree reads it: veilnet.cpp's LocalEntry returns false on `idx == 0xffff`
// (the game's own reads of cs+0x130 are not in this file; the 0xffff of the decompilation's `local_58` is a different local).
inline constexpr std::uint32_t kNoPlayerIndex = 0xFFFF;

// The tac mod's slot and the record layout are the release's (src/runtime/patch/equipment_refire_rules.h: Slot::kTacMod,
// kRecordValueOffset[1] = 0x20, kIndexTableOffset, kRecordsOffset, kRecordStride): no copy of them lives here (one implementation).
// The setter that writes the tac mod: 0x140D43F00 is CR15NetPlayerEquipmentCS::SetAbilitySlot (100 B) and sets the tac mod at +0x20;
// (b) medium, nevr-giveyouup answer 2b.md (that file's own last line says "Confidence: high"; the medium label is nevr-pm's ruling).

}  // namespace nevr_combat_equipment
