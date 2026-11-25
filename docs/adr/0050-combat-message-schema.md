---
# atwd read contract
read: whole
read_via: cat docs/adr/0050-combat-message-schema.md
audience: all
---

# ADR 0050: the combat message schema

Status: accepted. Nothing of it is built. It fixes the names, ids, fields, bounds, senders and rates of the messages
that replace EchoCombat's 16-byte datagrams, before the code that carries them (the combat component's codec, its PC
edge and its Quest edge, none of which is in the tree yet). It also records where a combat component's files live.
Builds on ADR 0039 (one owner per game behaviour) and ADR 0046 (combat is part of the Quest runtime).

## Read for this record

| Path | Lines (`wc -l`) | Read |
| --- | --- | --- |
| `src/runtime/compat/peer_message_rules.h` | 492 | whole |
| `src/runtime/compat/peer_dispatch_rules.h` | 116 | whole |
| `src/runtime/compat/peer_message.cpp` | 423 | whole |
| `sdk/include/nevr/broadcast.h` | 75 | whole |
| `docs/reference/plugin-broadcast.md` | 105 | whole |
| `src/runtime/patch/ec_rules.h` | 385 | whole |
| `git show 353a0217d750a1946b2ddbf9ac2641fe6f6ba49e:src/runtime/combat/match_control_rules.h` | 168 | whole |
| `src/runtime/patch/powerboost_rules.h` | 207 | whole |
| `src/runtime/combat/veilnet.cpp` | 2949 | the header comment, `Remember`, `Relay`, `VeilNet_DroneKilled`, `VeilNet_Medigun`, the RULES mailbox and its asks, `SessionPrivacy`, `MapSwitchEvent`, `RulesWord`, `ResetRules`, `Handle`, `ApplyMapSwitch`, `Tick`'s client loop |
| `src/runtime/combat/powerboost.cpp` | 2761 | `Hooked_Heal`, `LinkState`, `ConeFilter`, `SlotDamageable`, the signatures of `AddBuff`, `EndBuff`, `AddBoost` and `AddSelfDamage`, the MEDIGUN block (`SlotOfBubble`, `SendMedigun`, `OwnerOn`, the trigger's resend, `PowerBoost_MedigunRemote`) |
| `src/runtime/combat/rules_state.h`, `payload_speed_rules.h`, `git show 353a0217d750a1946b2ddbf9ac2641fe6f6ba49e:src/runtime/combat/veilnet_gate.h`, `match_type.h` | 116, 110, 138, 40 | the constants and functions cited below |
| `docs/standards/naming.md` | 273 | whole |
| `docs/adr/0046-combat-is-part-of-the-quest-runtime.md` | 140 | whole |
| `.claude/skills/nevr-combat-message/SKILL.md` | 93 | whole |

Every claim below about what the code does was read in these files at this record's commit. Nothing was run in a game.

## Requirement

EchoCombat's VeilNet carries its features between machines as 16-byte UDP datagrams on the game's own socket
(`nevr_ec::Packet` in `ec_rules.h`: two magics, a type byte and a 32-bit `id`). Twelve types ride it (`nevr_ec::Known`:
H A V P T O K M C L R G), and POWER BOOST carries three more kinds inside the game's own damage message, as negative
"marker" amounts (`nevr_powerboost::Decode` and its bands in `powerboost_rules.h`): 12 + 3 = 15 source kinds. They are
replaced by the fifteen typed messages of section 4, on the game's broadcaster, which is not one message per kind: 'H'
and 'A' are dropped, 'C' splits in two and 'R' is folded into the rules message (section 6). Before any of them is
coded, each needs one written definition: its name and id, who sends it to whom, its fields with types and bounds, its
size, how often it goes, what a receiver does with a value it cannot take, and the log record it leaves. A builder and a reviewer check the code against this record.

## Decision

### 1. The carrier

Every combat message is a typed message (`nevr_peer_message::EncodeTyped` and `DecodeTyped` in
`peer_message_rules.h`): a `gameservice.v1.Envelope` whose `unknown_message` arm holds the type id and the body bytes,
inside the game message NEVRProtobufMessageV1 (`kMessageSymbol`), sent on the net game's broadcaster with `dest = ~0`,
the reliable queue (`Send` in `peer_message.cpp`). A body is at most `kMaxTypedBodyBytes` (1007) bytes, the Envelope at
most `kMaxEnvelopeBytes` (1024); the arm costs `kTypedEnvelopeOverheadBytes` (17) for a body of 128 to 1007 bytes, and
the SDK's `nevr::kBroadcastMaxBody` is held equal to it by a `static_assert` in
`src/runtime/tests/peer_dispatch_rules_test.cpp`.

The combat core is one owner in `PeerDispatch` (`peer_dispatch_rules.h`) and registers each of the fifteen types; no
plugin can then take one (`kDuplicateType`), and none of them is a host-reserved type (`kReservedType`).

Cat's sender sends every datagram twice "against loss" (`Relay`, `VeilNet_Medigun`, `MapSwitchEvent`, `Tick`). A combat
message is sent once. INFERENCE: the reliable queue resends and orders what it carries, so a second copy adds nothing;
the basis is the header comment of `peer_message_rules.h` (#2365), not a measurement made here.

### 2. The body is JSON, through nlohmann

A body is one JSON object, written with `nlohmann::json::dump()` and read with `nlohmann::json::parse` in its
non-throwing form (as `Decode` in `peer_message_rules.h` reads the host's own capabilities, ping and pong). This holds
until nevr-proto has a combat arm; section 9 says how that arm replaces it. The reasons:

- AGENTS.md "No hand-built serialization": a packed integer written with shifts and masks is a format the code builds by
  hand, and a body built with the library cannot be malformed by its own values.
- The host's own messages already have JSON bodies, so the combat core adds no second codec.
- Size is not the constraint: the largest body below is 207 bytes against the 1007 bound.
- A field has a name in the body, the test and the log line, so a reviewer reads `pause` and not bits 3 and 4.

Every encoder's output is parsed in a test (AGENTS.md "Validate the output"): the test calls `nlohmann::json::parse` on
the body the encoder made and gets every field back, for each of the fifteen types.

### 3. The field rules every type shares

- **Types.** An integer field is a JSON integer with no sign and no fraction (nlohmann's `is_number_unsigned`, as
  `ReadSeq` checks `seq`). A flag is JSON `true` or `false`, never 0 or 1. A word is a JSON string from the field's
  listed set, lower case. `round_total_s` (section 5) is the one JSON number that may have a fraction.
- **Every field is required.** A body that lacks one is refused.
- **No other field.** A key the type does not list is refused. A type's body never changes meaning: a message whose
  fields change gets a new name, so a new id (the `nevr-combat-message` skill, section 1). There is no version field.
- **Refuse, never clamp.** A value outside its bound is refused, and nothing acts on the message. This departs from Cat's
  decoders where they map a value they cannot read onto a default: `match_control::Decode` reads a LOADOUTS of 3 as ALL
  and a PAUSE of 3 as off, `Parts` reads a bad round time as 0 and 0, and `Handle` drops a bad map index or rate step
  without a word. A sender that obeys this record never sends such a value, so a refused one is a defect in the sender or
  a sender that is not ours, and the Warning says so.
- **Refusal tokens.** The host's (`RefusalName`): `empty`, `oversize`, `undecodable`, `unexpected_message`,
  `unknown_type`, `bad_body` (`Refusal::kBadBody`; here, a body that is not a JSON object), `wrong_sender`,
  `not_for_server`. Added by the combat core for a body: `missing_field`, `wrong_type`, `out_of_range`,
  `unknown_word`, `unknown_field`. Added for direction and rules: `not_for_client` (a client-to-server type received by a client), `match_control_off`, `not_private`, `medigun_off`
  (section 4 says where each applies). `not_active` (an `overcharge_link` from a peer with no open use window, section 4 row 14)
  and `table_full` (an `overcharge_link` for a 65th distinct target of one peer, section 7's 64) are rule tokens of the same kind.
  Each token has its own test case.
- **Idempotent.** A receiver keeps the ids it has acted on (Cat's ring of 32, `nevr_ec::BasicState::FirstTime`, is the
  model), and a message whose id or sequence it has seen has no second effect. That is not a refusal: it is logged at
  Debug.
- **Who decides.** A client message is a request. The server decides from its own state and sends an outcome it
  encodes itself; it never forwards a client's body bytes.

### 4. The fifteen messages

Direction: C to S is client to server; S to all is the server to every peer of its match (`MatchView::peers`); S to
others is the same, without the peer whose request it answers (Cat's `Relay` skips `from`).

Admission is the host's `Admit` first: a client takes a message only from its authority peer, the server only from a
peer in its match. Then the combat core refuses the wrong direction: a server that receives an S-to-clients type
answers `not_for_server`, a client that receives a C-to-S type answers `not_for_client`.

| # | Name | CSymbol64 | Replaces | Direction | Sender rule | Largest body (bytes) |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `nevr_combat_item_use` | `0x901a325648d9e307` | 'V' 'P' 'T' 'O', up | C to S | a client in the match, once its server states EchoCombat (`gate::SendAllowed`, `nevr_server_features`) | 37 |
| 2 | `nevr_combat_veil` | `0xc20415287cb531f8` | 'V', relayed | S to others | the server, for an item use it took | 17 |
| 3 | `nevr_combat_point` | `0x287dd9a66033b320` | 'P', relayed | S to others | as #2 | 17 |
| 4 | `nevr_combat_teleport` | `0x8d0b3b5e67c3e216` | 'T', relayed | S to others | as #2 | 17 |
| 5 | `nevr_combat_overcharge` | `0x4dc76acdb0cd3281` | 'O', relayed | S to others | as #2 | 17 |
| 6 | `nevr_combat_drone_killed` | `0x183e8372dfe2e8be` | 'K' | S to all | the server, when a drone's health runs out (`VeilNet_DroneKilled`) | 28 |
| 7 | `nevr_combat_medigun_beam` | `0xb18c5cafeb0d9eb9` | 'M', up | C to S | a client holding MEDIGUN; the server takes it only with `combat.medigun` on (`g_medigun_on_server`), else `medigun_off` | 34 |
| 8 | `nevr_combat_medigun_state` | `0xd5200f5b944bddef` | 'M', relayed | S to others | the server, for a beam message it took; a client acts on it only while its server states MEDIGUN (`MedigunAllowedNow`) | 34 |
| 9 | `nevr_combat_rules_ask` | `0x908a2fa7953c8a85` | 'C' with a RULES or PAUSE ask | C to S | a client; the server takes it only with `combat.match_control` on (`g_match_control`), else `match_control_off`, and only in a private match (`SessionPrivacy`), else `not_private` | 38 |
| 10 | `nevr_combat_map_ask` | `0x15a7a0fd4fc56f13` | 'C' with `WANT_MAP` | C to S | as #9 | 9 |
| 11 | `nevr_combat_rules` | `0x287dd9a47a36b827` | 'G' and 'R' | S to all on a change; S to one peer when the server greets it | the server | 207 |
| 12 | `nevr_combat_map_switch` | `0x17b66ee6ea9eab66` | 'L' | S to all | the server, for a map ask it took | 9 |
| 13 | `nevr_combat_overcharge_use` | `0xca2d2426e40a287f` | the use marker, `[1e6, 2e6)` (+ rez) | C to S | a client whose player used POWER BOOST | 69 |
| 14 | `nevr_combat_overcharge_link` | `0x5b85e5a2088ca66f` | the link marker, `[2e6, 3e6)` (+ rez) | C to S | a client with a POWER BOOST use of its own within `kUseWindowMs`; the server refuses with `not_active` when the peer has no open use window and `table_full` for a 65th distinct target | 69 |
| 15 | `nevr_combat_overcharge_unlink` | `0x4d8806230b155c81` | the unlink marker, `[6e6, 7e6)` | C to S | as #14 | 25 |

Each id is `EchoVR::CSymbol64Hash` of the name, recomputed for this record with the repository's Go hash
(`tools/internal/csymbol`), which gives `0x2fda8a9b57734284` for `medigun` and `0xe32dc7c9da8051a4` for `scout`, the
`MEDIGUN` and `SCOUT` constants of `powerboost.cpp`. The fifteen are distinct and none equals `kCapabilitiesType`,
`kPingType` or `kPongType`. The largest body is the compact `dump()` of the longest value of each field (the largest
integer, the longest word, `false` for a flag, and for `round_total_s` a 32-bit float whose shortest text is 22
characters, such as `1.1210387714598537e-44`), measured with Python's `json.dumps` with nlohmann's separators.
INFERENCE: nlohmann writes the same text; the codec's round-trip test measures it.

### 5. The fields

`id` (#1 to #5) is the request id the client draws (`nevr_ec::WatchUses`: tick, process id, use count and kind mixed).
It is 1 to 4294967295: Cat's ring is zero-filled, so an id of 0 is never "first" and has no effect (`FirstTime`).

| Message | Key | Type | Bound | Source |
| --- | --- | --- | --- | --- |
| `item_use` | `item` | word | `veil`, `point`, `teleport`, `overcharge` | the carried types, `nevr_ec::Carried` ("VPTO") |
| `item_use` | `id` | integer | 1 to 4294967295 | `WatchUses`, `FirstTime` |
| `veil`, `point`, `teleport`, `overcharge` | `id` | integer | 1 to 4294967295; the id of the `item_use` it answers | `Handle`'s relay of a carried type |
| `drone_killed` | `kill` | integer | 0 to 65535: the server's kill count, low 16 bits | `VeilNet_DroneKilled` (`g_kills << 16`) |
| `drone_killed` | `drone` | integer | 0 to 65535: the drone's damageable index | `VeilNet_DroneKilled` (`index & 0xffff`), `ClientResult::drone` |
| `medigun_beam`, `medigun_state` | `slot` | integer | 0 to 15: the beam owner's heal-bubble slot | `SlotOfBubble` (16 slots), `g_local_slot` |
| `medigun_beam`, `medigun_state` | `on` | flag | | `SendMedigun` (bit 16 of Cat's id) |
| `medigun_beam`, `medigun_state` | `seq` | integer | 0 to 32767 | `SendMedigun` (`g_seq & 0x7fff`, bits 17 to 31) |
| `rules_ask` | `rule` | word | `loadout`, `series10_only`, `rate`, `pause` | `Tick`'s ask: `WANT_CHASSIS`, `WANT_RATE`, `WANT_PAUSE`, else a LOADOUTS value |
| `rules_ask` (`rule` `loadout`) | `loadout` | word | `all`, `classic`, `new` | `kLoadoutAll`, `kLoadoutClassic`, `kLoadoutNew` |
| `rules_ask` (`rule` `series10_only`, `pause`) | `on` | flag | | bit 0 of the ask (`WANT_CHASSIS`, `WANT_PAUSE`) |
| `rules_ask` (`rule` `rate`) | `quarters` | integer | 1 to 10, the steps of `kRateSteps` | `RateStep`, `Handle`'s check against `kRateSteps` |
| `map_ask`, `map_switch` | `map` | integer | 0 to 3, below `kMapCount`: DYSON, COMBUSTION, FISSION, SURGE (`kMapNames`) | `MapIndexValid`, `WANT_MAP` |
| `rules` | see the next table | | | `match_control::RulesWord`, `kRoundTotal` |
| `overcharge_use` | `damageable` | integer | 0 to 4294967294: the sender's own player's damageable handle (slot index in the low 16 bits, its generation above), the one the use marker is a heal of; 4294967295 is refused (`out_of_range`) | `Hooked_Heal` (`g_self_index = index & 0xffff`), `SlotDamageable` |
| `overcharge_link`, `overcharge_unlink` | `damageable` | integer | 0 to 4294967294: the TARGET's damageable handle, the teammate the cone linked or let go; 4294967295 is refused (`out_of_range`) | `ConeFilter`, `LinkState(dcs, index, linked)` |
| `overcharge_use` | `dr_permille` | integer | 0 to 999 | `Marker::drPermille` (`v / 1000`, `v` at most `kValueMax`) |
| `overcharge_use` | `seconds` | integer | 0 to 999 | `Marker::seconds` (`v % 1000`) |
| `overcharge_link` | `dr_permille` | integer | 0 to 999 | `UseState::drPermille`, `LinkMarker` |
| `overcharge_link` | `seconds` | integer | 1 to 999: the use's seconds left | `LeftSeconds` (at least 1) |
| `overcharge_use`, `overcharge_link` | `rez` | flag | | the rez flag, `kRezFlag` |

`damageable` 4294967295 is `~0`, the value `SlotDamageable` returns for "no player in that slot": a message about no
damageable has nothing to act on, so it is refused rather than taken as a no-op. The whole handle is carried because
Cat's server uses both forms: `AddBuff` and `EndBuff` take the slot index (`(uint16_t)index`), `AddBoost` and
`AddSelfDamage` the 32-bit handle.

A `rules_ask` carries `rule` and exactly the one value key its rule names; any other key is `unknown_field`. A value is
absolute, never a step: the client turns a podium's up or down into the target with `RateStep`, as `Tick` does, so a
repeated ask has no second effect. The server applies a `rate` ask to POINT RATE, or to PAYLOAD SPEED on a payload map
(`Handle`: `g_payload_map ? g_pspeed : g_rate`). The PAUSE rules are `Handle`'s: on from running or resuming, off only
from on, into the resume countdown (`RESUME_MS`), and on a payload map an ask to pause waits for a checkpoint
(`payload_speed::PauseWaitsForCheckpoint`). A map ask while a switch is under way has no effect, as in `Handle`
(`g_map_want`, `g_map_announce`, `g_map_leaving`).

`rules` is the server's whole match-control state, one key per field of Cat's 'G' word (`match_control::Pack` and
`Decode`) plus the round time Cat sent as 'R'. Cat's bit layout, as named fields:

| Key | Type | Bound | Cat's 'G' bits | Source |
| --- | --- | --- | --- | --- |
| `loadout` | word | `all`, `classic`, `new` | 0 to 1 | `kLoadoutMask`; Cat reads 3 as ALL, this record refuses it |
| `series10_only` | flag | | 2 | `kChassisShift` |
| `pause` | word | `off`, `on`, `resuming` | 3 to 4 | `kPauseShift`, `kPauseMask`, `rules::Pause`; Cat reads 3 as off, this record refuses it |
| `payload_map` | flag | | 5 | `payload_speed::kMapShift` |
| `driving_to_checkpoint` | flag | | 6 | `kSkipShift` (`RulesWord::skipping`) |
| `pause_queued` | flag | | 7 | `kPauseQueuedShift` |
| `point_rate` | integer | 1 to 10 (quarters) | 8 to 15 | `kRateShift`; the server holds a `kRateSteps` value, `rules::kRateDefault` after `ResetRules` |
| `payload_speed` | integer | 1 to 10 (quarters) | 16 to 23 | `payload_speed::kSpeedShift`; as `point_rate` |
| `round_total_s` | number | finite, 0 to `kMaxRoundSeconds` (1.0e6), and exactly a 32-bit float | Cat's 'R' `id`, the float's bits | `rules::kRoundTotal`, `match_control::Parts` |

Bits 24 and 25 (`kCheckpointShift`, the checkpoint used) are not carried: no server packs them (`Pack`'s comment, and
`RulesWord` in `veilnet.cpp`), and the CHECKPOINT USED row they served was dropped (`Tick` skips a `WANT_CHECKPOINT` ask).
`match_control::Apply` decodes Cat's word into a `RulesWord` and writes its `checkpoint` into the mailbox's checkpoint
byte (`rules::kCheckpointShown`). A client applying `rules` fills a `RulesWord` with `checkpoint` at its default, 0, so
that byte is written 0, as it is today from a word in which no server sets bits 24 and 25.

`round_total_s` is the RULES page's T, POINT UNLOCK in minutes times 60 plus CAPTURE TIME in seconds; 0 is unset, the
map's own (the comment above `g_rules_total`). The server writes the float's value; a receiver converts the number to a
float and refuses one that does not convert back to the same number. A client applies the message as Cat's client
applies 'G' and 'R' (`match_control::Apply`, `ApplyRoundTotal`).

### 6. What is not carried

- **'H' hello and 'A' answer** are dropped. The server's greeting is the host's `nevr_peer_capabilities`
  (`GreetBook`, `GearFromFeatures`): its `gear` list carries what 'A' carried, MEDIGUN included (`medigun`, from the
  `echocombat_medigun` feature), and the client already follows its server's lobby settings, not 'A' (#2333). The hello's
  other two jobs go too: the server's peers are its match (`MatchView::peers`), not the clients `Remember` heard, and the
  rules a hello's answer carried are sent as `rules` (section 7).
- **'C' splits in two**: `rules_ask` (#9) and `map_ask` (#10). Cat told them apart by the top nibble of `id`
  (`WANT_KIND_MASK`); here each is its own type, so the server's rule for each is stated once.
- **'R' is folded into `rules`** (#11) rather than given its own message. Cat sent it only beside 'G' in the answer to a
  hello (`Handle`); both are server state the client copies into the RULES mailbox, and one message keeps them one
  snapshot.
- **The marker encoding.** POWER BOOST's use, link and unlink ride today inside the game's DamageDealt message as a
  negative amount the server turns into a heal (`Hooked_Heal`, `LinkState`; `powerboost.cpp` sends `-amount` through
  `SendDamageDealt`). FACT (read in code): the receiver tells a marker from a heal by float bands, rounds, and declines a
  value whose rounding leaves its band (`kDeclined`; the header of `powerboost_rules.h` shows how a misread marker ends
  the immunity it was meant to give). The new messages carry `dr_permille`, `seconds`, `rez` and the damageable as typed
  fields, so no band, rounding or decline rule carries over, and the game's damage message carries only damage.

### 7. How often, and the host's bound

| Message | When it is sent |
| --- | --- |
| `item_use` | once per local use (`WatchUses`, at most 4 per pass of a loop that sleeps 10 ms); the real rate is the tac mods' cooldowns, not read |
| `veil`, `point`, `teleport`, `overcharge` | once per `item_use` the server took, to each other peer |
| `drone_killed` | once per drone death on the server |
| `medigun_beam` | on each beam on and off, and once per 1000 ms while on (the trigger's resend); a beam unheard for 2500 ms ends (`OwnerOn`) |
| `medigun_state` | once per `medigun_beam` the server took, to each other peer |
| `rules_ask` | once per podium press (the mailbox's request count changes) |
| `map_ask` | at most once per 1500 ms (`MapSwitchEvent`) |
| `rules` | on each change of the server's state (a taken ask, a PAUSE step such as the end of `RESUME_MS`, a payload-map change, a new session's `ResetRules`) and once to each peer the server greets (`GreetBook`) |
| `map_switch` | once per switch (`g_map_announce` is cleared after one send) |
| `overcharge_use` | once per POWER BOOST use |
| `overcharge_link`, `overcharge_unlink` | when a target's linked state flips, at most once per `kLinkMinMs` (250 ms) per target, only within `kUseWindowMs` (30 s) of the client's own use (`ConeDecide`, `LinkMarker`); the targets are those of `ConeTable`, `kBubbles` (8) bubbles of `kLinksPerBubble` (8) each, 64 in all, and `ConeFilter` fills it for every POWER BOOST bubble the client's game checks, not only the client's own |

The host's bound is `AcceptLimiter`: at most `kAcceptPerWindow` (10) messages per peer in `kAcceptWindowMs` (10 s), for
every kind together; the rest are dropped, not acted on, and counted in the next taken line's `dropped_before`
(`Take` in `peer_message.cpp`). FACT (read in code): in this tree it bounds only the host's own kinds; no code takes a
typed message off the broadcaster yet (`DecodeTyped` and `PeerDispatch::Deliver` are called only by
`src/runtime/tests/peer_dispatch_rules_test.cpp`).

The link arithmetic, from the code: `ConeDecide` sends only when a target's sent state differs from its linked state and
`kLinkMinMs` has passed, so one target sends at most 10 s / 250 ms = 40 messages in 10 s, and because each send flips
the sent state they alternate: at most 20 links and 20 unlinks. With the table's 64 targets a client may send up to
64 x 20 = 1280 `overcharge_link` and 1280 `overcharge_unlink` in 10 s, 2560 together.

That bound cannot carry these messages as one count per peer: one MEDIGUN beam alone sends 10 messages in 10 s, a
POWER BOOST user may send the link traffic above, and a client hears every outcome of every other player from one peer,
its server. So this record decides, for the platform half that takes typed messages:

- On the server, a combat type is bounded per (peer, type), not per peer. The bound is the host's 10 per 10 s, except
  `medigun_beam`, 20 per 10 s (10 resends at one per 1000 ms, plus 10 for its edges, which no constant bounds), and
  `overcharge_link` and `overcharge_unlink`, 1280 per 10 s each (64 targets x 20, above). A message past its bound is
  dropped and counted, as `AcceptLimiter` does.
- The combat core's per-(peer, type) limiter is the only rate bound a combat type meets. The host's per-peer
  `AcceptLimiter` is not applied to a combat type first: if the platform half took a typed message through `Take`'s
  sequence, the host's 10 per peer would drop the eleventh message of any kind from that peer, and every bound above 10
  would be dead text. So the typed accept bound for combat types is replaced by the core's, and the host's per-peer
  bound stays as it is for the host's own kinds and for plugin types. Raising the host's typed bound instead is rejected:
  it would loosen the bound for every plugin type too, and one count per peer cannot hold a different bound per type.
- On a client, a combat message from its authority peer is not dropped for rate: the server is the authority, and an
  outcome or a state it drops is lost to the player. Only the log lines are bounded (section 8).

### 8. The records

Under `[NEVR.COMBAT]` (the tag exists; this record adds none). Every line carries `kind` (the message's name without
`nevr_combat_`), `role`, `peer` and `bytes`, and never the body, only its validated fields (`docs/standards/logging.md`
Rule 4):

- one Info `<kind> sent` and one Info `<kind> received` per message, with its fields, at most 10 per (peer, kind) in
  10 s; the lines past that are counted in the next one's `unlogged_before`. A `medigun_beam` or `medigun_state` that
  repeats an owner's state (a resend while on) is Debug;
- one Warning `message refused` per refusal, with `reason` (section 3's tokens), at most 10 in 10 s, the rest counted in
  the next one's `suppressed`, as the host's `RefusalLimiter` does;
- a message with no second effect (an id or sequence already seen) is Debug.

The change that writes them adds them to the component's doc (section 10), and a test reads each line the code wrote.

### 9. A later protobuf arm

When nevr-proto has a combat arm, it replaces the JSON body. The name and the type id of each message stay: the id is
what the dispatch table keys on, what the logs show as `kind`, and what an older build refuses as `unknown_type`. Each
JSON key becomes one protobuf field of the same name, with the same bound and the same refusal tokens, and the decoder
refuses a field it does not know as the JSON decoder refuses a key (`unknown_field`). A field number is never reused.
How long a build takes both arms is that change's decision, not this record's.

### 10. Where a combat component's files live

naming.md places a component whose core runs on both platforms in its own directory under `src/`, named for it
(`src/cdn/`). It states no rule for a directory that groups several components of one area, nor for a component's own
sub-directories. This record decides both, for the combat components the port builds. That places them differently
from naming.md's own-directory form; naming.md is not changed by this record:

- A **directory** under `src/combat/` groups the components of one area, named for the area, in lower case with `_`
  (`src/combat/drone/` groups the drone components, `drone_kill` and `drone_muzzle` among them; `medigun/` and
  `overcharge/` are the medigun and overcharge areas).
- A **component** is a stem: its name is the file stem without its role suffix, and is named by naming.md "The name".
  `drone_kill_targets.h` is the `drone_kill` component's pins; `drone_muzzle_targets.h` is `drone_muzzle`'s.
- A component has at most one `<component>_rules.h`, the decisions, the message codec among them (encode, decode, the
  field bounds and `Admit`-style checks are pure, as `peer_message_rules.h` holds the host's codec), and at most one
  `<component>_targets.h`, the game's addresses it hooks or reads (naming.md "File roles"). The unsuffixed
  `<component>.h` and `<component>.cpp` hold the core that is not a pure rule; the PC edge is `<component>_windows.cpp`
  and the Quest edge `<component>_posix.cpp`. The codec has no file of its own: `codec` is not a role suffix, so a
  `<component>_codec.h` would be read as a second name.
- The tests of a directory are in its `tests/` (`src/combat/drone/tests/`): one `<stem>_test.cpp` per file under test,
  with its CMake fragment `<stem>_test.cmake` beside it. `<stem>` is the stem of the file the test runs, role suffix
  included: `drone_kill_targets_test.cpp` tests `drone_kill_targets.h`. The test of a component's `<component>_rules.h`
  is `<component>_rules_test.cpp`, the name naming.md "The name" gives the shared rules header's test; the two
  statements agree because the stem of that file is `<component>_rules`. `src/combat/CMakeLists.txt` picks up every
  fragment matching `*/tests/*.cmake` and `tests/*.cmake`, so a new test touches no shared CMake file.
- Each directory has one test-map file pair, `tools/test_map/components/src~combat~<dir>.jsonl` and
  `src~combat~<dir>~tests.jsonl` for its tests, as AGENTS.md "Builds" names the map's files. The components of one
  directory share its pair, so a branch that adds a component to a directory edits that directory's two files.
- The shared infrastructure of the combat area is no component. `combat_host.h` and `combat_messages.h` live directly
  under `src/combat/`, and their tests, `combat_host_test.cpp` and `combat_messages_test.cpp` with the fake
  `combat_host_fake.h`, live in `src/combat/tests/`, with the test-map files `src~combat.jsonl` and
  `src~combat~tests.jsonl`. No component lives there. The glob in `src/combat/CMakeLists.txt` picks up the fragments of
  both places.
- A component's log records are documented in `docs/quest/combat/<component>.md`, the doc naming.md gives a combat
  component on both platforms.
- A **proven reconstruction body** (a game function rewritten from the disassembly and graded ACCEPT by the equivalence
  check) lives in the directory of the component it serves, `src/combat/<dir>/<stem>.cpp`, beside that component's
  targets header and its tests. Its only source is the proven copy in nevr-giveyouup. Its header names the nevr-giveyouup
  commit and the grade; where the body is kept byte for byte and its header cannot take that line, the header of its
  test names them instead. No proven body lives anywhere else in nevr-runtime, and an unproven reconstruction is not
  kept in this repository.
- Shared infrastructure that more than one body includes, such as the reconstruction prelude `pipeline_prelude.h`, lives
  directly under `src/combat/`, not in a component directory, and a test reaches it through its include path.

Checked against naming.md: the stems keep the component's name plus at most one listed role suffix; `<stem>_test.cpp`
and `<stem>_test.cmake` share a stem and differ only in extension, which naming.md counts as one name; no stem carries a
platform word after its first; the directory names are lower case with `_` (N-DIRS). The component that owns the fifteen
messages is named by the change that writes their codec.

**Linking an imported body into the PC runtime.** An imported body is compiled into `nevr_runtime` only through a PC binding
translation unit under `src/runtime/combat/`. The binding includes, at global scope and in this order, the standard headers
the body needs and `combat/pipeline_prelude.h`; then it includes the body's source inside a namespace named for that one body:

```cpp
#include <cstdint>
#include <cstddef>
#include "combat/pipeline_prelude.h"
namespace binding_heal_bubble_update {
#include "combat/medigun/cr15_net_heal_bubble_cs_update.cpp"
// the body's externs, defined here, in the same namespace
}
```

The prelude is `#pragma once` and defines its typedefs and helpers at global scope. Included inside a body's namespace, it would
reach only the first body that pulled it in, so the binding includes it before any namespace opens; a body's own quoted include
of it then does nothing. The GetWeaponSlot body quotes it at its top. The binding's target puts `src/combat` on its include path
for that quoted include.

The namespace gives the body's qualified names (`NRadEngine::SCompactPoolHandle`, `NRadEngine::NRadGame::CR15NetGame` and the
rest) an enclosing namespace of its own. Two bodies can define one name with two layouts: the GetWeaponSlot body's
`SCompactPoolHandle` is one `uint64_t` and the heal bubble body's is a `uint16_t` index and a `uint16_t` generation. Included
without the wrappers, the second body is a redefinition and the build fails. `src/combat/tests/body_coexistence_test.cpp`
compiles both bodies this way in one translation unit and runs them in one binary: its cases pin the two handle sizes, one call
of the GetWeaponSlot getter, and one parameter update of the heal bubble body. A binding defines the body's out-of-line members,
and the functions and data the body declares and does not define, inside the same namespace. It holds the PC adapter from the
hooked game function's real shape to the body's signature. The body's text is kept byte for byte; the binding edits none of it.

The runtime links one translation unit per body, so the hazard that matters across units is a shared symbol. A distinct
namespace gives a body's types, functions, vtables and weak symbols distinct mangled names, so two binding translation units
define no symbol in common. The namespace name is unique per body across the whole runtime.

No other target includes a body. `nevr_combat` stays free of bodies, a body is in no library, and a binding translation unit is
the only file that includes one. A binding is `src/runtime/combat/bindings/<stem>.cpp` with a fragment `<stem>.cmake` beside it, and is
listed nowhere else: the fragment calls `nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/<stem>.cpp" [COMPILE_OPTIONS <opt>...])`
(`cmake/NevrRuntimeBindings.cmake`), which adds the source to `nevr_runtime` and sets, on that source only, `SKIP_PRECOMPILE_HEADERS`,
`src/combat` on its include path and the fragment's own flags, with no runtime header that brings the Windows SDK header windows.h into the body's scope.
`src/runtime/CMakeLists.txt` picks the directory up (`CONFIGURE_DEPENDS`) and stops the configure when a fragment registers nothing or a
source outside the directory, or a `.cpp` there has no fragment, so a new binding touches no shared CMake file.

This paragraph calls both bodies imported. The bullet above keeps the word "proven" for a body graded ACCEPT; the heal bubble
body carries the grade REVIEW in its own header (`src/combat/medigun/cr15_net_heal_bubble_cs_update.cpp`), and is not called proven.

**Call shapes the adapter accounts for.** The binding's adapter accounts for two differences between the bodies and the PC
binary, and the body's text is not changed to do it:

- The heal bubble body tests its component's validity through the vtable slot `0x1d0` (`Valid()` in the body). That is the
  Quest slot. The PC binary calls the same virtual `IsComponentValid` at slot `0x1c8` (`src/combat/medigun/heal_bubble_update_targets.h`).
  This record does not settle how the adapter makes the body's read reach slot `0x1c8`; it is the first question of the heal bubble binding.
- The GetWeaponSlot body returns the slot as its value, which is the Quest shape. The PC function takes its output by pointer
  (the handle in `r8`, the output in `rdx`) and returns that pointer in `rax` (`src/combat/medigun/medigun_targets.h`);
  `src/runtime/combat/powerboost.cpp` calls it as `Real_Slot(cs, out, handle)`.

**Detours already present.** `src/runtime/combat/powerboost.cpp` already detours both targets: GetWeaponSlot at `SLOT_RVA`
(`0xcea200`) and the heal bubble update at `BUBBLE_UPDATE_RVA` (`0xd66310`). A binding for either body sits behind that detour
and adds no detour of its own, because one owner holds each hooked function (ADR 0039).

A binding that calls the body in place of `Real_Slot` or `Real_BubbleUpdate` replaces the original of a per-frame function. That
is a full replacement under ADR 0038: it needs an ADR 0038 measurement recorded before it ships. The binding task owns that measurement.

## Alternatives

- **A fixed binary layout like Cat's 16 bytes.** Small, and the receiver already knows it. Rejected: it is a format
  built by hand with shifts and masks (AGENTS.md "No hand-built serialization"), its 32-bit `id` packs several fields
  into one word (the rules word, the MEDIGUN id, the kill id) so a bad field cannot be refused on its own, and its size
  buys nothing under a 1007-byte bound.
- **The protobuf arm now.** The final form, and no second codec later. Rejected for this release: nevr-proto has no
  combat arm, the change is in another repository, and it would hold the PC combat codec and its edge behind that
  change. Section 9 keeps the ids and fields so that arm replaces the JSON body without a rename.
- **The packed rules word inside JSON** (`{"word": n}`). Faithful to Cat. Rejected: the bits stay opaque and a bad
  LOADOUTS or PAUSE value still reads as a default instead of being refused.
- **`round_time` as its own message.** One message per Cat type. Rejected: 'R' and 'G' were always sent together, both
  are the server's state for one mailbox, and two messages would let a client hold one without the other.
- **A version field `v`.** Rejected: a type's body never changes meaning (a changed body gets a new name), so a version
  inside the body has nothing to tell apart.
- **Ignore unknown keys,** so a sender may add a field. Rejected for the same reason, and because a refused key shows a
  sender's mistake where an ignored one hides it.
- **The host's bound as it is, per peer.** No change to the host. Rejected: section 7's arithmetic drops MEDIGUN and
  POWER BOOST link messages in ordinary play.
- **Keep 'H' and 'A'.** Rejected: capabilities and the lobby settings carry what they carried, and the match's peer list
  replaces the hello's record of who to send to.
- **Keep the markers in the damage message.** No new message. Rejected: the band and rounding rules are the source of
  the declined-marker trap in `powerboost_rules.h`, and a client-chosen negative damage is a request the server cannot
  tell from damage.

## Consequences

- The combat core registers fifteen types under one owner; a plugin that tries one gets `NEVR_BROADCAST_DUPLICATE_TYPE`.
- A build that does not know these types, and has the host's listener, refuses each one as `unknown_type`, with a
  bounded Warning (`Take` and `Refuse` in `peer_message.cpp`), and does nothing with it.
- A machine that speaks only Cat's datagrams and one that speaks these messages do not understand each other. The
  comment in `Handle` says Cat's 'A' reaches a client only once the sendto and recvfrom hooks see the game's datagrams
  (#2334); whether any datagram reaches a handler today was not checked here.
- The platform half that takes typed messages must bound combat types per (peer, type) with the bounds of section 7,
  must not put them through the host's per-peer `AcceptLimiter` first, and must not rate-drop a client's messages from
  its authority peer.
- Two texts state the host's per-peer bound as the bound for every typed message: the `nevr-combat-message` skill
  (section 4, "How often", and section 7's rate test, the eleventh message from one peer) and
  `docs/reference/plugin-broadcast.md` ("It also bounds the rate per peer"). They stay as they are in this record and
  change with the code that takes typed messages off the broadcaster and applies section 7's decision.
- `kRateSteps` and the rules ask's words move from `veilnet.cpp` into the component's `<component>_rules.h`, since the
  decoder checks `quarters` against them.
- The checkpoint bits (24 and 25 of Cat's word) leave the wire.
- The records of section 8 are added to the component's doc (section 10), not to the `[NEVR.COMBAT]` row of
  `docs/standards/logging.md`, in the change that writes them.

## What is not known

- Nothing here was run in a game. Cat's rules are read from the code at this record's commit; every behaviour stated is
  what that code does, not what was observed.
- HYPOTHESIS: the broadcaster's reliable queue delivers each message once and in order, so a single send replaces Cat's
  two. The basis is the header comment of `peer_message_rules.h` (#2365); no measurement was made here.
- No code takes a typed message off the broadcaster in this tree, so the admission, the direction checks and the bounds
  of section 7 are requirements on code not yet written.
- The Quest has no broadcaster binding (`peer_message_targets.h`: its values are recorded, not built), and the Envelope
  needs protobuf, which the Quest build does not link. The schema is the same on both platforms; when the Quest can send
  it is the Quest edge's question.
- The rate of `item_use`, `rules_ask` and `overcharge_use` in play: no constant bounds them at the sender, and the tac
  mods' cooldowns were not read. Whether 10 per 10 s fits a real match is not shown.
- How often a MEDIGUN beam turns on and off: no constant bounds its edges; section 7's 10 is a choice.
- Whether 1280 per 10 s per link type holds: `ConeTable::For` gives a bubble unseen for `kBubbleReuseMs` a fresh entry
  whose targets start unsent, so a churn of bubbles can send more than the steady-state arithmetic of section 7; how much
  more was not worked out. Whether a client should send links for bubbles that are not its own (`ConeFilter` does) is
  the sender's question, not this schema's.
- Whether the server can check that a `medigun_beam`'s `slot` or an `overcharge_*`'s `damageable` belongs to the
  sender, and whether it checks `dr_permille` and `seconds` against its own POWER BOOST settings instead of taking the
  client's. Cat's server takes them from the marker (`Hooked_Heal`).
- INFERENCE: `damageable` names a damageable of the player component system that the marker's heal and `LinkState`'s
  `dcs` act on, from the names in `powerboost.cpp`; how the game's DamageDealt serialises that damageable was not read.
- Whether the server has a source of its own for "an item was used"; it relays the client's request as Cat's does
  (`Handle`).
- INFERENCE: nlohmann prints the same body text as the Python measure of section 4's sizes.
