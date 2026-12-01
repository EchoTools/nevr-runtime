// Tests for the self-cost clock (self_cost.h): the cost OVERCHARGE takes from its user while a use's window is open. The windows are the real
// OverchargeRules; the step and the started and refused callbacks are fakes that each record their own calls.

#include "combat/overcharge/self_cost.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

namespace oc = nevr_combat::overcharge;

constexpr std::uint64_t kPeerA = 11;
constexpr std::uint64_t kPeerB = 12;
constexpr std::uint32_t kUserA = 7;
constexpr std::uint32_t kUserB = 8;
constexpr std::uint32_t kGeneration = 0x00030000u;  // the handle's high bits: the clock matches the low 16
constexpr std::uint32_t kSeconds = 5;
constexpr std::uint32_t kLongerSeconds = 10;
constexpr std::uint64_t kStartMs = 10000;
constexpr std::uint64_t kHitchMs = 4500;  // a frame arriving this long after the last tick: more than a tick late
constexpr std::uint64_t kHalfTickMs = oc::kSelfDamageTickMs / 2;

oc::OverchargeUse Use(std::uint32_t damageable, std::uint32_t seconds) {
  oc::OverchargeUse u;
  u.damageable = damageable;
  u.drPermille = 0;
  u.seconds = seconds;
  return u;
}

struct Record {
  std::vector<std::uint32_t> stepped;
  std::vector<std::uint32_t> started;
  std::vector<std::uint64_t> startedEnd;
  std::vector<std::uint32_t> refused;
  std::vector<oc::SelfCostRefusal> refusedWhy;
  oc::SelfCostStep result = oc::SelfCostStep::kApplied;
  bool owned = true;                       // whether the fake ownership check says the sender owns the damageable
  std::vector<std::uint64_t> askedPeers;   // the peers the ownership check was asked about
};

void Frame(oc::SelfCostClock& clock, const oc::OverchargeRules& rules, std::uint64_t nowMs, Record& r) {
  clock.Tick(
      rules, nowMs,
      [&r](std::uint64_t peer, std::uint32_t) {
        r.askedPeers.push_back(peer);
        return r.owned;
      },
      [&r](std::uint32_t damageable) {
        r.stepped.push_back(damageable);
        return r.result;
      },
      [&r](std::uint32_t damageable, std::uint64_t endMs) {
        r.started.push_back(damageable);
        r.startedEnd.push_back(endMs);
      },
      [&r](std::uint32_t damageable, oc::SelfCostRefusal why) {
        r.refused.push_back(damageable);
        r.refusedWhy.push_back(why);
      });
}

TEST(SelfCostClock, AWindowStartsACostThatTicksEveryTickAfterTheUse) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  ASSERT_EQ(r.started.size(), 1u);
  EXPECT_EQ(r.started[0], kUserA);
  EXPECT_EQ(r.startedEnd[0], kStartMs + kSeconds * oc::kMsPerSecond);
  EXPECT_TRUE(r.stepped.empty());  // the first tick is a whole tick after the use
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs - 1, r);
  EXPECT_TRUE(r.stepped.empty());
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  ASSERT_EQ(r.stepped.size(), 1u);
  EXPECT_EQ(r.stepped[0], kUserA);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs + kHalfTickMs, r);
  EXPECT_EQ(r.stepped.size(), 1u);  // not twice in one tick
  Frame(clock, rules, kStartMs + 2 * oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 2u);
  EXPECT_EQ(r.started.size(), 1u);  // started once
}

TEST(SelfCostClock, ALateFrameTakesOneTickAndNeverABurst) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs + kHitchMs, r);  // far past the first due time
  ASSERT_EQ(r.stepped.size(), 1u);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs + kHitchMs + 1, r);
  EXPECT_EQ(r.stepped.size(), 1u);  // the next tick is a whole tick after the late one
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs + kHitchMs + oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 2u);
}

TEST(SelfCostClock, TheCostEndsWithTheWindow) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  const std::uint64_t endMs = kStartMs + kSeconds * oc::kMsPerSecond;
  Frame(clock, rules, endMs - 1, r);
  const std::size_t before = r.stepped.size();
  Frame(clock, rules, endMs, r);
  Frame(clock, rules, endMs + oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), before);
  EXPECT_EQ(clock.Running(), 0u);
}

TEST(SelfCostClock, ALaterUseStartsTheCostOver) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  const std::uint64_t again = kStartMs + oc::kSelfDamageTickMs + kHalfTickMs;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), again), oc::Refusal::kNone);
  Frame(clock, rules, again, r);
  EXPECT_EQ(r.started.size(), 2u);
  EXPECT_EQ(r.startedEnd[1], again + kLongerSeconds * oc::kMsPerSecond);
  EXPECT_TRUE(r.stepped.empty());  // re-armed: a whole tick from the new use
  Frame(clock, rules, again + oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 1u);
}

TEST(SelfCostClock, TwoUsersEachPayTheirOwnCost) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kSeconds), kStartMs), oc::Refusal::kNone);
  ASSERT_EQ(rules.Use(kPeerB, Use(kUserB, kSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  EXPECT_EQ(clock.Running(), 2u);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  ASSERT_EQ(r.stepped.size(), 2u);
  EXPECT_NE(r.stepped[0], r.stepped[1]);
}

TEST(SelfCostClock, ADeadUserEndsTheCostAndItIsNotTakenAgain) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  r.result = oc::SelfCostStep::kEnded;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  ASSERT_EQ(r.stepped.size(), 1u);
  EXPECT_EQ(clock.Running(), 0u);
  // The window is still open: the cost does not start over, now or on the frames that follow, until the window is gone.
  for (std::uint64_t t = 2; t < kLongerSeconds; ++t) Frame(clock, rules, kStartMs + t * oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 1u) << "no second tick for a user whose cost ended";
  EXPECT_EQ(r.started.size(), 1u) << "and no second start";
  EXPECT_EQ(clock.Held(), 1u) << "the slot is held while the window is open";
  Frame(clock, rules, kStartMs + kLongerSeconds * oc::kMsPerSecond, r);
  EXPECT_EQ(clock.Held(), 0u) << "and freed with the window";
}

TEST(SelfCostClock, ALaterUseRestartsTheCostOfAUserWhoseCostEnded) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  r.result = oc::SelfCostStep::kEnded;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  ASSERT_EQ(clock.Running(), 0u);
  r.result = oc::SelfCostStep::kApplied;
  const std::uint64_t again = kStartMs + 2 * oc::kSelfDamageTickMs;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), again), oc::Refusal::kNone);
  Frame(clock, rules, again, r);
  EXPECT_EQ(clock.Running(), 1u);
  EXPECT_EQ(r.started.size(), 2u);
  Frame(clock, rules, again + oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 2u);
}

TEST(SelfCostClock, AFaultedStepStopsTheCost) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  r.result = oc::SelfCostStep::kFaulted;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  ASSERT_EQ(r.stepped.size(), 1u);
  EXPECT_EQ(clock.Running(), 0u);
  // The window is still open: the faulted cost does not start over or step again on the frames that follow, until the window is gone.
  for (std::uint64_t t = 2; t < kLongerSeconds; ++t) Frame(clock, rules, kStartMs + t * oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.stepped.size(), 1u) << "no second step for a faulted cost";
  EXPECT_EQ(r.started.size(), 1u) << "and no second start";
  EXPECT_EQ(clock.Held(), 1u) << "the slot is held while the window is open";
  Frame(clock, rules, kStartMs + kLongerSeconds * oc::kMsPerSecond, r);
  EXPECT_EQ(clock.Held(), 0u) << "and freed with the window";
}

// The slot is matched by the handle's index: the same user with another generation is the same slot, and no second one is started.
TEST(SelfCostClock, AUserIsMatchedByTheLow16BitsOfItsHandle) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA | kGeneration, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  EXPECT_EQ(clock.Running(), 1u);
  EXPECT_EQ(r.started.size(), 1u) << "the same user (same index): no second start, the slot's end is unchanged";
}

TEST(SelfCostClock, AUserPastTheSlotsIsRefusedNotStarted) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  // kMaxPlayers windows are the rules' own bound; fill the clock's slots with distinct users first.
  for (std::uint32_t i = 0; i < oc::kSelfCostSlots; ++i) {
    ASSERT_EQ(rules.Use(kPeerA + i, Use(kUserA + i, kLongerSeconds), kStartMs), oc::Refusal::kNone) << i;
  }
  Frame(clock, rules, kStartMs, r);
  EXPECT_EQ(clock.Running(), oc::kSelfCostSlots);
  EXPECT_TRUE(r.refused.empty());
  ASSERT_EQ(rules.Use(kPeerA + oc::kSelfCostSlots, Use(kUserA + oc::kSelfCostSlots, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  ASSERT_EQ(r.refused.size(), 1u);
  EXPECT_EQ(r.refused[0], kUserA + oc::kSelfCostSlots);
  EXPECT_EQ(clock.Running(), oc::kSelfCostSlots);
}

// Two peers that name the same damageable: one slot, one start, the cost ticks, and it runs to the later window's end.
TEST(SelfCostClock, TwoWindowsThatNameOneUserShareOneSlotAndTheCostTicks) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kSeconds), kStartMs), oc::Refusal::kNone);
  ASSERT_EQ(rules.Use(kPeerB, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  for (std::uint64_t t = 0; t < 4; ++t) Frame(clock, rules, kStartMs + t * oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.started.size(), 1u) << "not re-armed on each frame";
  EXPECT_EQ(r.stepped.size(), 3u) << "the cost ticks on ticks 1 to 3";
  EXPECT_EQ(clock.Held(), 1u);
  // The earlier window ends; the later one keeps the cost going to its own end.
  const std::uint64_t afterFirst = kStartMs + kSeconds * oc::kMsPerSecond;
  Frame(clock, rules, afterFirst, r);
  Frame(clock, rules, afterFirst + oc::kSelfDamageTickMs, r);
  EXPECT_EQ(r.started.size(), 1u) << "the earlier window ending does not restart the cost";
  EXPECT_EQ(clock.Running(), 1u);
}

// A window whose sender does not own the damageable it names: no slot, no step, refused with its reason, and the ownership check was asked
// about the peer that opened the window.
TEST(SelfCostClock, AWindowTheSenderDoesNotOwnPaysNoCost) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  r.owned = false;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kLongerSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  Frame(clock, rules, kStartMs + oc::kSelfDamageTickMs, r);
  EXPECT_TRUE(r.started.empty());
  EXPECT_TRUE(r.stepped.empty());
  EXPECT_EQ(clock.Held(), 0u);
  ASSERT_FALSE(r.refusedWhy.empty());
  EXPECT_EQ(r.refusedWhy[0], oc::SelfCostRefusal::kNotOwned);
  EXPECT_EQ(r.refused[0], kUserA);
  ASSERT_FALSE(r.askedPeers.empty());
  EXPECT_EQ(r.askedPeers[0], kPeerA);
}

// An unowned window does not extend the cost of a user whose own window is owned.
TEST(SelfCostClock, AnUnownedWindowDoesNotExtendAnOwnedUsersCost) {
  oc::OverchargeRules rules;
  oc::SelfCostClock clock;
  Record r;
  ASSERT_EQ(rules.Use(kPeerA, Use(kUserA, kSeconds), kStartMs), oc::Refusal::kNone);
  Frame(clock, rules, kStartMs, r);
  ASSERT_EQ(clock.Running(), 1u);
  r.owned = false;  // from now on the check refuses every window; the slot of the owned window stays until it ends
  ASSERT_EQ(rules.Use(kPeerB, Use(kUserA, kLongerSeconds), kStartMs + 1), oc::Refusal::kNone);
  const std::uint64_t firstEnd = kStartMs + kSeconds * oc::kMsPerSecond;
  Frame(clock, rules, firstEnd, r);
  EXPECT_EQ(clock.Held(), 0u) << "the cost ended with the owned window, not with the unowned one";
}

// The owner's switch (kSelfCostShips) and the role are the cost path's only two inputs, and the role alone can only turn it off: a server runs
// the cost only with the switch on, and a client never runs it. The switch is the single point the decision flips at; the value is not asserted
// here, so the owner's change to it needs no test edit (the ownership answer lands with the switch, self_cost.h).
TEST(SelfCostClock, TheCostRunsOnlyOnAServerWithTheOwnerSwitchOn) {
  EXPECT_TRUE(oc::SelfCostEnabledFor(true, true));
  EXPECT_FALSE(oc::SelfCostEnabledFor(false, true));
  EXPECT_FALSE(oc::SelfCostEnabledFor(true, false));
  EXPECT_FALSE(oc::SelfCostEnabledFor(false, false));
}

}  // namespace
