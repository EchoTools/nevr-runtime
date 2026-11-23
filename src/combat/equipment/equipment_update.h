// equipment_update.h: the body of an equipment-update message, decoded from the bytes the game's listener receives (seam S53,
// area k). Platform-free: it reads a byte buffer and a pair of table words, and calls nothing of the game, so the same decode serves
// the PC listener and the Quest twin. Pinned by tests/equipment_update_test.cpp.
//
// The field offsets are the payload's (SMsg+0x10, the offset peer_message_targets.h holds as msgPayload, FACT on both binaries),
// read in ReVault's raw decompilation of echovr.exe 0x140d37300 (ghidra 12.1.3). The disassembly was read to its 40th instruction;
// the reads below are from the decompilation (FACT as a read of the raw decompilation, not as disassembly).
//   +0x00  u32   the slot handle: the low 16 bits are the index, the high 16 the generation (FACT: the decompiler's conditions)
//   +0x08  u64   the weapon value, stored at the slot record's +0x18 (FACT: the compare with *(record+0x18))
//   +0x10  u64   the ability value, stored at record +0x20 (FACT)
//   +0x18  u64   the grenade value, stored at record +0x28 (FACT)
//   +0x20  i32   the ordnance word, stored at record +0x30 (FACT)
// The smallest body the game reads ends at +0x24 (the last read is the i32 at +0x20): kMinBodyBytes is INFERRED from that. The
// message's full size is NOT ESTABLISHED, so a longer body is decoded from the same offsets and nothing past +0x24 is read.
//
// The handle's table is the game's own (FACT: the decompiler reads it at the net game's +0x138 index and +0x13a generation words,
// 4 bytes per slot, peer_message_targets.h slotIndexTable): HandleIsLive is the game's own test, written as a predicate, so the
// caller reads the two words and asks. A handle the game does not resolve is refused here, never clamped to a slot.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

namespace nevr_combat_equipment {

/// The slot count of the handle table: an index is a slot only below this (FACT: the decompiler's `(ushort)h < 0x10`).
inline constexpr std::uint32_t kHandleSlots = 0x10;
/// The no-slot word of a generation and of a table index (FACT: the decompiler compares both with -1).
inline constexpr std::uint16_t kNoSlotWord = 0xFFFF;
/// The smallest body: the end of the last field read (INFERRED, see above).
inline constexpr std::size_t kMinBodyBytes = 0x24;

inline constexpr std::size_t kHandleOffset = 0x00;
inline constexpr std::size_t kWeaponOffset = 0x08;
inline constexpr std::size_t kAbilityOffset = 0x10;
inline constexpr std::size_t kGrenadeOffset = 0x18;
inline constexpr std::size_t kOrdnanceOffset = 0x20;

struct Update {
  std::uint32_t handle = 0;
  std::uint64_t weapon = 0;
  std::uint64_t ability = 0;
  std::uint64_t grenade = 0;
  std::int32_t ordnance = 0;
};

/// Decodes a body of `len` bytes at `body` (the caller passes readable memory of that length). A body shorter than
/// kMinBodyBytes is refused, not decoded partly. Values are little-endian, as the x86-64 game writes them.
inline std::optional<Update> DecodeUpdate(const std::uint8_t* body, std::size_t len) {
  if (len < kMinBodyBytes) return std::nullopt;
  Update update;
  std::memcpy(&update.handle, body + kHandleOffset, sizeof update.handle);
  std::memcpy(&update.weapon, body + kWeaponOffset, sizeof update.weapon);
  std::memcpy(&update.ability, body + kAbilityOffset, sizeof update.ability);
  std::memcpy(&update.grenade, body + kGrenadeOffset, sizeof update.grenade);
  std::memcpy(&update.ordnance, body + kOrdnanceOffset, sizeof update.ordnance);
  return update;
}

/// The mask of a handle's index, its low 16 bits (FACT: the decompiler's `(ushort)h`).
inline constexpr std::uint32_t kHandleIndexMask = 0xFFFFU;
/// The shift of a handle's generation, its high 16 bits (FACT: the decompiler's `h >> 0x10`).
inline constexpr unsigned kHandleGenerationShift = 16;

/// The index of a handle: its low 16 bits.
constexpr std::uint32_t HandleIndex(std::uint32_t handle) { return handle & kHandleIndexMask; }

/// The generation of a handle: its high 16 bits.
constexpr std::uint16_t HandleGeneration(std::uint32_t handle) {
  return static_cast<std::uint16_t>(handle >> kHandleGenerationShift);
}

/// The game's own resolution test (FACT: the decompiler's conditions on 0x140d37300): the index is below kHandleSlots, the
/// handle's generation is not the no-slot word, the table's generation at that index equals the handle's, and the table's index
/// word at that slot is not the no-slot word. The two table words are the game's, read by the caller.
constexpr bool HandleIsLive(std::uint32_t handle, std::uint16_t tableGeneration, std::uint16_t tableIndex) {
  return HandleIndex(handle) < kHandleSlots && HandleGeneration(handle) != kNoSlotWord &&
         tableGeneration == HandleGeneration(handle) && tableIndex != kNoSlotWord;
}

}  // namespace nevr_combat_equipment
