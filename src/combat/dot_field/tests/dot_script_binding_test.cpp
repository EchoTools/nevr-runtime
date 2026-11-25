// Tests for the PC binding of the DOT FIELD script's hooks (src/runtime/combat/bindings/dot_script.cpp). The binding's rows must equal
// the stock file's rows (src/runtime/combat/dot_script.cpp) byte for byte, and its log line must equal the stock file's. This test
// compiles the stock translation unit into itself, runs its Register and the binding's, and compares what each hands the script hook
// table. The table, the module lookup and Log are fakes that record and do nothing: nothing is installed in any process.

#include "runtime/combat/bindings/dot_script.cpp"
#include "runtime/combat/dot_script.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace bds = binding_dot_script;
namespace stock = nevr_combat::dot_script;
namespace tgt = nevr_combat::dot_field::dot_script_targets;
namespace rules = nevr_combat::dot_field::dot_script;

namespace {

constexpr std::size_t kLogBufferBytes = 2048;
constexpr std::size_t kExpectedRows = 9;
constexpr std::size_t kExpectedDetours = 5;
constexpr std::size_t kExpectedPins = 4;
constexpr std::uint16_t kFlagOn = 1;
constexpr std::size_t kObjectBytes = tgt::kContextPointer + sizeof(void*);
constexpr std::size_t kContextBytes = rules::kContextFirst + std::size(rules::kBlockContextValues) * sizeof(std::uint64_t);
constexpr std::size_t kNodeBytes = tgt::kEventOffset + sizeof(std::uint32_t);
constexpr std::uint64_t kReturnedByOriginal = 0x5EC0DE5EC0DE5EC0ULL;
// An event no rule names: it must reach the original as it is (the rules test declares the same value).
constexpr std::uint32_t kUnrelatedEvent = 0x12345678;
// The scene-set test fills the context with distinct bytes, byte i = i * stride + offset, so a wrong offset in the
// context read changes the block the helper receives. The values are arbitrary; only their distinctness matters.
constexpr std::size_t kContextFillStride = 7;
constexpr std::size_t kContextFillOffset = 3;

// What the fakes record, each in its own variable.
std::vector<nevr_script_hooks::Hook> g_recorded;
std::size_t g_register_calls = 0;
std::vector<std::string> g_logged;
void* g_loaded_base = nullptr;

// The stand-ins for the stock original: what each was called with, in its own variables.
std::size_t g_execute_calls = 0;
std::uint32_t g_execute_event_seen = 0;
std::size_t g_next_calls = 0;

}  // namespace

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  ++g_register_calls;
  g_recorded.assign(rows, rows + count);
}
void* LoadedBase(std::uint64_t script) {
  (void)script;
  return g_loaded_base;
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

std::uint64_t FakeExecute(void* node, void* ctx) {
  (void)ctx;
  ++g_execute_calls;
  std::memcpy(&g_execute_event_seen, static_cast<std::uint8_t*>(node) + tgt::kEventOffset, sizeof g_execute_event_seen);
  return kReturnedByOriginal;
}

// The game's own result for the setup node's out port: the scene-set node the rule skips.
std::uint64_t FakeNextNode(std::uint64_t node, std::uint64_t port) {
  (void)node;
  (void)port;
  ++g_next_calls;
  return rules::kFirstSceneSetNode;
}

// The scene-set helper the rebuilt nodes call through the module base. It records the block it is given, the node, and its calls.
std::size_t g_helper_calls = 0;
std::array<std::uint8_t, rules::kBlockSize> g_helper_block{};
void* g_helper_node = nullptr;
constexpr std::uint64_t kHelperReturn = 0x7E1F7E1F7E1F7E1FULL;

std::uint64_t FakeReadContext(void* block, void* node) {
  ++g_helper_calls;
  std::memcpy(g_helper_block.data(), block, g_helper_block.size());
  g_helper_node = node;
  return kHelperReturn;
}

class DotScriptBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g_recorded.clear();
    g_register_calls = 0;
    g_logged.clear();
    g_loaded_base = nullptr;
    g_execute_calls = 0;
    g_execute_event_seen = 0;
    g_next_calls = 0;
    nevr_combat::dot_script::ResetForTest();
    bds::ResetForTest();
    bds::g_execute = nullptr;
    bds::g_next_node = nullptr;
  }
};

struct Captured {
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::string> log;
};

Captured RunStock() {
  nevr_combat::dot_script::ResetForTest();
  stock::Register();
  return Captured{g_recorded, g_logged};
}

Captured RunBinding() {
  g_recorded.clear();
  g_logged.clear();
  bds::ResetForTest();
  bds::Register();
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

// ---- the rows and the log line ----------------------------------------------------------------------------------------------

TEST_F(DotScriptBinding, TheStockFileRegistersNineRowsFiveDetoursAndFourPins) {
  const Captured stock_side = RunStock();
  ASSERT_EQ(stock_side.rows.size(), kExpectedRows);
  std::size_t detours = 0;
  for (const nevr_script_hooks::Hook& row : stock_side.rows) detours += row.detour != nullptr ? 1 : 0;
  EXPECT_EQ(detours, kExpectedDetours);
  EXPECT_EQ(stock_side.rows.size() - detours, kExpectedPins);
}

TEST_F(DotScriptBinding, TheBindingRegistersTheStockRowsInTheStockOrderByteForByte) {
  const Captured stock_side = RunStock();
  const Captured binding_side = RunBinding();
  ASSERT_EQ(binding_side.rows.size(), stock_side.rows.size());
  for (std::size_t i = 0; i < stock_side.rows.size(); ++i) {
    SCOPED_TRACE(i);
    ExpectSameRow(stock_side.rows[i], binding_side.rows[i]);
  }
}

TEST_F(DotScriptBinding, TheBindingLogsTheStockLogLine) {
  const Captured stock_side = RunStock();
  const Captured binding_side = RunBinding();
  ASSERT_EQ(stock_side.log.size(), 1u);
  ASSERT_EQ(binding_side.log.size(), 1u);
  EXPECT_EQ(binding_side.log[0], stock_side.log[0]);
}

TEST_F(DotScriptBinding, BuildingTheRowsInstallsNothing) {
  const auto rows = bds::BuildRows();
  EXPECT_EQ(rows.size(), kExpectedRows);
  EXPECT_EQ(g_register_calls, 0u) << "building the rows must not reach the script hook table";
  EXPECT_TRUE(g_recorded.empty());
}

// ---- the constants the rows are built from, tied to the stock file's ----------------------------------------------------------

TEST_F(DotScriptBinding, TheTargetsAreTheStockFilesConstants) {
  EXPECT_EQ(tgt::kScript, stock::kScript);
  EXPECT_EQ(tgt::kEventOffset, stock::kEventOffset);
  EXPECT_EQ(tgt::kPlaySoundExecuteRva, stock::kPlaySoundExecuteRva);
  EXPECT_EQ(tgt::kNextNodeRva, stock::kNextNodeRva);
  EXPECT_EQ(tgt::kFieldSoundSiteRva, stock::kFieldSoundSiteRva);
  EXPECT_EQ(tgt::kMagazineSoundSiteRva, stock::kMagazineSoundSiteRva);
  EXPECT_EQ(tgt::kSetupNextImmediateRva, stock::kSetupNextImmediateRva);
  EXPECT_EQ(tgt::kShowSceneSetRva, stock::kShowSceneSetRva);
  EXPECT_EQ(tgt::kHideSceneSetRva, stock::kHideSceneSetRva);
  EXPECT_EQ(tgt::kBubbleSceneSetRva, stock::kBubbleSceneSetRva);
  EXPECT_EQ(tgt::kReadContextVariablesRva, stock::kReadContextVariablesRva);
  EXPECT_EQ(tgt::kContextPointer, stock::kContextPointer);
  ExpectSameBytes(tgt::kPlaySoundPrologue, sizeof tgt::kPlaySoundPrologue, stock::kPlaySoundPrologue,
                  sizeof stock::kPlaySoundPrologue);
  ExpectSameBytes(tgt::kNextNodePrologue, sizeof tgt::kNextNodePrologue, stock::kNextNodePrologue, sizeof stock::kNextNodePrologue);
  ExpectSameBytes(tgt::kFieldSoundSite, sizeof tgt::kFieldSoundSite, stock::kFieldSoundSite, sizeof stock::kFieldSoundSite);
  ExpectSameBytes(tgt::kMagazineSoundSite, sizeof tgt::kMagazineSoundSite, stock::kMagazineSoundSite,
                  sizeof stock::kMagazineSoundSite);
  ExpectSameBytes(tgt::kSetupNextImmediate, sizeof tgt::kSetupNextImmediate, stock::kSetupNextImmediate,
                  sizeof stock::kSetupNextImmediate);
  ExpectSameBytes(tgt::kShowSceneSetPrologue, sizeof tgt::kShowSceneSetPrologue, stock::kShowSceneSetPrologue,
                  sizeof stock::kShowSceneSetPrologue);
  ExpectSameBytes(tgt::kHideSceneSetPrologue, sizeof tgt::kHideSceneSetPrologue, stock::kHideSceneSetPrologue,
                  sizeof stock::kHideSceneSetPrologue);
  ExpectSameBytes(tgt::kBubbleSceneSetPrologue, sizeof tgt::kBubbleSceneSetPrologue, stock::kBubbleSceneSetPrologue,
                  sizeof stock::kBubbleSceneSetPrologue);
  ExpectSameBytes(tgt::kReadContextPrologue, sizeof tgt::kReadContextPrologue, stock::kReadContextPrologue,
                  sizeof stock::kReadContextPrologue);
}

// ---- the detour bodies, on fakes --------------------------------------------------------------------------------------------

TEST_F(DotScriptBinding, PlaySoundRewritesTheFieldsEventBeforeTheOriginalRuns) {
  bds::g_execute = &FakeExecute;
  std::array<std::uint8_t, kNodeBytes> node{};
  const std::uint32_t field_event = rules::kFieldOnEvent;
  std::memcpy(node.data() + tgt::kEventOffset, &field_event, sizeof field_event);
  std::array<std::uint8_t, 1> ctx{};
  EXPECT_EQ(bds::PlaySoundExecute(node.data(), ctx.data()), kReturnedByOriginal);
  EXPECT_EQ(g_execute_calls, 1u);
  EXPECT_EQ(g_execute_event_seen, rules::kStunActivate) << "the original is given the stun's event";
}

TEST_F(DotScriptBinding, PlaySoundLeavesAnotherEventAsItIs) {
  bds::g_execute = &FakeExecute;
  std::array<std::uint8_t, kNodeBytes> node{};
  const std::uint32_t other_event = kUnrelatedEvent;
  std::memcpy(node.data() + tgt::kEventOffset, &other_event, sizeof other_event);
  std::array<std::uint8_t, 1> ctx{};
  bds::PlaySoundExecute(node.data(), ctx.data());
  EXPECT_EQ(g_execute_event_seen, other_event);
}

TEST_F(DotScriptBinding, NextNodeHookAppliesTheRuleOverTheGamesResult) {
  bds::g_next_node = &FakeNextNode;
  EXPECT_EQ(bds::NextNodeHook(rules::kSetupNode, 0), rules::kAfterSceneSetNodes);
  EXPECT_EQ(g_next_calls, 1u) << "the game's resolve_next_node runs once, and its result is the rule's input";
}

// ---- the scene-set body with no module --------------------------------------------------------------------------------------

TEST_F(DotScriptBinding, ASceneSetNodeWithNoModuleCallsNothingAndReturnsTheGamesSuccessLikeTheStockOne) {
  std::array<std::uint8_t, kContextBytes> context{};
  std::array<std::uint8_t, kObjectBytes> object{};
  const std::uintptr_t context_address = reinterpret_cast<std::uintptr_t>(context.data());
  std::memcpy(object.data() + tgt::kContextPointer, &context_address, sizeof context_address);
  std::uint64_t node[1] = {reinterpret_cast<std::uintptr_t>(object.data())};
  g_loaded_base = nullptr;
  EXPECT_EQ(bds::SceneSetNode(node, kFlagOn), stock::SceneSetNode(node, kFlagOn));
  EXPECT_EQ(bds::SceneSetNode(node, kFlagOn), 0u);
}


// ---- the scene-set bodies with the module loaded ------------------------------------------------------------------------

// Each scene-set hook calls the helper on the block its flag makes: show sets the scene on (flag 1), hide and the bubble node
// set it off (flag 0). The flag is in the block, so a swapped flag gives a different block and this test fails on it.
TEST_F(DotScriptBinding, EachSceneSetHookCallsTheHelperWithItsOwnFlagAndTheNode) {
  std::array<std::uint8_t, kContextBytes> context{};
  for (std::size_t i = 0; i < context.size(); ++i) context[i] = static_cast<std::uint8_t>(i * kContextFillStride + kContextFillOffset);
  std::array<std::uint8_t, kObjectBytes> object{};
  const std::uintptr_t context_address = reinterpret_cast<std::uintptr_t>(context.data());
  std::memcpy(object.data() + tgt::kContextPointer, &context_address, sizeof context_address);
  std::uint64_t node[1] = {reinterpret_cast<std::uintptr_t>(object.data())};
  // The module base is placed so that base plus the helper's RVA is the fake's address.
  g_loaded_base = reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(&FakeReadContext) - tgt::kReadContextVariablesRva);
  const auto expected_block = [&](std::uint16_t flag) {
    std::array<std::uint8_t, rules::kBlockSize> block{};
    rules::FillSceneSetBlock(block.data(), context.data(), rules::kArcScene, flag);
    return block;
  };
  EXPECT_NE(expected_block(1), expected_block(0)) << "the flag is in the block, so a swapped flag changes what the helper gets";

  g_helper_calls = 0;
  EXPECT_EQ(bds::ShowSceneSetHook(node), kHelperReturn);
  EXPECT_EQ(g_helper_calls, 1u);
  EXPECT_EQ(g_helper_node, static_cast<void*>(node)) << "the helper is given the scene-set node";
  EXPECT_EQ(g_helper_block, expected_block(1)) << "show sets the scene on: flag 1";

  g_helper_calls = 0;
  EXPECT_EQ(bds::HideSceneSetHook(node), kHelperReturn);
  EXPECT_EQ(g_helper_calls, 1u);
  EXPECT_EQ(g_helper_block, expected_block(0)) << "hide sets the scene off: flag 0";

  g_helper_calls = 0;
  EXPECT_EQ(bds::BubbleSceneSetHook(node), kHelperReturn);
  EXPECT_EQ(g_helper_calls, 1u);
  EXPECT_EQ(g_helper_block, expected_block(0)) << "the bubble node stores the scene with flag 0";
}

// The once-guard of Register: the rows reach the script hook table once, and a later call is refused.
TEST_F(DotScriptBinding, RegisterInstallsTheRowsOnceAndALaterCallIsRefused) {
  bds::ResetForTest();
  bds::Register();
  bds::Register();
  EXPECT_EQ(g_register_calls, 1u) << "a second Register is refused by the once-guard";
  EXPECT_EQ(g_logged.size(), 1u) << "and logs nothing";
}

}  // namespace
