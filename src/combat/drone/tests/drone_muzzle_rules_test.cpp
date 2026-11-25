// drone_muzzle_rules_test: the decision a drone's shot makes before the proven FireBulletLocal body runs (drone_muzzle_rules.h).
// The DroneFix defect this pins: a drone shot must never run the body with no muzzle (the spawn would be the origin, 0,0,0),
// and must never run the body with an empty pool (the body then reports "No available bullets", fire_bullet_local.cpp:438-441).
// The body is proven and kept byte for byte (ADR 0050 section 10), so the rule is what stops the call, not an edit of the body.
#include <gtest/gtest.h>

#include <cstdint>

#include "combat/drone/drone_muzzle_rules.h"

namespace dm = nevr_drone_muzzle;

namespace {

// SCompactPoolHandle: bits 0-15 the slot, 0xffff = none (fire_bullet_local.cpp:44, the body's own comment).
// The highest slot that is a muzzle is the one just below none.
constexpr std::uint16_t kHighestMuzzleSlot = 0xfffe;
// An ordinary muzzle slot, distinct from 0 and from the bounds.
constexpr std::uint16_t kOrdinaryMuzzleSlot = 0x21;
constexpr std::uint16_t kNoSlot = dm::kNoSlot;

}  // namespace

TEST(DroneMuzzleRules, NoneSlotIsNotAMuzzle) { EXPECT_FALSE(dm::MuzzleHandleValid(kNoSlot)); }

TEST(DroneMuzzleRules, EverySlotBelowNoneIsAMuzzle) {
  EXPECT_TRUE(dm::MuzzleHandleValid(0));
  EXPECT_TRUE(dm::MuzzleHandleValid(kHighestMuzzleSlot));
}

TEST(DroneMuzzleRules, ShotWithNoMuzzleNeverRunsTheBody) {
  EXPECT_FALSE(dm::CallsBody(dm::DecideDroneShot(false, true)));
  EXPECT_FALSE(dm::CallsBody(dm::DecideDroneShot(false, false)));
}

TEST(DroneMuzzleRules, NoMuzzleIsRefusedBeforeThePool) {
  EXPECT_EQ(dm::DecideDroneShot(false, false), dm::Verdict::kRefuseNoMuzzle);
}

TEST(DroneMuzzleRules, EmptyPoolNeverRunsTheBodysShortageReport) {
  EXPECT_FALSE(dm::CallsBody(dm::DecideDroneShot(true, false)));
  EXPECT_EQ(dm::DecideDroneShot(true, false), dm::Verdict::kRefuseNoPooledActor);
}

TEST(DroneMuzzleRules, ShotWithMuzzleAndPoolRunsTheBody) {
  EXPECT_EQ(dm::DecideDroneShot(true, true), dm::Verdict::kSpawn);
  EXPECT_TRUE(dm::CallsBody(dm::DecideDroneShot(true, true)));
}

// The verdict is a function of the two inputs only: a muzzle that reads valid from its slot value is the only way in.
TEST(DroneMuzzleRules, MuzzleValidityComesFromTheSlotValue) {
  EXPECT_EQ(dm::DecideDroneShot(dm::MuzzleHandleValid(kNoSlot), true), dm::Verdict::kRefuseNoMuzzle);
  EXPECT_EQ(dm::DecideDroneShot(dm::MuzzleHandleValid(kOrdinaryMuzzleSlot), true), dm::Verdict::kSpawn);
}
