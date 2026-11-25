// Tests of the PC binding of the clocks held by PAUSE (src/runtime/combat/bindings/clock_pause.cpp). The binding is included whole.
// Its fifteen rows are compared with the stock reconstruction (src/runtime/combat/clock_pause.h) row by row, and each row's detour
// is driven through the row the script hook table would call, while PAUSE is off and on. The table is a fake below.
#include "runtime/combat/bindings/clock_pause.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>

#include "runtime/combat/clock_pause.h"

namespace bc = binding_clock_pause;
namespace stock = nevr_combat::clock_pause;
namespace mc = nevr_combat::match_control;
namespace rules = nevr_combat::rules;

// ---- the script hook table: a fake that records the rows and the count it is handed, in its own variables ---------------------
namespace nevr_script_hooks {
std::size_t g_fake_hook_calls = 0;
std::size_t g_fake_hook_count = 0;

void Register(const Hook* rows, std::size_t count) {
  (void)rows;
  ++g_fake_hook_calls;
  g_fake_hook_count = count;
}
}  // namespace nevr_script_hooks

namespace {

// Distinct values: the timer, a negative timer, and the stock function's own answer.
constexpr float kTimer = 5.25F;
constexpr float kNegativeTimer = -2.0F;
constexpr float kStockAnswer = 9.75F;
constexpr std::uint64_t kNodeStockAnswer = 77;
constexpr std::uint8_t kNodeFlagClear = 0;
constexpr std::uint8_t kNodeFlagSet = 0x80;
constexpr std::uint8_t kPausedOff = 0;
constexpr std::uint8_t kPausedOn = 1;
constexpr std::uint8_t kPausedResuming = 2;
constexpr std::uint64_t kNodeNoWriteReturn = ~std::uint64_t{0};

// The stock functions, faked: an expression (or game timer) and a node. Each records its calls in its own variables.
std::size_t g_expression_calls = 0;
float g_expression_answer = kStockAnswer;
float FakeExpression(void* node) {
  (void)node;
  ++g_expression_calls;
  return g_expression_answer;
}

std::size_t g_node_calls = 0;
std::uint64_t FakeNode(void* node) {
  (void)node;
  ++g_node_calls;
  return kNodeStockAnswer;
}

// A world for one call: the mailbox, the script's globals (the timers), the context that points at them, and the node that points at
// the context. The node's flag byte is the one the node rows read.
struct ClockWorld {
  std::array<std::uint8_t, rules::kMailboxSize> mailbox{};
  std::array<std::uint8_t, 0x100> globals{};
  std::array<std::uint8_t, 0x80> context{};
  std::array<std::uint8_t, 0x100> node{};

  ClockWorld() {
    std::uint8_t* globals_ptr = globals.data();
    std::memcpy(context.data() + stock::kContextGlobals, &globals_ptr, sizeof globals_ptr);
    std::uint8_t* context_ptr = context.data();
    std::memcpy(node.data(), &context_ptr, sizeof context_ptr);
  }

  void SetTimer(std::uint32_t offset, float value) { std::memcpy(globals.data() + offset, &value, sizeof value); }

  float Timer(std::uint32_t offset) const {
    float value = 0;
    std::memcpy(&value, globals.data() + offset, sizeof value);
    return value;
  }
};

}  // namespace

// ---- the rows against the stock reconstruction ----------------------------------------------------------------------------------

TEST(ClockPauseBinding, EveryRowIsTheStockRowByteForByte) {
  const auto hooks = bc::HookRows();
  ASSERT_EQ(hooks.size(), stock::kClockCount);
  for (std::size_t i = 0; i < stock::kClockCount; ++i) {
    SCOPED_TRACE(i);
    const auto& row = hooks[i];
    EXPECT_EQ(row.script, stock::kScript);
    EXPECT_EQ(row.rva, stock::kClocks[i].rva);
    ASSERT_EQ(row.expected_len, stock::kClocks[i].expected_len);
    EXPECT_EQ(0, std::memcmp(row.expected, stock::kClocks[i].expected, stock::kClocks[i].expected_len));
    EXPECT_STREQ(row.name, stock::kClocks[i].name);
    EXPECT_NE(row.detour, nullptr);
    EXPECT_EQ(row.original, reinterpret_cast<void**>(&bc::g_original[i]));
  }
}

TEST(ClockPauseBinding, PauseValuesMatchTheRuntimeEnum) {
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kOff), static_cast<std::uint8_t>(rules::Pause::kOff));
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kOn), static_cast<std::uint8_t>(rules::Pause::kOn));
  EXPECT_EQ(static_cast<std::uint8_t>(mc::PauseState::kResuming), static_cast<std::uint8_t>(rules::Pause::kResuming));
}

TEST(ClockPauseBinding, RegisterHandsTheFifteenRowsOnceAndNotAgain) {
  std::array<std::uint8_t, rules::kMailboxSize> mailbox{};
  bc::Register(mailbox.data());
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_calls, 1U);
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_count, stock::kClockCount);
  bc::Register(mailbox.data());
  EXPECT_EQ(nevr_script_hooks::g_fake_hook_calls, 1U);
}

// ---- the detours, through the rows ----------------------------------------------------------------------------------------------

class ClockBindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    hooks_ = bc::HookRows();
    for (std::size_t i = 0; i < stock::kClockCount; ++i) {
      // The expression and game-timer rows call the stock expression; the node rows call the stock node.
      *hooks_[i].original = stock::kClocks[i].kind == stock::Kind::kNode ? reinterpret_cast<void*>(&FakeNode)
                                                                         : reinterpret_cast<void*>(&FakeExpression);
    }
    g_expression_calls = 0;
    g_node_calls = 0;
    g_expression_answer = kStockAnswer;
  }

  void TearDown() override { bc::g_mailbox.store(nullptr); }

  void Bind(ClockWorld& world) { bc::g_mailbox.store(world.mailbox.data()); }

  std::array<nevr_script_hooks::Hook, stock::kClockCount> hooks_{};
};

TEST_F(ClockBindingTest, PauseOffRunsEveryStockFunctionAsShipped) {
  for (std::size_t i = 0; i < stock::kClockCount; ++i) {
    SCOPED_TRACE(i);
    ClockWorld world;
    Bind(world);
    world.SetTimer(stock::kClocks[i].timer, kTimer);
    world.mailbox[rules::kPausedShown] = kPausedOff;
    if (stock::kClocks[i].kind == stock::Kind::kNode) {
      const auto returned = reinterpret_cast<bc::NodeFn>(hooks_[i].detour)(world.node.data());
      EXPECT_EQ(returned, kNodeStockAnswer);
      EXPECT_EQ(g_node_calls, 1U);
    } else {
      const auto returned = reinterpret_cast<bc::ExpressionFn>(hooks_[i].detour)(world.node.data());
      EXPECT_EQ(returned, kStockAnswer);
      EXPECT_EQ(g_expression_calls, 1U);
    }
    EXPECT_EQ(world.Timer(stock::kClocks[i].timer), kTimer);  // not written: the stock function ran, not the held path
    g_expression_calls = 0;
    g_node_calls = 0;
  }
}

TEST_F(ClockBindingTest, PauseOnHoldsExpressionsAtTheZeroFrameTime) {
  for (std::size_t i = 0; i < stock::kClockCount; ++i) {
    if (stock::kClocks[i].kind == stock::Kind::kNode) continue;
    SCOPED_TRACE(i);
    g_expression_calls = 0;
    ClockWorld world;
    Bind(world);
    world.mailbox[rules::kPausedShown] = kPausedOn;
    world.SetTimer(stock::kClocks[i].timer, kTimer);
    if (stock::kClocks[i].kind == stock::Kind::kExpression) {
      EXPECT_EQ(reinterpret_cast<bc::ExpressionFn>(hooks_[i].detour)(world.node.data()), kTimer);
      EXPECT_EQ(g_expression_calls, 0U);  // a plain expression does not call the stock function while held
      world.SetTimer(stock::kClocks[i].timer, kNegativeTimer);
      EXPECT_EQ(reinterpret_cast<bc::ExpressionFn>(hooks_[i].detour)(world.node.data()), 0.0F);
    } else {
      // The game timer calls the stock function for its answer, and keeps that answer only when it is the timer unchanged.
      g_expression_answer = kTimer;
      EXPECT_EQ(reinterpret_cast<bc::ExpressionFn>(hooks_[i].detour)(world.node.data()), kTimer);
      EXPECT_EQ(g_expression_calls, 1U);
      g_expression_answer = kStockAnswer;
      EXPECT_EQ(reinterpret_cast<bc::ExpressionFn>(hooks_[i].detour)(world.node.data()), kTimer);
      EXPECT_EQ(g_expression_calls, 2U);
    }
  }
}

TEST_F(ClockBindingTest, PauseOnNodeWritesTheHeldClockOrReturnsMinusOne) {
  for (std::size_t i = 0; i < stock::kClockCount; ++i) {
    if (stock::kClocks[i].kind != stock::Kind::kNode) continue;
    SCOPED_TRACE(i);
    ClockWorld world;
    Bind(world);
    world.mailbox[rules::kPausedShown] = kPausedOn;
    world.SetTimer(stock::kClocks[i].timer, kTimer);

    world.node[stock::kNodeNoWrite] = kNodeFlagClear;
    EXPECT_EQ(reinterpret_cast<bc::NodeFn>(hooks_[i].detour)(world.node.data()), 0U);
    EXPECT_EQ(world.Timer(stock::kClocks[i].timer), kTimer);  // written back: max(timer, 0) at zero frame time

    world.SetTimer(stock::kClocks[i].timer, kNegativeTimer);
    EXPECT_EQ(reinterpret_cast<bc::NodeFn>(hooks_[i].detour)(world.node.data()), 0U);
    EXPECT_EQ(world.Timer(stock::kClocks[i].timer), 0.0F);

    world.SetTimer(stock::kClocks[i].timer, kTimer);
    world.node[stock::kNodeNoWrite] = kNodeFlagSet;
    EXPECT_EQ(reinterpret_cast<bc::NodeFn>(hooks_[i].detour)(world.node.data()), kNodeNoWriteReturn);
    EXPECT_EQ(world.Timer(stock::kClocks[i].timer), kTimer);  // the flag set: nothing written
    EXPECT_EQ(g_node_calls, 0U);
  }
}

TEST_F(ClockBindingTest, PauseResumingHoldsTheClocksToo) {
  ClockWorld world;
  Bind(world);
  world.mailbox[rules::kPausedShown] = kPausedResuming;
  world.SetTimer(stock::kGameTimer, kTimer);
  // Row 0 is the game timer: it calls the stock function for its answer, and the held clock is the timer unchanged.
  g_expression_answer = kStockAnswer;
  EXPECT_EQ(reinterpret_cast<bc::ExpressionFn>(hooks_[0].detour)(world.node.data()), kTimer);
  EXPECT_EQ(g_expression_calls, 1U);
}
