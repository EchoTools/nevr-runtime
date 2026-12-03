// The PC binding of the barrier copies (docs/adr/0050-combat-message-schema.md section 10): four detour rows of the script hook
// table (src/runtime/hook/script_hooks.h), one for each priming ShowModel node of each copy, UMBRAL VEIL's 94ba7ca09dcf7b0b and
// NEUTRON's 94ba7ca39fc97e1a. The node's body and the decision (show = 0) are src/combat/barrier/barrier_copies_rules.h; the
// addresses and the stock bytes are barrier_copies_targets.h, which names the revault reconstruction they rest on
// (b87ba2039b049d5e.dll, FUN_1800065F0 and FUN_180007480).
//
// Each row pins the node's whole stock body (240 bytes): the table checks every row of a copy when it loads, after its
// setup_bindings, installs the rows through the one hook manager (PatchDetour) only when every pin holds, logs a Warning with the
// row's name, RVA, expected and actual bytes for each pin that does not (logging.md Rule 6), and then runs the copy stock. Each
// detour is the node's one full replacement (ADR 0051 rule 3's form): it runs the stock body with the copies' show byte on the
// call slots the game's binder filled in that copy's loaded image. The trampoline the table keeps is called only when the table
// holds no loaded image for the copy, which it always does while a row is installed; the stock node is then the safe answer.
//
// Rate (ADR 0038 decision 4): each node runs when its copy's graph evaluates it (a tail jump from the script's node dispatcher,
// revault_xrefs 0x180005D5E and 0x180005C80), per event, not per frame by the script's shape; it is unmeasured. Each detour counts
// its calls with NEVR_SCRIPT_HOOK_CALL as its first statement, so a mingw-measure build reports the four rows.

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "combat/barrier/barrier_copies_rules.h"
#include "combat/barrier/barrier_copies_targets.h"
#include "core/logging.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_barrier_copies {

namespace rules = nevr_combat::barrier_copies_rules;
namespace targets = nevr_combat::barrier_copies_targets;

// The rows' names: the log's and the measurement counter's text.
inline constexpr const char* kSmokeRowA = "BARRIER COPY: UMBRAL VEIL priming hologram A off (ShowModel node 0x65F0)";
inline constexpr const char* kSmokeRowB = "BARRIER COPY: UMBRAL VEIL priming hologram B off (ShowModel node 0x7480)";
inline constexpr const char* kPointRowA = "BARRIER COPY: NEUTRON priming hologram A off (ShowModel node 0x65F0)";
inline constexpr const char* kPointRowB = "BARRIER COPY: NEUTRON priming hologram B off (ShowModel node 0x7480)";
inline constexpr std::size_t kRowCount = 4;

namespace {

std::atomic_bool g_registered{false};

// The table's originals: each node's address, then its trampoline, set on each install.
void* g_smoke_a = nullptr;
void* g_smoke_b = nullptr;
void* g_point_a = nullptr;
void* g_point_b = nullptr;

std::int64_t Run(std::uint64_t script, void* original, std::uint64_t model, rules::NodeThread* thread) {
  const auto* image = static_cast<const std::uint8_t*>(nevr_script_hooks::LoadedBase(script));
  if (image == nullptr) return reinterpret_cast<rules::NodeFn>(original)(thread);
  return rules::PrimingShowNodeEvaluate(thread, rules::SlotsFromImage(image), model);
}

}  // namespace

std::int64_t SmokeNodeA(rules::NodeThread* thread) {
  NEVR_SCRIPT_HOOK_CALL(kSmokeRowA);
  return Run(targets::kSmokeScript, g_smoke_a, targets::kModelA, thread);
}
std::int64_t SmokeNodeB(rules::NodeThread* thread) {
  NEVR_SCRIPT_HOOK_CALL(kSmokeRowB);
  return Run(targets::kSmokeScript, g_smoke_b, targets::kModelB, thread);
}
std::int64_t PointNodeA(rules::NodeThread* thread) {
  NEVR_SCRIPT_HOOK_CALL(kPointRowA);
  return Run(targets::kPointScript, g_point_a, targets::kModelA, thread);
}
std::int64_t PointNodeB(rules::NodeThread* thread) {
  NEVR_SCRIPT_HOOK_CALL(kPointRowB);
  return Run(targets::kPointScript, g_point_b, targets::kModelB, thread);
}

/// Adds the four detour rows to the script hook table. Called from combat.cpp's veil group before the game loads a copy. Once per
/// process: a second call does nothing.
void Register() {
  if (g_registered.exchange(true)) return;
  const nevr_script_hooks::Hook rows[kRowCount] = {
      {targets::kSmokeScript, targets::kNodeRvaA, targets::kNodeBodyA, targets::kNodeBodyLen, reinterpret_cast<void*>(&SmokeNodeA),
       &g_smoke_a, kSmokeRowA},
      {targets::kSmokeScript, targets::kNodeRvaB, targets::kNodeBodyB, targets::kNodeBodyLen, reinterpret_cast<void*>(&SmokeNodeB),
       &g_smoke_b, kSmokeRowB},
      {targets::kPointScript, targets::kNodeRvaA, targets::kNodeBodyA, targets::kNodeBodyLen, reinterpret_cast<void*>(&PointNodeA),
       &g_point_a, kPointRowA},
      {targets::kPointScript, targets::kNodeRvaB, targets::kNodeBodyB, targets::kNodeBodyLen, reinterpret_cast<void*>(&PointNodeB),
       &g_point_b, kPointRowB},
  };
  nevr_script_hooks::Register(rows, kRowCount);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] barrier copies registered for scripts 94ba7ca09dcf7b0b (UMBRAL VEIL) and 94ba7ca39fc97e1a (NEUTRON): each "
      "copy's two priming ShowModel nodes are replaced when it loads, so no priming hologram shows; whether a copy's rows went in "
      "is the table's own line when the copy loads (script hooks installed, or refused with the bytes that differ)");
}

#ifdef NEVR_TEST_HOOKS
/// Test only: clears the once-per-process guard.
void ResetForTest() { g_registered = false; }
#endif

}  // namespace nevr_combat::binding_barrier_copies
