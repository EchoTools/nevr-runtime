// Tests for the PC binding of the DOT trigger script's hooks (src/runtime/combat/bindings/dot_trigger.cpp). The binding's rows must equal
// the stock file's rows (src/runtime/combat/dot_trigger.cpp) byte for byte, and its log line must equal the stock file's. This test
// compiles the stock translation unit into itself, runs its Register and the binding's, and compares what each hands the script hook
// table. The table and Log are fakes that record and do nothing: nothing is installed in any process.

#include "runtime/combat/bindings/dot_trigger.cpp"
#include "runtime/combat/dot_trigger.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace bdt = binding_dot_trigger;
namespace stock = nevr_combat::dot_trigger;
namespace tgt = nevr_combat::dot_field::dot_trigger_targets;
namespace rules = nevr_combat::dot_field::dot_trigger;

namespace {

constexpr std::size_t kLogBufferBytes = 2048;
constexpr std::size_t kExpectedRows = 10;
constexpr std::size_t kExpectedDetours = 2;
constexpr std::size_t kExpectedPins = 8;
constexpr std::uint64_t kUnrelatedEvent = 0x1122334455667788ULL;
constexpr std::uint64_t kUnrelatedNode = 0x12345678ULL;
constexpr std::uint64_t kReturnedByOriginal = 0x5EC0DE5EC0DE5EC0ULL;
constexpr std::uint64_t kStockNext = 0x0badc0deULL;
// The number of calls to the game's next node after the second lookup: one in the first, and one more in the second.
constexpr std::size_t kCallsAfterSecondLookup = 2;

// What the fakes record, each in its own variables.
std::vector<nevr_script_hooks::Hook> g_recorded;
std::size_t g_register_calls = 0;
std::vector<std::string> g_logged;

// The stand-ins for the stock original: the event each was given, read from its argument, in its own variables.
std::size_t g_dispatch_calls = 0;
std::uint64_t g_dispatch_event_seen = 0;
std::uint64_t* g_dispatch_event_ptr = nullptr;  // the object the original was given, to tell a copy from the caller's own
std::size_t g_next_calls = 0;
std::uint64_t g_next_node_seen = 0;

}  // namespace

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  ++g_register_calls;
  g_recorded.assign(rows, rows + count);
}
void* LoadedBase(std::uint64_t script) {
  (void)script;
  return nullptr;
}
}  // namespace nevr_script_hooks

VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
  (void)level;
  char line[kLogBufferBytes];
  std::va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof line, format, args);
  va_end(args);
  g_logged.emplace_back(line);
}

namespace {

std::uint64_t FakeDispatch(void* first, std::uint64_t* event) {
  (void)first;
  ++g_dispatch_calls;
  g_dispatch_event_seen = *event;
  g_dispatch_event_ptr = event;
  return kReturnedByOriginal;
}

std::uint64_t FakeNextNode(std::uint64_t node, std::uint64_t event) {
  ++g_next_calls;
  g_next_node_seen = node;
  (void)event;
  return kStockNext;
}

class DotTriggerBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g_recorded.clear();
    g_register_calls = 0;
    g_logged.clear();
    g_dispatch_calls = 0;
    g_dispatch_event_seen = 0;
    g_dispatch_event_ptr = nullptr;
    g_next_calls = 0;
    g_next_node_seen = 0;
    nevr_combat::dot_trigger::ResetForTest();
    bdt::ResetForTest();
    bdt::g_dispatch = nullptr;
    bdt::g_next_node = nullptr;
  }
};

struct Captured {
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::string> log;
};

Captured RunStock() {
  nevr_combat::dot_trigger::ResetForTest();
  stock::Register();
  return Captured{g_recorded, g_logged};
}

Captured RunBinding() {
  g_recorded.clear();
  g_logged.clear();
  bdt::ResetForTest();
  bdt::Register();
  return Captured{g_recorded, g_logged};
}

void ExpectSameRow(const nevr_script_hooks::Hook& want, const nevr_script_hooks::Hook& got) {
  EXPECT_EQ(got.script, want.script);
  EXPECT_EQ(got.rva, want.rva);
  EXPECT_EQ(got.expected_len, want.expected_len);
  if (got.expected != nullptr && want.expected != nullptr && got.expected_len == want.expected_len) {
    EXPECT_EQ(std::memcmp(got.expected, want.expected, want.expected_len), 0) << "the pinned bytes differ";
  }
  EXPECT_EQ(got.detour != nullptr, want.detour != nullptr) << "a detour is present in one row and not the other";
  EXPECT_EQ(got.original != nullptr, want.original != nullptr) << "an original slot is present in one row and not the other";
  EXPECT_STREQ(got.name, want.name);
}

void ExpectSameBytes(const void* a, std::size_t a_len, const void* b, std::size_t b_len) {
  ASSERT_EQ(a_len, b_len);
  EXPECT_EQ(std::memcmp(a, b, a_len), 0);
}

// ---- the rows and the log line ---------------------------------------------------------------------------------------------

TEST_F(DotTriggerBinding, TheStockFileRegistersTenRowsTwoDetoursAndEightPins) {
  const Captured stock_side = RunStock();
  ASSERT_EQ(stock_side.rows.size(), kExpectedRows);
  std::size_t detours = 0;
  for (const nevr_script_hooks::Hook& row : stock_side.rows) detours += row.detour != nullptr ? 1 : 0;
  EXPECT_EQ(detours, kExpectedDetours);
  EXPECT_EQ(stock_side.rows.size() - detours, kExpectedPins);
}

TEST_F(DotTriggerBinding, TheBindingRegistersTheStockRowsInTheStockOrderByteForByte) {
  const Captured stock_side = RunStock();
  const Captured binding_side = RunBinding();
  ASSERT_EQ(binding_side.rows.size(), stock_side.rows.size());
  for (std::size_t i = 0; i < stock_side.rows.size(); ++i) {
    SCOPED_TRACE(i);
    ExpectSameRow(stock_side.rows[i], binding_side.rows[i]);
  }
}

TEST_F(DotTriggerBinding, TheBindingLogsTheStockLogLine) {
  const Captured stock_side = RunStock();
  const Captured binding_side = RunBinding();
  ASSERT_EQ(stock_side.log.size(), 1u);
  ASSERT_EQ(binding_side.log.size(), 1u);
  EXPECT_EQ(binding_side.log[0], stock_side.log[0]);
}

TEST_F(DotTriggerBinding, BuildingTheRowsInstallsNothing) {
  const auto rows = bdt::BuildRows();
  EXPECT_EQ(rows.size(), kExpectedRows);
  EXPECT_EQ(g_register_calls, 0u) << "building the rows must not reach the script hook table";
  EXPECT_TRUE(g_recorded.empty());
}

// ---- the constants the rows are built from, tied to the stock file's --------------------------------------------------------

TEST_F(DotTriggerBinding, TheTargetsAreTheStockFilesConstants) {
  EXPECT_EQ(tgt::kScript, stock::kScript);
  EXPECT_EQ(tgt::kDispatchRva, stock::kDispatchRva);
  EXPECT_EQ(tgt::kNextNodeRva, stock::kNextNodeRva);
  EXPECT_EQ(tgt::kNextNodeEndRva, stock::kNextNodeEndRva);
  EXPECT_EQ(tgt::kMovabsImmOffset, stock::kMovabsImmOffset);
  EXPECT_EQ(tgt::kEventSiteCount, stock::kEventSiteCount);
  EXPECT_EQ(tgt::kNodeSiteCount, stock::kNodeSiteCount);
  EXPECT_EQ(tgt::kSitePinCount, stock::kSitePinCount);
  ExpectSameBytes(tgt::kDispatchPrologue, sizeof tgt::kDispatchPrologue, stock::kDispatchPrologue,
                  sizeof stock::kDispatchPrologue);
  ExpectSameBytes(tgt::kNextNodePrologue, sizeof tgt::kNextNodePrologue, stock::kNextNodePrologue, sizeof stock::kNextNodePrologue);
  for (std::size_t i = 0; i < tgt::kEventSiteCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(tgt::kEventSiteRva[i], stock::kEventSiteRva[i]);
    ExpectSameBytes(tgt::kEventSiteBytes[i], sizeof tgt::kEventSiteBytes[i], stock::kEventSiteBytes[i],
                    sizeof stock::kEventSiteBytes[i]);
  }
  for (std::size_t i = 0; i < tgt::kNodeSiteCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(tgt::kNodeSiteRva[i], stock::kNodeSiteRva[i]);
    ExpectSameBytes(tgt::kNodeSiteBytes[i], sizeof tgt::kNodeSiteBytes[i], stock::kNodeSiteBytes[i],
                    sizeof stock::kNodeSiteBytes[i]);
  }
}

// ---- the detour bodies, on fakes -------------------------------------------------------------------------------------------

TEST_F(DotTriggerBinding, DispatchGivesTheOriginalTheNoEventForEachTriggerEvent) {
  bdt::g_dispatch = &FakeDispatch;
  std::uint64_t event = rules::kOnDeposited;
  EXPECT_EQ(bdt::DispatchHook(nullptr, &event), kReturnedByOriginal);
  EXPECT_EQ(g_dispatch_calls, 1u);
  EXPECT_EQ(g_dispatch_event_seen, rules::kNoEvent) << "the original never sees the trigger event";
  EXPECT_EQ(event, rules::kOnDeposited) << "the caller's event is not changed";
}

TEST_F(DotTriggerBinding, DispatchPassesAnotherEventAsItIs) {
  bdt::g_dispatch = &FakeDispatch;
  std::uint64_t event = kUnrelatedEvent;
  bdt::DispatchHook(nullptr, &event);
  EXPECT_EQ(g_dispatch_event_seen, kUnrelatedEvent);
}

// The pass-through: an event that is not a trigger reaches the original as the caller's own object, not a copy.
TEST_F(DotTriggerBinding, DispatchHandsAnotherEventsOwnPointerThrough) {
  bdt::g_dispatch = &FakeDispatch;
  std::uint64_t event = kUnrelatedEvent;
  bdt::DispatchHook(nullptr, &event);
  EXPECT_EQ(g_dispatch_event_ptr, &event) << "the original is given the caller's event object";
}

// The once-guard of Register: the rows reach the script hook table once, and a later call is refused.
TEST_F(DotTriggerBinding, RegisterInstallsTheRowsOnceAndALaterCallIsRefused) {
  bdt::ResetForTest();
  bdt::Register();
  bdt::Register();
  EXPECT_EQ(g_register_calls, 1u) << "a second Register is refused by the once-guard";
  EXPECT_EQ(g_logged.size(), 1u) << "and logs nothing";
}

TEST_F(DotTriggerBinding, NextNodeHookAppliesTheTableOverTheGamesResult) {
  bdt::g_next_node = &FakeNextNode;
  // A table row, its node and event: the row's next is returned, and the game's result is not used.
  const rules::Row& row = rules::kRows[0];
  EXPECT_EQ(bdt::NextNodeHook(row.node, row.event), row.next);
  EXPECT_EQ(g_next_calls, 1u);
  EXPECT_EQ(g_next_node_seen, row.node);
  // Another node: the game's own result.
  EXPECT_EQ(bdt::NextNodeHook(kUnrelatedNode, row.event), kStockNext);
  EXPECT_EQ(g_next_calls, kCallsAfterSecondLookup);
}

}  // namespace
