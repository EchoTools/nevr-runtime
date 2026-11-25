// PC binding of the spawn orbs of PAUSE. The decision is src/combat/match_control/orb_pause_rules.h; this file is the PC edge: the
// script's node hook, the field accessor slot, the RULES mailbox writes, and the two rows the script hook table takes.
//
// Compiled into nevr_runtime; no caller installs it yet. Register() is called from combat.cpp by the commit that also deletes
// the old file src/runtime/combat/orb_pause.cpp (and orb_pause.h). Until that commit the old file keeps its own rows and records
// (`orb pause fix registered`, `orb pause: match live ...`); this binding writes no record of its own.
//
// Status of the rows: written from the stock reconstruction (src/runtime/combat/orb_pause.h, Cat's rules, not stock facts: that
// file's own comment says so). The rows and the decisions are tested against it in src/combat/match_control/tests.
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

#include "combat/match_control/orb_pause_rules.h"
#include "runtime/combat/rules_state.h"
#include "runtime/hook/script_hooks.h"

namespace binding_orb_pause {
namespace mc = nevr_combat::match_control;
namespace pure = nevr_combat::match_control::orb_pause;

namespace {

using NodeFn = std::uint64_t (*)(void* thread);
using AccessorFn = std::uint64_t (*)(void* ctx, std::uint64_t field, void* out);

NodeFn g_node = nullptr;               // the stock node the hook calls through (the row's original)
void* g_accessor = nullptr;            // the engine's accessor the slot held (the slot row's original)
std::atomic<void*> g_module{nullptr};  // the script's base while the slot is replaced, null otherwise
std::atomic<volatile std::uint8_t*> g_mailbox{nullptr};
std::atomic_bool g_registered{false};

thread_local int t_in_node = 0;

struct NodeScope {
  NodeScope() { ++t_in_node; }
  ~NodeScope() { --t_in_node; }
  NodeScope(const NodeScope&) = delete;
  NodeScope& operator=(const NodeScope&) = delete;
};

std::uint64_t NodeHook(void* thread) {
  const NodeScope scope;
  return g_node(thread);
}

// One accessor call. For the spawn field read inside the node, it publishes match live to the mailbox and writes the value the
// orb acts on back over the qword the engine wrote.
std::uint64_t ReadField(AccessorFn engine, std::uint32_t spawn_field, bool in_node, const nevr_combat::rules::RulesState& rules,
                        void* ctx, std::uint64_t field, void* out) {
  const std::uint64_t r = engine(ctx, field, out);
  if (out == nullptr || !pure::IsSpawnAccessRead(spawn_field, in_node, field)) return r;
  std::uint64_t value = 0;
  std::memcpy(&value, out, sizeof value);  // a qword: the node compares it in full (`cmp r8, -1`)
  rules.SetMatchLive(pure::Live(value));
  const auto paused = static_cast<mc::PauseState>(static_cast<std::uint8_t>(rules.Paused()));
  const std::uint64_t acted = pure::Acted(value, paused);
  if (acted != value) std::memcpy(out, &acted, sizeof acted);
  return r;
}

std::uint64_t Accessor(void* ctx, std::uint64_t field, void* out) {
  const auto engine = reinterpret_cast<AccessorFn>(g_accessor);
  void* module = g_module.load();
  // No script, so no field id to compare: the engine's call only. Comparing with an id of 0 would act on field 0.
  if (module == nullptr) return engine(ctx, field, out);
  std::uint32_t spawn_field = 0;
  std::memcpy(&spawn_field, static_cast<std::uint8_t*>(module) + pure::kSpawnAccessFieldIdRva, sizeof spawn_field);
  const nevr_combat::rules::RulesState rules(g_mailbox.load());
  return ReadField(engine, spawn_field, t_in_node > 0, rules, ctx, field, out);
}

}  // namespace

// The rows the script hook table takes: the node's hook and the accessor's slot. Values, so a test reads them.
inline std::array<nevr_script_hooks::Hook, 1> HookRows() {
  return {{
      {pure::kScript, pure::kNodeRva, pure::kNodePrologue, sizeof pure::kNodePrologue, reinterpret_cast<void*>(&NodeHook),
       reinterpret_cast<void**>(&g_node), "spawn orbs: the pre-match orbs while PAUSE is on"},
  }};
}

inline std::array<nevr_script_hooks::Slot, 1> SlotRows() {
  return {{
      {pure::kScript, pure::kAccessorSlotRva, reinterpret_cast<void*>(&Accessor), &g_accessor, &g_module,
       "spawn orbs: field accessor (publishes match live, reads pre_match while paused)"},
  }};
}

// Hands both rows to the script hook table, once. No caller in this tree yet.
inline void Register(volatile std::uint8_t* mailbox) {
  if (g_registered.exchange(true)) return;
  g_mailbox.store(mailbox);
  const auto hooks = HookRows();
  nevr_script_hooks::Register(hooks.data(), hooks.size());
  const auto slots = SlotRows();
  nevr_script_hooks::Register(slots.data(), slots.size());
}

}  // namespace binding_orb_pause
