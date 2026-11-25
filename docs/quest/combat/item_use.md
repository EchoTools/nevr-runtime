# item_use (messages 1 to 5 of ADR 0050: the item-use token relay)

> **Not installed in this build.** Nothing in the runtime calls `nevr_item_use_relay::Install` or `OnFrame` (`src/runtime/combat/item_use_relay.h`): the four items'
> tokens still travel as VeilNet's 16-byte datagrams. The sources and tests describe the relay as written; the PC cutover that installs it also removes VeilNet's
> relay of the four carried types in the same change.

An UMBRAL VEIL, POINT, TRANSLOCATOR or OVERCHARGE use on one machine shows its effect on every other machine of the match. The client whose player used the item
tells the server (`nevr_combat_item_use`); the server answers every other peer with the item's own message (`nevr_combat_veil`, `_point`, `_teleport`,
`_overcharge`); each machine that takes one adds a token to the item's block, which the item's script on that machine takes. The decisions are
`src/combat/item_use/item_use_rules.h`; the core that registers the listeners, reads the counters, sends and writes the records is
`src/combat/item_use/item_use.h` (platform-free: the port `src/combat/combat_host.h` and the concept `ItemGame`); the PC binding that gives the core the EC page's
cells is `src/runtime/combat/bindings/item_use_relay.cpp`, and its declarations are `src/runtime/combat/item_use_relay.h`.

Tests: `src/combat/item_use/tests/item_use_rules_test.cpp` (the codec and the rules), `item_use_test.cpp` (the core on the fake edge), and
`item_use_relay_binding_test.cpp` (the cells and the install on the real PC edge over a fake plugin context).

## What each role does

| Role | Receives | Does |
|---|---|---|
| Server | `item_use` from a peer of its match | adds a token to its own block unless the item is the teleport, sends the item's outcome to every other peer of the match, never the sender |
| Server | an outcome | refuses it, `not_for_server` |
| Client | an outcome from its authority peer | adds one token to the item's block for each id it has not seen |
| Client | `item_use` | refuses it, `not_for_client` |
| Client | (its own use counter moves) | adds its own token unless the item is the teleport, and sends the server one `item_use` once the server states EchoCombat |

Every role registers all five types, so the combat core is the one owner of each (a plugin's listen for one answers `duplicate_type`). The host's admission runs
before any of this: a client takes a typed message only from its authority peer, a server only from a peer of its match.

## What the runtime supplies

`nevr_item_use_relay::Install(host, isServer, Inputs)` takes the one input the binding cannot read: the peers of the server's match (`Inputs::matchPeers`, the host's `MatchView::peers`).
KNOWN-WRONG #2841: the host exposes no accessor for them (the match source is the game server's own, set with `SetMatchViewSource`), so the cutover connects the input; with none, a
server knows no peer and refuses every request `wrong_sender`. Whether a client's server states EchoCombat is read from `nevr_server_features::Client()` (the gate the lobby settings
set), and the process id and the EC page come from the process.

## The cells (the EC page, `src/runtime/patch/ec_rules.h`)

The page is echovr.exe's spare bytes at `kPageRva` 0x2104000. The relay reads four use counters and writes four token blocks (`+00 u32 count`, `+08 u64 expiry`
in 100 ns, a token's life 1.5 s, `ec_rules.h` `AddToken`):

| Item | Use counter (read) | Token block (written) |
|---|---|---|
| veil | 0x2104f00 | 0x2104cc0 |
| point | 0x2104f80 | 0x2104ce0 |
| teleport | 0x2104d40 | 0x2104d20 |
| overcharge | 0x2104ca4 | 0x2104ca8 |

The writers of each cell, so that each has one while the relay is not installed: the counters are bumped by the item scripts (veil: `runtime/combat/barrier_copies.h`
`kVeilUseRva`; teleport: `runtime/combat/loc_script.h` `kCounterRva`); the relay only reads them. The blocks are added to by VeilNet (`runtime/combat/veilnet.cpp`: the
server branch of `Handle`, the client branch through `BasicState::Client`, `Tick`'s use watcher), which is their one adder until the cutover; they are taken from by
the wall script (veil and point: `runtime/combat/wall_script.h`) and the translocator script (`runtime/combat/loc_script.h` `kTokenRva`). The relay adds, never takes.

## The request id

`DrawRequestId` is `ec_rules.h` `WatchUses`' mix: the tick in milliseconds times 2654435761, XOR the process id shifted left 16, XOR the counter's value, XOR the item's
index. A mix of 0 is drawn as 1 (ADR 0050 section 5 refuses 0). The server remembers the last 32 (peer, id) pairs, the client the last 32 (authority, id) pairs; an id
seen has no second effect and is a Debug record. Cat's ring was keyed by id alone; two clients that draw one id are two requests here.

## Frequency (ADR 0038)

`OnFrame` is meant to run once per frame from the frame dispatcher, which runs at most once per 8 ms (`docs/quest/combat/combat_host.md`, `kTickIntervalUs`): about 125 calls a second. A
server returns at once. A client does four atomic loads of the use counters, one clock read and four compares, and allocates and logs only when a counter moved (a use). That is read from the code,
not measured; the cutover that calls it measures the frame cost before it adds the call.

## Rates

Each type is meant to be bounded per (peer, type) (KNOWN-WRONG #2840: until it is, the running host counts the five types by the shared per-peer bound, below): 10 messages in 10 s (`kRatePerWindow`, `kRateWindowMs`; the host's `kCombatTypePerWindow` and `kCombatWindowMs`, tied by
`item_use_relay_binding_test.cpp`). The use rate itself is the tac mods' cooldowns, which were not read (ADR 0050 "What is not known"). KNOWN-WRONG #2840: the plugin ABI's listen carries no rate, so
the host registers the relay's five types with the shared per-peer bound (10 per peer in 10 s for every type together), not this per-type rate, until a listen can carry the combat rate.

## Records

All are `[NEVR.COMBAT] <event> role=<server|client> <key>=<value> ...` lines written by the edge from the records the core states
(`docs/quest/combat/combat_host.md`, "Records"); no line carries a body. `kind` is the message's name without `nevr_combat_`: `item_use`, `veil`, `point`, `teleport`,
`overcharge`. The edge also writes the `<kind> sent` and `<kind> received` lines (`combat_host.md`).

| Level | Event and fields | When |
|---|---|---|
| Info | `item_use relay installed types=5 bound=<n> pending=<n> failed=<n>` | once per `Install`: the counts of the five listens |
| Warning | `message refused kind peer bytes reason suppressed` | a message the relay refuses. `reason` is one of the codec's tokens (`empty`, `oversize`, `bad_body`, `missing_field`, `wrong_type`, `out_of_range`, `unknown_word`, `unknown_field`) or the rule's (`wrong_sender`, `not_for_server`, `not_for_client`); at most 10 in 10 s, the rest counted in the next one's `suppressed` |
| Debug | `message repeated kind peer bytes id` | an id already acted on: no second token, no second outcome |
| Warning | `message not sent kind peer id reason suppressed consequence` | a request or outcome that did not go: `reason` is `server_states_no_echocombat` (a client whose server does not state EchoCombat; its own token is still added), `no_authority` (no server peer yet), or the edge's status word (`not_ready`, `bad_argument`, `reserved_type`, `duplicate_type`, `send_failed`, `not_offered`); `peer` is 0 where no peer was chosen; at most 10 in 10 s |
| Debug | `item_use taken kind item id peer recipients server_token` | the server granted a request |
| Debug | `token added kind id peer` | a client took an outcome |
| Warning | `item_use call failed where reason` | an exception ended a message handler (`where=on_message`) or the frame call (`where=on_frame`); the call answers nothing and the frame goes on |

## Platform

The core and the rules are platform-free and build for the Quest from the same files. The Quest has no broadcaster binding (ADR 0050 "What is not known"), so the Quest runs
EchoCombat's datagrams (`src/quest/combat/ec.cpp`) until it has one.
