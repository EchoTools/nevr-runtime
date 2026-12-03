// Tests for the shooter's damageable (src/combat/overcharge/shooter_slot.h): the slot table read, every refusal of a slot, the shooter
// lookup, the boost check through OverchargeRules, and the bonus it feeds. Native: no Windows header and no Wine. The game's lookups
// are fakes that record their arguments in their own variables.

#include "combat/overcharge/shooter_slot.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <cstdint>
#include <optional>

namespace {

namespace oc = nevr_combat::overcharge;

constexpr std::size_t kGameBytes = 0x200;
constexpr std::uint64_t kPlayerSymbol = 0x0123456789abcdefull;
constexpr std::uint32_t kHandle = 0x00010007u;          // a damageable handle (index 7, generation 1)
constexpr std::uint32_t kOtherHandle = 0x00020009u;
constexpr std::uint16_t kValue = 0x0102u;               // a player record's value in the table
constexpr std::uint16_t kGen = 5;                       // a slot's generation in the table
constexpr std::uint32_t kSlotIdx = 3;
constexpr std::uint32_t kSlot = kSlotIdx | (static_cast<std::uint32_t>(kGen) << oc::kSlotGenShift);
constexpr std::uint64_t kActorFromValue = 0x1000u;      // the fake actor id of a value: 0x1000 + value
constexpr std::uint16_t kValueBase = 0x100u;            // the first value of the per-index test: kValueBase + idx
constexpr std::uint32_t kIndexOutOfRange = oc::kSlotEntries;
constexpr std::uint32_t kGenMismatch = kGen + 1;
constexpr std::uint32_t kNoGenSlot = kSlotIdx | (static_cast<std::uint32_t>(oc::kSlotGenNone) << oc::kSlotGenShift);
constexpr std::size_t kEntryStride = oc::kSlotTableStride;

constexpr std::uint64_t kDrPermille = 20;
constexpr std::uint32_t kUseSeconds = 10;
constexpr std::uint64_t kUseAtMs = 1000;
constexpr std::uint64_t kUseEndMs = kUseAtMs + kUseSeconds * oc::kMsPerSecond;
constexpr std::uint32_t kShooterDamageable = 7;
constexpr std::uint32_t kShooterOtherGeneration = 0x00020007u;  // index 7 with another generation: the same index for Cat's boost
constexpr std::uint32_t kOtherDamageable = 8;
constexpr std::uint64_t kPeer = 42;
constexpr float kDamage = 10.0f;
constexpr float kBodyPlusBonus = kDamage + oc::kBodyBonusDamage;
constexpr int kBodyPart = 2;
constexpr std::uint64_t kShooterId = 0xabcdu;

// The table of a game object, with one slot written.
void WriteSlot(std::array<std::uint8_t, kGameBytes>& game, std::size_t idx, std::uint16_t gen, std::uint16_t value) {
  const std::size_t entry = idx * kEntryStride;
  std::memcpy(game.data() + oc::kSlotTableGen + entry, &gen, sizeof gen);
  std::memcpy(game.data() + oc::kSlotTableValue + entry, &value, sizeof value);
}

// Fakes. Each one writes what it was given into its own record.
struct Fakes {
  int actorCalls = 0;
  std::uint16_t lastValue = 0;
  int handleCalls = 0;
  std::uint64_t lastActor = 0;
  std::uint64_t lastSymbol = 0;
  bool actorNone = false;
  bool handleNone = false;
  std::uint32_t handleValue = kHandle;
  std::optional<std::uint64_t> actorOf(std::uint16_t value) {
    ++actorCalls;
    lastValue = value;
    if (actorNone) return std::nullopt;
    return kActorFromValue + value;
  }
  std::optional<std::uint32_t> handleOf(std::uint64_t actor, std::uint64_t symbol) {
    ++handleCalls;
    lastActor = actor;
    lastSymbol = symbol;
    if (handleNone) return std::nullopt;
    return handleValue;
  }
};

TEST(ShooterSlotTable, AValidSlotReadsItsValueAndNamesItsActorAndSymbol) {
  std::array<std::uint8_t, kGameBytes> game{};
  WriteSlot(game, kSlotIdx, kGen, kValue);
  Fakes f;
  const std::uint32_t got = oc::SlotDamageable(game.data(), kSlot, kPlayerSymbol,
                                               [&](std::uint16_t v) { return f.actorOf(v); },
                                               [&](std::uint64_t a, std::uint64_t s) { return f.handleOf(a, s); });
  EXPECT_EQ(got, kHandle);
  EXPECT_EQ(f.lastValue, kValue);
  EXPECT_EQ(f.lastActor, kActorFromValue + kValue);
  EXPECT_EQ(f.lastSymbol, kPlayerSymbol);
  EXPECT_EQ(f.actorCalls, 1);
  EXPECT_EQ(f.handleCalls, 1);
}

TEST(ShooterSlotTable, EveryIndexReadsItsOwnEntry) {
  for (std::size_t idx = 0; idx < oc::kSlotEntries; ++idx) {
    SCOPED_TRACE(idx);
    std::array<std::uint8_t, kGameBytes> game{};
    const std::uint16_t gen = static_cast<std::uint16_t>(idx + 1);
    const std::uint16_t value = static_cast<std::uint16_t>(kValueBase + idx);
    WriteSlot(game, idx, gen, value);
    Fakes f;
    const std::uint32_t slot = static_cast<std::uint32_t>(idx) | (static_cast<std::uint32_t>(gen) << oc::kSlotGenShift);
    EXPECT_EQ(oc::SlotDamageable(game.data(), slot, kPlayerSymbol,
                                 [&](std::uint16_t v) { return f.actorOf(v); },
                                 [&](std::uint64_t a, std::uint64_t s) { return f.handleOf(a, s); }),
              kHandle);
    EXPECT_EQ(f.lastValue, value);
  }
}

TEST(ShooterSlotTable, EveryRefusalIsKSlotNoneAndCallsNothingPastIt) {
  std::array<std::uint8_t, kGameBytes> game{};
  WriteSlot(game, kSlotIdx, kGen, kValue);
  const auto actor = [](Fakes& f) { return [&f](std::uint16_t v) { return f.actorOf(v); }; };
  const auto handle = [](Fakes& f) { return [&f](std::uint64_t a, std::uint64_t s) { return f.handleOf(a, s); }; };

  {  // no game object
    Fakes f;
    EXPECT_EQ(oc::SlotDamageable(nullptr, kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    EXPECT_EQ(f.actorCalls, 0);
  }
  {  // an index past the table: its entry is written to match the slot, so only the bound refuses it
    std::array<std::uint8_t, kGameBytes> past{};
    WriteSlot(past, kIndexOutOfRange, kGen, kValue);
    Fakes f;
    EXPECT_EQ(oc::SlotDamageable(past.data(), kIndexOutOfRange | (static_cast<std::uint32_t>(kGen) << oc::kSlotGenShift),
                                 kPlayerSymbol, actor(f), handle(f)),
              oc::kSlotNone);
    EXPECT_EQ(f.actorCalls, 0);
  }
  {  // a generation that no slot carries: the table entry holds that generation too, so only the gen-none check refuses the slot
    std::array<std::uint8_t, kGameBytes> noGen{};
    WriteSlot(noGen, kSlotIdx, oc::kSlotGenNone, kValue);
    Fakes f;
    EXPECT_EQ(oc::SlotDamageable(noGen.data(), kNoGenSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    EXPECT_EQ(f.actorCalls, 0);
  }
  {  // the slot was reused: its generation moved on
    Fakes f;
    EXPECT_EQ(oc::SlotDamageable(game.data(), kSlotIdx | (static_cast<std::uint32_t>(kGenMismatch) << oc::kSlotGenShift),
                                 kPlayerSymbol, actor(f), handle(f)),
              oc::kSlotNone);
    EXPECT_EQ(f.actorCalls, 0);
  }
  {  // a value that names no record
    std::array<std::uint8_t, kGameBytes> empty{};
    WriteSlot(empty, kSlotIdx, kGen, oc::kSlotValueNone);
    Fakes f;
    EXPECT_EQ(oc::SlotDamageable(empty.data(), kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    EXPECT_EQ(f.actorCalls, 0);
  }
  {  // no actor for the value
    Fakes f;
    f.actorNone = true;
    EXPECT_EQ(oc::SlotDamageable(game.data(), kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    EXPECT_EQ(f.handleCalls, 0);
  }
  {  // the game's find writes a 32-bit 0xffff, not ~0, when it holds no damageable for the actor (echovr.exe 0x1402d4e19): not a player
    Fakes f;
    f.handleValue = oc::kFindNotFoundIndex;
    EXPECT_EQ(oc::SlotDamageable(game.data(), kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    f.handleValue = (0x1234u << oc::kSlotGenShift) | oc::kFindNotFoundIndex;  // whatever the generation bits say
    EXPECT_EQ(oc::SlotDamageable(game.data(), kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
  }
  {  // no damageable for the actor
    Fakes f;
    f.handleNone = true;
    EXPECT_EQ(oc::SlotDamageable(game.data(), kSlot, kPlayerSymbol, actor(f), handle(f)), oc::kSlotNone);
    EXPECT_EQ(f.handleCalls, 1);
  }
}

TEST(ShooterLookup, OnlyAnApplyHitWithAKnownShooterIsLookedUp) {
  int slotCalls = 0;
  int damageableCalls = 0;
  const auto slotOf = [&](std::uint64_t) -> std::optional<std::uint32_t> {
    ++slotCalls;
    return kSlot;
  };
  const auto damageableOf = [&](std::uint32_t slot) -> std::uint32_t {
    ++damageableCalls;
    return slot == kSlot ? kHandle : kOtherHandle;
  };
  EXPECT_EQ(oc::ShooterDamageable(false, kShooterId, slotOf, damageableOf), oc::kSlotNone);
  EXPECT_EQ(oc::ShooterDamageable(true, oc::kNoShooter, slotOf, damageableOf), oc::kSlotNone);
  EXPECT_EQ(slotCalls, 0);
  EXPECT_EQ(damageableCalls, 0);
  EXPECT_EQ(oc::ShooterDamageable(true, kShooterId, slotOf, damageableOf), kHandle);
  EXPECT_EQ(slotCalls, 1);
  EXPECT_EQ(damageableCalls, 1);
}

TEST(ShooterLookup, AShooterWithNoSlotHasNoDamageable) {
  int damageableCalls = 0;
  const auto noSlot = [](std::uint64_t) -> std::optional<std::uint32_t> { return std::nullopt; };
  const auto emptySlot = [](std::uint64_t) -> std::optional<std::uint32_t> { return oc::kSlotNone; };
  const auto damageableOf = [&](std::uint32_t) -> std::uint32_t {
    ++damageableCalls;
    return kHandle;
  };
  EXPECT_EQ(oc::ShooterDamageable(true, kShooterId, noSlot, damageableOf), oc::kSlotNone);
  EXPECT_EQ(oc::ShooterDamageable(true, kShooterId, emptySlot, damageableOf), oc::kSlotNone);
  EXPECT_EQ(damageableCalls, 0);
}

TEST(ShooterBoost, TheShooterIsBoostedWhileItsOwnUseIsOpen) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeer, oc::OverchargeUse{kShooterDamageable, static_cast<std::uint32_t>(kDrPermille), kUseSeconds, false},
                      kUseAtMs),
            oc::Refusal::kNone);
  EXPECT_TRUE(oc::ShooterBoosted(rules, kShooterDamageable, kUseAtMs));
  EXPECT_TRUE(oc::ShooterBoosted(rules, kShooterDamageable, kUseEndMs - 1));
  EXPECT_FALSE(oc::ShooterBoosted(rules, kShooterDamageable, kUseEndMs));
  EXPECT_FALSE(oc::ShooterBoosted(rules, kOtherDamageable, kUseAtMs));
  EXPECT_FALSE(oc::ShooterBoosted(rules, oc::kSlotNone, kUseAtMs));
  // Cat's boost matches the index (the low 16 bits), not the whole handle: the same index with another generation is boosted.
  EXPECT_TRUE(oc::ShooterBoosted(rules, kShooterOtherGeneration, kUseAtMs));
}

TEST(ShooterBoost, TheNoDamageableSentinelIsRefusedEvenWhereAWindowMatchesItsIndexBits) {
  oc::OverchargeRules rules;
  // A damageable whose index is 0xffff, the low 16 bits of kNoDamageable: its window must not make the sentinel boosted.
  constexpr std::uint32_t kIndexFfff = 0x0001ffffu;
  constexpr std::uint64_t kOtherPeer = kPeer + 1;
  ASSERT_EQ(rules.Use(kOtherPeer, oc::OverchargeUse{kIndexFfff, static_cast<std::uint32_t>(kDrPermille), kUseSeconds, false},
                      kUseAtMs),
            oc::Refusal::kNone);
  EXPECT_TRUE(rules.SelfOpen(kIndexFfff, kUseAtMs));
  EXPECT_FALSE(rules.SelfOpen(oc::kNoDamageable, kUseAtMs));
  EXPECT_FALSE(oc::ShooterBoosted(rules, oc::kSlotNone, kUseAtMs));
}

TEST(ShooterBonus, TheChainFeedsTheBodyAmountOnlyToABoostedGunHit) {
  std::array<std::uint8_t, kGameBytes> game{};
  WriteSlot(game, kSlotIdx, kGen, kValue);
  Fakes f;
  const auto slotOf = [](std::uint64_t) -> std::optional<std::uint32_t> { return kSlot; };
  const auto damageableOf = [&](std::uint32_t slot) {
    return oc::SlotDamageable(game.data(), slot, kPlayerSymbol, [&](std::uint16_t v) { return f.actorOf(v); },
                              [&](std::uint64_t a, std::uint64_t s) { return f.handleOf(a, s); });
  };
  const std::uint32_t shooter = oc::ShooterDamageable(true, kShooterId, slotOf, damageableOf);
  EXPECT_EQ(shooter, kHandle);

  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeer, oc::OverchargeUse{kHandle, static_cast<std::uint32_t>(kDrPermille), kUseSeconds, false}, kUseAtMs),
            oc::Refusal::kNone);
  const bool boosted = oc::ShooterBoosted(rules, shooter, kUseAtMs);
  EXPECT_TRUE(boosted);
  EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kDamage, boosted, /*gun=*/true, kBodyPart), kBodyPlusBonus);
  EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kDamage, boosted, /*gun=*/false, kBodyPart), kDamage);
  EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kDamage, false, /*gun=*/true, kBodyPart), kDamage);
}

}  // namespace
