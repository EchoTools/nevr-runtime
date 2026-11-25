#include "runtime/combat/dot_trigger.h"

#include <atomic>

#include "core/logging.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::dot_trigger {
namespace {

using DispatchFn = std::uint64_t (*)(void* first, std::uint64_t* event);
using NextNodeFn = std::uint64_t (*)(std::uint64_t node, std::uint64_t event);

DispatchFn g_dispatch = nullptr;
NextNodeFn g_next_node = nullptr;
std::atomic_bool g_registered{false};

// The first argument and the return value pass through: the detour does not change what the dispatcher does with them.
std::uint64_t DispatchHook(void* first, std::uint64_t* event) {
  NEVR_SCRIPT_HOOK_CALL("DOT trigger dispatch");
  const std::uint64_t seen = EventForOriginal(*event);
  if (seen == *event) return g_dispatch(first, event);
  std::uint64_t replacement = seen;  // a local copy: the caller's event is not changed
  return g_dispatch(first, &replacement);
}

std::uint64_t NextNodeHook(std::uint64_t node, std::uint64_t event) {
  NEVR_SCRIPT_HOOK_CALL("DOT trigger resolve_next_node");
  return NextNode(node, event, g_next_node(node, event));
}

}  // namespace

bool IsTriggerEvent(std::uint64_t event) {
  return event == kOnSpawnedRemote || event == kOnDeposited || event == kOnTypeChanged;
}

std::uint64_t EventForOriginal(std::uint64_t event) { return IsTriggerEvent(event) ? kNoEvent : event; }

std::uint64_t NextNode(std::uint64_t node, std::uint64_t event, std::uint64_t stock) {
  for (const Row& row : kRows) {
    if (row.node != node) continue;
    if (row.event == event || (row.zero_event_too && event == 0)) return row.next;
  }
  return stock;
}

void Register() {
  if (g_registered.exchange(true)) return;
  constexpr std::size_t kHookCount = 2;
  nevr_script_hooks::Hook rows[kHookCount + kSitePinCount];
  std::size_t n = 0;
  rows[n++] = nevr_script_hooks::Hook{kScript, kDispatchRva, kDispatchPrologue, sizeof kDispatchPrologue,
                                      reinterpret_cast<void*>(&DispatchHook), reinterpret_cast<void**>(&g_dispatch),
                                      "DOT trigger: the three events the original never sees"};
  rows[n++] = nevr_script_hooks::Hook{kScript, kNextNodeRva, kNextNodePrologue, sizeof kNextNodePrologue,
                                      reinterpret_cast<void*>(&NextNodeHook), reinterpret_cast<void**>(&g_next_node),
                                      "DOT trigger: the next-node table"};
  // Cat's eight sites, as pins: nothing is written there. A copy whose bytes differ at any one of them is refused whole
  // (script_hooks refuses a script on one mismatched row), as Cat's tool refuses the copy.
  for (std::size_t i = 0; i < kEventSiteCount; ++i) {
    rows[n++] = nevr_script_hooks::Hook{kScript, kEventSiteRva[i] + kMovabsImmOffset, kEventSiteBytes[i],
                                        sizeof kEventSiteBytes[i], nullptr, nullptr, "DOT trigger: Cat's event immediate"};
  }
  for (std::size_t i = 0; i < kNodeSiteCount; ++i) {
    rows[n++] = nevr_script_hooks::Hook{kScript, kNodeSiteRva[i], kNodeSiteBytes[i], sizeof kNodeSiteBytes[i], nullptr,
                                        nullptr, "DOT trigger: Cat's next-node rewire"};
  }
  nevr_script_hooks::Register(rows, n);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] DOT trigger fix registered script=%016llx hooks=2 pins=%zu (the trigger's three events never start "
      "their threads; the detonator copy's state changes go to the release-trigger node or stop; the copy's eight stock "
      "sites are checked first, and a copy that differs runs stock; installed when the copy loads)",
      static_cast<unsigned long long>(kScript), kSitePinCount);
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() { g_registered = false; }
#endif

}  // namespace nevr_combat::dot_trigger
