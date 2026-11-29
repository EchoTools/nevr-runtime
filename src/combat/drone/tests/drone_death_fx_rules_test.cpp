// Tests for combat/drone/drone_death_fx_rules.h: the drone death explosion's queue outcome, its released-context check and the
// replay's order (runtime/combat/bindings/drone_observers.cpp QueueDeathFx, CtxUsable, SpawnDeathFx). Each
// case is one branch of the rule; the expected values are the dronefix code's.
#include "combat/drone/drone_death_fx_rules.h"

#include <gtest/gtest.h>

#include <cstdint>

namespace dfx = nevr_drone_death_fx;

namespace {

constexpr std::uint64_t kLiveDataBlock = 0x1234;     // any nonzero data block: the context was not released
constexpr std::uint64_t kReleasedDataBlock = 0;      // the block reads 0 once the context is released
constexpr std::uint64_t kOtherLiveDataBlock = 0xFFFFFFFFFFFFFFFFull;  // a second distinct live value
constexpr int kStubBit = 1;           // bit of the combination loop: the spawn stub is installed
constexpr int kUsableBit = 2;         // bit of the combination loop: the context is usable
constexpr int kStubUsableCombos = 4;  // every combination of the two bits

}  // namespace

TEST(DroneDeathFxRules, QueueTakenNeedsNoSoundsOffNow) {
  EXPECT_EQ(dfx::QueueOutcomeOf(true), dfx::QueueOutcome::kQueued);
}

TEST(DroneDeathFxRules, QueueRefusedSwitchesTheSoundsOffNow) {
  EXPECT_EQ(dfx::QueueOutcomeOf(false), dfx::QueueOutcome::kSoundsOffNow);
}

TEST(DroneDeathFxRules, NoContextIsNeverUsable) {
  EXPECT_FALSE(dfx::CtxUsableOf(false, kLiveDataBlock));
  EXPECT_FALSE(dfx::CtxUsableOf(false, kOtherLiveDataBlock));
  EXPECT_FALSE(dfx::CtxUsableOf(false, kReleasedDataBlock));
}

TEST(DroneDeathFxRules, ReleasedContextIsNotUsable) {
  EXPECT_FALSE(dfx::CtxUsableOf(true, kReleasedDataBlock));
}

TEST(DroneDeathFxRules, LiveContextIsUsable) {
  EXPECT_TRUE(dfx::CtxUsableOf(true, kLiveDataBlock));
  EXPECT_TRUE(dfx::CtxUsableOf(true, kOtherLiveDataBlock));
}

TEST(DroneDeathFxRules, ReplayNeedsBothTheStubAndAUsableContext) {
  for (int bits = 0; bits < kStubUsableCombos; ++bits) {
    const bool stub = (bits & kStubBit) != 0;
    const bool usable = (bits & kUsableBit) != 0;
    SCOPED_TRACE(::testing::Message() << "stub=" << stub << " usable=" << usable);
    const dfx::ReplayAction want = !stub    ? dfx::ReplayAction::kSkipNoSpawnStub
                                   : !usable ? dfx::ReplayAction::kSkipReleasedContext
                                             : dfx::ReplayAction::kReplay;
    EXPECT_EQ(dfx::ReplayOf(stub, usable), want);
  }
}

TEST(DroneDeathFxRules, MissingStubIsReportedBeforeAReleasedContext) {
  EXPECT_EQ(dfx::ReplayOf(false, false), dfx::ReplayAction::kSkipNoSpawnStub);
}

TEST(DroneDeathFxRules, ReleasedContextWithAStubIsSkipped) {
  EXPECT_EQ(dfx::ReplayOf(true, false), dfx::ReplayAction::kSkipReleasedContext);
}

TEST(DroneDeathFxRules, UsableContextWithAStubIsReplayed) {
  EXPECT_EQ(dfx::ReplayOf(true, true), dfx::ReplayAction::kReplay);
}
