// Tests for the PC binding of the DOT FIELD script's hooks (src/runtime/combat/bindings/dot_script.cpp). The binding's rows must be the
// nine rows written out below, in that order, byte for byte (the game's addresses and bytes, as dot_script_targets.h names them), and
// its log line must be the line written out below. This test includes the binding's translation unit, runs its Register and compares
// what it hands the script hook table. The table, the module lookup and Log are fakes that record and do nothing: nothing is
// installed in any process.

#include "runtime/combat/bindings/dot_script.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace bds = nevr_combat::binding_dot_script;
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
    bds::ResetForTest();
    bds::g_execute = nullptr;
    bds::g_next_node = nullptr;
  }
};

struct Captured {
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::string> log;
};

Captured RunBinding() {
  g_recorded.clear();
  g_logged.clear();
  bds::ResetForTest();
  bds::Register();
  return Captured{g_recorded, g_logged};
}

// ---- the rows and the log line ----------------------------------------------------------------------------------------------

// The game's bytes at each row, written out here (read from the shipped script DLL with objdump -d), so one changed byte or address
// in dot_script_targets.h fails the row test below.
constexpr std::uint8_t kWantPlaySoundPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                   0xec, 0x20, 0x48, 0x83, 0x7a, 0x18, 0x00};
constexpr std::uint8_t kWantNextNodePrologue[] = {0xb8, 0xcb, 0xb4, 0x54, 0x83, 0x48, 0x3b, 0xc8, 0x0f, 0x8f};
constexpr std::uint8_t kWantFieldSoundSite[] = {0xc7, 0x45, 0xef, 0x80, 0x2b, 0xc9, 0xf7, 0xe8, 0xb0, 0x92, 0xff, 0xff};
constexpr std::uint8_t kWantMagazineSoundSite[] = {0xc7, 0x45, 0xef, 0x96, 0x39, 0xcd, 0xc9, 0xe8, 0x40, 0x5f, 0xff, 0xff};
constexpr std::uint8_t kWantSetupNextImmediate[] = {0xb8, 0x91, 0xdc, 0x07, 0x95};
constexpr std::uint8_t kWantShowSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                      0x0f, 0x6f, 0x05, 0xa1, 0xe9, 0x00, 0x00, 0xc7};
constexpr std::uint8_t kWantHideSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                      0x0f, 0x6f, 0x05, 0x81, 0xdf, 0x00, 0x00, 0xc7};
constexpr std::uint8_t kWantBubbleSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                        0x0f, 0x6f, 0x05, 0xf1, 0x0c, 0x01, 0x00, 0xc7};
constexpr std::uint8_t kWantReadContextPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                     0xec, 0x20, 0x48, 0x83, 0x7a, 0x18, 0x00};
constexpr std::uint64_t kWantScript = 0x97d0806e6ea89130ULL;
constexpr std::uintptr_t kWantEventOffset = 0x28;
constexpr std::size_t kWantContextPointer = 0x68;

struct WantRow {
  std::uint32_t rva;
  const std::uint8_t* bytes;
  std::size_t length;
  bool hooked;  // a detour and an original slot, or a pin with neither
  const char* name;
};

const WantRow kWantRows[kExpectedRows] = {
    {0x3D10, kWantPlaySoundPrologue, sizeof kWantPlaySoundPrologue, true, "DOT FIELD: the stun grenade's sound events"},
    {0x10F30, kWantNextNodePrologue, sizeof kWantNextNodePrologue, true,
     "DOT FIELD: setup skips the three scene-set nodes; the sound leads to the show node; hide goes on to the sound stop"},
    {0xAA54, kWantFieldSoundSite, sizeof kWantFieldSoundSite, false,
     "DOT FIELD: the field's sound store and its call of 0x3D10 (pinned, not hooked)"},
    {0xDDC4, kWantMagazineSoundSite, sizeof kWantMagazineSoundSite, false,
     "DOT FIELD: the magazine's sound store and its call of 0x3D10 (pinned, not hooked)"},
    {0x116AF, kWantSetupNextImmediate, sizeof kWantSetupNextImmediate, false,
     "DOT FIELD: the setup node's stock next immediate (pinned, not hooked): the value the next-node rewrite keys on"},
    {0xCFE0, kWantShowSceneSetPrologue, sizeof kWantShowSceneSetPrologue, true, "DOT FIELD: show node (9507dc91) sets the field's bubble scene on"},
    {0xDA00, kWantHideSceneSetPrologue, sizeof kWantHideSceneSetPrologue, true, "DOT FIELD: hide node (69412c20) sets the field's bubble scene off"},
    {0xAC90, kWantBubbleSceneSetPrologue, sizeof kWantBubbleSceneSetPrologue, true, "DOT FIELD: node e94b7b9c stores the bubble scene with flag 0"},
    {0x4270, kWantReadContextPrologue, sizeof kWantReadContextPrologue, false, "DOT FIELD: the scene-set helper the rebuilt nodes call (pinned, not hooked)"},
};

// The log line the registration writes: the script, the counts computed from the rows, and what the fix does.
const char* const kWantLogLine =
    "[NEVR.COMBAT] DOT FIELD fix registered script=97d0806e6ea89130 hooks=5 pins=4 (the field plays the stun grenade's "
    "sounds; its setup skips three scene-set nodes on a model it does not have; its sound starts the bubble's show node "
    "and its hide node goes on to the field sound's stop; the scene sets load the bubble's scene; installed when the "
    "DOT's script loads)";

TEST_F(DotScriptBinding, TheBindingRegistersNineRowsFiveDetoursAndFourPins) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.rows.size(), kExpectedRows);
  std::size_t detours = 0;
  for (const nevr_script_hooks::Hook& row : got.rows) detours += row.detour != nullptr ? 1 : 0;
  EXPECT_EQ(detours, kExpectedDetours);
  EXPECT_EQ(got.rows.size() - detours, kExpectedPins);
}

TEST_F(DotScriptBinding, TheBindingRegistersTheNineRowsInOrderByteForByte) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.rows.size(), kExpectedRows);
  for (std::size_t i = 0; i < kExpectedRows; ++i) {
    SCOPED_TRACE(i);
    const nevr_script_hooks::Hook& row = got.rows[i];
    const WantRow& want = kWantRows[i];
    EXPECT_EQ(row.script, kWantScript);
    EXPECT_EQ(row.rva, want.rva);
    ASSERT_EQ(row.expected_len, want.length);
    ASSERT_NE(row.expected, nullptr);
    EXPECT_EQ(std::memcmp(row.expected, want.bytes, want.length), 0) << "the pinned bytes differ";
    EXPECT_EQ(row.detour != nullptr, want.hooked) << "a detour is present in one and not the other";
    EXPECT_EQ(row.original != nullptr, want.hooked) << "an original slot is present in one and not the other";
    EXPECT_STREQ(row.name, want.name);
  }
}

TEST_F(DotScriptBinding, TheBindingLogsItsLogLine) {
  const Captured got = RunBinding();
  ASSERT_EQ(got.log.size(), 1u);
  EXPECT_EQ(got.log[0], kWantLogLine);
}

TEST_F(DotScriptBinding, BuildingTheRowsInstallsNothing) {
  const auto rows = bds::BuildRows();
  EXPECT_EQ(rows.size(), kExpectedRows);
  EXPECT_EQ(g_register_calls, 0u) << "building the rows must not reach the script hook table";
  EXPECT_TRUE(g_recorded.empty());
}

// ---- the layout the detour bodies read ----------------------------------------------------------------------------------------

TEST_F(DotScriptBinding, TheNodeLayoutIsTheGames) {
  EXPECT_EQ(tgt::kEventOffset, kWantEventOffset);
  EXPECT_EQ(tgt::kContextPointer, kWantContextPointer);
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

TEST_F(DotScriptBinding, ASceneSetNodeWithNoModuleCallsNothingAndReturnsTheGamesSuccess) {
  std::array<std::uint8_t, kContextBytes> context{};
  std::array<std::uint8_t, kObjectBytes> object{};
  const std::uintptr_t context_address = reinterpret_cast<std::uintptr_t>(context.data());
  std::memcpy(object.data() + tgt::kContextPointer, &context_address, sizeof context_address);
  std::uint64_t node[1] = {reinterpret_cast<std::uintptr_t>(object.data())};
  g_loaded_base = nullptr;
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
