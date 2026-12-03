#pragma once

// Script guards (#600, EchoCombat slice 7 PR 2): a tac mod's script runs its activation only for the tac mod the player
// selected. The EchoCombat tac mods (UMBRAL VEIL, NEUTRON, OVERCHARGE) are copies of the stock barrier and heal scripts,
// attached to the same player actors as the stock ones, so without a guard a stock script and its copy both answer one
// use. Each guarded script's node dispatcher is wrapped by a detour through the script hook table
// (runtime/hook/script_hooks.h, which checks the pinned bytes before anything is written and installs through
// HookGuard): for a guarded node, on a client, once the player has selected a tac mod, and when that tac mod is not
// the script's own, the node's handler is not run and the wrapper returns 0, and the skip is counted in the shared
// cell (equip_cell.h) that pass_edge.cpp reads. Otherwise the game's dispatcher runs.
//
// The reconstruction this rests on (ReVault, project echovr):
//   * 6a0f689e5b91c666.dll execute_single_node at 0x18000a200 (RVA 0xA200, image base 0x180000000): the reconstructed
//     decompilation (claude-fable-5-2). It reads the node id at thread+0x10 (its first instruction, 48 8b 41 10,
//     mov rax,[rcx+0x10]) and reaches node 0xfb9e3f50 by `JMP 0x18000ac00` at 0x18000aaa0.
//   * b87ba2039b049d5e.dll execute_single_node at 0x180005be0 (RVA 0x5BE0): the reconstructed decompilation
//     (claude-fable-5-2, confidence H). Node 0x6fb98e2c is `JMP 0x1800069f0` at 0x180005cfa, node 0xd11498f0 is
//     `JMP 0x1800063d0` at 0x180005d90.
//   * What 0 means, from each dispatcher's two callers in its own DLL, which read the return differently:
//     - follow_node_chain (0x1800099f0 / 0x180005190): -1 stops the walk and returns -1; any other value is the
//       node's output, handed with the node id to the script's resolve_next_node, and 0 is the default output (the
//       one a NEXT pin takes). A skipped node goes on along its default output: in the barrier, 0xd11498f0 goes on
//       to 0x6fb98e2c (skipped too) and that to 0x53231c86, which runs; in the heal, 0xfb9e3f50 is never compared as
//       a current node in resolve_next_node (0x180010ab0), so its chain ends there.
//     - execute_node_block (0x1800098c0 / 0x180005060): it never calls resolve_next_node. -1 marks the block to run
//       again; any other value releases the node's entry (CALL 0x180012820 at 0x180009934 / CALL 0x180008ce0 at
//       0x1800050d4). A skipped node's entry is released.
//     On both paths 0 is not -1, so a skipped node is finished and not run again.
//   The three copies (94ba7ca09dcf7b0b, 94ba7ca39fc97e1a, 4b65d1b0088d2682) are not in ReVault: that their
//   dispatcher is the stock script's, at the same RVA with the same bytes, is checked only at run time, by the pinned
//   bytes below.
//
// Four guards, one per script that carries a use node of a tac mod:
//   * 6a0f689e5b91c666, Repair Matrix, the stock heal (own: "heal"). Its dispatcher is at 0xA200.
//   * 94ba7ca09dcf7b0b, UMBRAL VEIL's copy of the stock barrier b87ba2039b049d5e (own: "smoke"). Its dispatcher is at
//     0x5BE0; its use nodes are the custom-param node and the wall create.
//   * 94ba7ca39fc97e1a, NEUTRON's copy of the same barrier (own: "point"). The same dispatcher and use nodes.
//   * 4b65d1b0088d2682, OVERCHARGE's copy of the stock heal (own: "buff"). The heal dispatcher and its bubble activate.
// The stock barrier b87ba2039b049d5e has no row: its nodes always run.
//
// Each row is keyed by its script's hash, so a copy's rows install when that copy loads and only then. A row is planned
// when its script is held (the copy's file is served, or the stock script is in the install): Plan takes the held set
// and decides which rows are planned; RegisterPlanned installs them. combat.cpp calls Register, which plans every row
// as if all four scripts were held. The rows of a copy are not gated by the group that offers the tac mod.
//
// The hot-path rule (docs/adr/0038-hot-path-rule.md): the wrapper sits on the dispatcher of each guarded script
// (execute_single_node at kHealDispatchRva and kBarrierDispatchRva), so it runs once for each node such a script
// executes. Which game events make those calls, and how often, is not established here, and no measurement is in this
// change (ADR 0038 rule 2). What each call costs is known from the code: a call that is not skipped reads the shared
// selection word once and compares the node with the guard's node list (at most two entries); a skipped call adds one
// atomic and one interlocked count and writes one Debug line.
//
// A server runs every node: it has no local player whose selection would choose.

#include <cstddef>
#include <cstdint>

namespace nevr_combat::script_guard {

struct Guard {
  const char* name;
  std::uint64_t script;              // the script's hash
  std::uint32_t dispatch_rva;        // its node dispatcher: std::uint64_t (std::int64_t* thread), see kNodeIdOffset
  const std::uint8_t* expected;      // the dispatcher's first bytes (the stock script's, which a copy shares)
  std::size_t expected_len;
  std::uint64_t own;                 // the CSymbol64 of the tac mod this script is
  const std::int64_t* nodes;         // the nodes it runs only for its own tac mod
  std::size_t node_count;
};

// The scripts: a copy's name is the hash of its file, which the rekey writes from the stock barrier or heal.
inline constexpr std::uint64_t kHealScript = 0x6a0f689e5b91c666ULL;
inline constexpr std::uint64_t kBarrierSmokeScript = 0x94ba7ca09dcf7b0bULL;
inline constexpr std::uint64_t kBarrierPointScript = 0x94ba7ca39fc97e1aULL;
inline constexpr std::uint64_t kOverchargeScript = 0x4b65d1b0088d2682ULL;

// The tac mods' CSymbol64 values (the hashes of "heal", "smoke", "point" and "buff"; the test pins each).
inline constexpr std::uint64_t kHealSymbol = 0xc8c33e4832761fbcULL;
inline constexpr std::uint64_t kSmokeSymbol = 0xe32dc7c9d4804fb5ULL;
inline constexpr std::uint64_t kPointSymbol = 0xe32dc7cad6864aa4ULL;
inline constexpr std::uint64_t kBuffSymbol = 0xc8c33e48386618b6ULL;

// The dispatchers: execute_single_node of the heal script and of the barrier.
inline constexpr std::uint32_t kHealDispatchRva = 0xA200;
inline constexpr std::uint32_t kBarrierDispatchRva = 0x5BE0;
inline constexpr std::uint8_t kHealDispatchPrologue[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x28, 0xac, 0xd6, 0x80};
inline constexpr std::uint8_t kBarrierDispatchPrologue[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0xfc, 0x16, 0x94, 0xa6};

// The node id's offset in the thread record: each dispatcher's first instruction, `mov rax, [rcx + disp8]` (48 8b 41
// disp8), reads it, and the wrapper reads the same word. Held equal to the pinned bytes, so a change to either is a
// build error.
inline constexpr std::size_t kNodeIdOffset = 0x10;
inline constexpr std::size_t kMovRaxRcxDisp8Length = 3;  // 48 8b 41: REX.W, MOV r64 r/m64, ModRM rax <- [rcx + disp8]
inline constexpr std::uint8_t kMovRaxRcxDisp8[kMovRaxRcxDisp8Length] = {0x48, 0x8b, 0x41};
inline constexpr bool ReadsNodeIdFirst(const std::uint8_t* prologue) {
  for (std::size_t i = 0; i < kMovRaxRcxDisp8Length; ++i) {
    if (prologue[i] != kMovRaxRcxDisp8[i]) return false;
  }
  return prologue[kMovRaxRcxDisp8Length] == kNodeIdOffset;
}
static_assert(ReadsNodeIdFirst(kHealDispatchPrologue), "the heal dispatcher reads the node id at kNodeIdOffset first");
static_assert(ReadsNodeIdFirst(kBarrierDispatchPrologue),
              "the barrier dispatcher reads the node id at kNodeIdOffset first");
static_assert(kNodeIdOffset % sizeof(std::int64_t) == 0, "the node id is a whole 64-bit word of the thread record");

// The use nodes: the heal's bubble activate (R15NetHealBubbleActivate, node 0xFB9E3F50, FUN_18000ac00), and the barrier's
// custom-param node and wall create.
inline constexpr std::int64_t kHealBubbleActivate = 0xfb9e3f50;
inline constexpr std::int64_t kBarrierCustomParam = 0xd11498f0;
inline constexpr std::int64_t kBarrierWallCreate = 0x6fb98e2c;

/// Whether `guard` keeps node `node` from running: a client, a selection made, not the script's own, a guarded node.
inline bool Skips(const Guard& guard, bool is_server, std::uint64_t selected, std::int64_t node) {
  if (is_server || selected == 0 || selected == guard.own) return false;
  for (std::size_t i = 0; i < guard.node_count; ++i) {
    if (guard.nodes[i] == node) return true;
  }
  return false;
}

/// The guards, in the order Register installs them: the table's order, index 0 the stock heal.
const Guard* Guards(std::size_t* count);

/// The plan: the indexes into Guards() of the guards whose script is in `held` (the script hashes the install serves),
/// written in table order to `out` (room for every guard). Pure: no hook, no log. Returns how many it wrote.
std::size_t Plan(const std::uint64_t* held, std::size_t held_count, std::size_t* out);

/// Registers the guards Plan picks for `held` with the script hook table. Once per process (the first call decides).
void RegisterPlanned(volatile std::uint64_t* equip_cell, bool is_server, const std::uint64_t* held, std::size_t held_count);

/// Registers every guard, as if every script were held. Once.
void Register(volatile std::uint64_t* equip_cell, bool is_server);

/// The skips each guard has counted in this process, for tests and the log.
std::uint64_t SkipsCounted(std::size_t guard);

#ifdef NEVR_TEST_HOOKS
void ResetForTest();
#endif

}  // namespace nevr_combat::script_guard
