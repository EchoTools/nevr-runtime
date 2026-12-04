// drone_hit_sphere_rules_test: the decisions of the drone's server hit sphere (seam D6), and the echovr.exe instructions its flags
// and its death test are read from (ApplyWeaponDamageToTarget 0x140ceb2d0, ProcessDamageServer 0x140d29770). Each decision is
// pure and tested on its own: the geometry, the team rule, the bullet's eligibility, the dead-record rule and the damage. The
// game call BULLET_DAMAGE is not here: the caller, drone_observers.cpp, makes it and passes the damage in.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>

#include "combat/drone/drone_hit_sphere_rules.h"

namespace dh = nevr_drone_hit;

namespace {

// Team flags (the caller's reading of the team record, INFERRED in the header): bit 0 is team 0, bit 1 is team 1; 0 is an unknown team.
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

// The sphere's size (INFERRED in the header: nEVR's own hitbox), written here again so a change to it in the header alone fails a case.
constexpr float kExpectedHitCentreX = 0.064f;
constexpr float kExpectedHitCentreY = -0.024f;
constexpr float kExpectedHitCentreZ = 0.039f;
constexpr float kExpectedHitRadius = 0.18f;

// The immediates of the game's own instructions, read from echovr.exe (revault_read_memory at 0x140ceb378, 0x140ceb3b7, 0x140ceb3be
// and 0x140d29cbb): the bullet's "already hit" bit and the record's dead bit.
constexpr std::uint32_t kGameBulletHitFlag = 0x08u;
constexpr std::uint8_t kGameRecordDeadFlag = 0x04;
constexpr std::uint64_t kGameDeathAnnounce = 0x140ccf3a0;

// The spawn pose and the origin, for the centre tests.
constexpr dh::Vec3 kOrigin = {0.0f, 0.0f, 0.0f};
constexpr dh::Vec3 kPose = {2.5f, -3.25f, 7.125f};

// The damage record's health and damage values.
constexpr float kStartHealth = 100.0f;
constexpr float kSmallHit = 30.0f;
constexpr float kOverkill = 130.0f;
constexpr std::size_t kRecordFlagBits = 8;
constexpr std::size_t kBulletFlagBits = 32;
constexpr std::uint8_t kOtherRecordFlag = 1;

}  // namespace

// ---- the segment distance ---------------------------------------------------------------------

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

// A segment shorter than the degenerate limit is taken as its start point: the distance is to the origin,
// not to the segment's far end, which lies kTinySegmentEnd further along. A fallback of 1 for t fails here.
TEST(DroneHitSphereRules, ASegmentShorterThanTheLimitIsItsStartPoint) {
  EXPECT_NEAR(dh::SegmentDistance(kOrigin, {kTinySegmentEnd, 0.0f, 0.0f}, {kTinyPoint, 0.0f, 0.0f}), -kTinyPoint, kTinyTolerance);
}

// ---- the crossing test -----------------------------------------------------------------------------

TEST(DroneHitSphereRules, APathThroughTheCentreCrosses) {
  EXPECT_TRUE(dh::PathCrossesSphere({kPathStart, kInsideOffset, 0.0f}, {kPathEnd, kInsideOffset, 0.0f}, kOrigin));
}

TEST(DroneHitSphereRules, APathOutsideTheRadiusDoesNotCross) {
  EXPECT_FALSE(dh::PathCrossesSphere({kPathStart, kOutsideOffset, 0.0f}, {kPathEnd, kOutsideOffset, 0.0f}, kOrigin));
}

// A path exactly on the surface crosses: the test is "distance <= radius" (a distance above it is the only miss).
TEST(DroneHitSphereRules, APathExactlyOnTheSurfaceCrosses) {
  EXPECT_TRUE(dh::PathCrossesSphere({kPathStart, dh::kHitRadius, 0.0f}, {kPathEnd, dh::kHitRadius, 0.0f}, kOrigin));
}

TEST(DroneHitSphereRules, APathThatStopsShortOfTheSphereDoesNotCross) {
  EXPECT_FALSE(dh::PathCrossesSphere({kPathStart, 0.0f, 0.0f}, {kShortEnd, 0.0f, 0.0f}, kOrigin));
}

// ---- the team rule ---------------------------------------------------------------------------------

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

// ---- the bullet's eligibility ----------------------------------------------------------------------

// The sphere's size is the header's; a constant changed in the header alone fails here.
TEST(DroneHitSphereRules, TheSphereIsTheHeadersSize) {
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kX], kExpectedHitCentreX);
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kY], kExpectedHitCentreY);
  EXPECT_FLOAT_EQ(dh::kHitCentre[dh::kZ], kExpectedHitCentreZ);
  EXPECT_FLOAT_EQ(dh::kHitRadius, kExpectedHitRadius);
}

// The flags are the immediates the game tests and sets, and the header's instruction bytes carry them.
TEST(DroneHitSphereRules, TheFlagsAreTheGamesImmediates) {
  EXPECT_EQ(dh::kBulletHitFlag, kGameBulletHitFlag);
  EXPECT_EQ(dh::kRecordDeadFlag, kGameRecordDeadFlag);
  EXPECT_EQ(dh::kBulletHitTest[dh::kBulletHitTestImm], kGameBulletHitFlag);
  EXPECT_EQ(dh::kBulletHitSet[dh::kBulletHitSetImm], kGameBulletHitFlag);
  EXPECT_EQ(dh::kRecordDeadTest[dh::kRecordDeadTestImm], kGameRecordDeadFlag);
  EXPECT_EQ(dh::kRecordDeadSet[dh::kRecordDeadSetImm], kGameRecordDeadFlag);
}

// ProcessDamageServer's dead bit is set before its death call, and that call reaches the death announcement.
TEST(DroneHitSphereRules, TheGameSetsTheDeadBitThenAnnouncesTheDeath) {
  EXPECT_LT(dh::kRecordDeadSetVa, dh::kDeathCallVa);
  EXPECT_LT(dh::kDeathCompareVa, dh::kDeathBranchVa);
  EXPECT_LT(dh::kDeathBranchVa, dh::kRecordDeadSetVa);
  EXPECT_EQ(dh::CallTarget(dh::kDeathCallVa, dh::kDeathCall), kGameDeathAnnounce);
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

// ---- the dead-record rule and the damage ----------------------------------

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

// Health reaching exactly zero is a death: the game's death path runs unless health is above zero (0x140d29cb9 JA).
TEST(DroneHitSphereRules, HealthReachingExactlyZeroIsADeath) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, kStartHealth);
  EXPECT_EQ(out.outcome, dh::Outcome::kHitDied);
  EXPECT_FLOAT_EQ(out.health, 0.0f);
}

// A hit past zero is a death too, and the health is stored as zero, not negative (0x140d29cd2 MAXSS with 0.0).
TEST(DroneHitSphereRules, AHitPastZeroIsADeathAtZeroHealth) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, kOverkill);
  EXPECT_EQ(out.outcome, dh::Outcome::kHitDied);
  EXPECT_FLOAT_EQ(out.health, 0.0f);
}

// A NaN damage leaves a NaN health, which is not above zero: the game's COMISS/JA falls through to the death (0x140d29caf,
// 0x140d29cb9), and MAXSS with 0.0 stores 0.0. The rule dies the same way.
TEST(DroneHitSphereRules, ANanHealthIsADeathAtZeroHealth) {
  const dh::HitOutcome out = dh::TakeHit(0, kStartHealth, std::numeric_limits<float>::quiet_NaN());
  EXPECT_EQ(out.outcome, dh::Outcome::kHitDied);
  EXPECT_EQ(out.health, 0.0f);
}

// ---- the drone's centre -------------------------------------------------------------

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