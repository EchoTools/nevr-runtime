// Tests for the PC binding of the announcer callouts (src/runtime/combat/bindings/announcer_callouts.cpp). The binding installs the three
// rows the old registration installs (src/runtime/combat/announcer_callouts.cpp): the same stock script, the same entries, the same pins.
// This file checks the rows against the old file's constants (src/runtime/combat/announcer_callouts.h), so the two implementations
// cannot drift while both exist. The rules the binding calls are tested by announcer_callouts_rules_test.cpp.
//
// The binding is included as a source (the way the other bindings' tests do it), so it needs the runtime's script hook table and
// Log(). The test defines the two of them it calls (Register, AddFreeListener, LoadedBase and Log): the test binary links no runtime
// code, and the fakes record what the binding gave them.

#include "runtime/combat/bindings/announcer_callouts.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/combat/announcer_callouts.h"

namespace bann = binding_announcer_callouts;
namespace old = nevr_combat::announcer;

namespace {

// Named literals of this file (AGENTS.md "No magic numbers").
constexpr std::size_t kRowCount = 3;
constexpr std::size_t kHandlerRow = 0;
constexpr std::size_t kQueryRow = 1;
constexpr std::size_t kReadRow = 2;

// What the fake hook table and the free listener record (one variable per fact; no two fakes share one).
struct FakeHookTable {
  int register_hook_calls = 0;
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::uint64_t> free_listener_scripts;
  nevr_script_hooks::FreeListener free_listener = nullptr;
};
FakeHookTable g_table;

}  // namespace

// The PC build's script hook table, as the binding calls it. The binding installs through the Hook overload only.
namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  g_table.register_hook_calls += 1;
  g_table.rows.assign(rows, rows + count);
}
void AddFreeListener(std::uint64_t script, FreeListener listener) {
  g_table.free_listener_scripts.push_back(script);
  g_table.free_listener = listener;
}
void* LoadedBase(std::uint64_t) { return nullptr; }
}  // namespace nevr_script_hooks

// The PC build's Log(): the binding's lines are not checked here (the logging records are read from the code that writes them).
VOID Log(EchoVR::LogLevel, const CHAR*, ...) {}

namespace {

TEST(AnnouncerBinding, RegisterInstallsTheSameThreeRowsAsTheOldFile) {
  bann::Register();
  ASSERT_EQ(g_table.register_hook_calls, 1);
  ASSERT_EQ(g_table.rows.size(), kRowCount);

  const auto& handler = g_table.rows[kHandlerRow];
  const auto& query = g_table.rows[kQueryRow];
  const auto& read = g_table.rows[kReadRow];

  EXPECT_EQ(handler.script, old::kScript) << "the handler row's script";
  EXPECT_EQ(handler.rva, old::kHandlerRva) << "the handler row's RVA";
  ASSERT_EQ(handler.expected_len, sizeof old::kHandlerPin) << "the handler row's pin length";
  EXPECT_EQ(std::memcmp(handler.expected, old::kHandlerPin, handler.expected_len), 0) << "the handler row's pin bytes";

  EXPECT_EQ(query.script, old::kScript) << "the query row's script";
  EXPECT_EQ(query.rva, old::kEventsQueryRva) << "the query row's RVA";
  ASSERT_EQ(query.expected_len, sizeof old::kQueryPin) << "the query row's pin length";
  EXPECT_EQ(std::memcmp(query.expected, old::kQueryPin, query.expected_len), 0) << "the query row's pin bytes";

  EXPECT_EQ(read.script, old::kScript) << "the read row's script";
  EXPECT_EQ(read.rva, old::kReadContextRva) << "the read row's RVA";
  ASSERT_EQ(read.expected_len, sizeof old::kReadPin) << "the read row's pin length";
  EXPECT_EQ(std::memcmp(read.expected, old::kReadPin, read.expected_len), 0) << "the read row's pin bytes";
}

TEST(AnnouncerBinding, EveryRowHasADetourAndAnOriginalSlot) {
  bann::Register();  // each test is its own process under ctest: register here as well (the guard keeps it once)
  ASSERT_EQ(g_table.rows.size(), kRowCount);
  for (std::size_t i = 0; i < kRowCount; ++i) {
    EXPECT_NE(g_table.rows[i].detour, nullptr) << "row " << i;
    EXPECT_NE(g_table.rows[i].original, nullptr) << "row " << i;
    EXPECT_NE(g_table.rows[i].name, nullptr) << "row " << i;
  }
}

TEST(AnnouncerBinding, FreeListenerIsRegisteredForTheSameScript) {
  bann::Register();  // each test is its own process under ctest: register here as well (the guard keeps it once)
  ASSERT_EQ(g_table.free_listener_scripts.size(), 1u);
  EXPECT_EQ(g_table.free_listener_scripts[0], old::kScript);
  EXPECT_NE(g_table.free_listener, nullptr);
}

TEST(AnnouncerBinding, RegisterInstallsOnlyOnce) {
  bann::Register();
  EXPECT_EQ(g_table.register_hook_calls, 1) << "a second call installs nothing, as the old registration's guard does";
}

}  // namespace
