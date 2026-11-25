// Tests for combat/team_ready/team_ready_rules.h, the decisions of TEAM READY on Combat's game-mode script: the team flag is set
// (the value expressions answer true), and inside a shouldexecute a demo account's field read answers "not a demo". Pure
// rules: no game memory, no hook, no log.

#include <gtest/gtest.h>

#include <cstdint>

#include "combat/team_ready/team_ready_rules.h"

namespace {

namespace tr = nevr_combat_team_ready;

constexpr std::uint32_t kDemoField = 0x1234abcdU;
constexpr std::uint64_t kHighDword = std::uint64_t{0x77} << 32;
constexpr std::size_t kBits = 32;  // the field id is a dword

TEST(TeamReadyRules, TheFlagValueIsTrue) {
  EXPECT_TRUE(tr::TeamFlagValue());
}

TEST(TeamReadyRules, OutsideAShouldExecuteNothingIsMasked) {
  EXPECT_FALSE(tr::MasksDemoRead(false, kDemoField, kDemoField, true));
  EXPECT_FALSE(tr::MasksDemoRead(false, kDemoField, kDemoField | kHighDword, true));
}

TEST(TeamReadyRules, InsideAShouldExecuteTheDemoFieldIsMasked) {
  EXPECT_TRUE(tr::MasksDemoRead(true, kDemoField, kDemoField, true));
}

TEST(TeamReadyRules, WithoutAnOutputNothingIsMasked) {
  EXPECT_FALSE(tr::MasksDemoRead(true, kDemoField, kDemoField, false));
}

TEST(TeamReadyRules, OnlyTheLowDwordOfTheFieldIsCompared) {
  // The high dword of a 64-bit field id is not part of the demo field's id: the same low dword masks whatever the high one is.
  EXPECT_TRUE(tr::MasksDemoRead(true, kDemoField, kHighDword | kDemoField, true));
  EXPECT_FALSE(tr::MasksDemoRead(true, kDemoField, kHighDword | (kDemoField ^ 1U), true));
}

TEST(TeamReadyRules, EveryBitOfTheDemoFieldIdIsCompared) {
  for (std::size_t bit = 0; bit < kBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto one = static_cast<std::uint32_t>(std::uint32_t{1} << bit);
    const auto next = static_cast<std::uint32_t>(std::uint32_t{1} << ((bit + 1) % kBits));
    EXPECT_TRUE(tr::MasksDemoRead(true, one, one, true));
    EXPECT_FALSE(tr::MasksDemoRead(true, one, next, true));
  }
}

TEST(TeamReadyRules, TheAllBitsValueMasksOnlyItself) {
  constexpr std::uint32_t kAllBits = 0xffffffffU;
  EXPECT_TRUE(tr::MasksDemoRead(true, kAllBits, kAllBits, true));
  EXPECT_FALSE(tr::MasksDemoRead(true, kAllBits, kAllBits - 1U, true));
  EXPECT_FALSE(tr::MasksDemoRead(true, 0U, kAllBits, true));
}

}  // namespace
