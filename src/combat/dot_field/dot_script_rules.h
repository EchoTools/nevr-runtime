// Ported from he_is_the_cat's fix_dot_script.py and fix_dot_field.py (both named in the opening comment and the item list of src/runtime/combat/dot_script.h; no commit in the tree records a read of them).
#pragma once

// The DOT FIELD script's decisions (mp_combat_grenade_dot, 97d0806e6ea89130; docs/adr/0050-combat-message-schema.md section 10):
// which event a PlaySound node plays, which node follows a node, and the argument block a scene-set node passes to its helper.
// Pure: the standard library only, no game memory and no Windows header, so the host GTest runs it. The game's addresses and bytes
// are in dot_script_targets.h, and the hooks that call these are the PC binding (src/runtime/combat/bindings/dot_script.cpp).
//
// The claims the decisions rest on (the sound names, the setup chain's log lines, which node a result is) are read and claimed in
// src/runtime/combat/dot_script.h, the stock file, and are marked there as read or as unconfirmed. This header adds no fact.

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
