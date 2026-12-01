// drone_hit_sphere_binding_test: the PC binding of the drone's hit sphere (src/runtime/combat/bindings/drone_hit_sphere.cpp).
// The binding makes one game call, BULLET_DAMAGE. Its signature is read from the PC binary (B008 7av): the component pool, the
// component index of which only the low 16 bits are read, and a float. These cases pin the adapter to that reading, and the
// install gate to the table of callees the binding carries.
#include "runtime/combat/bindings/drone_hit_sphere.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace bdh = nevr_combat::binding_drone_hit_sphere;
namespace dh = nevr_drone_hit;

namespace {

// BULLET_DAMAGE's RVA as his dronefix.cpp holds it. The binding's own constant must equal it.
constexpr std::uint64_t kDronefixBulletDamageRva = 0xcc02f0ull;

constexpr std::size_t kPoolBytes = 8;
constexpr std::size_t kPoolAlignment = 8;
constexpr std::size_t kGateFixtureEntries = 2;
constexpr int kOneCall = 1;

// A handle with its high half set: the game reads only its low 16 bits, so the call must see 0x1234 and nothing above it.
constexpr std::uint32_t kHandleWithHighHalf = 0xabcd1234u;
constexpr std::uint64_t kLowHalfIndex = 0x1234u;

// The damage the fake game call returns, and the health it is taken from.
constexpr float kFakeDamage = 30.0f;
constexpr float kStartHealth = 100.0f;
constexpr float kHealthAfterHit = kStartHealth - kFakeDamage;

// The fake's own record of its arguments (trap 23c): only the fake writes these, and only a case reads them.
const void* g_fake_seen_pool = nullptr;
std::uint64_t g_fake_seen_index = 0;
int g_fake_calls = 0;

float FakeBulletDamage(const void* pool, std::uint64_t index) {
  g_fake_seen_pool = pool;
  g_fake_seen_index = index;
  ++g_fake_calls;
  return kFakeDamage;
}

// Two distinct pool objects (trap 23d): a mutant that passes the wrong one fails the pool check.
struct Pools {
  alignas(kPoolAlignment) char first[kPoolBytes] = {};
  alignas(kPoolAlignment) char second[kPoolBytes] = {};
};

class BulletDamageAdapter : public ::testing::Test {
 protected:
  void SetUp() override {
    bdh::g_bullet_damage = FakeBulletDamage;
    g_fake_seen_pool = nullptr;
    g_fake_seen_index = 0;
    g_fake_calls = 0;
  }
  void TearDown() override { bdh::g_bullet_damage = nullptr; }
  Pools pools_;
};

}  // namespace

// The inert default: this is the first test of the binary, so it reads g_bullet_damage before any test assigns it. A nonzero
// initial value would let the call run unbound (the cutover, not this commit, sets the pointer).
TEST(DroneHitSphereBinding, TheInstalledCallIsNullBeforeAnyAssignment) {
  EXPECT_EQ(bdh::g_bullet_damage, nullptr);
}

TEST(DroneHitSphereBinding, WithNoBoundCallTheAdapterReturnsNothing) {
  bdh::g_bullet_damage = nullptr;
  char pool[kPoolBytes] = {};
  EXPECT_FALSE(bdh::BulletDamageOf(pool, kHandleWithHighHalf).has_value());
}

TEST_F(BulletDamageAdapter, TheCallGetsTheComponentIndexAsItsLowSixteenBitsOnly) {
  (void)bdh::BulletDamageOf(pools_.first, kHandleWithHighHalf);
  EXPECT_EQ(g_fake_calls, kOneCall);
  EXPECT_EQ(g_fake_seen_index, kLowHalfIndex);
}

TEST_F(BulletDamageAdapter, TheCallGetsTheGivenPool) {
  (void)bdh::BulletDamageOf(pools_.second, kHandleWithHighHalf);
  EXPECT_EQ(g_fake_seen_pool, static_cast<const void*>(pools_.second));
  EXPECT_NE(g_fake_seen_pool, static_cast<const void*>(pools_.first));
}

TEST_F(BulletDamageAdapter, TheAdapterReturnsTheDamageTheCallReturns) {
  const std::optional<float> damage = bdh::BulletDamageOf(pools_.first, kHandleWithHighHalf);
  ASSERT_TRUE(damage.has_value());
  EXPECT_FLOAT_EQ(*damage, kFakeDamage);
}

TEST_F(BulletDamageAdapter, AHitTakesTheDamageThroughTheCall) {
  const std::optional<dh::HitOutcome> out = bdh::HitFromBullet(pools_.first, kHandleWithHighHalf, 0, kStartHealth);
  ASSERT_TRUE(out.has_value());
  EXPECT_EQ(out->outcome, dh::Outcome::kHitHealthLeft);
  EXPECT_FLOAT_EQ(out->health, kHealthAfterHit);
}

// The hit path passes the same low-half index as the adapter: HitFromBullet must not substitute another index.
TEST_F(BulletDamageAdapter, AHitPassesTheComponentIndexLowHalfOnly) {
  (void)bdh::HitFromBullet(pools_.first, kHandleWithHighHalf, 0, kStartHealth);
  EXPECT_EQ(g_fake_calls, kOneCall);
  EXPECT_EQ(g_fake_seen_index, kLowHalfIndex);
}

// The gate table: one entry, the BULLET_DAMAGE callee, at the RVA his dronefix.cpp holds, and its signature is established.
TEST(DroneHitSphereBinding, TheTableNamesBulletDamageAtItsRva) {
  ASSERT_EQ(bdh::kUnestablishedCallees.size(), bdh::kUnestablishedCalleeCount);
  EXPECT_EQ(bdh::kUnestablishedCallees[0].rva, kDronefixBulletDamageRva);
  EXPECT_EQ(bdh::kBulletDamageRva, kDronefixBulletDamageRva);
}

TEST(DroneHitSphereBinding, TheGateOpensWhenEveryCalleeIsEstablished) {
  EXPECT_TRUE(bdh::CheckInstall());
}

// The gate refuses while any entry is open: a table with one open entry among established ones is refused, whichever it is.
TEST(DroneHitSphereBinding, TheGateRefusesWhileAnyCalleeIsOpen) {
  constexpr std::array<bdh::UnestablishedCallee, kGateFixtureEntries> open_second = {{
      {"a callee that is established", 0u, "closed", true},
      {"a callee that is not", 0u, "open", false},
  }};
  EXPECT_FALSE(bdh::AllEstablished(open_second));
  constexpr std::array<bdh::UnestablishedCallee, kGateFixtureEntries> open_first = {{
      {"a callee that is not", 0u, "open", false},
      {"a callee that is established", 0u, "closed", true},
  }};
  EXPECT_FALSE(bdh::AllEstablished(open_first));
}

// The gate over a table with an open entry refuses, whatever the binding's own table says.
TEST(DroneHitSphereBinding, TheGateOverATableRefusesAnOpenEntry) {
  constexpr std::array<bdh::UnestablishedCallee, kGateFixtureEntries> open = {{
      {"a callee that is established", 0u, "closed", true},
      {"a callee that is not", 0u, "open", false},
  }};
  EXPECT_FALSE(bdh::CheckInstall(open));
}

// Unbound, the hit takes nothing: the adapter returns nothing and no record is changed.
TEST(DroneHitSphereBinding, HitFromBulletWithNoBoundCallTakesNothing) {
  bdh::g_bullet_damage = nullptr;
  char pool[kPoolBytes] = {};
  EXPECT_FALSE(bdh::HitFromBullet(pool, kHandleWithHighHalf, 0, kStartHealth).has_value());
}

TEST(DroneHitSphereBinding, TheGateOpensWhenAllEntriesAreEstablished) {
  constexpr std::array<bdh::UnestablishedCallee, kGateFixtureEntries> closed = {{
      {"a callee that is established", 0u, "closed", true},
      {"another callee that is established", 0u, "closed", true},
  }};
  EXPECT_TRUE(bdh::AllEstablished(closed));
}
