// Ported from he_is_the_cat's fix_dot_script.py and fix_dot_field.py (both named in the item list of src/combat/dot_field/dot_script_rules.h; the read of fix_dot_script.py is recorded at 4cb13264c, "He_is_the_cat's fix_dot_script.py, read as text, made the same three changes as byte patches", and tools/cmd/content-pack-build/steps_dot_field.go cites fix_dot_field.py at 82ad7ba).
// PC binding of the DOT FIELD script's hooks, built from the decisions of src/combat/dot_field/dot_script_rules.h and the addresses
// of dot_script_targets.h. Two detours (PlaySound's Execute at 0x3D10, resolve_next_node at 0x10F30), three scene-set detours (0xCFE0,
// 0xDA00, 0xAC90) and four pins that are checked and never written (the two stores and calls, the setup's next immediate, and the
// scene-set helper at 0x4270). ADR 0050 section 10.
//
// combat.cpp calls Register ungated, beside the shared magazine fix: it repairs the stock script and changes no gameplay value, so no
// combat group gates it (the binding has no header, so combat.cpp declares its entry point; tools/internal/combatwiring pins the call,
// #2850). The binding test (src/combat/dot_field/tests/dot_script_binding_test.cpp) pins the rows, their order and the log line, and
// src/runtime/tests/test_dot_script.cpp installs them on a fake script image.
//
// The rules and targets headers are included at global scope, as item_use_relay.cpp includes its headers. ADR 0050 section 10's
// namespace wrapper is for the source of an imported body, and these headers are not bodies: their inline names sit in
// nevr_combat::dot_field::dot_script and nevr_combat::dot_field::dot_script_targets.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/dot_field/dot_script_rules.h"
#include "combat/dot_field/dot_script_targets.h"
#include "core/logging.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_dot_script {

namespace rules = nevr_combat::dot_field::dot_script;
namespace targets = nevr_combat::dot_field::dot_script_targets;

inline constexpr std::size_t kRowCount = 9;

using ExecuteFn = std::uint64_t (*)(void* node, void* ctx);
using NextNodeFn = std::uint64_t (*)(std::uint64_t node, std::uint64_t port);
using ReadContextFn = std::uint64_t (*)(void* block, void* node);

// The rows' original slots. Every row is detour-only: the two stock E rows call their original through these, and the three
// scene-set N rows never call theirs (the slots exist because the table writes one on each install).
ExecuteFn g_execute = nullptr;
NextNodeFn g_next_node = nullptr;
void* g_show_original = nullptr;
void* g_hide_original = nullptr;
void* g_bubble_original = nullptr;
std::atomic_bool g_registered{false};

std::uint64_t PlaySoundExecute(void* node, void* ctx) {
  auto* at = static_cast<std::uint8_t*>(node) + targets::kEventOffset;
  std::uint32_t event = 0;
  std::memcpy(&event, at, sizeof event);  // a dword: the builders write it with `mov dword [rbp-0x11], imm32`
  const std::uint32_t played = rules::Event(event);
  if (played != event) std::memcpy(at, &played, sizeof played);
  return g_execute(node, ctx);
}

std::uint64_t NextNodeHook(std::uint64_t node, std::uint64_t port) {
  NEVR_SCRIPT_HOOK_CALL("DOT FIELD resolve_next_node");
  return rules::NextNode(node, g_next_node(node, port));
}

// The scene-set node's body: fills the block from the node's context and calls the helper on the block and the node. With no
// module base (the rows are not installed) it calls nothing and returns 0, the game's success value.
std::uint64_t SceneSetNode(std::uint64_t* node, std::uint16_t flag) {
  const auto* object = reinterpret_cast<const std::uint8_t*>(node[0]);  // *param_1
  const auto* context = *reinterpret_cast<const std::uint8_t* const*>(object + targets::kContextPointer);
  std::uint8_t block[rules::kBlockSize];
  rules::FillSceneSetBlock(block, context, rules::kArcScene, flag);
  auto* base = static_cast<std::uint8_t*>(nevr_script_hooks::LoadedBase(targets::kScript));
  if (base == nullptr) return 0;  // the module is not loaded: nothing to call; 0 is the game's success value
  return reinterpret_cast<ReadContextFn>(base + targets::kReadContextVariablesRva)(block, node);
}

// The scene-set detours: the rebuilt nodes' return is the helper's, as the stock nodes' is.
std::uint64_t ShowSceneSetHook(std::uint64_t* node) { return SceneSetNode(node, 1); }    // ARC_SCENE on
std::uint64_t HideSceneSetHook(std::uint64_t* node) { return SceneSetNode(node, 0); }    // ARC_SCENE off (the hide node)
std::uint64_t BubbleSceneSetHook(std::uint64_t* node) { return SceneSetNode(node, 0); }  // e94b7b9c: flag 0, as in his build

// The rows Register installs, in order.
std::array<nevr_script_hooks::Hook, kRowCount> BuildRows() {
  return {{
      {targets::kScript, targets::kPlaySoundExecuteRva, targets::kPlaySoundPrologue, sizeof targets::kPlaySoundPrologue,
       reinterpret_cast<void*>(&PlaySoundExecute), reinterpret_cast<void**>(&g_execute),
       "DOT FIELD: the stun grenade's sound events"},
      {targets::kScript, targets::kNextNodeRva, targets::kNextNodePrologue, sizeof targets::kNextNodePrologue,
       reinterpret_cast<void*>(&NextNodeHook), reinterpret_cast<void**>(&g_next_node),
       "DOT FIELD: setup skips the three scene-set nodes; the sound leads to the show node; hide goes on to the sound stop"},
      {targets::kScript, targets::kFieldSoundSiteRva, targets::kFieldSoundSite, sizeof targets::kFieldSoundSite, nullptr, nullptr,
       "DOT FIELD: the field's sound store and its call of 0x3D10 (pinned, not hooked)"},
      {targets::kScript, targets::kMagazineSoundSiteRva, targets::kMagazineSoundSite, sizeof targets::kMagazineSoundSite, nullptr,
       nullptr, "DOT FIELD: the magazine's sound store and its call of 0x3D10 (pinned, not hooked)"},
      {targets::kScript, targets::kSetupNextImmediateRva, targets::kSetupNextImmediate, sizeof targets::kSetupNextImmediate, nullptr,
       nullptr, "DOT FIELD: the setup node's stock next immediate (pinned, not hooked): the value the next-node rewrite keys on"},
      {targets::kScript, targets::kShowSceneSetRva, targets::kShowSceneSetPrologue, sizeof targets::kShowSceneSetPrologue,
       reinterpret_cast<void*>(&ShowSceneSetHook), &g_show_original, "DOT FIELD: show node (9507dc91) sets the field's bubble scene on"},
      {targets::kScript, targets::kHideSceneSetRva, targets::kHideSceneSetPrologue, sizeof targets::kHideSceneSetPrologue,
       reinterpret_cast<void*>(&HideSceneSetHook), &g_hide_original, "DOT FIELD: hide node (69412c20) sets the field's bubble scene off"},
      {targets::kScript, targets::kBubbleSceneSetRva, targets::kBubbleSceneSetPrologue, sizeof targets::kBubbleSceneSetPrologue,
       reinterpret_cast<void*>(&BubbleSceneSetHook), &g_bubble_original, "DOT FIELD: node e94b7b9c stores the bubble scene with flag 0"},
      {targets::kScript, targets::kReadContextVariablesRva, targets::kReadContextPrologue, sizeof targets::kReadContextPrologue, nullptr,
       nullptr, "DOT FIELD: the scene-set helper the rebuilt nodes call (pinned, not hooked)"},
  }};
}

// Registers the rows with the script hook table, once.
void Register() {
  if (g_registered.exchange(true)) return;
  const auto rows = BuildRows();
  std::size_t hooks = 0;  // rows with a detour
  std::size_t pins = 0;   // rows that only check their bytes
  for (const nevr_script_hooks::Hook& row : rows) (row.detour != nullptr ? hooks : pins) += 1;
  nevr_script_hooks::Register(rows.data(), rows.size());
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] DOT FIELD fix registered script=%016llx hooks=%llu pins=%llu (the field plays the stun grenade's "
      "sounds; its setup skips three scene-set nodes on a model it does not have; its sound starts the bubble's show node "
      "and its hide node goes on to the field sound's stop; the scene sets load the bubble's scene; installed when the "
      "DOT's script loads)",
      static_cast<unsigned long long>(targets::kScript), static_cast<unsigned long long>(hooks),
      static_cast<unsigned long long>(pins));
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() { g_registered = false; }
#endif

}  // namespace nevr_combat::binding_dot_script
