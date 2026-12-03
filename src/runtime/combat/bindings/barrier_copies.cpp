// The PC binding of the barrier copies' rows (docs/adr/0050-combat-message-schema.md section 10). The decisions and the addresses are
// src/combat/barrier/barrier_copies_rules.h and barrier_copies_targets.h; this file is the edge that hands their rows to the script
// hook table (src/runtime/hook/script_hooks.h).
//
// Inert: nothing calls Register. The module that does (nevr_combat::barrier_copies::Register, from src/runtime/combat/combat.cpp) is
// still the one that installs the rows, until the cutover seam that removes it (step B of this area). Until then this file is
// compiled and its test runs; the game is unchanged. Its rows are the old file's rows, and the test in
// src/combat/barrier/tests/barrier_copies_binding_test.cpp compares them with that file byte for byte.
//
// It includes no combat body (the binding's rules are in the pure headers above).

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/barrier/barrier_copies_rules.h"
#include "combat/barrier/barrier_copies_targets.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_barrier_copies {

namespace rules = nevr_combat::barrier_copies_rules;
namespace targets = nevr_combat::barrier_copies_targets;

std::atomic_bool g_registered{false};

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

/// Adds the six value rows to the script hook table. Once per process: a second call does nothing.
void Register() {
  if (g_registered.exchange(true)) return;
  nevr_script_hooks::Patch patches[rules::kRowCount] = {};
  for (std::size_t i = 0; i < rules::kRowCount; ++i) {
    const rules::PatchRule& rule = rules::kPatchRules[i];
    const SiteBytes bytes = BytesOf(rule.site);
    patches[i] = {rule.script, rule.rva, bytes.expected, bytes.patched, bytes.len, rule.name};
  }
  nevr_script_hooks::Register(patches, rules::kRowCount);
}

}  // namespace nevr_combat::binding_barrier_copies
