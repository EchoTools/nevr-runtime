// peer_message.h: nEVR's control messages between a dedicated server and its clients on the game's own broadcaster
// (#2365). The rules (codec, refusals, who is taken) are runtime/compat/peer_message_rules.h; the game's addresses are
// runtime/compat/peer_message_targets.h. This is the PC half: it registers the listener, sends, and logs.
//
// What runs, in this slice (the host's own kinds are unchanged):
//   - Both roles listen for NEVRProtobufMessageV1 on the net game's peer broadcaster (NetGame+0x28c8) once it exists.
//   - The server sends `capabilities` (the gear its features offer) and a `ping` to each peer its match accepts, once per
//     peer per session.
//   - A client that takes `capabilities` from the authority peer pings it back; either side answers a `ping` with a
//     `pong` to its sender.
//   - A message of any other type is a typed message: from an admitted sender (the authority peer on a client, a match peer
//     on the server) it goes to the handler a plugin registered for its type (Dispatch), at most 10 taken per peer per
//     10 s, its own bound beside the host kinds'. A type with no handler is refused as an unknown type.
// Every line is `[NEVR.PEER]`: one Info line per message sent or taken (at most 10 taken per peer per 10 s, the rest
// dropped and counted), a Warning (bounded, counted) per refusal.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nevr_peer_message {

class PeerDispatch;  // runtime/compat/peer_dispatch_rules.h: forward-declared, so this header pulls in no protobuf

/// What the server knows of its match, from its lobby (runtime/server/server_context.h). Read on the game thread.
struct MatchView {
  bool valid = false;                    // a lobby exists
  std::string session;                   // the session id ("" between sessions)
  std::vector<std::uint64_t> peers;      // the broadcaster peer of each accepted entrant (join state 4)
  std::uintptr_t lobbyBroadcaster = 0;   // the lobby's CBroadcaster*, logged against the net game's once
};

/// The server's source of its match. Set once by the game server; a client has none.
void SetMatchViewSource(std::function<MatchView()> source);

/// Called from the per-frame dispatcher (runtime/frame/tick.cpp) on the game thread. It acts at most every 250 ms: then
/// a few guarded reads (each a VirtualQuery), on a client one call of the game's GetAuthorityPeer, on the server one read
/// of its match. The cost is not measured.
void Poll(std::uint64_t nowUs);

/// The process's table of typed-message handlers (peer_dispatch_rules.h). The listener delivers a typed message (an
/// Envelope whose type is none of the host's own) to the handler registered for its type, after the sender is admitted and
/// the peer's bound is taken. ResetForTest does not clear it: whoever registers a handler removes it.
PeerDispatch& Dispatch();

/// The millisecond clock the half's limiters read; a test sets one so a window can pass without a wait. nullptr (what
/// ResetForTest sets) is the game's tick count.
using ClockFn = std::uint64_t (*)();
void SetClockForTest(ClockFn clock);

/// Puts every piece of Poll's state back to its first-call value (the listener, the greeted peers, the limiters, the
/// resolved authority lookup, the match source, the test clock). A test calls it before each case; nothing in the runtime does.
void ResetForTest();

}  // namespace nevr_peer_message
