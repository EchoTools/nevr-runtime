// PC binding of the shared magazine's rows (src/runtime/combat/shared_magazine.cpp, Register): the frisbee condition, node
// 849d6789's executor, node 5cb3552e's condition pinned, and the magazine field accessor's slot. The rows are the old registration's
// values as data; the detours, the trampolines and the install stay in the old file until step B (the S7 cutover), which installs
// these rows and removes the old file. Nothing calls this: it is inert. The decision and the game addresses it uses are copies in
// src/combat/shared_magazine (shared_magazine_rules.h, shared_magazine_targets.h); the binding's test compares every one with the
// old header's (src/combat/shared_magazine/tests/shared_magazine_binding_test.cpp).
// ADR 0050 section 10: the binding includes its body's headers at global scope, then defines its own namespace.
#include <cstddef>
#include <cstdint>

#include "combat/shared_magazine/shared_magazine_rules.h"
#include "combat/shared_magazine/shared_magazine_targets.h"

namespace binding_shared_magazine {

// The row shape of the script hook table (runtime/hook/script_hooks.h `Hook`), without the detour and the trampoline.
struct Row {
  std::uint64_t script;
  std::uint32_t rva;
  const std::uint8_t* expected;  // the bytes at the function the detour was written against
  std::size_t expected_len;
  const char* name;
};

// The shape of the script's slot row (`Slot`), without the replacement, the original and the module pointer.
struct SlotRow {
  std::uint64_t script;
  std::uint32_t rva;
  const char* name;
};

namespace targets = nevr_combat::shared_magazine_targets;
namespace rules = nevr_combat::shared_magazine_rules;

inline constexpr Row kRows[] = {
    {targets::kScript, targets::kConditionRva, targets::kConditionPrologue, sizeof targets::kConditionPrologue,
     "shared magazine: no frisbee for the dot or the drone"},
    {targets::kScript, rules::kFrisbeeDisableRva, rules::kFrisbeeDisablePrologue, sizeof rules::kFrisbeeDisablePrologue,
     "shared magazine: no frisbee disable for the dot or the drone (node 849d6789)"},
    // A pin: the condition the executor calls is checked with the script's other rows, and nothing is installed there.
    {targets::kScript, rules::kExplodedConditionRva, targets::kConditionPrologue, sizeof targets::kConditionPrologue,
     "shared magazine: node 5cb3552e's condition, called by the frisbee disable (pin)"},
};

inline constexpr SlotRow kSlots[] = {
    {targets::kScript, targets::kAccessorSlotRva,
     "shared magazine: field accessor (records the magazine type inside the frisbee condition)"},
};

}  // namespace binding_shared_magazine
