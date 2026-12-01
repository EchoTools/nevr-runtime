// Ported from he_is_the_cat's fix_dot_trigger.py (read as text at 82ad7ba).
// PC binding of the DOT trigger script's hooks, built from the decisions of src/combat/dot_field/dot_trigger_rules.h and the addresses
// of dot_trigger_targets.h. Two detours (the event dispatcher at 0xB870, resolve_next_node at 0xBD00) and eight pins that are checked
// and never written (Cat's three event immediates and five next-node rewires). ADR 0050 section 10.
//
// combat.cpp calls Register ungated, beside the DOT FIELD fix (#2805): the gate is the script hook table's, not a combat group, because
// the DOT FIELD has no combat.* key of its own (the binding has no header, so combat.cpp declares its entry point;
// tools/internal/combatwiring pins the call, #2850). The binding test (src/combat/dot_field/tests/dot_trigger_binding_test.cpp) pins the
// rows, their order and the log line, and src/runtime/tests/test_dot_trigger.cpp installs them on a fake copy of the detonator.
//
// The rules and targets headers are included at global scope, as item_use_relay.cpp includes its headers. ADR 0050 section 10's
// namespace wrapper is for the source of an imported body, and these headers are not bodies: their inline names sit in
// nevr_combat::dot_field::dot_trigger and nevr_combat::dot_field::dot_trigger_targets.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/dot_field/dot_trigger_rules.h"
#include "combat/dot_field/dot_trigger_targets.h"
#include "core/logging.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_dot_trigger {

namespace rules = nevr_combat::dot_field::dot_trigger;
namespace targets = nevr_combat::dot_field::dot_trigger_targets;

// Two detours and the eight pins.
inline constexpr std::size_t kHookRowCount = 2 + targets::kSitePinCount;

using DispatchFn = std::uint64_t (*)(void* first, std::uint64_t* event);
using NextNodeFn = std::uint64_t (*)(std::uint64_t node, std::uint64_t event);

DispatchFn g_dispatch = nullptr;
NextNodeFn g_next_node = nullptr;
std::atomic_bool g_registered{false};

// The first argument and the return value pass through: the detour does not change what the dispatcher does with them.
std::uint64_t DispatchHook(void* first, std::uint64_t* event) {
  NEVR_SCRIPT_HOOK_CALL("DOT trigger dispatch");
  const std::uint64_t seen = rules::EventForOriginal(*event);
  if (seen == *event) return g_dispatch(first, event);
  std::uint64_t replacement = seen;  // a local copy: the caller's event is not changed
  return g_dispatch(first, &replacement);
}

std::uint64_t NextNodeHook(std::uint64_t node, std::uint64_t event) {
  NEVR_SCRIPT_HOOK_CALL("DOT trigger resolve_next_node");
  return rules::NextNode(node, event, g_next_node(node, event));
}

// The rows Register installs, in order: the two detours, the three event pins, the five next-node pins.
std::array<nevr_script_hooks::Hook, kHookRowCount> BuildRows() {
  std::array<nevr_script_hooks::Hook, kHookRowCount> rows{};
  std::size_t n = 0;
  rows[n++] = nevr_script_hooks::Hook{targets::kScript, targets::kDispatchRva, targets::kDispatchPrologue,
                                      sizeof targets::kDispatchPrologue, reinterpret_cast<void*>(&DispatchHook),
                                      reinterpret_cast<void**>(&g_dispatch), "DOT trigger: the three events the original never sees"};
  rows[n++] = nevr_script_hooks::Hook{targets::kScript, targets::kNextNodeRva, targets::kNextNodePrologue,
                                      sizeof targets::kNextNodePrologue, reinterpret_cast<void*>(&NextNodeHook),
                                      reinterpret_cast<void**>(&g_next_node), "DOT trigger: the next-node table"};
  // Cat's eight sites, as pins: nothing is written there. A copy whose bytes differ at any one of them is refused whole.
  for (std::size_t i = 0; i < targets::kEventSiteCount; ++i) {
    rows[n++] = nevr_script_hooks::Hook{targets::kScript, targets::kEventSiteRva[i] + targets::kMovabsImmOffset,
                                        targets::kEventSiteBytes[i], sizeof targets::kEventSiteBytes[i], nullptr, nullptr,
                                        "DOT trigger: Cat's event immediate"};
  }
  for (std::size_t i = 0; i < targets::kNodeSiteCount; ++i) {
    rows[n++] = nevr_script_hooks::Hook{targets::kScript, targets::kNodeSiteRva[i], targets::kNodeSiteBytes[i],
                                        sizeof targets::kNodeSiteBytes[i], nullptr, nullptr, "DOT trigger: Cat's next-node rewire"};
  }
  return rows;
}

// Registers the rows with the script hook table, once.
void Register() {
  if (g_registered.exchange(true)) return;
  const auto rows = BuildRows();
  nevr_script_hooks::Register(rows.data(), rows.size());
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] DOT trigger fix registered script=%016llx hooks=2 pins=%zu (the copy's eight stock sites are checked "
      "first, and a copy that differs runs stock; installed when the copy loads)",
      static_cast<unsigned long long>(targets::kScript), targets::kSitePinCount);
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() { g_registered = false; }
#endif

}  // namespace nevr_combat::binding_dot_trigger
