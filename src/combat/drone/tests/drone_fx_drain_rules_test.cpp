// Tests for combat/drone/drone_fx_drain_rules.h: the NEUTRON queue's defer write (the follow update's install,
// runtime/combat/bindings/follow_player_update.cpp Install) and one call of the follow update's replacement (FollowFrame: the drone's
// per-frame work, the explosion replay, the NEUTRON drain, the orbit target's refresh, then the body, which is skipped while the orbit
// target is null). FollowFrame is the binding's, so this file includes the binding, and through it the body: the body is the one the
// binding installs, not a copy. NEVR_FOLLOW_UPDATE_HOST_TEST leaves out the binding's PC half (Windows, the install).
//
// The fakes stamp each call from one shared counter into their OWN field, so a mutant that swaps two calls changes two fields that
// no other fake writes.
#include "combat/drone/drone_fx_drain_rules.h"
#include "combat/drone/drone_follow_targets.h"
#define NEVR_FOLLOW_UPDATE_HOST_TEST
#include "runtime/combat/bindings/follow_player_update.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fxd = nevr_drone_fx_drain;
namespace body = nevr_combat::binding_follow_player_update::NRadEngine::nevr_drone;
namespace ft = nevr_combat_drone;
namespace bind = nevr_combat::binding_follow_player_update;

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

namespace {

// A component block whose clock holder is `holder` (its clock null, so the body asks the fallback) and whose orbit target is `target`.
void MakeComponent(std::array<std::byte, kComponentBytes>& component, const std::byte* holder, std::uintptr_t target) {
  std::memcpy(component.data() + ft::kSelfClockHolder, &holder, sizeof holder);
  std::memcpy(component.data() + ft::kSelfTargetBodySystem, &target, sizeof target);
}

constexpr std::uintptr_t kSomeTarget = 0x1000;  // any non-null orbit target
constexpr std::uintptr_t kNoTarget = 0;

int g_before_calls = 0;
int g_before_stamp = 0;
Clock* g_before_clock = nullptr;
void Before() {
  ++g_before_calls;
  g_before_stamp = g_before_clock->next++;
}

struct BodyRun {
  FakeFollowOps& ops;
  void* self;
  void operator()() const { body::FollowPlayerUpdate(self, ops); }
};

// The resolver for the tests that keep the orbit target as they set it.
const auto kKeepTarget = [](void*) {};

}  // namespace

// The replacement runs the drone's frame work, then the replay, then the drain, then the body; each once.
TEST(DroneFxDrainRules, ReplacementRunsTheWorkThenTheReplayThenTheDrainThenTheBody) {
  Clock clock;
  FakeDrivers drivers(clock);
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kSomeTarget);
  FakeFollowOps ops(clock, clock_block.data());
  g_before_calls = 0;
  g_before_clock = &clock;

  const auto outcome = bind::FollowFrame(component.data(), &Before, &drivers, kKeepTarget, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kRan);
  EXPECT_EQ(g_before_calls, 1);
  EXPECT_EQ(drivers.death_calls, 1);
  EXPECT_EQ(drivers.wall_calls, 1);
  EXPECT_EQ(ops.fallback_calls, 1);
  EXPECT_LT(g_before_stamp, drivers.death_stamp) << "the frame work (clock, hit sphere) comes before the explosion replay";
  EXPECT_LT(drivers.death_stamp, drivers.wall_stamp) << "the explosion replay must come before the NEUTRON drain";
  EXPECT_LT(drivers.wall_stamp, ops.fallback_stamp) << "the drivers must run before the body";
}

// With no orbit target the body is skipped (the stock step would read through the null target), and the drone's work still runs.
TEST(DroneFxDrainRules, ANullOrbitTargetSkipsTheBodyButNotTheWork) {
  Clock clock;
  FakeDrivers drivers(clock);
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kNoTarget);
  FakeFollowOps ops(clock, clock_block.data());
  g_before_calls = 0;
  g_before_clock = &clock;

  const auto outcome = bind::FollowFrame(component.data(), &Before, &drivers, kKeepTarget, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kSkippedNoTarget);
  EXPECT_EQ(ops.fallback_calls, 0) << "the body must not run while the orbit target is null";
  EXPECT_EQ(g_before_calls, 1);
  EXPECT_EQ(drivers.death_calls, 1);
  EXPECT_EQ(drivers.wall_calls, 1);
}

// With combat.drone off the replacement is given no work: only the body runs.
TEST(DroneFxDrainRules, WithNoWorkOnlyTheBodyRuns) {
  Clock clock;
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kSomeTarget);
  FakeFollowOps ops(clock, clock_block.data());

  const auto outcome = bind::FollowFrame(component.data(), nullptr, nullptr, kKeepTarget, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kRan);
  EXPECT_EQ(ops.fallback_calls, 1);
}

namespace {

// The game's symbol hash for the player's nav, as the fake hash cell holds it, and two nav entries the fake space can hold.
constexpr std::uint64_t kNavHash = 0x0123456789abcdefULL;
constexpr std::uintptr_t kOldNav = 0x2000;  // an orbit target cached before the nav was replaced
constexpr std::uintptr_t kNewNav = 0x3000;  // the nav the space holds now

// A fake holder space: its lookup answers `nav` (0 when the nav is absent) and records what it was asked.
struct FakeSpace {
  std::uintptr_t nav = 0;
  int lookups = 0;
  void* seen_space = nullptr;
  std::uint64_t seen_hash = 0;
  std::uintptr_t operator()(void* space, std::uint64_t hash) {
    ++lookups;
    seen_space = space;
    seen_hash = hash;
    return nav;
  }
};

std::uintptr_t TargetOf(const std::array<std::byte, kComponentBytes>& component) {
  std::uintptr_t target = 0;
  std::memcpy(&target, component.data() + ft::kSelfTargetBodySystem, sizeof target);
  return target;
}

}  // namespace

// The orbit target is looked up each frame, so a target the stock left null (its init found no nav) is set once the nav is there, and
// the body runs with it. FakeFollowOps counts the body's clock fallback, which is the body's first call: it shows the body ran.
TEST(DroneFollowOrbitTarget, ACachedNullWithAValidNavStepsTheFollower) {
  Clock clock;
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kNoTarget);
  FakeSpace space{kNewNav};
  FakeFollowOps ops(clock, clock_block.data());

  const auto outcome = bind::FollowFrame(
      component.data(), nullptr, nullptr,
      [&space](void* self) { bind::RefreshOrbitTarget(self, kNavHash, space); }, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kRan);
  EXPECT_EQ(TargetOf(component), kNewNav);
  EXPECT_EQ(ops.fallback_calls, 1) << "the body ran with the target the lookup found";
}

// A target cached before the nav was replaced is replaced by the nav the space holds now: the stock never refreshed it.
TEST(DroneFollowOrbitTarget, AStaleTargetIsReplacedByTheNavNow) {
  Clock clock;
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kOldNav);
  FakeSpace space{kNewNav};
  FakeFollowOps ops(clock, clock_block.data());

  const auto outcome = bind::FollowFrame(
      component.data(), nullptr, nullptr,
      [&space](void* self) { bind::RefreshOrbitTarget(self, kNavHash, space); }, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kRan);
  EXPECT_EQ(TargetOf(component), kNewNav);
  EXPECT_EQ(space.lookups, 1);
}

// A nav that is gone clears the target, so no stale orbit target is stepped; the body is skipped and the step is never reached.
TEST(DroneFollowOrbitTarget, ANavThatIsGoneClearsTheTargetAndSkipsTheStep) {
  Clock clock;
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  std::array<std::byte, kBlockBytes> clock_block{};
  MakeComponent(component, holder.data(), kOldNav);
  FakeSpace space{kNoTarget};
  FakeFollowOps ops(clock, clock_block.data());

  const auto outcome = bind::FollowFrame(
      component.data(), nullptr, nullptr,
      [&space](void* self) { bind::RefreshOrbitTarget(self, kNavHash, space); }, BodyRun{ops, component.data()});

  EXPECT_EQ(outcome, bind::FollowOutcome::kSkippedNoTarget);
  EXPECT_EQ(TargetOf(component), kNoTarget);
  EXPECT_EQ(ops.fallback_calls, 0) << "the body must not run on a target the space no longer holds";
}

// The lookup is asked of the component's holder (its space) under the hash it is given: the stock init's arguments.
TEST(DroneFollowOrbitTarget, TheLookupIsAskedOfTheHoldersSpaceUnderTheNavHash) {
  std::array<std::byte, kComponentBytes> component{};
  std::array<std::byte, kBlockBytes> holder{};
  MakeComponent(component, holder.data(), kNoTarget);
  FakeSpace space{kNewNav};

  bind::RefreshOrbitTarget(component.data(), kNavHash, space);

  EXPECT_EQ(space.lookups, 1);
  EXPECT_EQ(space.seen_space, static_cast<void*>(holder.data()));
  EXPECT_EQ(space.seen_hash, kNavHash);
}

// A component with no holder has no space to look in: no lookup is made, and the target is null.
TEST(DroneFollowOrbitTarget, ANullHolderHasNoSpaceSoNoLookupIsMade) {
  std::array<std::byte, kComponentBytes> component{};
  MakeComponent(component, nullptr, kOldNav);
  FakeSpace space{kNewNav};

  bind::RefreshOrbitTarget(component.data(), kNavHash, space);

  EXPECT_EQ(space.lookups, 0);
  EXPECT_EQ(TargetOf(component), kNoTarget);
}
