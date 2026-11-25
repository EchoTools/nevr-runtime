// PC binding of the clocks held by PAUSE: Combat's game-mode script's fifteen clock functions, wrapped so the clocks stand still
// while the RULES mailbox's PAUSE byte is not 0. The decision is src/combat/match_control/clock_pause_rules.h; this file is the PC
// edge: the node and expression detours, the mailbox read, the node's timer writes, and the fifteen rows the script hook table takes.
//
// Compiled into nevr_runtime; no caller installs it yet. Register() is called from combat.cpp by the commit that also deletes
// the old file src/runtime/combat/clock_pause.cpp (and clock_pause.h). Until that commit the old file keeps its own rows and
// records (`clock pause fix registered`, `clock pause: clocks held ...`); this binding writes no record of its own.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

#include "combat/match_control/clock_pause_rules.h"
#include "runtime/combat/rules_state.h"
#include "runtime/hook/script_hooks.h"

namespace binding_clock_pause {
namespace mc = nevr_combat::match_control;
namespace pure = nevr_combat::match_control::clock_pause;

namespace {

using ExpressionFn = float (*)(void* node);
using NodeFn = std::uint64_t (*)(void* node);

void* g_original[pure::kClockCount] = {};  // each function's trampoline, set by the hook table on each install
std::atomic<volatile std::uint8_t*> g_mailbox{nullptr};
std::atomic_bool g_registered{false};

mc::PauseState Paused() {
  const nevr_combat::rules::RulesState rules(g_mailbox.load(std::memory_order_relaxed));
  return static_cast<mc::PauseState>(static_cast<std::uint8_t>(rules.Paused()));
}

// node -> [node] the context (qword) -> [context+0x68] the globals (qword) -> + the clock's offset (a float).
std::uint8_t* TimerAt(void* node, std::uint32_t timer) {
  std::uint8_t* context = nullptr;
  std::memcpy(&context, node, sizeof context);
  std::uint8_t* globals = nullptr;
  std::memcpy(&globals, context + pure::kContextGlobals, sizeof globals);
  return globals + timer;
}

float ReadTimer(void* node, std::uint32_t timer) {
  float value = 0;
  std::memcpy(&value, TimerAt(node, timer), sizeof value);  // movss: 4 bytes
  return value;
}

template <std::size_t I>
float Expression(void* node) {
  if (!pure::Held(Paused())) return reinterpret_cast<ExpressionFn>(g_original[I])(node);
  return pure::HeldValue(ReadTimer(node, pure::kClocks[I].timer));
}

template <std::size_t I>
std::uint64_t Node(void* node) {
  if (!pure::Held(Paused())) return reinterpret_cast<NodeFn>(g_original[I])(node);
  const float held = pure::HeldValue(ReadTimer(node, pure::kClocks[I].timer));
  if (pure::NodeWritesNothing(static_cast<const std::uint8_t*>(node)[pure::kNodeNoWrite])) return ~std::uint64_t{0};
  std::memcpy(TimerAt(node, pure::kClocks[I].timer), &held, sizeof held);  // movss: 4 bytes
  return 0;
}

template <std::size_t I>
float GameTimer(void* node) {
  if (!pure::Held(Paused())) return reinterpret_cast<ExpressionFn>(g_original[I])(node);
  const float timer = ReadTimer(node, pure::kClocks[I].timer);
  return pure::HeldGameTimer(timer, reinterpret_cast<ExpressionFn>(g_original[I])(node));
}

template <std::size_t I>
void* Detour() {
  switch (pure::kClocks[I].kind) {
    case pure::Kind::kExpression:
      return reinterpret_cast<void*>(&Expression<I>);
    case pure::Kind::kNode:
      return reinterpret_cast<void*>(&Node<I>);
    case pure::Kind::kGameTimer:
      return reinterpret_cast<void*>(&GameTimer<I>);
  }
  return nullptr;
}

template <std::size_t... I>
std::array<nevr_script_hooks::Hook, sizeof...(I)> RowsFor(std::index_sequence<I...>) {
  return {{nevr_script_hooks::Hook{pure::kScript, pure::kClocks[I].rva, pure::kClocks[I].expected,
                                   pure::kClocks[I].expected_len, Detour<I>(), &g_original[I], pure::kClocks[I].name}...}};
}

}  // namespace

// The fifteen rows the script hook table takes, in the decision's table order. Values, so a test reads them.
inline std::array<nevr_script_hooks::Hook, pure::kClockCount> HookRows() {
  return RowsFor(std::make_index_sequence<pure::kClockCount>{});
}

// Hands the rows to the script hook table, once. No caller in this tree yet.
inline void Register(volatile std::uint8_t* mailbox) {
  if (g_registered.exchange(true)) return;
  g_mailbox.store(mailbox);
  const auto rows = HookRows();
  nevr_script_hooks::Register(rows.data(), rows.size());
}

}  // namespace binding_clock_pause
