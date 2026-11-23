// plugin_broadcast.h: the host's side of plugin API v10's three broadcast calls (docs/reference/plugin-broadcast.md).
//
// The plugin ABI (sdk/include/nevr/plugin_interface.h) gives a plugin three function pointers at the tail of its
// NevrGameContext: broadcast_listen, broadcast_send and broadcast_authority_peer. Offer fills them in. Each one goes to the
// host's typed-message half (compat/peer_message.h):
//   - broadcast_listen registers the handler in nevr_peer_message::Dispatch(), one handler per type, the host's own types
//     reserved (compat/peer_dispatch_rules.h),
//   - broadcast_send is nevr_peer_message::SendTyped,
//   - broadcast_authority_peer is nevr_peer_message::AuthorityPeer.
// The owner of a handler is the plugin's id (ctx->plugin_id, the `name` of its config.yaml entry). RemoveListeners drops every
// handler an owner registered; the loader calls it before a plugin's shutdown (and after a failed init), so a handler never
// outlives the plugin's code.
//
// Threads: broadcast_listen is called from a plugin's init (or, while it is told NEVR_BROADCAST_NOT_READY, later from
// the game thread); broadcast_send and broadcast_authority_peer are game-thread calls. A handler is called by the listener's
// poll, on the game thread.
//
// Nothing here throws across the C ABI: each call catches the named exception types and answers a status (Guarded).
//
// PCH-light on purpose: the loader includes this header, and the test targets that link the loader link a stub of these two
// functions (tests/plugin_broadcast_stub.cpp) instead of the typed-message half and its protobuf.
#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>

#include "nevr/plugin_interface.h"
#include "runtime/compat/peer_message.h"

namespace nevr_peer_message {
enum class RegisterResult;  // runtime/compat/peer_dispatch_rules.h
}  // namespace nevr_peer_message

namespace nevr_plugin_broadcast {

/// The plugin ABI's status for what the handler table answered (a registration), and for what SendTyped / AuthorityPeer
/// answered. The three registration refusals about the arguments (an empty owner, a zero type, a null handler) are all
/// NEVR_BROADCAST_BAD_ARGUMENT.
int32_t StatusOf(nevr_peer_message::RegisterResult result);
int32_t StatusOf(nevr_peer_message::SendStatus status);

/// The three functions a plugin's context points at. `pluginId` is ctx->plugin_id.
int32_t HostBroadcastListen(const char* pluginId, uint64_t type, NevrBroadcastHandlerFn handler, void* user);
int32_t HostBroadcastSend(const char* pluginId, uint64_t peer, uint64_t type, const void* body, uint64_t size);
int32_t HostBroadcastAuthorityPeer(uint64_t* peer);

/// Sets the three broadcast fields of `ctx`. ctx.ctx_size is the caller's: a plugin built before API v10 never reads them.
void Offer(NevrGameContext& ctx);

/// Removes every handler `pluginId` registered and logs how many. Returns the count.
std::size_t RemoveListeners(const char* pluginId);

/// What each call answers when it caught a standard exception (the docs/reference/plugin-broadcast.md "No exception" rule):
/// nothing was registered or written, so a listen and the authority peer may be tried again, and a send did not go.
inline constexpr int32_t kListenThrown = NEVR_BROADCAST_NOT_READY;
inline constexpr int32_t kSendThrown = NEVR_BROADCAST_SEND_FAILED;
inline constexpr int32_t kAuthorityPeerThrown = NEVR_BROADCAST_NOT_READY;

namespace detail {

/// Writes the Warning for a call that caught an exception (the exception's text is not logged, Rule 4). Never throws.
void ReportThrown(const char* pluginId, const char* call, int32_t result);

/// Runs `fn`, and answers `onThrow` (after the report) when it throws a std::exception. The only exception types the
/// calls can raise are the standard library's (an allocation in the handler table or the Envelope).
template <typename Fn>
int32_t Guarded(const char* pluginId, const char* call, int32_t onThrow, Fn&& fn) {
  try {
    return fn();
  } catch (const std::exception&) {
    ReportThrown(pluginId, call, onThrow);
    return onThrow;
  }
}

}  // namespace detail

}  // namespace nevr_plugin_broadcast
