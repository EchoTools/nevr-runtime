// Tests for the PC step of OVERCHARGE's self-cost (runtime/combat/bindings/self_cost_pass.h). The damageable system is a byte array laid out at the
// offsets ProcessDamageServer reads (process_damage_server_targets.h); the stock apply and the guard are fakes that each record their own calls.

#include "runtime/combat/bindings/self_cost_pass.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

namespace oc = nevr_combat::overcharge;
namespace pin = nevr_combat_overcharge;
namespace bsc = nevr_combat::binding_self_cost;
namespace bad = nevr_combat::binding_apply_damage_pass;
namespace bpd = nevr_combat::binding_process_damage_pass;

constexpr std::size_t kObjectBytes = 0x200;
constexpr std::size_t kRowCount = 2;
constexpr std::size_t kUserRow = 1;        // the handle table maps the user's handle to this row
constexpr std::uint32_t kUser = 7;
constexpr std::uint32_t kGeneration = 0x00050000u;  // a handle's high bits: the row is found by the low 16
constexpr float kShield = 40.0f;
constexpr float kHealth = 100.0f;
constexpr float kLowHealth = 3.0f;
constexpr float kFloorLeft = kLowHealth - oc::kHealthFloor;  // the most a survivable tick takes with no shield
constexpr std::uint64_t kZero = 0;

// What the fake stock apply saw. Each fake writes into its own record.
struct ApplyRecord {
  int calls = 0;
  void* cs = nullptr;
  std::uint64_t handle = 0;
  float damage = 0.0f;
  std::uint64_t shooter = 0;
  std::uint64_t position = 0;
  std::uint64_t direction = 0;
  std::array<std::uint64_t, 4> rest{};
  bool selfCostFlag = false;
};
ApplyRecord g_apply;

void FakeApply(void* cs, std::uint64_t handle, float damage, std::uint64_t shooter, std::uint64_t a5, std::uint64_t a6, std::uint64_t a7,
               std::uint64_t a8, std::uint64_t a9, std::uint64_t a10) {
  ++g_apply.calls;
  g_apply.cs = cs;
  g_apply.handle = handle;
  g_apply.damage = damage;
  g_apply.shooter = shooter;
  g_apply.position = a5;
  g_apply.direction = a6;
  g_apply.rest = {a7, a8, a9, a10};
  g_apply.selfCostFlag = bpd::g_selfCostCall;
}

int g_guardCalls = 0;
bool RunningGuard(void (*fn)(void*), void* ctx) {
  ++g_guardCalls;
  fn(ctx);
  return true;
}
bool FaultingGuard(void (*fn)(void*), void* ctx) {  // runs the work, then reports a fault: the flag the work set must not survive it
  ++g_guardCalls;
  fn(ctx);
  return false;
}
bool RefusingGuard(void (*)(void*), void*) {  // reports a fault without running anything
  ++g_guardCalls;
  return false;
}

class SelfCostPassFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    g_apply = ApplyRecord{};
    g_guardCalls = 0;
    std::memset(object_.data(), 0, object_.size());
    rows_.assign(kRowCount * pin::kRowStride, std::uint8_t{0});
    table_.assign(kRowCount * oc::kDamageableIndexMask + pin::kHandleStride, std::uint8_t{0});
    // The user's handle (index kUser) maps to the user's row.
    const std::uint16_t row = static_cast<std::uint16_t>(kUserRow);
    std::memcpy(table_.data() + kUser * pin::kHandleStride, &row, sizeof row);
    const std::uint8_t* rowsData = rows_.data();
    const std::uint8_t* tableData = table_.data();
    std::memcpy(object_.data() + pin::kThisRows, &rowsData, sizeof rowsData);
    std::memcpy(object_.data() + pin::kThisHandleTable, &tableData, sizeof tableData);
    SetVitals(kShield, kHealth, 0);
    bad::g_stock_apply = &FakeApply;
    bpd::g_guard_run = &RunningGuard;
    bpd::g_selfCostCall = false;
    bad::g_last_system.store(object_.data());
  }
  void TearDown() override {
    bad::g_stock_apply = nullptr;
    bpd::g_guard_run = nullptr;
    bpd::g_selfCostCall = false;
    bad::g_last_system.store(nullptr);
  }

  void SetVitals(float shield, float health, std::uint8_t flags) {
    std::uint8_t* row = rows_.data() + kUserRow * pin::kRowStride;
    std::memcpy(row + pin::kRowFirstPool, &shield, sizeof shield);
    std::memcpy(row + pin::kRowSecondPool, &health, sizeof health);
    row[pin::kRowFlags] = flags;
  }

  std::array<std::uint8_t, kObjectBytes> object_{};
  std::vector<std::uint8_t> rows_;
  std::vector<std::uint8_t> table_;
};

TEST_F(SelfCostPassFixture, ATickTakesTheCostThroughTheStockApplyAsASelfCostCall) {
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kApplied);
  ASSERT_EQ(g_apply.calls, 1);
  EXPECT_EQ(g_apply.cs, static_cast<void*>(object_.data()));
  EXPECT_EQ(g_apply.handle, kUser);
  EXPECT_EQ(g_apply.damage, oc::kSelfDamagePerTick);
  EXPECT_EQ(g_apply.shooter, oc::kNoShooter) << "no shooter: Cat's ~0ull";
  EXPECT_NE(g_apply.position, kZero);
  EXPECT_NE(g_apply.direction, kZero);
  EXPECT_NE(g_apply.position, g_apply.direction);
  EXPECT_EQ(g_apply.rest, (std::array<std::uint64_t, 4>{kZero, kZero, kZero, kZero}));
  EXPECT_TRUE(g_apply.selfCostFlag) << "the damage pass-through must see the self-cost flag during the call";
  EXPECT_FALSE(bpd::g_selfCostCall) << "and the flag is cleared after it";
}

TEST_F(SelfCostPassFixture, TheCostNeverTakesTheLastPointOfHealth) {
  SetVitals(0.0f, kLowHealth, pin::kFlagFirstPoolSpent);  // the first pool is spent: the tick would reach health
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kApplied);
  ASSERT_EQ(g_apply.calls, 1);
  EXPECT_EQ(g_apply.damage, kFloorLeft);
}

TEST_F(SelfCostPassFixture, ADeadUserEndsTheCostAndIsNotDamaged) {
  SetVitals(kShield, kHealth, pin::kFlagDead);
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kEnded);
  EXPECT_EQ(g_apply.calls, 0);
}

TEST_F(SelfCostPassFixture, AUserWhoCouldTakeNoSurvivableDamageIsNotApplied) {
  SetVitals(0.0f, oc::kHealthFloor, pin::kFlagFirstPoolSpent);  // exactly the floor: nothing survivable to take
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kApplied);
  EXPECT_EQ(g_apply.calls, 0);
}

TEST_F(SelfCostPassFixture, TheUsersRowIsFoundByTheLow16BitsOfItsHandle) {
  EXPECT_EQ(bsc::Step(kUser | kGeneration), oc::SelfCostStep::kApplied);
  ASSERT_EQ(g_apply.calls, 1);
  EXPECT_EQ(g_apply.handle, kUser | kGeneration);
  EXPECT_EQ(g_apply.damage, oc::kSelfDamagePerTick);
}

TEST_F(SelfCostPassFixture, WithNoDamageableSystemYetTheCostWaits) {
  bad::g_last_system.store(nullptr);
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kApplied);
  EXPECT_EQ(g_apply.calls, 0);
  EXPECT_EQ(g_guardCalls, 0);
}

TEST_F(SelfCostPassFixture, NothingRunsWithoutTheGuard) {
  bpd::g_guard_run = nullptr;
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kFaulted);
  EXPECT_EQ(g_apply.calls, 0);
}

TEST_F(SelfCostPassFixture, NothingRunsWithoutTheStockApply) {
  bad::g_stock_apply = nullptr;
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kFaulted);
  EXPECT_EQ(g_guardCalls, 0);
}

TEST_F(SelfCostPassFixture, AFaultInsideTheGuardIsReportedAndLeavesNoFlag) {
  bpd::g_guard_run = &FaultingGuard;
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kFaulted);
  EXPECT_EQ(g_apply.calls, 1);
  EXPECT_FALSE(bpd::g_selfCostCall);
}

TEST_F(SelfCostPassFixture, AGuardThatRunsNothingReportsAFault) {
  bpd::g_guard_run = &RefusingGuard;
  EXPECT_EQ(bsc::Step(kUser), oc::SelfCostStep::kFaulted);
  EXPECT_EQ(g_apply.calls, 0);
}

// The apply entry notes the damageable system it ran on, which the step reads: the server sees the system on every hit.
TEST_F(SelfCostPassFixture, TheApplyEntryNotesTheDamageableSystem) {
  bad::g_last_system.store(nullptr);
  std::array<std::uint8_t, kObjectBytes> other{};
  bad::ApplyDamageAndNotifyPassThroughEntry(other.data(), kUser, kHealth, oc::kNoShooter, kZero, kZero, kZero, kZero, kZero, kZero);
  EXPECT_EQ(bad::g_last_system.load(), static_cast<void*>(other.data()));
  EXPECT_EQ(g_apply.cs, static_cast<void*>(other.data())) << "and the stock apply still runs";
}

}  // namespace
