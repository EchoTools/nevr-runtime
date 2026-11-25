// Tests of the spawn-orb decision (src/combat/match_control/orb_pause_rules.h). The constants and the pinned prologue are copied from
// the stock reconstruction in src/runtime/combat/orb_pause.h, so the test ties each copy to its other home.
#include "combat/match_control/orb_pause_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "runtime/combat/orb_pause.h"

namespace mc = nevr_combat::match_control;
namespace pure = nevr_combat::match_control::orb_pause;
namespace stock = nevr_combat::orb_pause;

namespace {

// Distinct values: a decision that confuses two of them fails a case.
constexpr std::uint64_t kSetValue = 0x0000000012345678ULL;
constexpr std::uint64_t kOtherSetValue = 0x00000000ABCDEF01ULL;
constexpr std::uint32_t kSpawnField = 0x1B2A3C4DU;
constexpr std::uint32_t kOtherField = 0x0F0E0D0CU;
constexpr std::size_t kLowDwordBits = 32;
constexpr std::size_t kUpperDwordFirstBit = 32;
constexpr std::size_t kQwordBits = 64;

}  // namespace

TEST(OrbPauseRules, ConstantsMatchTheStockReconstruction) {
  EXPECT_EQ(pure::kScript, stock::kScript);
  EXPECT_EQ(pure::kNodeRva, stock::kNodeRva);
  EXPECT_EQ(pure::kNodeId, stock::kNodeId);
  EXPECT_EQ(pure::kAccessorSlotRva, stock::kAccessorSlotRva);
  EXPECT_EQ(pure::kSpawnAccessFieldIdRva, stock::kSpawnAccessFieldIdRva);
  EXPECT_EQ(pure::kPreMatch, stock::kPreMatch);
  EXPECT_EQ(pure::kUnset, stock::kUnset);
  ASSERT_EQ(sizeof pure::kNodePrologue, sizeof stock::kNodePrologue);
  EXPECT_EQ(0, std::memcmp(pure::kNodePrologue, stock::kNodePrologue, sizeof stock::kNodePrologue));
}

TEST(OrbPauseRules, LiveIsSetAndNotPreMatch) {
  EXPECT_FALSE(pure::Live(pure::kUnset));
  EXPECT_FALSE(pure::Live(pure::kPreMatch));
  EXPECT_TRUE(pure::Live(0));  // 0 is a set value: only kUnset and kPreMatch are not live
  EXPECT_TRUE(pure::Live(kSetValue));
  EXPECT_TRUE(pure::Live(kOtherSetValue));
}

TEST(OrbPauseRules, ActedIsPreMatchOnlyWhilePaused) {
  EXPECT_EQ(pure::Acted(kSetValue, mc::PauseState::kOff), kSetValue);
  EXPECT_EQ(pure::Acted(kOtherSetValue, mc::PauseState::kOff), kOtherSetValue);
  EXPECT_EQ(pure::Acted(pure::kUnset, mc::PauseState::kOff), pure::kUnset);
  EXPECT_EQ(pure::Acted(kSetValue, mc::PauseState::kOn), pure::kPreMatch);
  EXPECT_EQ(pure::Acted(pure::kUnset, mc::PauseState::kOn), pure::kPreMatch);
  // Resuming (the countdown after PAUSE) leaves the round's orbs in place, so players can spawn back in.
  EXPECT_EQ(pure::Acted(kSetValue, mc::PauseState::kResuming), kSetValue);
}

TEST(OrbPauseRules, SpawnAccessReadIsInTheNodeForTheSpawnField) {
  EXPECT_TRUE(pure::IsSpawnAccessRead(kSpawnField, true, kSpawnField));
  EXPECT_FALSE(pure::IsSpawnAccessRead(kSpawnField, false, kSpawnField));  // the accessor's other callers are not the node
  EXPECT_FALSE(pure::IsSpawnAccessRead(kSpawnField, true, kOtherField));   // another field the node reads
}

TEST(OrbPauseRules, SpawnAccessReadComparesEveryLowDwordBit) {
  for (std::size_t bit = 0; bit < kLowDwordBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto flipped = static_cast<std::uint64_t>(kSpawnField ^ (std::uint32_t{1} << bit));
    EXPECT_FALSE(pure::IsSpawnAccessRead(kSpawnField, true, flipped));
  }
}

TEST(OrbPauseRules, SpawnAccessReadIgnoresTheUpperDword) {
  for (std::size_t bit = kUpperDwordFirstBit; bit < kQwordBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto with_upper = static_cast<std::uint64_t>(kSpawnField) | (std::uint64_t{1} << bit);
    EXPECT_TRUE(pure::IsSpawnAccessRead(kSpawnField, true, with_upper));
  }
}
