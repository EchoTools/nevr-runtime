// drone_hit_sphere_rules_test: the decisions of the drone's server hit sphere (seam D6; dronefix.cpp DroneHitsDue :1437-1567,
// its geometry :1372-1386 and :1421-1435). Each decision is pure and tested on its own: the geometry, the team rule, the bullet's
// eligibility, the dead-record rule and the damage. The game call BULLET_DAMAGE is not here; the binding's test covers it.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "combat/drone/drone_hit_sphere_rules.h"

namespace dh = nevr_drone_hit;

namespace {

// Team flags (dronefix.cpp:1384, 1409): bit 0 is team 0, bit 1 is team 1; 0 is an unknown team.
constexpr std::uint32_t kTeamZero = 1u;
constexpr std::uint32_t kTeamOne = 2u;
constexpr std::uint32_t kTeamBoth = 3u;
constexpr std::uint32_t kUnknownTeam = 0u;
constexpr std::size_t kTeamBitCount = 2;

// Segment geometry: a segment from the origin to (kSegmentEnd, 0, 0), and a 3-4-5 triangle for the clamped ends. Every distance
// here is exact in float.
constexpr float kSegmentEnd = 4.0f;
constexpr float kMidpoint = 2.0f;
constexpr float kPerpendicular = 2.0f;
constexpr float kBeyondEnd = 2.0f;
constexpr float kTriLegA = 3.0f;
constexpr float kTriLegB = 4.0f;
constexpr float kTriHypotenuse = 5.0f;

// A path along x through the sphere at the origin: from kPathStart to kPathEnd, at an offset from the centre.
constexpr float kPathStart = -3.0f;
constexpr float kPathEnd = 3.0f;
constexpr float kInsideOffset = 0.1f;   // less than kHitRadius
constexpr float kOutsideOffset = 0.2f;  // more than kHitRadius
constexpr float kShortEnd = -2.0f;      // a path that stops before the sphere

// Quaternions (x, y, z, w): the identity, and a half-turn about z.
constexpr float kQuatZero = 0.0f;
constexpr float kQuatOne = 1.0f;

// A short segment (length 0.5, above the degenerate limit): its projection, not the point at its start, sets the distance.
constexpr float kShortSegmentEnd = 0.5f;
constexpr float kShortSegmentMid = 0.25f;
constexpr float kShortPerpendicular = 1.0f;

// A segment off the xy plane: its start has z = kZStart, so the z terms of the segment vectors are not zero.
constexpr float kZStart = 1.0f;

// A segment shorter than the degenerate limit (length 6e-5, squared 3.6e-9 against 1e-8): it is taken as its start point, which
// lies kTinyPoint away from the origin. A tolerance for a float distance near 1e-4.
constexpr float kTinySegmentEnd = 6e-5f;
constexpr float kTinyPoint = -1e-4f;
constexpr float kTinyTolerance = 1e-8f;

// The values dronefix.cpp holds for the sphere and the flags (dronefix.cpp:1384-1386, 1534, 1552), written here from that source so
// a change to any of them in the header fails a case.
constexpr float kDronefixHitCentreX = 0.064f;
constexpr float kDronefixHitCentreY = -0.024f;
constexpr float kDronefixHitCentreZ = 0.039f;
constexpr float kDronefixHitRadius = 0.18f;
constexpr std::uint32_t kDronefixBulletHitFlag = 8u;
constexpr std::uint8_t kDronefixRecordDeadFlag = 4;

// The spawn pose and the origin, for the centre tests.
constexpr dh::Vec3 kOrigin = {0.0f, 0.0f, 0.0f};
constexpr dh::Vec3 kPose = {2.5f, -3.25f, 7.125f};

// The damage record's health and damage values (dronefix.cpp:1553-1554).
constexpr float kStartHealth = 100.0f;
constexpr float kSmallHit = 30.0f;
constexpr float kOverkill = 130.0f;
constexpr std::size_t kRecordFlagBits = 8;
constexpr std::size_t kBulletFlagBits = 32;
constexpr std::uint8_t kOtherRecordFlag = 1;

}  // namespace

// ---- the segment distance (dronefix.cpp:1428-1435) ---------------------------------------------------------------------

TEST(DroneHitSphereRules, SegmentDistanceIsZeroOnTheSegment) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {kSegmentEnd, 0.0f, 0.0f}, {kMidpoint, 0.0f, 0.0f}), 0.0f);
}

TEST(DroneHitSphereRules, SegmentDistanceIsThePerpendicularDistance) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {kSegmentEnd, 0.0f, 0.0f}, {kMidpoint, kPerpendicular, 0.0f}), kPerpendicular);
}

TEST(DroneHitSphereRules, SegmentDistanceClampsToTheFarEnd) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {kSegmentEnd, 0.0f, 0.0f}, {kSegmentEnd + kBeyondEnd, 0.0f, 0.0f}), kBeyondEnd);
}

TEST(DroneHitSphereRules, SegmentDistanceClampsToTheNearEnd) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {kSegmentEnd, 0.0f, 0.0f}, {-kTriLegA, kTriLegB, 0.0f}), kTriHypotenuse);
}

TEST(DroneHitSphereRules, SegmentDistanceProjectsOntoAShortSegment) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {kShortSegmentEnd, 0.0f, 0.0f}, {kShortSegmentMid, kShortPerpendicular, 0.0f}),
                  kShortPerpendicular);
}

TEST(DroneHitSphereRules, SegmentDistanceOfADegenerateSegmentIsThePointDistance) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, kOrigin, {0.0f, kTriLegA, kTriLegB}), kTriHypotenuse);
}

// The z terms of the segment vectors: a segment at z = kZStart, the point at z = kZStart, so every z difference is zero in the
// right answer and a sign or a sum on any z term moves the distance.
TEST(DroneHitSphereRules, SegmentDistanceUsesTheZAxisOfASegmentOffThePlane) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance({0.0f, 0.0f, kZStart}, {kSegmentEnd, 0.0f, kZStart}, {kMidpoint, kPerpendicular, kZStart}),
                  kPerpendicular);
}

// A segment along z: the z terms of its length and its projection are the only non-zero ones.
TEST(DroneHitSphereRules, SegmentDistanceAlongTheZAxis) {
  EXPECT_FLOAT_EQ(dh::SegmentDistance(kOrigin, {0.0f, 0.0f, kSegmentEnd}, {kMidpoint, 0.0f, kMidpoint}), kMidpoint);
}

// A segment shorter than the degenerate limit is taken as its start point (dronefix.cpp:1428-1435): the distance is to the origin,
// not to the segment's far end, which lies kTinySegmentEnd further along. A fallback of 1 for t fails here.
TEST(DroneHitSphereRules, ASegmentShorterThanTheLimitIsItsStartPoint) {
  EXPECT_NEAR(dh::SegmentDistance(kOrigin, {kTinySegmentEnd, 0.0f, 0.0f}, {kTinyPoint, 0.0f, 0.0f}), -kTinyPoint, kTinyTolerance);
}

// ---- the crossing test (dronefix.cpp:1546) -----------------------------------------------------------------------------

TEST(DroneHitSphereRules, APathThroughTheCentreCrosses) {
  EXPECT_TRUE(dh::PathCrossesSphere({kPathStart, kInsideOffset, 0.0f}, {kPathEnd, kInsideOffset, 0.0f}, kOrigin));
}

TEST(DroneHitSphereRules, APathOutsideTheRadiusDoesNotCross) {
  EXPECT_FALSE(dh::PathCrossesSphere({kPathStart, kOutsideOffset, 0.0f}, {kPathEnd, kOutsideOffset, 0.0f}, kOrigin));
}

// A path exactly on the surface crosses: the test is "distance <= radius" (dronefix.cpp:1546 skips only a distance above it).
TEST(DroneHitSphereRules, APathExactlyOnTheSurfaceCrosses) {
  EXPECT_TRUE(dh::PathCrossesSphere({kPathStart, dh::kHitRadius, 0.0f}, {kPathEnd, dh::kHitRadius, 0.0f}, kOrigin));
}

TEST(DroneHitSphereRules, APathThatStopsShortOfTheSphereDoesNotCross) {
  EXPECT_FALSE(dh::PathCrossesSphere({kPathStart, 0.0f, 0.0f}, {kShortEnd, 0.0f, 0.0f}, kOrigin));
}

// ---- the team rule (dronefix.cpp:1545) ---------------------------------------------------------------------------------

TEST(DroneHitSphereRules, SameTeamNeedsAKnownSharedTeam) {
  EXPECT_TRUE(dh::SameTeam(kTeamZero, kTeamZero));
  EXPECT_FALSE(dh::SameTeam(kTeamZero, kTeamOne));
  EXPECT_TRUE(dh::SameTeam(kTeamBoth, kTeamOne));
  EXPECT_FALSE(dh::SameTeam(kUnknownTeam, kTeamOne));
  EXPECT_FALSE(dh::SameTeam(kTeamOne, kUnknownTeam));
  EXPECT_FALSE(dh::SameTeam(kUnknownTeam, kUnknownTeam));
}

TEST(DroneHitSphereRules, SameTeamForEveryTeamBit) {
  for (std::size_t i = 0; i < kTeamBitCount; ++i) {
    const std::uint32_t bit = 1u << i;
    const std::uint32_t other = kTeamBoth ^ bit;
    SCOPED_TRACE(i);
    EXPECT_TRUE(dh::SameTeam(bit, bit));
    EXPECT_FALSE(dh::SameTeam(bit, other));
  }
}

// ---- the bullet's eligibility (dronefix.cpp:1534) ----------------------------------------------------------------------

// The header's constants equal the values dronefix.cpp holds. A constant changed in the header alone fails here.
TEST(DroneHitSphereRules, TheConstantsAreTheDronefixValues) {
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kX], kDronefixHitCentreX);
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kY], kDronefixHitCentreY);
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kZ], kDronefixHitCentreZ);
  EXPECT_FLOAT_EQ(dh::kHitRadius, kDronefixHitRadius);
  EXPECT_EQ(dh::kBulletHitFlag, kDronefixBulletHitFlag);
  EXPECT_EQ(dh::kRecordDeadFlag, kDronefixRecordDeadFlag);
}

TEST(DroneHitSphereRules, AFreshBulletAgainstATargetIsTested) { EXPECT_TRUE(dh::BulletTestable(false, false, true, 0u)); }

TEST(DroneHitSphereRules, ADoneBulletIsNotTested) { EXPECT_FALSE(dh::BulletTestable(true, false, true, 0u)); }

TEST(DroneHitSphereRules, ADronesOwnShotIsNotTested) { EXPECT_FALSE(dh::BulletTestable(false, true, true, 0u)); }

TEST(DroneHitSphereRules, WithNoTargetsNothingIsTested) { EXPECT_FALSE(dh::BulletTestable(false, false, false, 0u)); }

TEST(DroneHitSphereRules, ABulletThatAlreadyHitIsNotTested) {
  EXPECT_FALSE(dh::BulletTestable(false, false, true, dh::kBulletHitFlag));
}

// Only the hit flag (bit 3, the value 8) stops a test: every other single bit of the 32 leaves a fresh bullet testable.
TEST(DroneHitSphereRules, OnlyTheHitFlagStopsATest) {
  for (std::size_t i = 0; i < kBulletFlagBits; ++i) {
    const std::uint32_t bit = 1u << i;
    SCOPED_TRACE(i);
    EXPECT_EQ(dh::BulletTestable(false, false, true, bit), bit != dh::kBulletHitFlag);
  }
}

// ---- the dead-record rule (dronefix.cpp:1552) and the damage (dronefix.cpp:1553-1554) ----------------------------------

TEST(DroneHitSphereRules, OnlyTheDeadFlagStopsARecordTakingAHit) {
  for (std::size_t i = 0; i < kRecordFlagBits; ++i) {
    const std::uint8_t bit = static_cast<std::uint8_t>(1u << i);
    SCOPED_TRACE(i);
    EXPECT_EQ(dh::RecordTakesHit(bit), bit != dh::kRecordDeadFlag);
  }
  EXPECT_FALSE(dh::RecordTakesHit(static_cast<std::uint8_t>(dh::kRecordDeadFlag | kOtherRecordFlag)));
}

TEST(DroneHitSphereRules, ALiveRecordTakesTheDamageOffItsHealth) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, kSmallHit);
  EXPECT_EQ(out.outcome, dh::Outcome::kHitHealthLeft);
  EXPECT_FLOAT_EQ(out.health, kStartHealth - kSmallHit);
}

TEST(DroneHitSphereRules, ADeadRecordTakesNoDamage) {
  const dh::HitOutcome out = dh::TakeHit(dh::kRecordDeadFlag, kStartHealth, kSmallHit);
  EXPECT_EQ(out.outcome, dh::Outcome::kNoHit);
  EXPECT_FLOAT_EQ(out.health, kStartHealth);
}

// Health reaching exactly zero is a death (dronefix.cpp:1558 tests hp <= 0).
TEST(DroneHitSphereRules, HealthReachingExactlyZeroIsADeath) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, kStartHealth);
  EXPECT_EQ(out.outcome, dh::Outcome::kHitDied);
  EXPECT_FLOAT_EQ(out.health, 0.0f);
}

// A hit past zero is a death too, and the health stays at zero, not negative (dronefix.cpp:1554).
TEST(DroneHitSphereRules, AHitPastZeroIsADeathAtZeroHealth) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, kOverkill);
  EXPECT_EQ(out.outcome, dh::Outcome::kHitDied);
  EXPECT_FLOAT_EQ(out.health, 0.0f);
}

// ---- the drone's centre (dronefix.cpp:1421-1426, 1492-1493) -------------------------------------------------------------

TEST(DroneHitSphereRules, WithTheIdentityTurnTheCentreIsThePosePlusTheOffset) {
  const dh::Quat identity = {kQuatZero, kQuatZero, kQuatZero, kQuatOne};
  const dh::Vec3 centre = dh::DroneCentre(identity, kPose);
  EXPECT_FLOAT_EQ(centre[dh::kX], kPose[dh::kX] + dh::kHitCentre[dh::kX]);
  EXPECT_FLOAT_EQ(centre[dh::kY], kPose[dh::kY] + dh::kHitCentre[dh::kY]);
  EXPECT_FLOAT_EQ(centre[dh::kZ], kPose[dh::kZ] + dh::kHitCentre[dh::kZ]);
}

// A half-turn about z negates x and y of the offset and keeps z: a mutant that drops the turn, or turns it about the wrong axis,
// moves the centre and fails.
TEST(DroneHitSphereRules, AHalfTurnAboutZTurnsTheOffset) {
  const dh::Quat half_turn_z = {kQuatZero, kQuatZero, kQuatOne, kQuatZero};
  const dh::Vec3 centre = dh::DroneCentre(half_turn_z, kOrigin);
  EXPECT_FLOAT_EQ(centre[dh::kX], -dh::kHitCentre[dh::kX]);
  EXPECT_FLOAT_EQ(centre[dh::kY], -dh::kHitCentre[dh::kY]);
  EXPECT_FLOAT_EQ(centre[dh::kZ], dh::kHitCentre[dh::kZ]);
}

// A half-turn about x negates y and z of the offset (q.x = 1, so the x and y cross terms are exercised by the turn's own formula).
TEST(DroneHitSphereRules, AHalfTurnAboutXTurnsTheOffset) {
  const dh::Quat half_turn_x = {kQuatOne, kQuatZero, kQuatZero, kQuatZero};
  const dh::Vec3 centre = dh::DroneCentre(half_turn_x, kOrigin);
  EXPECT_FLOAT_EQ(centre[dh::kX], dh::kHitCentre[dh::kX]);
  EXPECT_FLOAT_EQ(centre[dh::kY], -dh::kHitCentre[dh::kY]);
  EXPECT_FLOAT_EQ(centre[dh::kZ], -dh::kHitCentre[dh::kZ]);
}

// A half-turn about y negates x and z of the offset: its cross terms are the ones a sign change moves (q.y = 1, q.x = 0).
TEST(DroneHitSphereRules, AHalfTurnAboutYTurnsTheOffset) {
  const dh::Quat half_turn_y = {kQuatZero, kQuatOne, kQuatZero, kQuatZero};
  const dh::Vec3 centre = dh::DroneCentre(half_turn_y, kOrigin);
  EXPECT_FLOAT_EQ(centre[dh::kX], -dh::kHitCentre[dh::kX]);
  EXPECT_FLOAT_EQ(centre[dh::kY], dh::kHitCentre[dh::kY]);
  EXPECT_FLOAT_EQ(centre[dh::kZ], -dh::kHitCentre[dh::kZ]);
}