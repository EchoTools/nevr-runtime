// Tests for the POWER BOOST cone on a client (src/combat/overcharge/cone_edge.h): which bubble the cone decides, the owner, the range,
// the slack and the rate limit of a change, the link and unlink messages a change sends, the use window, and the boost of this
// client's own damageable. Native: no Windows header and no Wine. The angles are measured from the aim axis (+z), so a target at
// `degrees` off it and `metres` away is (metres sin, 0, metres cos).

#include "combat/overcharge/cone_edge.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace {

namespace oc = nevr_combat::overcharge;
namespace pbr = ::nevr_powerboost;

constexpr double kPi = 3.14159265358979323846;
constexpr double kHalfTurnDegrees = 180.0;

// A POWER BOOST bubble: 12 m, 37 degrees (12.00037: whole metres + angle / 100000). Its cone reaches 12 m and 37 degrees.
constexpr float kPowerBoostRadius = 12.00037f;
constexpr float kStockRadius = 12.0f;                 // no angle: the game's own check
constexpr float kMedigunRadius = 12.00501f;           // a MEDIGUN angle (501): not this cone

constexpr std::uintptr_t kBubble = 0x1000;
constexpr std::uintptr_t kDcs = 0x2000;
constexpr std::uintptr_t kOtherDcs = 0x3000;
constexpr std::uint32_t kOwnDamageable = 7;           // this client's player
constexpr std::uint32_t kTeammate = 9;

constexpr float kInsideDeg = 30.0f;                   // inside the cone (37 degrees)
constexpr float kSlackDeg = 40.0f;                    // past the angle, inside the slack (37 + 5)
constexpr float kOutsideDeg = 60.0f;                  // past the slack
constexpr float kFarMetres = 5.0f;
constexpr float kOwnerTooClose = 0.2f;               // closer than the owner's minimum (0.3 m)
constexpr float kOutOfRangeMetres = 13.0f;            // past the 12 m reach

constexpr std::uint32_t kDr = 20;
constexpr std::uint32_t kSeconds = 10;
constexpr std::uint32_t kSecondsLeftAtLink = 9;       // 10 s use, linked 1 s later
constexpr std::uint64_t kUseAtMs = 1000;
constexpr std::uint64_t kFirstLinkMs = 2000;
constexpr std::uint64_t kLinkedAgainMs = 2100;        // a change inside kLinkMinMs of the last one
constexpr std::uint64_t kLaterMs = 2300;
constexpr std::uint64_t kChangeMs = 2600;
constexpr std::uint64_t kBeyondWindowMs = kUseAtMs + pbr::kUseWindowMs + 1;
// The boost the use itself sets (EC's g_boosted_until = g_used_at + seconds), and the boost a link at kLaterMs sets: 9 s left then.
// The two differ, so a link that sets nothing, or sets the use's end, fails by name.
constexpr std::uint64_t kBoostedUntilFromUse = kUseAtMs + kSeconds * oc::kMsPerSecond;
constexpr std::uint64_t kBoostedUntilAfterLaterLink = kLaterMs + kSecondsLeftAtLink * oc::kMsPerSecond;

// A target `degrees` off the aim axis and `metres` away from the head at the origin.
oc::ConeInput Target(float degrees, float metres, std::uint32_t index, std::uintptr_t dcs) {
  const double rad = static_cast<double>(degrees) * kPi / kHalfTurnDegrees;
  oc::ConeInput in;
  in.bubble = kBubble;
  in.radius = kPowerBoostRadius;
  in.dcs = dcs;
  in.index = index;
  in.target[0] = static_cast<float>(metres * std::sin(rad));
  in.target[1] = 0.0f;
  in.target[2] = static_cast<float>(metres * std::cos(rad));
  return in;
}

// This client has used OVERCHARGE: 20% for 10 s, on its own damageable, at kUseAtMs.
oc::ClientUse UsedClient() {
  oc::ClientUse client;
  oc::RecordClientUse(client, oc::OverchargeUse{kOwnDamageable, kDr, kSeconds, false}, kUseAtMs, kDcs);
  return client;
}

TEST(ConeEdgeBubbles, StockAndMedigunBubblesAreLeftToTheGame) {
  oc::ClientUse client = UsedClient();
  for (const float radius : {kStockRadius, kMedigunRadius, std::numeric_limits<float>::quiet_NaN()}) {
    oc::ConeInput in = Target(kInsideDeg, kFarMetres, kTeammate, kDcs);
    in.radius = radius;
    const oc::ConeStep step = oc::ConeLinks().Check(in, client, kFirstLinkMs);
    EXPECT_TRUE(step.ok) << "radius " << radius;
    EXPECT_FALSE(step.link.has_value()) << "radius " << radius;
    EXPECT_FALSE(step.unlink.has_value()) << "radius " << radius;
  }
}

TEST(ConeEdgeOwner, TheOwnerIsNeverLinked) {
  oc::ClientUse client = UsedClient();
  oc::ConeLinks links;
  const oc::ConeStep step = links.Check(Target(kInsideDeg, kOwnerTooClose, kTeammate, kDcs), client, kFirstLinkMs);
  EXPECT_FALSE(step.ok);
  EXPECT_FALSE(step.link.has_value());
  EXPECT_FALSE(step.unlink.has_value());
}

TEST(ConeEdgeLink, InsideTheConeLinksOnceAndSendsTheLinkWithTheUsesClaim) {
  oc::ClientUse client = UsedClient();
  oc::ConeLinks links;
  const oc::ConeStep first = links.Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kFirstLinkMs);
  EXPECT_TRUE(first.ok);
  ASSERT_TRUE(first.link.has_value());
  EXPECT_EQ(first.link->damageable, kTeammate);
  EXPECT_EQ(first.link->drPermille, kDr);
  EXPECT_EQ(first.link->seconds, kSecondsLeftAtLink);
  EXPECT_FALSE(first.link->rez);
  EXPECT_FALSE(first.unlink.has_value());

  const oc::ConeStep again = links.Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kLinkedAgainMs);
  EXPECT_TRUE(again.ok);
  EXPECT_FALSE(again.link.has_value());
  EXPECT_FALSE(again.unlink.has_value());
}

TEST(ConeEdgeRange, PastTheReachIsNotLinkedAndSendsNothing) {
  oc::ClientUse client = UsedClient();
  const oc::ConeStep step = oc::ConeLinks().Check(Target(kInsideDeg, kOutOfRangeMetres, kTeammate, kDcs), client, kFirstLinkMs);
  EXPECT_FALSE(step.ok);
  EXPECT_FALSE(step.link.has_value());
  EXPECT_FALSE(step.unlink.has_value());
}

TEST(ConeEdgeSlack, ALinkedTargetStaysInTheSlackAndLeavesPastIt) {
  oc::ClientUse client = UsedClient();
  oc::ConeLinks links;
  ASSERT_TRUE(links.Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kFirstLinkMs).link.has_value());

  const oc::ConeStep slack = links.Check(Target(kSlackDeg, kFarMetres, kTeammate, kDcs), client, kLaterMs);
  EXPECT_TRUE(slack.ok);
  EXPECT_FALSE(slack.link.has_value());
  EXPECT_FALSE(slack.unlink.has_value());

  const oc::ConeStep out = links.Check(Target(kOutsideDeg, kFarMetres, kTeammate, kDcs), client, kChangeMs);
  EXPECT_FALSE(out.ok);
  EXPECT_FALSE(out.link.has_value());
  ASSERT_TRUE(out.unlink.has_value());
  EXPECT_EQ(out.unlink->damageable, kTeammate);
}

TEST(ConeEdgeRate, AChangeInsideTheSendIntervalWaitsForTheLatestState) {
  oc::ClientUse client = UsedClient();
  oc::ConeLinks links;
  ASSERT_TRUE(links.Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kFirstLinkMs).link.has_value());

  const oc::ConeStep early = links.Check(Target(kOutsideDeg, kFarMetres, kTeammate, kDcs), client, kLinkedAgainMs);
  EXPECT_FALSE(early.ok);
  EXPECT_FALSE(early.unlink.has_value());  // 100 ms after the link: not yet

  const oc::ConeStep due = links.Check(Target(kOutsideDeg, kFarMetres, kTeammate, kDcs), client, kLaterMs);
  EXPECT_FALSE(due.ok);
  ASSERT_TRUE(due.unlink.has_value());     // 300 ms after: the latest state is sent
  EXPECT_EQ(due.unlink->damageable, kTeammate);
}

TEST(ConeEdgeUse, WithoutAUseOfOursNothingIsSent) {
  oc::ClientUse client;  // no use
  const oc::ConeStep step = oc::ConeLinks().Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kFirstLinkMs);
  EXPECT_TRUE(step.ok);
  EXPECT_FALSE(step.link.has_value());
  EXPECT_FALSE(step.unlink.has_value());
}

TEST(ConeEdgeUse, AUseOutsideItsWindowSendsNothing) {
  oc::ClientUse client = UsedClient();
  const oc::ConeStep step = oc::ConeLinks().Check(Target(kInsideDeg, kFarMetres, kTeammate, kDcs), client, kBeyondWindowMs);
  EXPECT_TRUE(step.ok);
  EXPECT_FALSE(step.link.has_value());
}

TEST(ConeEdgeBoost, ALinkOfOurOwnDamageableBoostsItUntilItBreaks) {
  oc::ClientUse client = UsedClient();
  EXPECT_EQ(client.boostedUntilMs, kBoostedUntilFromUse);
  oc::ConeLinks links;
  const oc::ConeStep linked = links.Check(Target(kInsideDeg, kFarMetres, kOwnDamageable, kDcs), client, kLaterMs);
  EXPECT_TRUE(linked.ok);
  ASSERT_TRUE(linked.link.has_value());
  EXPECT_EQ(client.boostedUntilMs, kBoostedUntilAfterLaterLink);

  const oc::ConeStep broke = links.Check(Target(kOutsideDeg, kFarMetres, kOwnDamageable, kDcs), client, kChangeMs);
  EXPECT_FALSE(broke.ok);
  ASSERT_TRUE(broke.unlink.has_value());
  EXPECT_EQ(client.boostedUntilMs, kChangeMs);
}

TEST(ConeEdgeBoost, ASameIndexInAnotherDamageableSystemIsNotOurs) {
  oc::ClientUse client = UsedClient();
  oc::ConeLinks links;
  const oc::ConeStep step = links.Check(Target(kInsideDeg, kFarMetres, kOwnDamageable, kOtherDcs), client, kLaterMs);
  EXPECT_TRUE(step.ok);
  ASSERT_TRUE(step.link.has_value());
  EXPECT_EQ(client.boostedUntilMs, kBoostedUntilFromUse);
}

}  // namespace
