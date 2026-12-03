// The PC binding of the item-use relay (src/combat/item_use/item_use.h; docs/adr/0050-combat-message-schema.md section 4, rows 1 to 5):
// what the runtime calls to put the relay on the process's one combat edge (runtime/combat/combat_edge.h). The implementation is
// src/runtime/combat/bindings/item_use_relay.cpp; the relay's cells are the EC page's teleport use counter and token blocks (runtime/patch/
// ec_rules.h kPageRva, the page in echovr.exe's spare bytes).
//
// The caller is runtime/combat/combat.cpp's item_use_cutover: armed at boot with combat.veil (and the cells gate), it calls Install on
// the first frame that has the edge's host and OnFrame on every frame after it. The relay is the one adder of the four token blocks
// from the network; veilnet.cpp carries none of the four types (ADR 0051 rule 1, ADR 0050 section 1).
//
// Threads: every call is made on the game-loop thread (the frame dispatcher's, as nevr_combat_edge::OnFrame is).
#pragma once

#include <cstdint>
#include <vector>

#include "combat/combat_host_windows.h"
#include "combat/item_use/item_use_rules.h"

namespace nevr_item_use_relay {

/// What the runtime supplies that the binding cannot read itself.
struct Inputs {
  /// The peers of the server's match (the host's MatchView::peers): the runtime passes nevr_peer_message::MatchPeers
  /// (runtime/compat/peer_message.h; combat.cpp, item_use_cutover). Required on a server; with none, the server knows no peer and refuses
  /// every request as wrong_sender. A client passes the same accessor, which answers empty outside a lobby, and never reaches
  /// ReceiveUse: only a report reaches a client.
  std::vector<std::uint64_t> (*matchPeers)() = nullptr;
};

/// Creates the process's one relay for `host` and registers its five listeners on it (the owner is the edge's, kCombatPluginId). Answers
/// the first status that is neither kOk nor kNotReady, kDuplicateType when a relay already exists, and kOk otherwise. A listen the host
/// answers kNotReady for is asked again by the edge's own Tick. Call once, after the edge exists (nevr_combat_edge::Host()).
nevr_combat::HostStatus Install(nevr_combat::WindowsHost& host, bool isServer, const Inputs& inputs);

/// Once per frame, after the edge's Tick: a client reads its teleport use counter and sends one request for each use (the veil, point and
/// overcharge counters are not read, NoteLocalUse takes the first two). A server, and any call before Install or after Shutdown, does nothing.
void OnFrame();

/// A client's own use of the veil or the point, seen in the game's cooldown node: one local token and one request to the authority. False
/// when no relay exists, on a server, and for any other item.
bool NoteLocalUse(::nevr_combat::item_use::Item item);

/// Drops the relay. Call after nevr_combat_edge::Shutdown(), which removes the listeners that point at it.
void Shutdown();

}  // namespace nevr_item_use_relay
