// Ported from he_is_the_cat's fix_dot_script.py and fix_dot_field.py (both named in the opening comment and the item list below; the read of fix_dot_script.py is recorded at 4cb13264c, "He_is_the_cat's fix_dot_script.py, read as text, made the same three changes as byte patches", and tools/cmd/content-pack-build/steps_dot_field.go cites fix_dot_field.py at 82ad7ba).
#pragma once

// The DOT FIELD script's decisions (mp_combat_grenade_dot, 97d0806e6ea89130; docs/adr/0050-combat-message-schema.md section 10):
// which event a PlaySound node plays, which node follows a node, and the argument block a scene-set node passes to its helper.
// Pure: the standard library only, no game memory and no Windows header, so the host GTest runs it. The game's addresses and bytes
// are in dot_script_targets.h, and the hooks that call these are the PC binding (src/runtime/combat/bindings/dot_script.cpp).
//
// What the decisions rest on, with what is read and what is Cat's claim, unconfirmed (carried from the file this binding replaced):
//
// The DOT FIELD's own script, mp_combat_grenade_dot (97d0806e6ea89130) (#600, EchoCombat slice 7 PR 5; he_is_the_cat's
// fix_dot_script.py, read as text, reconstructed here as two hooks):
//
// 1. Sound. Its two PlaySound builders store the Wwise event as a dword at node+0x28 (`movl $imm32,-0x11(%rbp)`, the node
//    at rbp-0x39: field activates at 0xAA54, magazine deposited at 0xDDC4), and each then calls RVA 0x3D10 at once (`call`
//    at 0xAA5B and 0xDDCB). The shipped DLL's export table has one export, setup_bindings (RVA 0x65E0, read with objdump
//    -p), so 0x3D10 has no export name here; Cat's name for it, read_context_variables, is unconfirmed. The DLL's only
//    direct calls to 0x3D10 are the two above (read with objdump -d). The stores and calls are read from the shipped DLL
//    (objdump -d); they are pinned (kFieldSoundSite, kMagazineSoundSite). The events 0xF7C92B80 play_grenade_stun_active
//    and 0xC9CD3996 stop_grenade_stun_active are, by Cat's computation, the FNV-1 hashes of their names (unconfirmed: not
//    recomputed here). Each dword occurs once in the DLL, and neither occurs in any other script DLL (read: a byte search,
//    567 of 567). The stun script 190ed14ff6dc4ad8 contains the bytes of 0x5B47A1CD (play_grenade_stun_activate) and of
//    0xBDE3209D (stop_grenade_stun); the store form is not read here (unconfirmed).
//    The rows rewrite the event at 0x3D10's entry: no code runs between a builder's store and its call, so the value
//    rewritten is the one the store wrote. Cat claims the DOT's two names are in no sound bank, so the field is silent
//    (unconfirmed: no sound bank was read). A node carrying one of the two is given the stun's before the original runs.
// 2. Scene sets. The setup chain runs three scene-set nodes (9507dc91, cd089ec5, 878f54cb) on a model component the DOT
//    does not have. Cat claims they log "Scriptnode can't find actor/component" three times a spawn (unconfirmed: no log
//    was read). next_node (RVA 0x10F30, next_node(node, port) -> the next node id) returns 0x9507DC91 for node 0x393F4ADA
//    and ports `out` and 0 only, through the immediate at 0x116AF (read: the listing's arm at 0x180011697 and the shipped
//    DLL's bytes; that no other arm returns the same value is not checked). The wrap returns 0x013166C6 for that result instead: node
//    0x878F54CB's stock output for the same ports is 0x013166C6 (0x180011EC7), so the skip goes past the three nodes. How
//    cd089ec5 links into the chain is not established by this listing. The immediate is pinned (kSetupNextImmediate).
// 3. The hide node (69412c20, ARC_SCENE off) goes on to the field sound's stop (5fefe254) instead of 0x169412C20
//    (fix_dot_field.py LINKS[2]; next_node arm at VA 0x180011b5a of 97d0806e6ea89130.dll).
// 4. The field's scene sets (fix_dot_field.py, the port of its .rdata write and flag stores). The three scene-set nodes
//    that load the DOT's (FIELD, 678a..) pair (show 9507dc91 at FUN_18000CFE0, hide 69412c20 at FUN_18000DA00, and
//    e94b7b9c at FUN_18000AC90) are rebuilt to store (FIELD, ARC_SCENE) instead, with the flag each one stored: show 1,
//    hide 0, and e94b7b9c 0 (so ARC_SCENE is off there too, as in his build; X2). The stock constant in .rdata is not
//    written. Each body is the same 0x40-byte argument block passed to read_context_variables (RVA 0x4270), which the
//    script's helpers fill from the node's context; the rebuilt node calls that helper itself and never the stock node.
// 5. The field's sound (node f2a71917 returns the sound's start, 0x1F2A71917 at 0x12B4F in fix_dot_field.py LINKS[0],
//    which cmp's rcx against 0xF2A71917 at 0x180012B01) goes on to the show node (9507dc91) instead; the show node's end
//    (0xCD089EC5 at 0x11E33, LINKS[1]) ends the chain (-1).
//    Both are keyed on the node and the game's own result, so no other node's next changes.
//
// Which path each serves: the setup chain (node 393f4ada) skips the three stock scene-set nodes (item 2); the field's
// show path reaches 9507dc91 only through item 5, after the sound starts, and its hide path through item 3.
//
// What these rows do not set. No row here reads or writes a position or a target: they set event ids, next nodes and the
// scene-set argument block (component, scene, flag), and nothing else. Cat claims the DOT's pull toward world 0,0,0 comes
// from the stock magazine's rigid-attach and parented constraint rows (unconfirmed: the content pack removes those rows as
// data, tools/cmd/content-pack-build/steps_dot_constraints.go, and no step in this tree sets a position). Still open, not
// shown in this tree: whether the pull is gone on a live PC client (a run owed), and the rocket-away and grab defects
// (a B008 row, to be filed).

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace nevr_combat::dot_field::dot_script {

// The field's own pair of events and the stun grenade's pair it is played as (Event).
inline constexpr std::uint32_t kFieldOnEvent = 0xF7C92B80;    // play_grenade_stun_active
inline constexpr std::uint32_t kStunActivate = 0x5B47A1CD;    // play_grenade_stun_activate
inline constexpr std::uint32_t kFieldStopEvent = 0xC9CD3996;  // stop_grenade_stun_active
inline constexpr std::uint32_t kStunStop = 0xBDE3209D;        // stop_grenade_stun

// The setup chain's nodes and their stock results (NextNode).
inline constexpr std::uint64_t kSetupNode = 0x393f4ada;
inline constexpr std::uint64_t kFirstSceneSetNode = 0x9507dc91;  // the setup chain's first scene-set node (skipped)
inline constexpr std::uint64_t kAfterSceneSetNodes = 0x013166c6;  // where the chain goes instead

// The field's hide chain: the hide node's stock result is the node after it, which the field's sound stop replaces.
inline constexpr std::uint64_t kHideNode = 0x69412c20;            // the hide node (ARC_SCENE off)
inline constexpr std::uint64_t kHideStockNext = 0x169412c20;
inline constexpr std::uint64_t kSoundStop = 0x5FEFE254;           // the field sound's stop

// The field's sound and the show node (NextNode).
inline constexpr std::uint64_t kSoundNode = 0xf2a71917;          // the field sound's node
inline constexpr std::uint64_t kSoundStartNext = 0x1f2a71917;    // the sound's start, its stock result
inline constexpr std::uint64_t kShowNode = kFirstSceneSetNode;  // the show node (ARC_SCENE on): the same node as the first scene-set node
inline constexpr std::uint64_t kShowStockNext = 0xcd089ec5;      // the show node's stock result: its end
inline constexpr std::uint64_t kChainEnd = ~std::uint64_t{0};    // next_node's -1: the chain ends

// The argument block a scene-set node passes: the component and the scene the DOT's pair names (FillSceneSetBlock).
// FIELD and ARC_SCENE are the CSymbol64 hashes of the model component and the arc mine's arming-bubble scene set.
inline constexpr std::uint64_t kFieldComponent = 0x51b9f7653ecac7cbULL;
inline constexpr std::uint64_t kArcScene = 0x0c8dd23bd40ba0c4ULL;

inline constexpr std::size_t kBlockSize = 0x40;
inline constexpr std::size_t kBlockComponent = 0x20;
inline constexpr std::size_t kBlockScene = 0x28;
inline constexpr std::size_t kBlockFlag = 0x34;
inline constexpr std::size_t kBlockTail = 0x38;
inline constexpr std::uint32_t kBlockTailValue = 0xFF;
// The context's three values, read from kContextFirst in 8-byte steps, land at these block offsets.
inline constexpr std::size_t kContextFirst = 0xB0;
inline constexpr std::size_t kBlockContextValues[] = {0x08, 0x10, 0x18};

// The event a PlaySound node plays: the stun grenade's for the field's two, else the stock event.
inline std::uint32_t Event(std::uint32_t stock) {
  if (stock == kFieldOnEvent) return kStunActivate;
  if (stock == kFieldStopEvent) return kStunStop;
  return stock;
}

// The next node after `node`, given the game's own result `stock`.
inline std::uint64_t NextNode(std::uint64_t node, std::uint64_t stock) {
  if (node == kSetupNode && stock == kFirstSceneSetNode) return kAfterSceneSetNodes;
  if (node == kHideNode && stock == kHideStockNext) return kSoundStop;
  if (node == kSoundNode && stock == kSoundStartNext) return kShowNode;
  if (node == kShowNode && stock == kShowStockNext) return kChainEnd;
  return stock;
}

// Fills the 0x40-byte block a scene-set node passes to its helper: the three context values, the component, the scene, the
// flag (a 16-bit word, its high byte zero) and the 0xFF tail; every other byte is zero.
inline void FillSceneSetBlock(std::uint8_t* block, const std::uint8_t* context, std::uint64_t scene, std::uint16_t flag) {
  std::memset(block, 0, kBlockSize);
  for (std::size_t i = 0; i < std::size(kBlockContextValues); ++i) {
    std::memcpy(block + kBlockContextValues[i], context + kContextFirst + i * sizeof(std::uint64_t), sizeof(std::uint64_t));
  }
  std::memcpy(block + kBlockComponent, &kFieldComponent, sizeof kFieldComponent);
  std::memcpy(block + kBlockScene, &scene, sizeof scene);
  std::memcpy(block + kBlockFlag, &flag, sizeof flag);  // the flag is the low half of a word: the high byte stays 0
  std::memcpy(block + kBlockTail, &kBlockTailValue, sizeof kBlockTailValue);
}

}  // namespace nevr_combat::dot_field::dot_script
