// Tests of the PC binding of the spawn orbs (src/runtime/combat/bindings/orb_pause.cpp). The binding is included whole. Its rows are
// compared with the stock reconstruction (src/runtime/combat/orb_pause.h) byte for byte, and its detours are driven through the rows
// the script hook table would call. The table is a fake below, which records what it is handed in its own variables.
#include "runtime/combat/bindings/orb_pause.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/combat/orb_pause.h"

namespace bp = binding_orb_pause;
namespace stock = nevr_combat::orb_pause;
namespace mc = nevr_combat::match_control;
namespace rules = nevr_combat::rules;

// ---- the script hook table: a fake that records the rows and the count it is handed, in its own variables ---------------------
namespace nevr_script_hooks {
std::size_t g_fake_hook_calls = 0;
std::size_t g_fake_hook_count = 0;
std::size_t g_fake_slot_calls = 0;
std::size_t g_fake_slot_count = 0;

void Register(const Hook* rows, std::size_t count) {
  (void)rows;
  ++g_fake_hook_calls;
  g_fake_hook_count = count;
}
void Register(const Slot* slots, std::size_t count) {
  (void)slots;
  ++g_fake_slot_calls;
  g_fake_slot_count = count;
}
}  // namespace nevr_script_hooks

namespace {

// Distinct values: the set value, the spawn field and another field.
constexpr std::uint64_t kSetValue = 0x0000000012345678ULL;
constexpr std::uint32_t kSpawnField = 0x1B2A3C4DU;
constexpr std::uint32_t kOtherField = 0x0F0E0D0CU;
constexpr std::uint8_t kSentinel = 0x7E;  // the mailbox's match-live byte before a case writes it
constexpr std::uint64_t kEngineReturn = 0x55;
constexpr std::uint8_t kPausedOff = 0;
constexpr std::uint8_t kPausedOn = 1;
constexpr std::uint8_t kPausedResuming = 2;

// The stock node, faked: it asks the slot replacement for `g_read_field`, writing into `g_read_out`, as the script's node does.
std::size_t g_node_calls = 0;
std::uint64_t g_read_field = 0;
void* g_read_out = nullptr;
bp::AccessorFn g_slot_replacement = nullptr;

std::uint64_t FakeNode(void* thread) {
  ++g_node_calls;
  return g_slot_replacement(thread, g_read_field, g_read_out);
}

// The engine's accessor, faked: it records the field it was asked for and writes `g_engine_value` into `out`.
std::size_t g_engine_calls = 0;
std::uint64_t g_engine_field = 0;
std::uint64_t g_engine_value = 0;

std::uint64_t FakeEngineAccessor(void* ctx, std::uint64_t field, void* out) {
  (void)ctx;
  ++g_engine_calls;
  g_engine_field = field;
  if (out != nullptr) std::memcpy(out, &g_engine_value, sizeof g_engine_value);
  return kEngineReturn;
}

}  // namespace

// ---- the rows against the stock reconstruction ----------------------------------------------------------------------------------

TEST(OrbPauseBinding, HookRowIsTheStockNodeRowByteForByte) {
  const auto hooks = bp::HookRows();
  ASSERT_EQ(hooks.size(), 1U);
  const auto& row = hooks[0];
  EXPECT_EQ(row.script, stock::kScript);
  EXPECT_EQ(row.rva, stock::kNodeRva);
  ASSERT_EQ(row.expected_len, sizeof stock::kNodePrologue);
  EXPECT_EQ(0, std::memcmp(row.expected, stock::kNodePrologue, sizeof stock::kNodePrologue));
  EXPECT_NE(row.detour, nullptr);
  EXPECT_EQ(row.original, reinterpret_cast<void**>(&bp::g_node));
  EXPECT_STREQ(row.name, "spawn orbs: the pre-match orbs while PAUSE is on");
}

TEST(OrbPauseBinding, SlotRowIsTheStockAccessorRow) {
  const auto slots = bp::SlotRows();
  ASSERT_EQ(slots.size(), 1U);
  const auto& row = slots[0];
  EXPECT_EQ(row.script, stock::kScript);
  EXPECT_EQ(row.rva, stock::kAccessorSlotRva);
  EXPECT_NE(row.replacement, nullptr);
  EXPECT_EQ(row.original, &bp::g_accessor);
  EXPECT_EQ(row.module, &bp::g_module);
  EXPECT_STREQ(row.name, "spawn orbs: field accessor (publishes match live, reads pre_match while paused)");
}

TEST(OrbPauseBinding, PauseValuesMatchTheRuntimeEnum) {
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kOff), static_cast<std::uint8_t>(rules::Pause::kOff));
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kOn), static_cast<std::uint8_t>(rules::Pause::kOn));
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kResuming), static_cast<std::uint8_t>(rules::Pause::kResuming));
}

TEST(OrbPauseBinding, RegisterHandsBothRowsOnceAndNotAgain) {
  std::array<std::uint8_t, rules::kMailboxSize> mailbox{};
  bp::Register(mailbox.data());
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_calls, 1U);
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_count, 1U);
  EXPECT_EQ(nevr_script_hooks::g_fake_slot_calls, 1U);
  EXPECT_EQ(nevr_script_hooks::g_fake_slot_count, 1U);
  bp::Register(mailbox.data());
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_calls, 1U);
  EXPECT_EQ(nevr_script_hooks::g_fake_slot_calls, 1U);
}

// ---- the detours, through the rows ----------------------------------------------------------------------------------------------

class OrbBindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    mailbox_.fill(0);
    mailbox_[rules::kMatchLive] = kSentinel;
    module_.assign(stock::kSpawnAccessFieldIdRva + sizeof(std::uint32_t), 0);
    std::memcpy(module_.data() + stock::kSpawnAccessFieldIdRva, &kSpawnField, sizeof kSpawnField);
    g_node_calls = 0;
    g_engine_calls = 0;
    g_engine_field = 0;
    g_engine_value = 0;
    hooks_ = bp::HookRows();
    slots_ = bp::SlotRows();
    *slots_[0].original = reinterpret_cast<void*>(&FakeEngineAccessor);
    *hooks_[0].original = reinterpret_cast<void*>(&FakeNode);
    g_slot_replacement = reinterpret_cast<bp::AccessorFn>(slots_[0].replacement);
    bp::g_mailbox.store(mailbox_.data());
    bp::g_module.store(module_.data());
  }

  void TearDown() override {
    bp::g_module.store(nullptr);
    bp::g_mailbox.store(nullptr);
  }

  // Runs the node once: it asks for `field` and the engine answers `engine_value`. Returns the qword the node reads.
  std::uint64_t RunNode(std::uint32_t field, std::uint64_t engine_value) {
    g_engine_value = engine_value;
    std::uint64_t read = 0;
    g_read_field = field;
    g_read_out = &read;
    reinterpret_cast<bp::NodeFn>(hooks_[0].detour)(&node_token_);
    return read;
  }

  std::array<std::uint8_t, rules::kMailboxSize> mailbox_{};
  std::vector<std::uint8_t> module_;
  std::array<nevr_script_hooks::Hook, 1> hooks_{};
  std::array<nevr_script_hooks::Slot, 1> slots_{};
  int node_token_ = 0;
};

TEST_F(OrbBindingTest, PauseOffReadsTheValueAndPublishesLive) {
  mailbox_[rules::kPausedShown] = kPausedOff;
  EXPECT_EQ(RunNode(kSpawnField, kSetValue), kSetValue);
  EXPECT_EQ(mailbox_[rules::kMatchLive], 1);
  EXPECT_EQ(g_node_calls, 1U);
  EXPECT_EQ(g_engine_calls, 1U);
  EXPECT_EQ(g_engine_field, kSpawnField);
}

TEST_F(OrbBindingTest, PauseOnActsPreMatch) {
  mailbox_[rules::kPausedShown] = kPausedOn;
  EXPECT_EQ(RunNode(kSpawnField, kSetValue), bp::pure::kPreMatch);
  EXPECT_EQ(mailbox_[rules::kMatchLive], 1);
}

TEST_F(OrbBindingTest, PauseOnWithUnsetValueActsPreMatchAndIsNotLive) {
  mailbox_[rules::kPausedShown] = kPausedOn;
  EXPECT_EQ(RunNode(kSpawnField, bp::pure::kUnset), bp::pure::kPreMatch);
  EXPECT_EQ(mailbox_[rules::kMatchLive], 0);
}

TEST_F(OrbBindingTest, PreMatchValueIsNotLive) {
  mailbox_[rules::kPausedShown] = kPausedOff;
  EXPECT_EQ(RunNode(kSpawnField, bp::pure::kPreMatch), bp::pure::kPreMatch);
  EXPECT_EQ(mailbox_[rules::kMatchLive], 0);
}

TEST_F(OrbBindingTest, ResumingLeavesTheRoundsOrbsInPlace) {
  mailbox_[rules::kPausedShown] = kPausedResuming;
  EXPECT_EQ(RunNode(kSpawnField, kSetValue), kSetValue);
  EXPECT_EQ(mailbox_[rules::kMatchLive], 1);
}

TEST_F(OrbBindingTest, AnotherFieldInTheNodeIsNotTouched) {
  mailbox_[rules::kPausedShown] = kPausedOn;
  EXPECT_EQ(RunNode(kOtherField, kSetValue), kSetValue);
  EXPECT_EQ(mailbox_[rules::kMatchLive], kSentinel);
}

TEST_F(OrbBindingTest, TheSpawnFieldOutsideTheNodeIsNotTouched) {
  mailbox_[rules::kPausedShown] = kPausedOn;
  g_engine_value = kSetValue;
  std::uint64_t read = 0;
  EXPECT_EQ(g_slot_replacement(&node_token_, kSpawnField, &read), kEngineReturn);
  EXPECT_EQ(read, kSetValue);
  EXPECT_EQ(mailbox_[rules::kMatchLive], kSentinel);
}

TEST_F(OrbBindingTest, WithNoScriptTheEngineCallPassesThrough) {
  bp::g_module.store(nullptr);
  mailbox_[rules::kPausedShown] = kPausedOn;
  g_engine_value = kSetValue;
  std::uint64_t read = 0;
  EXPECT_EQ(g_slot_replacement(&node_token_, kSpawnField, &read), kEngineReturn);
  EXPECT_EQ(g_engine_calls, 1U);
  EXPECT_EQ(read, kSetValue);
  EXPECT_EQ(mailbox_[rules::kMatchLive], kSentinel);
}
