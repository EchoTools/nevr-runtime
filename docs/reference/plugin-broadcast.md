# Plugin broadcast messages (plugin API v10)

A plugin sends and receives typed messages on the game's broadcaster, the channel the game's own peers use. A message
has a 64-bit `type` and a body of bytes. The type is the game's CSymbol64 hash of a name (`nevr/symbol_hash.h`), so a
plugin names its own types and the host keeps its own (`nevr_peer_*`) to itself. The host delivers a message to the
handler listening for its type, and only from the peers the game's roles allow.

The declarations are in `sdk/include/nevr/plugin_interface.h` (`NevrBroadcastHandlerFn`, `NevrBroadcastStatus`, and the
three fields at the tail of `NevrGameContext`). The wrappers are in `sdk/include/nevr/broadcast.h`
(`nevr::BroadcastListen`, `nevr::BroadcastSend`, `nevr::BroadcastAuthorityPeer`, `nevr::kBroadcastMaxBody`).

## The three calls

| Field of `NevrGameContext` | Wrapper | What it does |
| --- | --- | --- |
| `broadcast_listen(plugin_id, type, handler, user)` | `BroadcastListen` | Registers `handler` for the messages of `type` that the host admits to this plugin. |
| `broadcast_send(plugin_id, peer, type, body, size)` | `BroadcastSend` | Sends `size` bytes at `body` as one message of `type` to `peer`. |
| `broadcast_authority_peer(peer)` | `BroadcastAuthorityPeer` | Writes the peer id of the server this client is connected to into `*peer`. |

`plugin_id` is `ctx->plugin_id`, which the wrappers pass for you. Each field is null on a host that does not offer it.
A plugin checks that `ctx_size` reaches the field and that the pointer is not null before it calls the field. The
wrappers do both, and answer `NEVR_BROADCAST_NOT_OFFERED` when either fails. A plugin must not retry on `NEVR_BROADCAST_NOT_OFFERED`: this host does not offer the call.

## Contract

- **Handler.** The host calls a handler on the game thread (from the listener's poll), once for each message it admits for the handler's type. The
  `body` pointer is valid only for that call; a handler that keeps the bytes copies them. A handler must not throw.
- **Game thread.** `BroadcastSend` and `BroadcastAuthorityPeer` must be called from the game thread: from
  `NevrPluginOnFrame`, from a broadcast handler, or from `NevrPluginOnGameStateChange`. The host does not check the thread.
- **Admission.** The host admits a message to a handler only from the peers the game's roles allow: on a client, the
  server's authority peer; on a server, a peer in its match. It also bounds the rate. A plugin's type shares one per-peer bound with every other plugin type; the bound is the host's
  own and this API states no number for it. The host's combat messages are limited per (peer, type), apart from the
  plugin types: a listen carries no rate, and the host gives one of the fifteen combat types its bound only when the
  listen's id is `combat`, the combat core's owner (`peer_dispatch_rules.h` `ListenRate`); every other listen shares the
  per-peer bound. A client takes its authority's combat messages without a count. A message outside those rules is
  dropped and logged by the host.
- **Size.** A body is at most `nevr::kBroadcastMaxBody` bytes, which is 1007. A null body with a size above 0 is refused.
  The bound comes from the wire format: an Envelope of N body bytes is N + 17 bytes, and the host's Envelope limit is
  1024 bytes. `nevr/broadcast.h` has the arithmetic.
- **Ownership.** `plugin_id` is the host's name for the plugin, the `name` of its `config.yaml` entry. An entry named as an
  owner id the runtime's own code registers under (the combat core's `combat`, a map's `map:<id>`) is refused before its DLL
  loads (`reason=reserved_name`), so a plugin never shares the combat core's listeners. The host removes a
  plugin's listeners when it shuts that plugin down (before the plugin's shutdown export runs) and when its init fails, so a
  handler never outlives the plugin's code. It logs each registration and each removal (`[NEVR.PLUGIN]`,
  `docs/reference/logs/nevr-plugin.md`).
- **Contexts.** The host sets the three fields in every context it passes a plugin: init, per-frame and state change. A plugin
  may therefore retry `BroadcastListen` from `NevrPluginOnFrame`. The context's `ctx_size` is the host's
  `sizeof(NevrGameContext)`; a plugin built before API v10 never reads the fields.
- **No exception.** No exception crosses the call. When the host's call throws a standard exception (an allocation), the host
  logs one Warning and answers `NEVR_BROADCAST_NOT_READY` for `BroadcastListen` and `BroadcastAuthorityPeer` (nothing was
  registered or written) and `NEVR_BROADCAST_SEND_FAILED` for `BroadcastSend`.
- **One handler per type.** A second listener for a type in the process gets `NEVR_BROADCAST_DUPLICATE_TYPE`.
- **Platforms.** The Quest host does not offer these fields in this API version.

## Status

`BroadcastListen`, `BroadcastSend` and `BroadcastAuthorityPeer` return a `NevrBroadcastStatus`. 0 is OK; every other
value is a refusal.

| Value | Name | Meaning |
| --- | --- | --- |
| 0 | `NEVR_BROADCAST_OK` | Done. For `BroadcastAuthorityPeer`, `*peer` holds the server's peer. |
| 1 | `NEVR_BROADCAST_NOT_READY` | The host offers the call but has no broadcaster or no session yet: try again on a later frame. |
| 2 | `NEVR_BROADCAST_BAD_ARGUMENT` | A null `plugin_id`, handler or output pointer; a null body with a size above 0; a type of 0; a body above `kBroadcastMaxBody`. |
| 3 | `NEVR_BROADCAST_RESERVED_TYPE` | The type is one the host uses for its own messages (`nevr_peer_*`). |
| 4 | `NEVR_BROADCAST_DUPLICATE_TYPE` | A handler already listens for the type in this process. |
| 5 | `NEVR_BROADCAST_SEND_FAILED` | The game refused the send. |
| 6 | `NEVR_BROADCAST_NOT_OFFERED` | This host does not offer the call: the context is null or its `ctx_size` ends before the field, the field's pointer is null, the host is a Quest host, or `BroadcastAuthorityPeer` runs on a dedicated server, which has no authority peer (`*peer` is left alone). A plugin must not retry on this status. |

## Example

A plugin listens for a greeting from the server, and once it knows the server's peer it sends one back. It retries the
listener on later frames while the status is `NEVR_BROADCAST_NOT_READY`, because the broadcaster may not exist at init.

```cpp
#include <cstdint>

#include "nevr/broadcast.h"
#include "nevr/symbol_hash.h"

namespace {

const uint64_t kGreetType = EchoVR::CSymbol64Hash("my_plugin_greet");
int32_t g_listenStatus = NEVR_BROADCAST_NOT_READY;
bool g_sent = false;

void OnGreet(void* user, uint64_t sender_peer, uint64_t type, const void* body, uint64_t size) {
    // `body` holds `size` bytes for this call only; copy what you keep. This example keeps nothing.
    static_cast<void>(user);
    static_cast<void>(sender_peer);
    static_cast<void>(type);
    static_cast<void>(body);
    static_cast<void>(size);
}

}  // namespace

NEVR_PLUGIN_API int NevrPluginInit(const NevrGameContext* ctx) {
    g_listenStatus = nevr::BroadcastListen(ctx, kGreetType, OnGreet, nullptr);
    return 0;
}

NEVR_PLUGIN_API void NevrPluginOnFrame(const NevrGameContext* ctx) {
    if (g_listenStatus == NEVR_BROADCAST_NOT_READY) {
        g_listenStatus = nevr::BroadcastListen(ctx, kGreetType, OnGreet, nullptr);
    }
    if (g_sent) return;
    uint64_t server = 0;
    if (nevr::BroadcastAuthorityPeer(ctx, &server) != NEVR_BROADCAST_OK) return;
    static const unsigned char kHello[] = {'h', 'i'};
    g_sent = nevr::BroadcastSend(ctx, server, kGreetType, kHello, sizeof kHello) == NEVR_BROADCAST_OK;
}
```

## Not covered

- The rate bound a plugin's types share per peer is the host's. This API does not publish a number for it.
- The host's own message types (`nevr_peer_*`) are reserved, and a plugin's type is its own name's hash.
- Quest: the Quest host does not offer the fields in this API version.
