---
# atwd read contract
read: whole
read_via: cat docs/adr/0050-combat-message-schema.md
audience: all
areas: [quest-combat, pc-combat]
summary: Fifteen typed message ids and their PC registration are built; the Quest edge and the datagram replacement are not.
---

# ADR 0050: the combat message schema

Status: accepted; partly built. Built: the fifteen message ids (`src/combat/combat_messages.h:19-35`), their host registration (`WindowsHost::Listen`, `src/combat/combat_host_windows.cpp:220-235`), codec rules under `src/combat/<area>/` (drone, item_use, match_control, medigun, overcharge), the component layout of section 10 (`src/combat/`, with 29 bindings in `src/runtime/combat/bindings/`: 29 `.cpp` units, each with its `.cmake` fragment, and 7 shared headers, 65 files), and the dedupe identity of section 3 in the item-use core and, equivalently, the drone-killed ledger. Not built: the Quest edge (no broadcaster binding under `src/quest/`), the replacement of EchoCombat's datagrams on the Quest (`SendPacket` in `src/quest/combat/ec.cpp` still sends them; the PC sends none, since commit 9bf548e52 deleted its datagram transport, `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, and `src/runtime/combat/combat.cpp` logs `sendto_recvfrom_hooks_not_installed`), and the pair identity in the Quest's legacy VeilNet datagram ring (section 3). Fixes the names, ids, fields, bounds, senders and rates of the messages that replace EchoCombat's 16-byte datagrams, before the code that carries them (the combat codec, its PC edge, its Quest edge), and where a combat component's files live. Builds on ADR 0039 (one owner per game behaviour) and ADR 0046 (combat is part of the Quest runtime).

Claims about code were read in the source at this record's commit; nothing was run in a game.

EchoCombat's VeilNet carries 12 kinds as 16-byte UDP datagrams on the game's own socket (on the Quest, `src/quest/combat/ec.cpp`; the PC's transport is deleted) (`nevr_ec::Packet`, `nevr_ec::Known`: H A V P T O K M C L R G), and POWER BOOST carries 3 more as negative marker amounts inside the game's damage message (`nevr_powerboost::Decode`): 15 source kinds, replaced by 15 typed messages. Each needs one written definition before it is coded: name and id, sender and receiver, fields with types and bounds, size, rate, what a receiver does with a value it cannot take, and the log record it leaves. A builder and a reviewer check the code against this record.

## Decision

### 1. The carrier

Every combat message is a typed message (`nevr_peer_message::EncodeTyped`/`DecodeTyped`, `peer_message_rules.h`): a `gameservice.v1.Envelope` whose `unknown_message` arm holds the type id and the body bytes, inside the game message NEVRProtobufMessageV1 (`kMessageSymbol`), sent on the net game's broadcaster with `dest = ~0` on the reliable queue. Body at most `kMaxTypedBodyBytes` (1007) bytes, Envelope at most `kMaxEnvelopeBytes` (1024); the arm costs `kTypedEnvelopeOverheadBytes` (17) for a body of 128 to 1007 bytes, and the SDK's `nevr::kBroadcastMaxBody` is held equal to it by a `static_assert` in `src/runtime/tests/peer_dispatch_rules_test.cpp`.

The combat core is one owner in `PeerDispatch` (`peer_dispatch_rules.h`, ADR 0039) and registers each of the fifteen types; no plugin can then take one (`kDuplicateType`), and none is a host-reserved type (`kReservedType`).

A combat message is sent once, not twice as Cat's sender does 'against loss' (`Relay`, `VeilNet_Medigun`, `MapSwitchEvent`, `Tick`). INFERENCE: the reliable queue resends and orders what it carries, so a second copy adds nothing; basis is the header comment of `peer_message_rules.h` (#2365), not a measurement.

### 2. The body is JSON, through nlohmann

A body is one JSON object, written with `nlohmann::json::dump()` and read with non-throwing `nlohmann::json::parse` (as `Decode` in `peer_message_rules.h` reads the host's own messages), until nevr-proto has a combat arm (section 9). Reasons: AGENTS.md 'No hand-built serialization' (a body built with the library cannot be malformed by its own values); the host's own messages already have JSON bodies, so no second codec; size is not the constraint (largest body 207 bytes against 1007); a field has a name in the body, the test and the log line.

Acceptance: for each of the fifteen types a test calls `nlohmann::json::parse` on the encoder's output and gets every field back (AGENTS.md 'Validate the output').

### 3. The field rules every type shares

Field rules every type shares. Integer: JSON integer, unsigned, no fraction (`is_number_unsigned`). Flag: `true` or `false`, never 0 or 1. Word: lower-case JSON string from the field's listed set. `round_total_s` is the one number that may have a fraction. Every field is required; a body that lacks one is refused. A key the type does not list is refused. A type's body never changes meaning: changed fields get a new name, so a new id (`nevr-combat-message` skill, section 1); there is no version field.

Refuse, never clamp: a value outside its bound is refused and nothing acts on the message. This departs from Cat's decoders, which map an unreadable value onto a default (`match_control::Decode` reads LOADOUTS 3 as ALL and PAUSE 3 as off, `Parts` reads a bad round time as 0 and 0, `Handle` drops a bad map index or rate step silently). A sender that obeys this record never sends such a value, so a refusal is a defect in the sender or a sender that is not ours, and the Warning says so.

Refusal tokens: the host's `RefusalName` set (including `bad_body`, here a body that is not a JSON object, `wrong_sender`, `not_for_server`). Added by the combat core for a body: `missing_field`, `wrong_type`, `out_of_range`, `unknown_word`, `unknown_field`. For direction and rules: `not_for_client` (a client-to-server type received by a client), `match_control_off`, `not_private`, `medigun_off`, `not_active` (an `overcharge_link` from a peer with no open use window), `table_full` (an `overcharge_link` for a 65th distinct target of one peer, section 7's 64). Each token has its own test case.

Idempotent by the identity the body carries. A body with an id is deduplicated on the (sender, id) pair: a receiver keeps the (sender, id) pairs it has acted on (model: Cat's ring of 32, `nevr_ec::BasicState::FirstTime`), a pair it has seen has no second effect (not a refusal; logged at Debug), and two peers that draw the same id are two messages, neither suppressing the other. The sender is part of the identity because ids are drawn per client (`DrawRequestId` mixes the local tick, pid, use counter and item index, `src/combat/item_use/item_use_rules.h`), so two clients can draw one id, and an id-only ring then loses one player's effect.

The identities, per type:
- On the pair: the item-use request and its four outcomes, #1 to #5 (`RequestRing`, `src/combat/item_use/item_use_rules.h`).
- Id alone, where the ring is one sender's and empties when the sender changes: the drone-killed message, #6 (`KillLedger::SeeAuthority`, `src/combat/drone/drone_killed_rules.h`); the verdict is the pair's.
- A sequence: the medigun's beam and state, #7 and #8, keyed on (slot, 15-bit sequence) with no sender in the key and no reset when the authority changes (`BeamBook`, `src/combat/medigun/medigun_rules.h`). INFERENCE, and an open item: `SeqNewer` compares on the 15-bit circle, so a sequence is not newer until it is ahead of the last one the book admitted for that slot by less than half the circle; a new authority whose sequence starts behind that value is stale for that slot until its sequence advances past it, and nothing resets the book.
- No id: `rules_ask` and `map_ask`, #9 and #10, are absolute values, so reapplying one leaves the state unchanged; the `rules` state, #11, is compared whole (`SameRules`, `src/combat/match_control/match_control_messages_rules.h`), and `map_switch`, #12, names the map the server switched to; the three overcharge messages, #13 to #15, carry no id, so a repeated use moves its window's end (`OverchargeRules::Use`, `src/combat/overcharge/overcharge_rules.h`).

The legacy VeilNet datagram ring is id-only (`nevr_ec::BasicState::FirstTime`, `src/runtime/patch/ec_rules.h`) and runs on the Quest only (`src/quest/combat/ec_core.h`); the PC has no datagram path since commit 9bf548e52. It departs from the rule for the types it carries and ends with the Quest's datagram path. The relay cutover is #2870 (B3, landed); the Quest's transport cutover has no tracker yet.

Local and pre-connection use: a machine's own use is not an inbound message and never takes a pair entry. It acts once on the machine that drew it: a client's own token is added in the relay's frame (`item_use.h`, `game_.AddToken`; the teleport adds none). Before the session names an authority peer no item request is sent and no echo can arrive, so nothing is owed then. No item use is answered to the peer that sent it (section 4's rows 2 to 5, `S to others`, `docs/reference/combat-message-schema.md`; the rules and map asks are answered to every client including the asker when the ask changes the state, and they carry no id; a rules ask that changes nothing is not answered, and a map ask while a switch is under way is ignored), so a sender receives no echo of its own use. A path that does echo a use to its sender must remember the ids that machine drew, id alone (the machine has no pair key for its own use), and take an inbound message carrying one of them as the use already acted on. Keying that echo under the authority, or under no peer, is what this paragraph forbids: the first adds a second token, the second suppresses another sender's same id.

Who decides: a client message is a request. The server decides from its own state and sends an outcome it encodes itself; it never forwards a client's body bytes.

### 4. The fifteen messages

Moved: `docs/reference/combat-message-schema.md`.

Admission is the host's `Admit` first (a client takes a message only from its authority peer, the server only from a peer in its match); then the combat core refuses the wrong direction: a server receiving an S-to-clients type answers `not_for_server`, a client receiving a C-to-S type answers `not_for_client`. The fifteen messages are `nevr_combat_` + `item_use`, `veil`, `point`, `teleport`, `overcharge`, `drone_killed`, `medigun_beam`, `medigun_state`, `rules_ask`, `map_ask`, `rules`, `map_switch`, `overcharge_use`, `overcharge_link`, `overcharge_unlink`; ids, direction, sender rule and largest body of each are in docs/reference/combat-message-schema.md. Gates: `item_use` only once the server states EchoCombat; `medigun_beam` only with `combat.medigun` on, else `medigun_off`; `rules_ask` and `map_ask` only with `combat.match_control` on, else `match_control_off`, and only in a private match, else `not_private`.

Each id is `EchoVR::CSymbol64Hash` of the name (computed with the repository's Go hash, `tools/internal/csymbol`). The fifteen are distinct and none equals `kCapabilitiesType`, `kPingType` or `kPongType`.

### 5. The fields

Moved: `docs/reference/combat-message-fields.md`.

`damageable` 4294967295 (`~0`, what `SlotDamageable` returns for 'no player in that slot') is refused (`out_of_range`) rather than taken as a no-op, because a message about no damageable has nothing to act on. The whole 32-bit handle is carried because Cat's server uses both forms: `AddBuff` and `EndBuff` take the slot index, `AddBoost` and `AddSelfDamage` the handle.

A `rules_ask` carries `rule` and exactly the one value key its rule names; any other key is `unknown_field`. A value is absolute, never a step: the client turns a podium's up or down into the target with `RateStep`, so a repeated ask has no second effect. The server applies a `rate` ask to POINT RATE, or to PAYLOAD SPEED on a payload map.

`rules` is the server's whole match-control state: one key per field of Cat's 'G' word (`match_control::Pack`, `Decode`) plus the round time Cat sent as 'R'; keys, bounds and bit positions are in docs/reference/combat-message-fields.md.

Bits 24 and 25 (`kCheckpointShift`, the checkpoint used) are not carried: no server packs them and the CHECKPOINT USED row they served was dropped. A client applying `rules` fills a `RulesWord` with `checkpoint` 0, so the mailbox byte (`rules::kCheckpointShown`) is written 0, as today.

### 6. What is not carried

Not carried or merged. 'H' hello and 'A' answer are dropped: the host's greeting `nevr_peer_capabilities` (`GreetBook`, `GearFromFeatures`) has a `gear` list that carries what 'A' carried, MEDIGUN included (`medigun`, from feature `echocombat_medigun`); the client follows its server's lobby settings, not 'A' (#2333); the server's peers are its match (`MatchView::peers`), not the clients `Remember` heard; the rules a hello's answer carried are sent as `rules` (section 7). 'C' splits into `rules_ask` and `map_ask` (Cat told them apart by the top nibble of `id`, `WANT_KIND_MASK`), so the server's rule for each is stated once. 'R' is folded into `rules`: both are server state the client copies into the RULES mailbox, and one message keeps them one snapshot.

POWER BOOST's use, link and unlink no longer ride as negative amounts in the game's DamageDealt message (`Hooked_Heal`, `LinkState`; the receiver tells a marker from a heal by float bands and rounding, and a misread marker ends the immunity it gave, header of `powerboost_rules.h`). The new messages carry `dr_permille`, `seconds`, `rez` and the damageable as typed fields, so no band, rounding or decline rule (`kDeclined`) carries over, and the damage message carries only damage.

### 7. How often, and the host's bound

Moved: `docs/reference/combat-message-rates.md`.

The host's bound is `AcceptLimiter`: at most `kAcceptPerWindow` (10) messages per peer in `kAcceptWindowMs` (10 s), for every kind together; the rest are dropped, not acted on, and counted in the next taken line's `dropped_before`.

Link arithmetic: `ConeDecide` sends only when a target's sent state differs from its linked state and `kLinkMinMs` (250 ms) has passed, so one target sends at most 10 s / 250 ms = 40 messages in 10 s; each send flips the sent state, so they alternate: at most 20 links and 20 unlinks. With the table's 64 targets, a client may send up to 64 x 20 = 1280 `overcharge_link` and 1280 `overcharge_unlink` in 10 s, 2560 together.

One count per peer cannot carry these messages: one MEDIGUN beam alone sends 10 messages in 10 s, a POWER BOOST user may send the link traffic above, and a client hears every outcome of every other player from one peer, its server. So, for the platform half that takes typed messages:

On the server a combat type is bounded per (peer, type), not per peer: 10 per 10 s, except `medigun_beam` 20 per 10 s (10 resends at one per 1000 ms, plus 10 for its edges, which no constant bounds) and `overcharge_link` and `overcharge_unlink` 1280 per 10 s each (64 targets x 20). A message past its bound is dropped and counted, as `AcceptLimiter` does.

The core's per-(peer, type) limiter is the only rate bound a combat type meets. The host's per-peer `AcceptLimiter` is not applied to a combat type first: through `Take`'s sequence its 10 per peer would drop the eleventh message of any kind and make every bound above 10 dead text. The host's per-peer bound stays for the host's own kinds and plugin types. Rejected: raising the host's typed bound, which loosens it for every plugin type, and one count per peer cannot hold a different bound per type.

On a client, a combat message from its authority peer is not dropped for rate: the server is the authority, and an outcome or a state it drops is lost to the player. Only the log lines are bounded (section 8).

### 8. The records

Records go under `[NEVR.COMBAT]` (the tag exists). Every line carries `kind` (message name without `nevr_combat_`), `role`, `peer` and `bytes`, never the body, only validated fields (`docs/standards/logging.md` Rule 4). One Info `<kind> sent` and one Info `<kind> received` per message, with its fields, at most 10 per (peer, kind) in 10 s; lines past that are counted in the next one's `unlogged_before`. A `medigun_beam` or `medigun_state` that repeats an owner's state (a resend while on) is Debug. One Warning `message refused` per refusal, with `reason` (section 3 tokens), at most 10 in 10 s, the rest counted in the next one's `suppressed`, as the host's `RefusalLimiter` does. A message with no second effect (its identity already seen, section 3: a (sender, id) pair, a sequence not newer than the one the receiver holds for that slot, or a state the receiver already holds) is Debug. The change that writes them adds them to the component's doc (section 10), and a test reads each line the code wrote.

### 9. A later protobuf arm

When nevr-proto has a combat arm it replaces the JSON body. The name and type id of each message stay (the id is the dispatch key, the `kind` in logs, and what an older build refuses as `unknown_type`). Each JSON key becomes one protobuf field of the same name, bound and refusal tokens; the decoder refuses an unknown field as the JSON decoder refuses a key (`unknown_field`); a field number is never reused. How long a build takes both arms is that change's decision.

### 10. Where a combat component's files live

naming.md places a component whose core runs on both platforms in its own directory under `src/` (`src/cdn/`) and states no rule for a directory that groups several components of one area or for a component's sub-directories. This record decides both for the combat components, which differs from naming.md's own-directory form; naming.md is not changed. The rules (directory `src/combat/<area>/`, component stem, `<component>_rules.h`, `<component>_targets.h`, `<component>_windows.cpp`, `<component>_posix.cpp`, `tests/`, test-map files, shared infrastructure, log docs) are in `docs/reference/combat-component-layout.md`.

Moved: `docs/reference/combat-component-layout.md`.

Apply ADR 0039 decision 5 to choose the combat subsystem directory, `src/combat/<area>/`. Put the proven reconstruction body (a game function rewritten from the disassembly and graded ACCEPT by the equivalence check) in `<stem>.cpp` beside the corresponding targets header and tests in that directory. Its header names the nevr-giveyouup commit and the grade. Where the body is kept byte for byte and its header cannot take that line, the header of its test names them. No proven body lives anywhere else in nevr-runtime. Shared infrastructure that more than one body includes (`pipeline_prelude.h`) lives directly under `src/combat/`, and a test reaches it through its include path.

Moved: `docs/reference/combat-body-binding.md`.

An imported body is compiled into `nevr_runtime` only through a PC binding translation unit under `src/runtime/combat/` that includes the standard headers and `combat/pipeline_prelude.h` at global scope, then the body's source inside a namespace named for that one body (procedure in docs/reference/combat-body-binding.md). The namespace is needed because two bodies can define one name with two layouts: the GetWeaponSlot body's `SCompactPoolHandle` is one `uint64_t`, the heal bubble body's a `uint16_t` index and a `uint16_t` generation; without the wrapper the second is a redefinition and the build fails. Acceptance: `src/combat/tests/body_coexistence_test.cpp` compiles both bodies this way in one translation unit and runs them in one binary (pins both handle sizes, one GetWeaponSlot call, one heal bubble parameter update). A binding defines the body's out-of-line members and the functions and data the body declares and does not define, inside the same namespace, and holds the PC adapter from the hooked game function's real shape to the body's signature. The body's text is kept byte for byte; the binding edits none of it.

The runtime links one translation unit per body. A distinct namespace gives a body's types, functions, vtables and weak symbols distinct mangled names, so two binding units define no symbol in common; the namespace name is unique per body across the whole runtime.

No other target includes a body. `nevr_combat` stays free of bodies, a body is in no library, and a binding translation unit (`src/runtime/combat/bindings/<stem>.cpp`, with fragment `<stem>.cmake` beside it) is the only file that includes one.

'Imported' covers both bodies; 'proven' is kept for a body graded ACCEPT, and for HealServer's body, which is accepted as proven because the game function's code is the same on PC and Quest apart from its addresses (no grade is recorded for it in this tree). The heal bubble body carries the grade REVIEW in its own header (`src/combat/medigun/cr15_net_heal_bubble_cs_update.cpp`) and is not called proven.

The binding's adapter accounts for two differences between the bodies and the PC binary without changing the body's text. (1) The heal bubble body tests validity through vtable slot `0x1d0` (the Quest slot); the PC binary calls the same virtual `IsComponentValid` at `0x1c8` (`src/combat/medigun/heal_bubble_update_targets.h`). How the adapter makes the body's read reach `0x1c8` is not settled here; it is the first question of the heal bubble binding. (2) The GetWeaponSlot body returns the slot by value (Quest shape); the PC function writes it through an output pointer (`src/combat/medigun/medigun_targets.h`).

Apply ADR 0039 decision 5 to the bindings for GetWeaponSlot at RVA `0xcea200` and the heal bubble update at RVA `0xd66310`. Each platform binding installs the subsystem entry under ADR 0034. The OVERCHARGE cutover routes damage calls to the stock function through a pass-through, and installs the apply pass-through on the server when its prerequisites hold. The reconstructed damage body is not installed. The damageable subsystem's HealServer entry (ADR 0039 decision 5) runs the reconstructed heal body for every amount below 1,000,000 once the install has checked the prologue of each function the body calls, and drops an amount of 1,000,000 or more (the content set's POWER BOOST script heals its user with one as EchoCombat's marker; nothing reads its value); when a prologue does not match, the entry runs the stock function. A client's own POWER BOOST use comes from the ability subsystem's entry, the game's generic cooldown node (`R15NetAbilityCooldownNode::Enter` at RVA `0xdd8f40`, `src/combat/item_use/cooldown_node_use_targets.h`): the binding observes it after the game's own call, the node's data names the player's slot and the local player's tac mod names the ability, and OVERCHARGE takes the use as its input (`src/runtime/combat/combat.cpp`, `NoticeLocalUse`). The node carries no duration, so the use's seconds are a debt constant (`cooldown_node_use_rules.h`, `kPowerBoostSeconds`). It is installed on a client only, since the node runs where the ability's script runs. The heal bubble's activation (`CR15NetHealBubbleCS` at RVA `0xca5710`) is not entered, on the client or the server, when POWER BOOST fires, so it is not observed.

A binding that calls the body in place of `Real_Slot` or `Real_BubbleUpdate` replaces the original of a per-frame function: a full replacement under ADR 0038, which needs an ADR 0038 measurement recorded before it ships. The binding task owns that measurement.

## Consequences
- A build without these types that has the host's listener refuses each as `unknown_type` with a bounded Warning (`Take`, `Refuse` in `peer_message.cpp`) and does nothing with it.
- A machine speaking only Cat's datagrams and one speaking these messages do not understand each other. The PC sends and reads no datagram (its transport is deleted, commit 9bf548e52); on the Quest, whether any datagram reaches `Handle` (`nevr_ec::BasicState::Handle`, `src/runtime/patch/ec_rules.h`, called from `src/quest/combat/ec.cpp`) was not checked here.

The decoder checks `quarters` against `kMinRateQuarters` and `kMaxRateQuarters` and reads the rules ask's words from `src/combat/match_control/match_control_asks_rules.h`; `kRateSteps` went with the PC transport (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp`).

## Not known
- Nothing was run in a game. Cat's rules are read from code at the record's commit; stated behaviour is what the code does, not what was observed.

The Quest has no broadcaster binding (`peer_message_targets.h`: values recorded, not built) and its build does not link protobuf, which the Envelope needs. The schema is the same on both platforms; when the Quest can send it is the Quest edge's question.

Rates are not measured: no constant bounds `item_use`, `rules_ask` or `overcharge_use` at the sender (tac mod cooldowns not read), so whether 10 per 10 s fits a real match is not shown; a MEDIGUN beam's edges are unbounded, so 10 is a choice; whether 1280 per 10 s per link type holds is open, since `ConeTable::For` gives a bubble unseen for `kBubbleReuseMs` a fresh entry with unsent targets and bubble churn can exceed the steady-state arithmetic. Whether a client should send links for bubbles that are not its own (`ConeFilter` does) is the sender's question.

Open: whether the server can check that a `medigun_beam`'s `slot` or an `overcharge_*`'s `damageable` belongs to the sender, and whether it checks `dr_permille` and `seconds` against its own POWER BOOST settings instead of the client's. Cat's server takes them from the marker (`Hooked_Heal`).

Open: whether the server has its own source for 'an item was used'; it relays the client's request as Cat's does (`Handle`).
