// Tests of the clock-hold decision (src/combat/match_control/clock_pause_rules.h). The constants and the fifteen rows (their RVAs,
// kinds, timer offsets, pinned bytes and names) are copied from the stock reconstruction in src/runtime/combat/clock_pause.h, so
// the test ties each copy to that header row by row.
#include "combat/match_control/clock_pause_rules.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

#include "runtime/combat/clock_pause.h"

namespace mc = nevr_combat::match_control;
namespace pure = nevr_combat::match_control::clock_pause;
namespace stock = nevr_combat::clock_pause;

namespace {

// Distinct values, so a mutant that swaps two inputs fails a case.
constexpr float kTimer = 5.25F;
constexpr float kOtherTimer = 8.5F;
constexpr float kNegativeTimer = -2.0F;
constexpr float kResult = 9.75F;
constexpr std::size_t kFlagBits = 8;
constexpr std::uint8_t kAllFlagBits = 0xFF;

}  // namespace

TEST(ClockPauseRules, ConstantsMatchTheStockReconstruction) {
  EXPECT_EQ(pure::kScript, stock::kScript);
  EXPECT_EQ(pure::kContextGlobals, stock::kContextGlobals);
  EXPECT_EQ(pure::kGameTimer, stock::kGameTimer);
  EXPECT_EQ(pure::kLobbyLockTimer, stock::kLobbyLockTimer);
  EXPECT_EQ(pure::kCountdownTimer, stock::kCountdownTimer);
  EXPECT_EQ(pure::kNodeNoWrite, stock::kNodeNoWrite);
  EXPECT_EQ(pure::kClockCount, stock::kClockCount);
}

TEST(ClockPauseRules, EveryRowMatchesTheStockReconstructionRowByRow) {
  ASSERT_EQ(pure::kClockCount, stock::kClockCount);
  for (std::size_t i = 0; i < pure::kClockCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(pure::kClocks[i].rva, stock::kClocks[i].rva);
    EXPECT_EQ(static_cast<std::uint8_t>(pure::kClocks[i].kind), static_cast<std::uint8_t>(stock::kClocks[i].kind));
    EXPECT_EQ(pure::kClocks[i].timer, stock::kClocks[i].timer);
    ASSERT_EQ(pure::kClocks[i].expected_len, stock::kClocks[i].expected_len);
    EXPECT_EQ(0, std::memcmp(pure::kClocks[i].expected, stock::kClocks[i].expected, stock::kClocks[i].expected_len));
    EXPECT_STREQ(pure::kClocks[i].name, stock::kClocks[i].name);
  }
}

TEST(ClockPauseRules, HeldOnlyWhilePauseIsSet) {
  EXPECT_FALSE(pure::Held(mc::PauseState::kOff));
  EXPECT_TRUE(pure::Held(mc::PauseState::kOn));
  EXPECT_TRUE(pure::Held(mc::PauseState::kResuming));  // the resume countdown holds the clocks too
}

TEST(ClockPauseRules, HeldValueIsTheClockAtZeroFrameTime) {
  EXPECT_EQ(pure::HeldValue(kTimer), kTimer);
  EXPECT_EQ(pure::HeldValue(0.0F), 0.0F);
  EXPECT_EQ(pure::HeldValue(kNegativeTimer), 0.0F);
  EXPECT_FALSE(std::signbit(pure::HeldValue(kNegativeTimer)));  // a clock below zero reads +0
  EXPECT_TRUE(std::signbit(pure::HeldValue(-0.0F)));            // -0.0 stays -0.0 (the game's comiss, jae keeps it)
  EXPECT_EQ(pure::HeldValue(std::numeric_limits<float>::quiet_NaN()), 0.0F);  // NaN compares false: 0
  EXPECT_EQ(pure::HeldValue(std::numeric_limits<float>::infinity()), std::numeric_limits<float>::infinity());
}

TEST(ClockPauseRules, HeldGameTimerKeepsTheOriginalOnlyWhenItIsTheTimerUnchanged) {
  // The engine's answer kept the timer: the result is that answer, bit for bit.
  const float unchanged = pure::HeldGameTimer(kTimer, kTimer);
  EXPECT_EQ(std::memcmp(&unchanged, &kTimer, sizeof kTimer), 0);
  // The engine's answer is another value: the clock is max(timer, 0) instead.
  EXPECT_EQ(pure::HeldGameTimer(kTimer, kResult), kTimer);
  EXPECT_EQ(pure::HeldGameTimer(kOtherTimer, kResult), kOtherTimer);
  EXPECT_EQ(pure::HeldGameTimer(kNegativeTimer, kResult), 0.0F);
  EXPECT_EQ(pure::HeldGameTimer(kNegativeTimer, kNegativeTimer), kNegativeTimer);  // equal bits: kept, not clamped
}

TEST(ClockPauseRules, NodeWritesNothingWhenItsByteIsSet) {
  EXPECT_FALSE(pure::NodeWritesNothing(0));
  EXPECT_TRUE(pure::NodeWritesNothing(kAllFlagBits));
  for (std::size_t bit = 0; bit < kFlagBits; ++bit) {
    SCOPED_TRACE(bit);
    EXPECT_TRUE(pure::NodeWritesNothing(static_cast<std::uint8_t>(std::uint8_t{1} << bit)));
  }
}
