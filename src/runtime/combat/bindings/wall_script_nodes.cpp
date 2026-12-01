// PC binding of the UMBRAL VEIL wall's two stock node entries (src/runtime/combat/wall_script_nodes.h): ShowModelNodeEvaluate
// (FUN_180006D30) at RVA 0x6D30 and EnableComponentNodeEvaluate (FUN_180007190) at RVA 0x7190 of ac4e9374a146d3a4. Two detour
// rows of the script hook table: the table checks each entry's bytes when the script loads and installs the row, and the
// hook manager's trampoline holds the stock entry. Each detour runs the reconstructed body as the whole function (ADR 0051
// rule 3: one full replacement, not a wrapper), so the trampoline is kept for the table's teardown and is not called.
//
// Expected bytes are the stock file's, not a mnemonic: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b. RVA 0x6D30 -> file offset 0x6130 `40 53 48 83 ec 50`;
// RVA 0x7190 -> file offset 0x6590 `4c 8b dc 53 48 83 ec 50`.
//
// Each detour counts its calls with NEVR_SCRIPT_HOOK_CALL as its first statement, so a mingw-measure build reports both rows;
// the release build compiles the counter to nothing. ADR 0038 rule 4's rate is unmeasured: the nodes run once per node
// evaluation (per event, not per frame by the script's shape), and the measurement is debt row 5 of wall_script.h.
//
// Debt (ADR 0051 rule 5, the five fields in wall_script.h): row 1 is the bodies' equivalence with the stock code and row 4 is
// the slot/pin addresses this binding reads out of the loaded image. Neither stops the install; a disagreement is written
// there and owned. Row 2 (the two mid-function decision stores) is the behavioural debt this install leaves: the entries run
// the stock bodies, so a wall's show and physics bytes are the stock ones.
#include "combat/pipeline_prelude.h"

#include <cstddef>
#include <cstdint>

#include "runtime/combat/wall_script.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_wall_script_nodes {
#include "runtime/combat/wall_script_nodes.h"
}  // namespace nevr_combat::binding_wall_script_nodes

namespace nevr_combat::binding_wall_script_nodes {

// The two entry sites and their stock bytes (see the header comment). Public so the binding's test pins them against the file.
inline constexpr std::uint32_t kShowEntryRva = 0x6D30;
inline constexpr std::uint32_t kEnableEntryRva = 0x7190;
inline constexpr std::uint8_t kShowEntryBytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x50};
inline constexpr std::uint8_t kEnableEntryBytes[] = {0x4c, 0x8b, 0xdc, 0x53, 0x48, 0x83, 0xec, 0x50};
inline constexpr std::size_t kNodeRowCount = 2;
// The rows' names: the log line's and the measurement counter's, one string each (NEVR_SCRIPT_HOOK_CALL names its row with
// the same text).
inline constexpr const char* kShowRowName = "UMBRAL VEIL wall: show node entry (0x6D30)";
inline constexpr const char* kEnableRowName = "UMBRAL VEIL wall: physics node entry (0x7190)";

namespace {

namespace wall = nevr_combat::wall_script_nodes;

// The table's originals: the stock entries, then their trampolines, set on each install. The detours below are full
// replacements, so nothing calls them; the table writes them and removes them with the rows.
void* g_show_original = nullptr;
void* g_enable_original = nullptr;

}  // namespace

/// The show node's entry: the stock body, run on the call slots the game's binders filled in the loaded image. The image is
/// the table's loaded base for the script; the table calls a row only after setup_bindings, so the slots are set. The slots are
/// read on every call, not cached, so a reloaded script's fresh slots are the ones the body uses.
std::int64_t ShowEntry(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL(kShowRowName);
  const auto* const image =
      static_cast<const std::uint8_t*>(nevr_script_hooks::LoadedBase(::nevr_combat::wall_script::kScript));
  if (image == nullptr) return 0;
  return wall::ShowModelNodeEvaluate(static_cast<wall::ShowNodeContext*>(ctx), wall::ShowSlotsFromImage(image));
}

/// The physics node's entry, the same way.
std::int64_t EnableEntry(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL(kEnableRowName);
  const auto* const image =
      static_cast<const std::uint8_t*>(nevr_script_hooks::LoadedBase(::nevr_combat::wall_script::kScript));
  if (image == nullptr) return 0;
  return wall::EnableComponentNodeEvaluate(static_cast<wall::EnableNodeContext*>(ctx), wall::EnableSlotsFromImage(image));
}

/// The rows, built once: public so the binding's test can read the detour and the original it keeps.
const nevr_script_hooks::Hook* NodeRows() {
  static const nevr_script_hooks::Hook rows[kNodeRowCount] = {
      {::nevr_combat::wall_script::kScript, kShowEntryRva, kShowEntryBytes, sizeof kShowEntryBytes,
       reinterpret_cast<void*>(&ShowEntry), &g_show_original, kShowRowName},
      {::nevr_combat::wall_script::kScript, kEnableEntryRva, kEnableEntryBytes, sizeof kEnableEntryBytes,
       reinterpret_cast<void*>(&EnableEntry), &g_enable_original, kEnableRowName},
  };
  static_assert(sizeof rows / sizeof rows[0] == kNodeRowCount, "the binding registers exactly the two node entries");
  return rows;
}

/// Adds the two node-entry rows to the script table. The caller (nevr_combat::binding_wall_script::Register) registers the global-length
/// patch after this, so the patch is installed only where both entries are.
void RegisterNodeRows() { nevr_script_hooks::Register(NodeRows(), kNodeRowCount); }

}  // namespace nevr_combat::binding_wall_script_nodes
