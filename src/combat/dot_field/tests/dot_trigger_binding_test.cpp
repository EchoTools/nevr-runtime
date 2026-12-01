// Tests for the PC binding of the DOT trigger script's hooks (src/runtime/combat/bindings/dot_trigger.cpp). The binding's rows must be
// the ten rows described below, in that order, byte for byte (the game's addresses and bytes, as dot_trigger_targets.h names them),
// and its log line must be the line written out below. This test includes the binding's translation unit, runs its Register and
// compares what it hands the script hook table. The table and Log are fakes that record and do nothing: nothing is installed in
// any process.

#include "runtime/combat/bindings/dot_trigger.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace bdt = nevr_combat::binding_dot_trigger;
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
    bdt::ResetForTest();
    bdt::g_dispatch = nullptr;
    bdt::g_next_node = nullptr;
  }
};

struct Captured {
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::string> log;
};

Captured RunBinding() {
  g_recorded.clear();
  g_logged.clear();
  bdt::ResetForTest();
  bdt::Register();
  return Captured{g_recorded, g_logged};
}

// ---- the rows and the log line ---------------------------------------------------------------------------------------------

// The game's bytes and addresses of the two detours, written out here (the stock detonator script's, read with objdump -d), so one
// changed byte or address in dot_trigger_targets.h fails the row test below. The eight pinned sites' own bytes are pinned, against
// literals read from the stock script, by src/runtime/tests/test_dot_trigger_sites.cpp; this test pins which row each one is.
constexpr std::uint8_t kWantDispatchPrologue[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48,
                                                  0xb8, 0xf2, 0xc4, 0xe6, 0xb7, 0x89, 0x48, 0x0c};
constexpr std::uint8_t kWantNextNodePrologue[] = {0xb8, 0x22, 0x1f, 0xc2, 0x80, 0x48, 0x3b, 0xc8, 0x0f, 0x8f};
constexpr std::uint64_t kWantScript = 0x4e8af51fe7d6af8cULL;
constexpr std::uint32_t kWantDispatchRva = 0xB870;
constexpr std::uint32_t kWantNextNodeRva = 0xBD00;
constexpr std::size_t kDispatchRow = 0;
constexpr std::size_t kNextNodeRow = 1;
constexpr std::size_t kFirstEventPinRow = 2;
constexpr std::size_t kFirstNodePinRow = kFirstEventPinRow + 3;
constexpr std::size_t kWantEventSites = 3;
constexpr std::size_t kWantNodeSites = 5;

// The log line the registration writes: the script, the counts, and what the fix does.
const char* const kWantLogLine =
    "[NEVR.COMBAT] DOT trigger fix registered script=4e8af51fe7d6af8c hooks=2 pins=8 (the copy's eight stock sites are checked "
    "first, and a copy that differs runs stock; installed when the copy loads)";

void ExpectRow(const nevr_script_hooks::Hook& row, std::uint32_t rva, const std::uint8_t* bytes, std::size_t length, bool hooked,
               const char* name) {
  EXPECT_EQ(row.script, kWantScript);
  EXPECT_EQ(row.rva, rva);
  ASSERT_EQ(row.expected_len, length);
  ASSERT_NE(row.expected, nullptr);
  EXPECT_EQ(std::memcmp(row.expected, bytes, length), 0) << "the pinned bytes differ";
  EXPECT_EQ(row.detour != nullptr, hooked) << "a detour is present in one and not the other";
  EXPECT_EQ(row.original != nullptr, hooked) << "an original slot is present in one and not the other";
  EXPECT_STREQ(row.name, name);
}

TEST_F(DotTriggerBinding, TheBindingRegistersTenRowsTwoDetoursAndEightPins) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.rows.size(), kExpectedRows);
  std::size_t detours = 0;
  for (const nevr_script_hooks::Hook& row : got.rows) detours += row.detour != nullptr ? 1 : 0;
  EXPECT_EQ(detours, kExpectedDetours);
  EXPECT_EQ(got.rows.size() - detours, kExpectedPins);
}

TEST_F(DotTriggerBinding, TheBindingRegistersTheTwoDetoursThenTheEightPinsInOrderByteForByte) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.rows.size(), kExpectedRows);
  ExpectRow(got.rows[kDispatchRow], kWantDispatchRva, kWantDispatchPrologue, sizeof kWantDispatchPrologue, true,
            "DOT trigger: the three events the original never sees");
  ExpectRow(got.rows[kNextNodeRow], kWantNextNodeRva, kWantNextNodePrologue, sizeof kWantNextNodePrologue, true,
            "DOT trigger: the next-node table");
  ASSERT_EQ(tgt::kEventSiteCount, kWantEventSites);
  ASSERT_EQ(tgt::kNodeSiteCount, kWantNodeSites);
  for (std::size_t i = 0; i < kWantEventSites; ++i) {
    SCOPED_TRACE(i);
    ExpectRow(got.rows[kFirstEventPinRow + i], tgt::kEventSiteRva[i] + tgt::kMovabsImmOffset, tgt::kEventSiteBytes[i],
              sizeof tgt::kEventSiteBytes[i], false, "DOT trigger: Cat's event immediate");
  }
  for (std::size_t i = 0; i < kWantNodeSites; ++i) {
    SCOPED_TRACE(i);
    ExpectRow(got.rows[kFirstNodePinRow + i], tgt::kNodeSiteRva[i], tgt::kNodeSiteBytes[i], sizeof tgt::kNodeSiteBytes[i], false,
              "DOT trigger: Cat's next-node rewire");
  }
}

TEST_F(DotTriggerBinding, TheBindingLogsItsLogLine) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.log.size(), 1u);
  EXPECT_EQ(got.log[0], kWantLogLine);
}

TEST_F(DotTriggerBinding, BuildingTheRowsInstallsNothing) {
  const auto rows = bdt::BuildRows();
  EXPECT_EQ(rows.size(), kExpectedRows);
  EXPECT_EQ(g_register_calls, 0u) << "building the rows must not reach the script hook table";
  EXPECT_TRUE(g_recorded.empty());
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
