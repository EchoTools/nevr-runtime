# OVERCHARGE messages

Files: `src/combat/overcharge/overcharge_rules.h` (the codec of the bodies and the server's rule), `src/combat/overcharge/overcharge.h` (the sender and the listener,
over the combat core's port), `src/combat/overcharge/tests/overcharge_rules_test.cpp` and `src/combat/overcharge/tests/overcharge_test.cpp` (their tests, targets
`test_overcharge_rules` and `test_overcharge`), `src/runtime/combat/combat_edge.cpp` (`InstallOvercharge`, the one registration call) and
`src/runtime/tests/combat_edge_test.cpp` (its cases). The messages are `nevr_combat_overcharge_use`, `nevr_combat_overcharge_link` and
`nevr_combat_overcharge_unlink` of `docs/adr/0050-combat-message-schema.md` section 4 (rows 13 to 15); their ids are in `src/combat/combat_messages.h`.

## What it does

A client whose player used POWER BOOST sends its server one `overcharge_use`; while the use lasts, each time a teammate enters or leaves the client's cone
it sends one `overcharge_link` or `overcharge_unlink` naming that teammate. Each body is one JSON object (`overcharge_rules.h`): `damageable` (the sender's own
handle on a use, the target's on a link and an unlink; 0 to 4294967294, and 4294967295 is refused as `out_of_range`), and on a use and a link `dr_permille`,
`seconds` and `rez`. A body is refused, never clamped.

The server decides from its own table (`OverchargeRules`): a use opens the sender's window for its `seconds`, a link names a target inside an open window
(`not_active` otherwise, `table_full` for a 65th target), an unlink removes one, and the reduction a target gets is the server's own
(`kServerDamageReductionPermille`), never a field of a message. The listener hands the decoded body to that rule and forwards no body bytes.

## The sender and the listener (`overcharge.h`)

`nevr_combat::overcharge::Messages<Host>` is written against the port (`combat_host.h`), so the same file runs on the PC edge, the fake and the Quest's later.

| Call | Role | What it does |
| --- | --- | --- |
| `Install()` | both | registers the listener of each of the three types (the port's status for each); a client registers them too, so no plugin can take a type (`kDuplicateType`) |
| `SendUse`, `SendLink`, `SendUnlink` | client | encodes the body, asks the port for the authority peer and sends once to it; a value out of its bound is refused before anything is sent (`Sent::refusal`); `kNotReady` is a wait the caller retries on a later frame; a server answers `kNotOffered` |
| the listener of a type | server | decodes the body (the codec's tokens), calls `OverchargeRules::Use`, `Link` or `Unlink`, writes the record |
| the listener of a type | client | refuses as `not_for_client` (ADR section 4) and acts on nothing |
| `Tick()` | server | ends the windows whose time has come (`OverchargeRules::Tick`) |

Admission (who may send) and the rate are the host's, before the listener: a client takes a message only from its authority peer, a server only from a peer in its
match (`peer_message_rules.h` `Admit`). On a server the host counts each type per (peer, type) (`peer_dispatch_rules.h` `TypedLimits`), with the bound the combat
owner's listen registers it with (`ListenRate`): 10 per 10 s for `overcharge_use`, 1280 per 10 s each for `overcharge_link` and `overcharge_unlink`. The listener adds no count of its own.

`runtime/combat/combat_edge.h` `InstallOvercharge(overchargeOn)` creates the `Messages` on the process's one edge and registers the three listeners, only when
`combat.overcharge` is on; with the switch off it registers nothing. Nothing in the runtime calls it yet: the OVERCHARGE cutover does, together with the removal of
the code it replaces, so until then the three types are unregistered and the game is unchanged. `Shutdown` removes the combat listeners, then drops the
`Messages`, then the edge.

## Records

All are `[NEVR.COMBAT]` records the core states through `Log(record)`; the edge adds the tag and the role (`combat_host.md`, "Records"). No record carries a body, only its
validated fields. The edge writes the `overcharge_use sent` / `overcharge_use received` lines (`kind`, `peer`, `bytes`, `unlogged_before`) for every message it takes or sends;
these are the core's own:

| Level | Event and fields | When |
| --- | --- | --- |
| Info | `overcharge_use accepted kind peer damageable dr_permille seconds rez` | a use the rule took; at most 10 per peer in 10 s, the host's per-(peer, type) bound. `dr_permille` is the sender's claim, recorded and never used for a reduction |
| Debug | `overcharge_link accepted kind peer damageable links` | a link the rule took; `links` is the sender's link count after it. Debug because a client may flip up to 64 targets 20 times in 10 s |
| Debug | `overcharge_unlink accepted kind peer damageable links` | an unlink the rule took, with the count after it |
| Warning | `message refused kind peer bytes reason suppressed` | a body the codec refused (`empty`, `oversize`, `bad_body`, `missing_field`, `wrong_type`, `out_of_range`, `unknown_field`), a request the rule refused (`not_active`, `table_full`) or a request that reached a client (`not_for_client`); at most 10 in 10 s, the rest counted in the next one's `suppressed` |
| Warning | `message not sent kind peer bytes reason suppressed` | a send the sender did not make: the value was refused (the codec's token), the role is a server (`not_offered`), or the port answered a final status (`not_offered`, `bad_argument`, `reserved_type`, `duplicate_type`, `send_failed`); `peer` is 0 when no peer was asked; the same bound as `message refused`. A `not_ready` answer writes nothing: the caller retries |

## Tests

`test_overcharge` (`src/combat/overcharge/tests/overcharge_test.cpp`) drives the sender and the listener on the fake edge: each request's body is parsed back, the largest handle goes and
4294967295 is refused before a send, a server sends nothing, a wait is not logged, a final status is, each of the codec's and the rule's refusal tokens has a case for each
type, a client refuses all three, and the refusal line is bounded and counted by the next window. `test_combat_edge` (`src/runtime/tests/combat_edge_test.cpp`) holds
`InstallOvercharge`: nothing registered before the first frame or with the switch off, three types under the combat owner once, a server edge's listener opens the sender's window and a
client edge's refuses.
