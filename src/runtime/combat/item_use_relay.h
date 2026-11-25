// The PC binding of the item-use relay (src/combat/item_use/item_use.h; docs/adr/0050-combat-message-schema.md section 4, rows 1 to 5):
// what the runtime calls to put the relay on the process's one combat edge (runtime/combat/combat_edge.h). The implementation is
// src/runtime/combat/bindings/item_use_relay.cpp; the relay's cells are the EC page's use counters and token blocks (runtime/patch/
// ec_rules.h kPageRva, the page in echovr.exe's spare bytes).
//
// Inert: nothing in the runtime calls these functions. The item-use cutover (brief 19 B3) calls Install and OnFrame and removes
// veilnet.cpp's relay of the four carried types in the same change; until then veilnet.cpp is the one writer of the token blocks
// from the wire and the one sender of the item-use datagrams.
//
// Threads: every call is made on the game-loop thread (the frame dispatcher's, as nevr_combat_edge::OnFrame is).
#pragma once

#include <cstdint>
#include <vector>

#include "combat/combat_host_windows.h"

namespace nevr_item_use_relay {

/// What the runtime supplies that the binding cannot read itself.
struct Inputs {
  /// The peers of the server's match (the host's MatchView::peers; runtime/compat/peer_message.h states it, and has no accessor for it
  /// yet: the server's match source is the game server's own, set with SetMatchViewSource). Required on a server; with none, the server
  /// knows no peer and refuses every request as wrong_sender. A client passes nothing.
  std::vector<std::uint64_t> (*matchPeers)() = nullptr;
};

/// Creates the process's one relay for `host` and registers its five listeners on it (the owner is the edge's, kCombatPluginId). Answers
/// the first status that is neither kOk nor kNotReady, kDuplicateType when a relay already exists, and kOk otherwise. A listen the host
/// answers kNotReady for is asked again by the edge's own Tick. Call once, after the edge exists (nevr_combat_edge::Host()).
nevr_combat::HostStatus Install(nevr_combat::WindowsHost& host, bool isServer, const Inputs& inputs);

/// Once per frame, after the edge's Tick: a client reads its four use counters and sends one request for each use. A server, and any
/// call before Install or after Shutdown, does nothing.
void OnFrame();

/// Drops the relay. Call after nevr_combat_edge::Shutdown(), which removes the listeners that point at it.
void Shutdown();

}  // namespace nevr_item_use_relay
