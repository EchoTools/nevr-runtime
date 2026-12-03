// cooldown_node_use_targets.h: what the generic ability cooldown node's Enter (0x140dd8f40, pinned in ability_activate_targets.h) reads
// that the local-use observer needs: the node's state word and the node data's mode byte. Pinned by
// tests/cooldown_node_use_rules_test.cpp.
//
// Grades: FACT = read in this pass in ReVault's disassembly of echovr.exe (project echovr.exe, 0x140dd8f40 to 0x140dd90e7, 106
// instructions); INFERRED = reasoned from reads, the basis named; NOT ESTABLISHED = not read. The address, the 15-byte prologue, the
// node-data pointer offset 0xb0, the handle offset 0 and the activated offset 6 are in ability_activate_targets.h (S57) and are
// not spelled again here.
//
// The node's state machine, FACT, each line a read instruction of Enter:
//   0x140dd8f4f  MOV RAX,[RCX+0x18]       the state word (kNodeStateOffset)
//   0x140dd8f5d  TEST RAX,RAX / JZ 0x140dd90a6   state 0 (init): the node data's handle is set to 0xffffffff, byte +4 to 0, the
//                                          state becomes 1 (0x140dd90c9), and Enter returns -1
//   0x140dd8f66  SUB RAX,1 / JZ 0x140dd8f88      state 1 (send): the one state that sends (kStateSend)
//   0x140dd8f6c  CMP RAX,1 / JZ 0x140dd9079      state 2 (wait): polls the node's timer and returns 0 or -1, sends nothing
//   0x140dd8fb2  CMP byte [RBX+5],0              the node data's mode byte (kNodeDataModeOffset): zero takes the activate path
//                                          (0x140dd900d to the CALL 0x14012a010 of kEnterSendCallVa); non-zero sends
//                                          SR15NetAbilityCooldown through 0x14012a420 instead
//   0x140dd9071  MOV qword [RDI+0x18],2          the state becomes 2 after either send
// So a node in state 1 with mode 0 sends SR15NetAbilityActivate {handle, activated} to the authority peer exactly once; the same
// node is in state 2 on its later calls.
//
// What the node data does NOT carry, FACT (ability_activate_targets.h, section 2): no ability id and no duration. Which ability the
// node belongs to is not read from the node. This tree takes it from the machine's own record: the local player's tac mod
// (runtime/scenario/local_equip_read.h LocalTacMod), the one ability script this machine runs for its own player.
//
// Frequency, INFERRED (ADR 0038): Enter is entered once per call of the node, and a node in state 2 is entered on later calls too, so
// it can be called on more than one frame while an ability is in flight. NOT MEASURED: ADR 0038 decision 2's measurement has not been
// made for it. The detour's cost on a call that is not a send is one eight-byte read and a compare.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "combat/item_use/ability_activate_targets.h"

namespace nevr_combat_item_use::cooldown_node {

namespace aa = nevr_combat_item_use::ability_activate;

inline constexpr std::uint64_t kEnterVa = aa::kEnterVa;
inline constexpr std::uint64_t kImageBase = 0x140000000ULL;  // echovr.exe's preferred image base; the VAs above are image VAs
inline constexpr std::uint32_t kEnterRva = static_cast<std::uint32_t>(aa::kEnterVa - kImageBase);
inline constexpr std::size_t kPrologueSize = aa::kEnterPrologueSize;
inline constexpr std::array<std::uint8_t, kPrologueSize> kPrologue = aa::kEnterPrologue;

inline constexpr std::size_t kNodeStateOffset = 0x18;       // MOV RAX,[RCX+0x18] at 0x140dd8f4f
inline constexpr std::uint64_t kStateSend = 1;              // SUB RAX,1 / JZ at 0x140dd8f66
inline constexpr std::size_t kNodeDataPointer = aa::kNodeDataPointer;
inline constexpr std::size_t kNodeDataHandleOffset = aa::kNodeDataHandleOffset;
inline constexpr std::size_t kNodeDataModeOffset = 5;       // CMP byte [RBX+5],0 at 0x140dd8fb2
inline constexpr std::size_t kNodeDataActivatedOffset = aa::kNodeDataActivatedOffset;
inline constexpr std::uint8_t kModeActivate = 0;            // JZ 0x140dd900d: the activate path

// The game's calls the reconstructed Enter makes (cooldown_node_enter.h). Each VA is the target of the CALL named beside it; a name in
// brackets is the callgraph's or an annotation's, not read in the body's proof. Read in ReVault (revault node 100895198, grade M).
inline constexpr std::uint64_t kScriptResourceInitVa = 0x140532220;  // CALL at 0x140dd90b8 (CScriptResource::Init)
inline constexpr std::uint64_t kNodeRefBindVa = 0x1400d45a0;         // CALL at 0x140dd90c4 (CNodeRef::Bind)
inline constexpr std::uint64_t kGetNetGameVa = 0x140113a90;          // CALL at 0x140dd8fa1 (GetNetGameFromContext)
// GetAuthorityPeer(net, out) stores its result through `out` on every path (0x1401ab5c0..0x1401ab646) and returns `out`; the content
// `out` holds on entry is not read. The two calls are at 0x140dd8fe6 and 0x140dd904c.
inline constexpr std::uint64_t kGetAuthorityPeerVa = 0x1401ab5c0;
inline constexpr std::uint64_t kWriteLogVa = 0x1400ebe50;            // CALL at 0x140dd9019 (NWriteLog::WriteLog)
// SendActivate and SendCooldown take R8 = 0 and R9 = 0 (0x140dd8ff8, 0x140dd905e; the sends' R8 and R9 are zeroed by XOR, 0x140dd8ff5 and
// 0x140dd905b). The platform binding passes them as zero.
inline constexpr std::uint64_t kSendActivateVa = 0x14012a010;        // CALL at 0x140dd906c [SR15NetAbilityActivate, annotation]
inline constexpr std::uint64_t kSendCooldownVa = 0x14012a420;        // CALL at 0x140dd9006 [SR15NetAbilityCooldown, annotation]
inline constexpr std::uint64_t kSendGlobalVa = 0x141ccfb90;          // the qword read at 0x140dd8fc3 and 0x140dd9041: the send's sixth argument
inline constexpr std::uint64_t kLogTextVa = 0x141cbb978;             // LEA R8 at 0x140dd900f: the WriteLog text (contents NOT read here)

}  // namespace nevr_combat_item_use::cooldown_node
