#pragma once
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its SlotDamageable and the shooter lookup
// of Hooked_Damage. These are the damageable of a hit's shooter, for the boosted-shooter bonus (ShooterBonusDamage, overcharge_rules.h).
//
// The game calls are injected: the slot lookup (the game's shooter function, row 5) and the actor and handle lookups (row 6) are
// functions the binding passes, so this header reads only the slot table it is given and calls nothing of the game's.
//
// Proof basis (coordinator, 06:58 CST): ReVault raw reads. Row 5's read: the game's shooter function at PC 0x1401c9520 takes (game,
// out, shooter): it resolves the shooter's entity by component (ResolveEntityByComponent, PC 0x140ce12b0, with game+0x2b08) and
// writes the handle through ResolveHandle (PC 0x1401c92d0). Row 6's read: the slot record at PC 0x1401c76b0 copies 16 bytes from
// game + slot * 0x250 + 0x180 and then calls ResolveEntityComponent (PC 0x140363610). The upper 8 bytes of that copy are the actor
// id Cat keys on; the reconstructed name CPlayerSlot::GetPosition describes the copy as a position, which the read does not support.
// Unproven until the in-game check after cutover.
// The binding that makes the game calls owns two of Cat's guards, which this header cannot have: it refuses an unset player symbol
// (Cat's !g_player_symbol, powerboost.cpp:220), and it guards its game calls with SEH (Cat's NEVR_FAULT_TRY, powerboost.cpp:208-236). This
// header takes the symbol as a value and calls nothing, so it cannot tell an unset symbol from a set one.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "combat/overcharge/overcharge_rules.h"

namespace nevr_combat::overcharge {

inline constexpr std::uint32_t kSlotNone = 0xffffffffu;      // Cat's ~0 for a handle or a slot that names no player
inline constexpr std::uint64_t kNoShooter = ~std::uint64_t{0};  // Cat's ~0ull for a shooter that is not known
inline constexpr std::uint32_t kSlotIndexMask = 0xffffu;     // the slot's index: 16 bits
inline constexpr std::uint32_t kSlotGenShift = 16;           // the slot's generation: the bits above the index
inline constexpr std::uint16_t kSlotGenNone = 0xffffu;       // a generation no slot carries
inline constexpr std::size_t kSlotEntries = 16;              // the table holds 16 slots (Cat: idx >= 16 is refused)
inline constexpr std::size_t kSlotTableValue = 0x138;        // u16 value of slot idx at +0x138 + idx * 4
inline constexpr std::size_t kSlotTableGen = 0x13a;          // u16 generation of slot idx at +0x13a + idx * 4
inline constexpr std::size_t kSlotTableStride = 4;
inline constexpr std::uint16_t kSlotValueNone = 0xffffu;     // a value that names no player record
// The damageable system's find (vtable +0x1b0, echovr.exe 0x1402d4d10) writes a 32-bit 0xffff, not ~0, when it holds no damageable for the
// (actor, symbol) key (`MOV dword ptr [R12], 0xffff` at 0x1402d4e19); a found handle is index | generation << 16 with a real index.
inline constexpr std::uint32_t kFindNotFoundIndex = 0xffffu;

namespace detail {

// A little-endian u16 at byte offset `at` of the table; the caller has checked the offset is in range.
inline std::uint16_t ReadU16(const std::uint8_t* game, std::size_t at) {
  std::uint16_t v = 0;
  std::memcpy(&v, game + at, sizeof v);
  return v;
}

}  // namespace detail

// The damageable of the player in `slot` (index | generation << 16), or kSlotNone. `game` is the damageable system's game object
// (the damageable system's +0xB8); actorOf(value) gives the actor id of the table value, handleOf(actor, symbol) the damageable of
// the actor for the player symbol (Cat's find through the system's +0x1B0 call).
template <typename ActorOf, typename HandleOf>
std::uint32_t SlotDamageable(const std::uint8_t* game, std::uint32_t slot, std::uint64_t playerSymbol, ActorOf actorOf,
                             HandleOf handleOf) {
  if (game == nullptr) return kSlotNone;
  const std::uint32_t idx = slot & kSlotIndexMask;
  const std::uint32_t gen = slot >> kSlotGenShift;
  if (idx >= kSlotEntries || gen == kSlotGenNone) return kSlotNone;
  const std::size_t entry = idx * kSlotTableStride;
  if (detail::ReadU16(game, kSlotTableGen + entry) != gen) return kSlotNone;
  const std::uint16_t value = detail::ReadU16(game, kSlotTableValue + entry);
  if (value == kSlotValueNone) return kSlotNone;
  const std::optional<std::uint64_t> actor = actorOf(value);
  if (!actor.has_value()) return kSlotNone;
  const std::optional<std::uint32_t> handle = handleOf(*actor, playerSymbol);
  if (!handle.has_value() || (*handle & kSlotIndexMask) == kFindNotFoundIndex) return kSlotNone;
  return *handle;
}

// The damageable of a hit's shooter: the shooter's slot from slotOf(shooter) (the game's shooter function), then that slot's
// damageable. A hit outside the apply path, or with no known shooter, has none (Cat's t_in_apply and t_shooter checks).
template <typename SlotOf, typename DamageableOf>
std::uint32_t ShooterDamageable(bool inApply, std::uint64_t shooter, SlotOf slotOf, DamageableOf damageableOf) {
  if (!inApply || shooter == kNoShooter) return kSlotNone;
  const std::optional<std::uint32_t> slot = slotOf(shooter);
  if (!slot.has_value() || *slot == kSlotNone) return kSlotNone;
  return damageableOf(*slot);
}

// The shooter's damageable is boosted when its own use's window is open (OverchargeRules::SelfOpen; EchoCombat's AddBoost for the user).
// kSlotNone is refused here as well: its low 16 bits would match another damageable's, and Cat refuses it too (powerboost.cpp
// Hooked_Damage, from != 0xffffffff).
inline bool ShooterBoosted(const OverchargeRules& rules, std::uint32_t shooterDamageable, std::uint64_t nowMs) {
  return shooterDamageable != kSlotNone && rules.SelfOpen(shooterDamageable, nowMs);
}

}  // namespace nevr_combat::overcharge
