// drone_tracer_rules_test: the filter that starts a drone's bullet tracer at the drone (seam D6). The port of dronefix.cpp
// AfterBulletSpawn (:1052-1069): a drone shot's shooter record takes the spawn pose and no velocity; any other shot is left as
// the game wrote it. The drone-shot fact is the one the port reads from t_velocity (dronefix.cpp:999-1000).
#include <gtest/gtest.h>

#include <cstddef>
#include <optional>

#include "combat/drone/drone_tracer_rules.h"

namespace dt = nevr_drone_tracer;

namespace {

// Spawn pose values, distinct from zero and from one another, so a swap of the two state fields, or of two axes, fails a case.
constexpr float kPoseX = 2.5f;
constexpr float kPoseY = -3.25f;
constexpr float kPoseZ = 7.125f;
constexpr dt::Vec3 kSpawnPose = {kPoseX, kPoseY, kPoseZ};

}  // namespace

TEST(DroneTracerRules, ANonDroneShotIsLeftAlone) { EXPECT_FALSE(dt::DroneTracerFilter(false, kSpawnPose).has_value()); }

TEST(DroneTracerRules, ADroneShotWithNoPoseIsLeftAlone) { EXPECT_FALSE(dt::DroneTracerFilter(true, std::nullopt).has_value()); }

TEST(DroneTracerRules, ADroneShotStartsAtTheSpawnPose) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  EXPECT_EQ(state->position, kSpawnPose);
}

TEST(DroneTracerRules, ADroneShotHasNoShooterVelocity) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  EXPECT_EQ(state->velocity, dt::Vec3{});
}

// Every axis is written from its own pose value, and every velocity axis is zero: a mutant that copies one axis wrong, or sets
// the velocity from the pose, fails the axis it touches.
TEST(DroneTracerRules, EveryAxisOfThePoseIsCopiedAndEveryVelocityAxisIsZero) {
  const auto state = dt::DroneTracerFilter(true, kSpawnPose);
  ASSERT_TRUE(state.has_value());
  for (std::size_t axis = 0; axis < dt::kAxes; ++axis) {
    SCOPED_TRACE(axis);
    EXPECT_FLOAT_EQ(state->position[axis], kSpawnPose[axis]);
    EXPECT_FLOAT_EQ(state->velocity[axis], 0.0f);
  }
}
