// PC binding of TEAM READY's rows on Combat's game-mode script (6fa8cc9cd721a563). It builds the rows the module
// src/runtime/combat/team_ready.cpp registers today: four hook rows (the two value expressions, the two shouldexecutes) and one
// slot (the engine's field accessor). The decisions are src/combat/team_ready/team_ready_rules.h; the pins are
// src/combat/team_ready/team_ready_targets.h.
//
// INERT: nothing calls Rows(). It builds the table and nothing installs it. The install (nevr_script_hooks::Register) is a later
// commit, which also removes the old module's files (src/runtime/combat/team_ready.cpp and .h) and its call in combat.cpp. Until
// that commit, the game runs the old module's rows, and this table is compiled and tested only. Debt (ADR 0051 rule 5): the table
// and the old module's rows coexist until that commit lands.
//
// The shouldexecutes are wrapped to mark the thread for the length of the call. The accessor slot is replaced: a read of the demo
// account's field inside a shouldexecute answers "not a demo". The accessor's other callers in the script are untouched.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/team_ready/team_ready_rules.h"
#include "combat/team_ready/team_ready_targets.h"
#include "runtime/hook/script_hooks.h"

namespace binding_team_ready {
namespace {

using ValueFn = bool (*)(void* ctx);
using ShouldExecuteFn = std::uint64_t (*)(void* ctx);
using AccessorFn = std::uint64_t (*)(void* ctx, std::uint64_t field, void* out);

ValueFn g_blue_value = nullptr;  // trampolines the hook manager fills; the detours never call them
ValueFn g_red_value = nullptr;
ShouldExecuteFn g_blue_should = nullptr;
ShouldExecuteFn g_red_should = nullptr;
void* g_accessor = nullptr;            // the engine's accessor the slot held
std::atomic<void*> g_module{nullptr};  // the script's base while the slot is replaced

thread_local int t_should_execute = 0;  // how deep this thread is inside a team-ready shouldexecute

// Marks this thread as inside a team-ready shouldexecute for its lifetime.
struct ShouldExecuteScope {
  ShouldExecuteScope() { ++t_should_execute; }
  ~ShouldExecuteScope() { --t_should_execute; }
  ShouldExecuteScope(const ShouldExecuteScope&) = delete;
  ShouldExecuteScope& operator=(const ShouldExecuteScope&) = delete;
};

bool ValueTrue(void*) { return nevr_combat_team_ready::TeamFlagValue(); }

std::uint64_t BlueShouldExecute(void* ctx) {
  const ShouldExecuteScope scope;
  return g_blue_should(ctx);
}

std::uint64_t RedShouldExecute(void* ctx) {
  const ShouldExecuteScope scope;
  return g_red_should(ctx);
}

// The engine's accessor, then the rule's decision: a demo read inside a shouldexecute is answered "not a demo".
std::uint64_t ReadField(AccessorFn engine, std::uint32_t demo_field, bool in_should_execute, void* ctx, std::uint64_t field,
                        void* out) {
  const std::uint64_t r = engine(ctx, field, out);
  if (nevr_combat_team_ready::MasksDemoRead(in_should_execute, demo_field, field, out != nullptr)) {
    *static_cast<std::uint8_t*>(out) = 0;
  }
  return r;
}

// The slot's replacement. The demo field's id is read from the script's image at its RVA, as a dword.
std::uint64_t Accessor(void* ctx, std::uint64_t field, void* out) {
  void* module = g_module.load();
  std::uint32_t demo = 0;
  if (module != nullptr) {
    std::memcpy(&demo, static_cast<std::uint8_t*>(module) + nevr_combat_team_ready::kDemoFieldIdRva, sizeof demo);
  }
  return ReadField(reinterpret_cast<AccessorFn>(g_accessor), demo, t_should_execute > 0, ctx, field, out);
}

}  // namespace

// The rows the binding names: a hook table and a slot table, as the script hook table takes them.
struct Table {
  const nevr_script_hooks::Hook* hooks;
  std::size_t hook_count;
  const nevr_script_hooks::Slot* slots;
  std::size_t slot_count;
};

// The rows in the module's order: blue value, red value, blue shouldexecute, red shouldexecute; then the accessor slot.
Table Rows() {
  static const nevr_script_hooks::Hook hooks[] = {
      {nevr_combat_team_ready::kScript, nevr_combat_team_ready::kBlueValueRva, nevr_combat_team_ready::kValuePrologue,
       sizeof nevr_combat_team_ready::kValuePrologue, reinterpret_cast<void*>(&ValueTrue),
       reinterpret_cast<void**>(&g_blue_value), "team ready: blue value (always true)"},
      {nevr_combat_team_ready::kScript, nevr_combat_team_ready::kRedValueRva, nevr_combat_team_ready::kValuePrologue,
       sizeof nevr_combat_team_ready::kValuePrologue, reinterpret_cast<void*>(&ValueTrue),
       reinterpret_cast<void**>(&g_red_value), "team ready: red value (always true)"},
      {nevr_combat_team_ready::kScript, nevr_combat_team_ready::kBlueShouldExecuteRva,
       nevr_combat_team_ready::kShouldExecutePrologue, sizeof nevr_combat_team_ready::kShouldExecutePrologue,
       reinterpret_cast<void*>(&BlueShouldExecute), reinterpret_cast<void**>(&g_blue_should),
       "team ready: blue shouldexecute (demo senders count)"},
      {nevr_combat_team_ready::kScript, nevr_combat_team_ready::kRedShouldExecuteRva,
       nevr_combat_team_ready::kShouldExecutePrologue, sizeof nevr_combat_team_ready::kShouldExecutePrologue,
       reinterpret_cast<void*>(&RedShouldExecute), reinterpret_cast<void**>(&g_red_should),
       "team ready: red shouldexecute (demo senders count)"},
  };
  static const nevr_script_hooks::Slot slots[] = {
      {nevr_combat_team_ready::kScript, nevr_combat_team_ready::kAccessorSlotRva, reinterpret_cast<void*>(&Accessor),
       &g_accessor, &g_module,
       "team ready: field accessor (a demo sender reads as not a demo inside the shouldexecutes)"},
  };
  return Table{hooks, sizeof hooks / sizeof hooks[0], slots, sizeof slots / sizeof slots[0]};
}

}  // namespace binding_team_ready
