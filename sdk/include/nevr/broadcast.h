/*
 * nevr/broadcast.h - typed messages on the game's broadcaster, as a plugin calls them (plugin API v10;
 * docs/reference/plugin-broadcast.md).
 *
 * The three calls are fields of NevrGameContext (nevr/plugin_interface.h). These wrappers check that the context
 * offers each field, and that the pointer is not null, before they call it. A context that does not offer a field
 * answers NEVR_BROADCAST_NOT_OFFERED, which means the host does not offer the call: a plugin must not retry it.
 * NEVR_BROADCAST_NOT_READY is different: the host offers the call and has no broadcaster or session yet, so a plugin
 * tries again on a later frame. The wrappers forward every argument unchanged and return the host's own status.
 *
 * Header only, C++17, free of Windows and of any game dependency: the PC and the Quest build share it.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "nevr/plugin_interface.h"

namespace nevr {

// The largest body a broadcast message carries, in bytes. Derived from the wire format, with the host's Envelope limit:
//   - the Envelope arm the message rides in is SNSUnknownMessage, field 13 of gameservice.v1.Envelope (the proto is
//     gameservice/v1/gameservice.proto in nevr-proto);
//   - SNSUnknownMessage.type is a SymbolHash, a message of one fixed64 (field 1): 1 tag + 8 value = 9 bytes, so the
//     field is 1 tag + 1 length + 9 = 11 bytes;
//   - SNSUnknownMessage.data (field 2) is 1 tag + varint(N) + N bytes for a body of N bytes;
//   - the Envelope's cid (field 1) is unset (proto3 omits it), so it adds nothing. A sender that sets cid carries fewer
//     bytes than this limit allows.
// The Envelope is then 1 tag + varint(L) + L bytes with L = 11 + 1 + varint(N) + N. For N from 128 to 1007 both varints
// are 2 bytes, so the Envelope is N + 17 bytes, and the host's limit of 1024 bytes (kMaxEnvelopeBytes in
// src/runtime/compat/peer_message_rules.h) allows N up to 1024 - 17 = 1007. N = 1008 makes 1025 bytes.
// The host refuses a larger body before it sends or delivers it.
inline constexpr std::uint64_t kBroadcastMaxBody = 1007;

namespace detail {

// True when `ctx` is not null and its ctx_size reaches the end of the field, `field_end` bytes into the struct.
inline bool BroadcastFieldOffered(const NevrGameContext* ctx, std::size_t field_end) {
    return ctx != nullptr && static_cast<std::size_t>(ctx->ctx_size) >= field_end;
}

}  // namespace detail

// Registers `handler` for the messages of `type` (see NevrGameContext::broadcast_listen). Returns a NevrBroadcastStatus.
inline int32_t BroadcastListen(const NevrGameContext* ctx, uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
    if (!detail::BroadcastFieldOffered(ctx, offsetof(NevrGameContext, broadcast_listen) + sizeof(ctx->broadcast_listen)) ||
        ctx->broadcast_listen == nullptr) {
        return NEVR_BROADCAST_NOT_OFFERED;
    }
    return ctx->broadcast_listen(ctx->plugin_id, type, handler, user);
}

// Sends `size` bytes at `body`, as one message of `type`, to `peer` (see NevrGameContext::broadcast_send). Call from the
// game thread. Returns a NevrBroadcastStatus.
inline int32_t BroadcastSend(const NevrGameContext* ctx, uint64_t peer, uint64_t type, const void* body, uint64_t size) {
    if (!detail::BroadcastFieldOffered(ctx, offsetof(NevrGameContext, broadcast_send) + sizeof(ctx->broadcast_send)) ||
        ctx->broadcast_send == nullptr) {
        return NEVR_BROADCAST_NOT_OFFERED;
    }
    return ctx->broadcast_send(ctx->plugin_id, peer, type, body, size);
}

// Writes the authority peer (the server, for a client) into *peer on NEVR_BROADCAST_OK (see
// NevrGameContext::broadcast_authority_peer). Call from the game thread. Returns a NevrBroadcastStatus.
inline int32_t BroadcastAuthorityPeer(const NevrGameContext* ctx, uint64_t* peer) {
    if (!detail::BroadcastFieldOffered(ctx, offsetof(NevrGameContext, broadcast_authority_peer) +
                                                sizeof(ctx->broadcast_authority_peer)) ||
        ctx->broadcast_authority_peer == nullptr) {
        return NEVR_BROADCAST_NOT_OFFERED;
    }
    return ctx->broadcast_authority_peer(peer);
}

}  // namespace nevr
