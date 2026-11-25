// Tests for combat/drone/drone_fx_drain_rules.h: the NEUTRON queue's defer write (runtime/combat/dronefix.cpp
// install) and the follow update's driver order (dronefix.cpp Hooked_FollowUpdate: the explosion replay,
// then the NEUTRON drain, before the original follow update). The adapter is the binding's FollowPlayerUpdateWithFx, so this file
// includes the binding, and through it the body: the body is the one the binding installs, not a copy.
//
// The fakes stamp each call from one shared counter into their OWN field, so a mutant that swaps two calls changes two fields that
// no other fake writes.
#include "combat/drone/drone_fx_drain_rules.h"
#include "combat/drone/drone_follow_targets.h"
#include "runtime/combat/bindings/follow_player_update.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fxd = nevr_drone_fx_drain;
namespace body = binding_follow_player_update::NRadEngine::nevr_drone;
namespace ft = nevr_combat_drone;

namespace {

constexpr int kOkBit = 1;      // bit of the combination loop: the install worked
constexpr int kServerBit = 2;  // bit of the combination loop: this process is the server
constexpr int kDroneBit = 4;   // bit of the combination loop: combat.drone is on
constexpr int kDeferCombos = 8;  // every combination of the three bits
constexpr std::size_t kComponentBytes = 0x200;  // a fake component block, larger than any offset the body reads
constexpr std::size_t kBlockBytes = 0x80;       // a fake holder or clock block

// One counter for the whole case; each fake reads it and writes its own stamp.
struct Clock {
  int next = 1;
};

class FakeDrivers : public fxd::FollowFxDrivers {
 public:
  explicit FakeDrivers(Clock& clock) : clock_(clock) {}
  void DeathFxDue() override {
    ++death_calls;
    death_stamp = clock_.next++;
  }
  void WallFxDue() override {
    ++wall_calls;
    wall_stamp = clock_.next++;
  }
  int death_calls = 0, wall_calls = 0;
  int death_stamp = 0, wall_stamp = 0;

 private:
  Clock& clock_;
};

// The body's two game calls. With the holder's clock pointer null, the body asks the fallback for the clock: that stamp shows
// the body ran, and where in the order it ran.
class FakeFollowOps : public body::FollowUpdateOps {
 public:
  FakeFollowOps(Clock& clock, void* clock_block) : clock_(clock), clock_block_(clock_block) {}
  void* ClockFallback() override {
    ++fallback_calls;
    fallback_stamp = clock_.next++;
    return clock_block_;
  }
  void Follow(void* /*self*/, std::uint32_t /*pair*/) override { ++follow_calls; }
  int fallback_calls = 0, follow_calls = 0;
  int fallback_stamp = 0;

 private:
  Clock& clock_;
  void* clock_block_;
};

}  // namespace

// The defer write goes on exactly when the install worked, on a client, with combat.drone on: three conditions, all eight combinations.
TEST(DroneFxDrainRules, FxDeferIsWrittenOnlyOnAClientWithTheDroneOnAfterAGoodInstall) {
  for (int bits = 0; bits < kDeferCombos; ++bits) {
    const bool ok = (bits & kOkBit) != 0;
    const bool server = (bits & kServerBit) != 0;
    const bool drone = (bits & kDroneBit) != 0;
    SCOPED_TRACE(::testing::Message() << "ok=" << ok << " server=" << server << " drone=" << drone);
    EXPECT_EQ(fxd::FxDeferWrites(ok, server, drone), ok && !server && drone);
  }
}

TEST(DroneFxDrainRules, AFailedInstallWritesNoDefer) {
  EXPECT_FALSE(fxd::FxDeferWrites(false, false, true));
}

TEST(DroneFxDrainRules, TheServerWritesNoDefer) {
  EXPECT_FALSE(fxd::FxDeferWrites(true, true, true));
}

TEST(DroneFxDrainRules, WithTheDroneOffNoDeferIsWritten) {
  EXPECT_FALSE(fxd::FxDeferWrites(true, false, false));
}

TEST(DroneFxDrainRules, AClientWithTheDroneOnWritesTheDefer) {
  EXPECT_TRUE(fxd::FxDeferWrites(true, false, true));
}

// The adapter (the binding's FollowPlayerUpdateWithFx) runs the replay, then the drain, then the body; each once.
TEST(DroneFxDrainRules, AdapterRunsTheReplayThenTheDrainThenTheBody) {
  Clock clock;
  FakeDrivers drivers(clock);
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  // The component's clock holder is the holder block; the holder's clock is null, so the body asks the fallback for it.
  const std::byte* holder_ptr = holder.data();
  std::memcpy(component.data() + ft::kSelfClockHolder, &holder_ptr, sizeof holder_ptr);
  FakeFollowOps ops(clock, clock_block.data());

  binding_follow_player_update::FollowPlayerUpdateWithFx(component.data(), ops, drivers);

  EXPECT_EQ(drivers.death_calls, 1);
  EXPECT_EQ(drivers.wall_calls, 1);
  EXPECT_EQ(ops.fallback_calls, 1);
  EXPECT_LT(drivers.death_stamp, drivers.wall_stamp) << "the explosion replay must come before the NEUTRON drain";
  EXPECT_LT(drivers.wall_stamp, ops.fallback_stamp) << "the drivers must run before the body";
}
