// The PC binding of the barrier copies' rows (docs/adr/0050-combat-message-schema.md section 10). The decisions and the addresses are
// src/combat/barrier/barrier_copies_rules.h and barrier_copies_targets.h; this file is the edge that hands their rows to the script
// hook table (src/runtime/hook/script_hooks.h) and holds the send's detour.
//
// Inert: nothing calls Register. The module that does (nevr_combat::barrier_copies::Register, from src/runtime/combat/combat.cpp) is
// still the one that installs the rows, until the cutover seam that removes it (step B of this area). Until then this file is
// compiled and its test runs; the game is unchanged. Its rows are the old file's rows, and the test in
// src/combat/barrier/tests/barrier_copies_binding_test.cpp compares them with that file byte for byte.
//
// This file includes the Windows header for GetModuleHandleW and InterlockedIncrement. It includes no combat body, so no body sees
// windows.h through it (the binding's rules are in the pure headers above).

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/barrier/barrier_copies_rules.h"
#include "combat/barrier/barrier_copies_targets.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_barrier_copies {

namespace rules = nevr_combat::barrier_copies_rules;
namespace targets = nevr_combat::barrier_copies_targets;

/// The send's type: the block and the node are passed through unchanged.
using SendFn = std::int64_t (*)(void* block, void* node);

std::atomic_bool g_registered{false};
SendFn g_send = nullptr;                          // the UMBRAL VEIL send's trampoline, set by the table on each install
SendFn g_point_send = nullptr;                    // the NEUTRON send's trampoline, set by the table on each install
volatile std::int32_t* g_use_counter = nullptr;        // the EC page's veil use counter (targets' kVeilUseRva), set at Register
volatile std::int32_t* g_point_use_counter = nullptr;  // the EC page's point use counter (targets' kPointUseRva), set at Register

/// One veil use: an atomic add of one to `counter`, then the original with the block and node it was given.
std::int64_t CountedSend(volatile std::int32_t* counter, SendFn original, void* block, void* node) {
  InterlockedIncrement(reinterpret_cast<volatile LONG*>(counter));
  return original(block, node);
}

/// The send of the UMBRAL VEIL copy: each call is one veil use, with the block and node passed through.
std::int64_t UseHook(void* block, void* node) {
  NEVR_SCRIPT_HOOK_CALL("BARRIER COPY: UMBRAL VEIL use counter");
  return CountedSend(g_use_counter, g_send, block, node);
}

/// The send of the NEUTRON copy: each call is one point use, with the block and node passed through.
std::int64_t PointUseHook(void* block, void* node) {
  NEVR_SCRIPT_HOOK_CALL("BARRIER COPY: NEUTRON use counter");
  return CountedSend(g_point_use_counter, g_point_send, block, node);
}

/// The bytes a value row is written against and writes, by its site.
struct SiteBytes {
  const std::uint8_t* expected;
  const std::uint8_t* patched;
  std::size_t len;
};

SiteBytes BytesOf(rules::Site site) {
  switch (site) {
    case rules::Site::kParamSmoke:
      return {targets::kParamSymbolStock, rules::kSmokeParamSymbol.data(), targets::kParamSymbolLen};
    case rules::Site::kParamPoint:
      return {targets::kParamSymbolStock, rules::kPointParamSymbol.data(), targets::kParamSymbolLen};
    case rules::Site::kPriming:
      return {rules::kShowOn, rules::kShowOff, rules::kShowLen};
  }
  return {nullptr, nullptr, 0};
}

/// Adds the two send hook rows and the six value rows to the script hook table. Once per process: a second call does nothing.
void Register() {
  if (g_registered.exchange(true)) return;
  std::uint8_t* const page = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
  g_use_counter = reinterpret_cast<volatile std::int32_t*>(page + rules::kHookRules[0].useCounterRva);
  g_point_use_counter = reinterpret_cast<volatile std::int32_t*>(page + rules::kHookRules[1].useCounterRva);
  const nevr_script_hooks::Hook hooks[rules::kHookCount] = {
      {rules::kHookRules[0].script, targets::kSendRva, targets::kSendBytes, sizeof targets::kSendBytes,
       reinterpret_cast<void*>(&UseHook), reinterpret_cast<void**>(&g_send), rules::kHookRules[0].name},
      {rules::kHookRules[1].script, targets::kSendRva, targets::kSendBytes, sizeof targets::kSendBytes,
       reinterpret_cast<void*>(&PointUseHook), reinterpret_cast<void**>(&g_point_send), rules::kHookRules[1].name},
  };
  nevr_script_hooks::Register(hooks, rules::kHookCount);

  nevr_script_hooks::Patch patches[rules::kRowCount] = {};
  for (std::size_t i = 0; i < rules::kRowCount; ++i) {
    const rules::PatchRule& rule = rules::kPatchRules[i];
    const SiteBytes bytes = BytesOf(rule.site);
    patches[i] = {rule.script, rule.rva, bytes.expected, bytes.patched, bytes.len, rule.name};
  }
  nevr_script_hooks::Register(patches, rules::kRowCount);
}

}  // namespace nevr_combat::binding_barrier_copies
