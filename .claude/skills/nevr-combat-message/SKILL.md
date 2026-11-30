---
name: nevr-combat-message
description: Use when a seam adds or changes a message that nEVR sends between a dedicated server and its clients on the game's broadcaster (a combat message, a typed plugin message, or the host's send and receive path for them). Fixes the id, the body and its bounds, who may send it and how often, and tests the round trip and every refusal.
---

# A message between server and clients

nEVR's messages ride the game's own broadcaster inside a protobuf Envelope (`src/runtime/compat/peer_message_rules.h`,
`[NEVR.PEER]` in `docs/standards/logging.md`). The host's own kinds (capabilities, ping, pong) are JSON bodies in
their Envelope arm. Typed messages (plugin API v10 and the combat core) carry a 64-bit type and an opaque body; the
host routes each type to the one owner that registered it. A combat message is a typed message whose owner is the
combat core. The typed codec, plugin API v10 and the host's routing are in this tree: `src/runtime/compat/peer_message_rules.h`
(the decisions and the bounds) and `peer_message.h` (the host's send and receive path). Plugin API v10's broadcast surface
is in `sdk/include/nevr/broadcast.h` and `sdk/include/nevr/plugin_interface.h`; the names below are those files' names.

## 1. The id

- The type is `EchoVR::CSymbol64Hash("<name>")` (`sdk/include/nevr/symbol_hash.h`), written as an `inline constexpr
  std::uint64_t` in the one ids header of its owner. Names are lower case whole words with the owner's prefix.
- The test compares each id with its literal hex from the source that fixed it (the seam names it), not with the hash
  function run again. All ids are distinct, and none equals a host-reserved type (capabilities, ping, pong).
- A message id is a wire value: once released it never changes meaning. A changed body gets a new name.

## 2. The body

- Encode with `nlohmann::json`; parse with `nlohmann::json::parse` and its non-throwing form, or catch its named
  exception types (AGENTS.md "No hand-built serialization"; addendum: no `catch(...)`). Never `snprintf` a body.
- Every field has a type, a range and a meaning written in the seam's ADR; the decoder refuses a missing field, a
  field of the wrong type, a value out of range and an unknown enum word, each with its own token.
- **The size bound is 1007 bytes.** The Envelope is at most 1024 bytes and the typed arm costs 17 bytes for a body of 128
  to 1007 bytes: 13 fixed (`SymbolHash.value` is `fixed64`, so its tag and 8 bytes are always there) plus two 2-byte
  length varints. The bound lives in one place on each side of the ABI (`kMaxTypedBodyBytes` in the rules header,
  `nevr::kBroadcastMaxBody` in the SDK; both in this tree) and `src/runtime/tests/peer_dispatch_rules_test.cpp` ties the two with a `static_assert`. The encoder
  refuses a body over the bound before anything is sent.
- No body carries text a player typed, a token or a path. A count or an index is an integer with a stated maximum.
- A combat component's codec is in its `<component>_rules.h`, with no file of its own and no `_codec` name. The file
  names follow `docs/adr/0050-combat-message-schema.md` section 10 and `docs/standards/naming.md` "File roles".

## 3. Who may send it

Admission is decided once, in the rules header, by role and sender, before the body is read:

- On a **client**, a message is taken only from the authority peer (the server). Anything else is `wrong_sender`.
- On a **server**, a message is taken only from a peer in the match; a kind the server never takes is `not_for_server`.
- The seam states the direction of each message (server to client, client to server, or both) and the admission
  test covers the wrong direction.
- A server decides; a client asks. A client message is a request, never a claim the server trusts: the server reads
  its own state to decide (damage, tokens, kills) and announces the result.

## 4. How often

- The host bounds what it takes. A combat message is limited per (peer, type): its own count in its own 10 s window,
  10 by default, with the bound a type registers with (`TypedRate` in `peer_dispatch_rules.h`; `TypeAcceptLimiter` in
  `peer_message_rules.h`), so one type cannot drop another's. A client takes its authority's combat messages without a
  count (`TypedLimits::Take`). Every other type (the plugin types) keeps the shared bound: at most 10 messages per
  peer per 10 s (`AcceptLimiter`). The rest are dropped and counted in the next taken line's `dropped_before`; refusals
  are logged at most 10 per 10 s (`RefusalLimiter`).
- A component that sends per event states the event's rate. A message sent per frame is a design error: send on
  change, with a sequence number, and let the receiver drop an old one.
- The receiver is idempotent on the (sender, id) pair: a pair seen twice has no second effect, and two senders that draw the same id are two messages (ADR 0050 section 3).

## 5. Sending under plugin API v10

These statuses are defined in `sdk/include/nevr/plugin_interface.h`; the SDK's broadcast wrapper is `sdk/include/nevr/broadcast.h`.

- `NEVR_BROADCAST_NOT_READY`: no broadcaster yet. Try again on a later frame.
- `NEVR_BROADCAST_NOT_OFFERED`: the call does not exist in this role (the authority peer on a server). Final; never
  retry it.
- `NEVR_BROADCAST_DUPLICATE_TYPE`: another owner holds the type. Final; the install reports it at Warning.
- Every other status is final for that send and is logged with the type and the status.

## 6. Logging

- One Info line per message sent and received, with `kind=<name>`, `peer`, `bytes` and `dropped_before`, bounded by
  the rates above; one Warning per refusal with `reason=<token>`, bounded. Never the body, only its size and its
  validated fields (Rule 4).
- The seam's log record names the tag (`[NEVR.COMBAT]` for the combat core, `[NEVR.PEER]` for the host path) and is
  asserted by a test.

## 7. The tests

- Round trip: each message encodes, the bytes parse as JSON, and decode gives back every field.
- Bound: a body of exactly 1007 bytes is sent whole; 1008 is refused and nothing reaches the broadcaster.
- Each refusal token has a case: empty, oversize, bad JSON, missing field, wrong type, out of range, unknown word,
  wrong sender, not for server, unknown type.
- Admission: the wrong direction is refused in each role.
- Rate: the eleventh message from one peer in a window is not delivered, and the next taken line says
  `dropped_before=1`.
- Idempotence: a repeated request id has no second effect.

## Checklist

- [ ] Ids are `CSymbol64Hash` constants in one header, each tested against its literal hex; distinct; none reserved.
- [ ] Body is JSON through nlohmann; every field typed and bounded; one token per refusal.
- [ ] 1007-byte bound enforced before send; tied to the SDK constant by a test.
- [ ] Direction and sender rule stated; admission decided in the rules header only.
- [ ] Rate and idempotence stated and tested.
- [ ] NOT_READY retried, NOT_OFFERED and DUPLICATE_TYPE final.
- [ ] Log lines carry kind, peer, bytes, reason; never the body; asserted by a test.
