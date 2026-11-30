// Ported from he_is_the_cat's fix_shared_frisbee.py (read as text; the decisions and the addresses are in
// src/combat/shared_magazine/shared_magazine_rules.h and shared_magazine_targets.h).
// PC binding of the shared magazine script fix: two detours (the frisbee condition at 0x1F290 and node 849d6789's executor at
// 0x11F00), one pin (node 5cb3552e's condition at 0x22230, which the executor calls) and one slot (the field accessor at 0x2BD60),
// registered with the script hook table (src/runtime/hook/script_hooks.h), which checks every row before it writes and installs
// them when the shared magazine script loads. combat.cpp calls Register once the image guard passes, ungated: the fix changes no
// gameplay value. The detours hold no decision of their own: each calls the rules header's (RunCondition, RunFrisbeeDisable,
// ReadField), on this thread's TypeRecord. The binding test (src/combat/shared_magazine/tests/shared_magazine_binding_test.cpp)
// runs Register and the detours on the host with a fake table, fake game functions and a fake Log.
//
// The rules and targets headers are included at global scope, as dot_script.cpp includes its headers. ADR 0050 section 10's
// namespace wrapper is for the source of an imported body, and these headers are not bodies: their inline names sit in
// nevr_combat::shared_magazine.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/shared_magazine/shared_magazine_rules.h"
#include "combat/shared_magazine/shared_magazine_targets.h"
#include "core/logging.h"
#include "runtime/hook/script_hooks.h"

namespace binding_shared_magazine {

namespace sm = nevr_combat::shared_magazine;

// The rows' originals: the two detours call theirs (the trampolines); the slot's is the engine's accessor the slot held.
sm::ConditionFn g_condition = nullptr;
sm::ExecutorFn g_frisbee_disable = nullptr;  // node 849d6789's stock executor (the trampoline)
void* g_accessor = nullptr;                  // the engine's function the slot held
std::atomic<void*> g_module{nullptr};        // the script's base while the slot is replaced
std::atomic_bool g_registered{false};

thread_local sm::TypeRecord t_record;

// The frisbee condition's detour.
bool ConditionHook(void* thread) { return sm::RunCondition(g_condition, thread, t_record); }

// Node 849d6789's executor's detour: asks the script's own condition twin (at the module base the slot holds) for the type.
std::uint64_t FrisbeeDisableHook(void* entry) {
  void* module = g_module.load();
  const sm::ConditionFn exploded =
      module != nullptr ? reinterpret_cast<sm::ConditionFn>(static_cast<std::uint8_t*>(module) + sm::kExplodedConditionRva)
                        : nullptr;
  bool skipped = false;
  const std::uint64_t r = sm::RunFrisbeeDisable(exploded, g_frisbee_disable, entry, t_record, &skipped);
  if (skipped) {
    Log(EchoVR::LogLevel::Debug,
        "[NEVR.COMBAT] frisbee disable skipped node=%08llx type=0x%016llx (a dot or a drone has no frisbee component, so "
        "the explode no longer asks the engine to disable one)",
        static_cast<unsigned long long>(sm::kFrisbeeDisableNode), static_cast<unsigned long long>(t_record.type));
  }
  return r;
}

// The slot's replacement: the type field's id is read from the loaded script (the condition loads it as a dword).
std::uint64_t Accessor(void* ctx, std::uint64_t field, void* out) {
  void* module = g_module.load();
  std::uint32_t type_field = 0;
  if (module != nullptr) std::memcpy(&type_field, static_cast<std::uint8_t*>(module) + sm::kTypeFieldIdRva, sizeof type_field);
  return sm::ReadField(reinterpret_cast<sm::AccessorFn>(g_accessor), type_field, t_record, ctx, field, out);
}

// Registers the rows and the slot with the script hook table, once.
void Register() {
  if (g_registered.exchange(true)) return;
  const nevr_script_hooks::Hook rows[] = {
      {sm::kScript, sm::kConditionRva, sm::kConditionPrologue, sizeof sm::kConditionPrologue,
       reinterpret_cast<void*>(&ConditionHook), reinterpret_cast<void**>(&g_condition),
       "shared magazine: no frisbee for the dot or the drone"},
      {sm::kScript, sm::kFrisbeeDisableRva, sm::kFrisbeeDisablePrologue, sizeof sm::kFrisbeeDisablePrologue,
       reinterpret_cast<void*>(&FrisbeeDisableHook), reinterpret_cast<void**>(&g_frisbee_disable),
       "shared magazine: no frisbee disable for the dot or the drone (node 849d6789)"},
      // A pin: the condition the executor calls is checked with the script's other rows, and nothing is installed there.
      {sm::kScript, sm::kExplodedConditionRva, sm::kConditionPrologue, sizeof sm::kConditionPrologue, nullptr, nullptr,
       "shared magazine: node 5cb3552e's condition, called by the frisbee disable (pin)"},
  };
  const nevr_script_hooks::Slot slots[] = {
      {sm::kScript, sm::kAccessorSlotRva, reinterpret_cast<void*>(&Accessor), &g_accessor, &g_module,
       "shared magazine: field accessor (records the magazine type inside the frisbee condition)"},
  };
  nevr_script_hooks::Register(rows, sizeof rows / sizeof rows[0]);
  nevr_script_hooks::Register(slots, sizeof slots / sizeof slots[0]);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] shared magazine fix registered script=%016llx hooks=2 slots=1 pins=1 (a thrown DOT FIELD or "
      "drone no longer asks for a frisbee component it does not have, nor, when it explodes, asks the engine to disable one; "
      "installed when the shared magazine script loads)",
      static_cast<unsigned long long>(sm::kScript));
}

#ifdef NEVR_TEST_HOOKS
// The type the last condition recorded on this thread, and whether one was.
bool RecordedType(std::uint64_t* type) {
  *type = t_record.type;
  return t_record.seen;
}

void ResetForTest() {
  g_registered = false;
  g_condition = nullptr;
  g_accessor = nullptr;
  g_frisbee_disable = nullptr;
  g_module.store(nullptr);
  t_record = sm::TypeRecord{};
}
#endif

}  // namespace binding_shared_magazine
