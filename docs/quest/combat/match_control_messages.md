# Match control messages: a client's PAUSE ask and the server's rules

Files: `src/combat/match_control/match_control_messages_rules.h` (the decisions: who a role takes a message from, the podium's ask, the
rate and the record bound), `src/combat/match_control/match_control_messages.h` (the core: the sender and the two listeners, written
against the port of `combat_host.md`), `src/runtime/combat/bindings/match_control_messages.cpp` and `.cmake` (the PC binding),
`src/combat/match_control/tests/match_control_messages_rules_test.cpp`, `match_control_messages_test.cpp` (on the fake edge) and
`match_control_messages_binding_test.cpp` with their `.cmake` fragments (targets `test_match_control_messages_rules`,
`test_match_control_messages`, `test_match_control_messages_binding`). The codecs and the state they call are
`match_control_asks_rules.h`, `match_control_announce_rules.h` and `match_control_state.h` in the same directory.

## What it does

`docs/adr/0050-combat-message-schema.md` fixes two messages for the RULES page's PAUSE: #9 `nevr_combat_rules_ask` (client to server) and
#11 `nevr_combat_rules` (server to all, on a change). This component is their sender and listeners:

- **A client** reads the podium's two ask bytes (RULES mailbox +0x12, the request count, and +0x13, the ask) once a frame. When the count
  moves and the ask is PAUSE (bit 0x20, its value bit 0), it sends one `rules_ask` to the authority peer. Every other ask kind is taken as
  seen and not sent: PAUSE is the one RULES-page ask the release keeps. A server that is not there yet (`not_ready`, from the authority peer
  or from the send) is asked again on a later frame; a refusal that will not change is one Warning and the press is given up.
- **A server** takes a `rules_ask` from a peer of its match, decides it with `MatchControlState` (match control on, a private match, the
  ADR's PAUSE rules) and, when the state moved, writes its own mailbox and sends one `rules` to every peer. It also sends one `rules` when
  the resume countdown (`kResumeMs`, 5 s) ends, when a new session resets the rules, and to one peer when the host greets it
  (`Greet`; the host's own greeting trigger is not wired here).
- **A client** takes a `rules` from its authority peer and applies it to its mailbox as VeilNet applies a 'G' and an 'R' (`src/combat/legacy_wire/rules_word_rules.h`
  `Apply` and `ApplyRoundTotal`). A message it takes again is applied again (the mailbox may have been cleared meanwhile) and logged at Debug. It applies a message whether or not `combat.match_control` is on there, as VeilNet's 'G' branch does.

Both roles register both types, so a message of the wrong direction is refused by name (`not_for_server`, `not_for_client`) and not as an
unknown type.

## Inert

Nothing in the runtime calls `binding_match_control_messages::Register`. Brief 19 step B2 calls it (and `OnFrame` once a frame, and `Greet`
from the host's greeting) in the change that removes VeilNet's PAUSE path. Until then no listener is registered and no message is sent.

## The seams

| Seam | Core | PC binding |
| --- | --- | --- |
| `RulesSink`: where a rules message lands | the interface | `MailboxSink`: `src/combat/legacy_wire/rules_word_rules.h Apply`, `ApplyRoundTotal` (client only) and `rules_state.h ApplyDefaults` (a new session) |
| `ServerInputs`: what only the server reads | the interface | `PcInputs`: the peers, the game type, the payload's facts and the session count come from the caller's `Sources`; T is read from the mailbox |
| The five calls of the port | `MatchControl<H>` over `CombatHost` | `Register(WindowsHost&, Setup)`, `OnFrame()`, `Greet(peer)` |

## The mailbox cells

The cells a `rules` message writes are the bytes VeilNet's 'G' branch writes: +0x11 LOADOUTS, +0x2C SERIES-10 ONLY, +0x2D POINT RATE, +0x2E PAUSE,
+0x30 payload map, +0x31 PAYLOAD SPEED, +0x32 checkpoint (written 0: no server packs it), +0x33 driving, +0x34 PAUSE queued, and on a client +0x08 T.
Today VeilNet writes each of them; nothing of this component runs, so each still has one writer. B2 makes this binding the writer in the same change that
removes VeilNet's.

The meaning of +0x2E (0 running, 1 paused, 2 resuming) is Cat's claim in the script hooks that read it (`clock_pause.h`, "Not confirmed here") and is unconfirmed here: the binding writes the byte as VeilNet's 'G' branch does and confirms nothing about its readers. The 'G' branch also redraws the page texts after its writes (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, `PageTexts`), which the binding does not, and a server with no `Sources.payload` writes 0 into +0x30..+0x33 over the payload code's values: both are the cutover's to carry.

The cells this component does not write, and who does: +0x2F (match live) is written by the spawn-orb script hook (`orb_pause.cpp`); +0x35 (PAUSE
allowed) is written by VeilNet's `ApplyPause` one second after +0x2F is set, a game-thread effect of PAUSE and not a field of a rules message (brief 19 A4);
+0x12 and +0x13 are the podium's (`git show d38725d00^:src/runtime/combat/podium_pages.cpp`) and are only read here.

## Rates and the host's registration

ADR 0050 section 7 bounds each combat type per (peer, type): 10 per 10 s for both of these (`kRulesAskRate`, `kRulesRate`, tied to the host's
`kCombatTypeRate` by the binding's test).

KNOWN-WRONG #2840: the edge's `Listen` has no rate parameter and the host's `HostBroadcastListen` registers a plugin-ABI listen with the shared per-peer bound, so
these rates reach no dispatch table and both types are counted by the shared bound until that issue lands.

The binding takes the server's match peers from `Sources.peers`, which the cutover supplies from the host's accessor, `nevr_peer_message::MatchPeers` (`src/runtime/compat/peer_message.h`).

## Frequency (ADR 0038)

`OnFrame` runs once per frame (the edge's `Tick` is called from the frame dispatcher, which runs at most once per 8 ms). On a client it is two byte reads and a
compare. On a server `Tick` is one call of the session count and one compare; the resume end and the session reset do more, once. The handlers run once per message,
at most 10 per peer per type per 10 s. This is read from the code; nothing was measured.

## Quest

Not applicable in this commit: the Quest has no broadcaster binding (ADR 0050 "What is not known"). The core and its rules are platform-free and build for the
Quest unchanged; the Quest's edge and binding are a later piece.

## Records

All are `[NEVR.COMBAT]` lines written through the port's `Log` (the edge adds the tag, the role and the run's header; `combat_host.md` "Records"). No line
carries a body. The edge also writes its own `<kind> sent` and `<kind> received` lines for each message (kind, peer, bytes); these are this component's.

| Level | Event and fields | When |
| --- | --- | --- |
| Info | `rules_ask asked kind=rules_ask peer=<authority> bytes=<n> rule=pause value=<on\|off> changed=true unlogged_before=<n>` | a client sent a `rules_ask` |
| Warning | `rules_ask not sent kind=rules_ask peer=<n> reason=<no_authority\|send_refused\|not_encoded> status=<name> suppressed=<n> consequence="..."` | a PAUSE press that cannot be sent and will not be retried (`not_ready` is retried and writes nothing) |
| Info | `rules_ask taken kind=rules_ask peer=<n> bytes=<n> rule=<loadout\|series10_only\|rate\|pause> value=<word\|on\|off\|quarters> changed=true unlogged_before=<n>` | a server decided a `rules_ask` and the state moved |
| Debug | `rules_ask unchanged ...` (the same fields, `changed=false`) | a server decided a `rules_ask` that moved nothing: no second effect, nothing is sent |
| Info | `rules announced kind=rules reason=<ask\|resume_ended\|session_reset\|greet> peers=<n> sent=<n> failed=0 bytes=<n> pause=<off\|on\|resuming> pause_queued=<bool> unlogged_before=<n> consequence="..."` | a server sent `rules` to its peers, every send taken |
| Warning | `rules announced ... failed=<n> status=<first failing status> consequence="..."` | a send was refused for at least one peer; the others were still sent |
| Info | `rules applied kind=rules peer=<authority> bytes=<n> pause=<word> pause_queued=<bool> round_total_s=<seconds> unlogged_before=<n>` | a client applied a `rules` that differs from the last it applied |
| Debug | `rules repeated ...` (the same fields) | a client applied a `rules` equal to the last: no second effect in the mailbox |
| Warning | `message refused kind=<rules_ask\|rules> peer=<n> bytes=<n> reason=<token> suppressed=<n> consequence="..."` | the core refused a message (ADR section 3): `not_for_server`, `not_for_client`, `wrong_sender`, `match_control_off`, `not_private`, and the body's `empty`, `oversize`, `bad_body`, `missing_field`, `wrong_type`, `out_of_range`, `unknown_word`, `unknown_field` |
| Warning | `message handling failed kind=<name> peer=<n> bytes=<n> suppressed=<n> consequence="..."` | a seam threw a `std::exception` inside a handler, `Tick` or `Greet`: the call returns and the game goes on |

Bounds (ADR section 8): each Info record is written at most 10 times in 10 s for its kind (not per peer, which is stricter), the rest counted in the next one's
`unlogged_before`; `message refused` and the other Warnings share one bound of 10 in 10 s, the rest counted in the next one's `suppressed`. The edge's own
`message refused` (for `oversize` and `undecodable`) has a bound of its own, so the two together write at most 20 in 10 s. A Debug record is not bounded.
