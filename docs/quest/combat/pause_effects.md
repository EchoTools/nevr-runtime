# PAUSE's game-thread effects

Files: `src/combat/match_control/pause_effects_rules.h` (the decisions), `pause_effects_targets.h` (the PC addresses, prologues and layouts),
`pause_effects.h` (the core, written against the port of `combat_host.md` and one surface of its own),
`src/runtime/combat/bindings/pause_effects.cpp` and `.cmake` (the PC binding), and in `src/combat/match_control/tests/`:
`pause_effects_rules_test.cpp`, `pause_effects_targets_test.cpp`, `pause_effects_test.cpp` (on the fake edge) and `pause_effects_binding_test.cpp`
with their `.cmake` fragments (targets `test_pause_effects_rules`, `test_pause_effects_targets`, `test_pause_effects`, `test_pause_effects_binding`).
The state and the messages it works beside are `match_control_state.h` and `match_control_messages.md`.

## What it does

Once a frame, on each machine, from the PAUSE state it holds (the server's own state, a client's shown byte +0x2E):

- **Server.** On a change between off and not-off it raises the game's cease-fire event (on, or off) through `DispatchEventToSession`, marked as its own so a
  cease-fire filter lets it through. On every change into on or resuming it makes each capture point neutral and announces its possession.
- **Client.** On a change to on it raises the war-room respawn, and raises it again at 800 ms and 2000 ms while the pause stays on (3 tries). On a change to
  resuming it says the countdown, 5 at once and then one a second. 600 ms after a change away from off it announces the capture points (no reset: the server's reset
  is what it announces). It writes the PAUSE-allowed byte (+0x35) 1000 ms after the match went live (+0x2F) and 0 when it is not live, and raises
  `nevt_all_update_state` and `delegate_onlobbymemberalignmentchanged` after the write. It sets the podium's button label: TEAM READY until +0x35 is set, then
  UNPAUSE while paused, QUEUED while a pause is queued, else PAUSE.
- **Both.** It makes the RULES page's rows again when a `rules` message was applied, when one of the five bytes they are made from (+0x11, +0x2C, +0x2D, +0x30,
  +0x31) changed, and once on the first frame (a second draw writes the same rows).

Each state change is done once: the rules keep the state they last did (`State::applied`), as VeilNet keeps `g_pause_applied`. A change is held until the game's
session is known, as VeilNet holds it.

## Claims that are not confirmed

Every one of these is EchoCombat's, taken from `git show 9bf548e52^:src/runtime/combat/veilnet.cpp` at release/v6.20.0, and is not confirmed here: an event hash is the hash of the name VeilNet gives it
(the tests tie each hash to its name through `CSymbol64Hash`; what the game does on the event was not read); the meaning of +0x2E (0 running, 1 paused, 2 resuming)
and of +0x35; the 3 respawn tries and their times ("it missed 1 in 2", VeilNet's own comment); the 1 s delay of +0x35; the 600 ms of the possession announce; the
5-step countdown and the order of the five countdown events; the capture system's field layout above the first two offsets (`pause_effects_targets.h`, grade CAT).
What is confirmed against `echovr.exe` (read from the file with the section table and objdump): the four entry points' first 16 bytes and their argument registers
(the prologue of each is in the targets header) and two offsets of the capture system, `+0xd0` and `+0x100`, with the 0x50 stride. Only `echovr.exe` was searched.

## Inert

Nothing in the runtime calls `binding_pause_effects::Install`. Brief 19 step B2 calls it (with `NoteSession`, `NoteCaptureTick`, `NoteReadyLabel`,
`NoteRulesApplied` and `OnFrame` once a frame) in the change that removes VeilNet's `ApplyPause`. Until then no game function is resolved, no byte is written and
nothing is called. The binding hooks nothing: the detours on DispatchEventToSession (`party_invite_gate`), SetText (`menu_version_label`) and DispatchComponentEvent
(VeilNet's, and the cease-fire filter of another piece) belong to their owners.

## The seams

| Seam | Core | PC binding |
| --- | --- | --- |
| `PauseSurface::Read` | the facts of a frame | the mailbox bytes (+0x2E, +0x2F, +0x34, +0x35 and the five page cells), the session noted by `NoteSession`, SetText present |
| `RaiseEvent` | one event, marked or not | `DispatchEventToSession(session, event)`; sets `RaisingOwnCeaseFire()` around a marked one |
| `CapturePoints` | reset and/or announce | the capture system `NoteCaptureTick` noted: `CaptureReset(system, handle)` and `DispatchComponentEvent(space, delegate_OnPossessionChanged, link, param, 1)` for each point, at most 16; every read of game memory is guarded |
| `WritePauseAllowed` | the value | one byte store at +0x35, the only cell this component writes |
| `SetLabel` | the text | `CanvasSetText(canvas, handle, element, text)` for each label `NoteReadyLabel` noted (at most 8); `DrawingOwnLabel()` is true meanwhile |
| `RedrawPageTexts` | the request | `Setup::redrawPageTexts`, which B2 supplies (VeilNet's `PageTexts`; its port is not in this piece) |
| `SessionLost` | a raise failed | forgets the session |

The own-raise mark has two faces. This binding exposes `RaisingOwnCeaseFire()`, true while it raises its own cease-fire event; the cease-fire filter of
another piece (#2869, not folded when this was written) exposes an `OwnRaise` scope in its rules header for the same flag. B2 connects the two and keeps one
of them.

What #2869's filter does with this piece's own cease-fire raise when both are installed: the filter does not read `RaisingOwnCeaseFire()`. The server's
own cease-fire-off raise passes the filter today only because the shown PAUSE byte (+0x2E) is already off when it raises, so the filter's drop condition does not hold.
B2 must connect the two flags (#2869's `OwnRaise` scope, or the filter also reading `RaisingOwnCeaseFire()`) before it relies on any other order.

`FilterText(written, shown)` is the decision B2's filter on SetText uses to show the label in place of the podium's TEAM READY.

## Calls and prologues

`Install` checks each of the four functions once: its first 16 bytes must be the stock prologue, or a 5-byte jump followed by the stock bytes from the first
instruction boundary after it (what a detour of the one hook manager, or of Detours, leaves). A mismatch, or an entry that cannot be read, is one Warning
(`pause target refused`, Rule 6 of `docs/standards/logging.md`: name, va, expected, actual, first_difference, consequence) and that function is unavailable. A call
goes through the entry, so an installed detour sees it; VeilNet called the function behind its detour. A fault inside a call is not caught here (VeilNet caught it and
dropped its session pointer); that is for B2 to decide.

## The cells

+0x35 is written by this component alone once B2 lands; today VeilNet's `ApplyPause` writes it and this component writes nothing. It reads +0x2E, +0x2F, +0x34 and
the five page cells and writes no other. A server's `ApplyShown` of `match_control_messages` writing +0x30..+0x33 from `Sources.payload` is not part of this piece.

## Frequency (ADR 0038)

`OnFrame` runs once a frame. It reads about nine mailbox bytes, makes one `Plan` on the stack and does nothing else when no state changes: no allocation, no
lock, no game call. The game calls are made on a state change, a respawn try, a countdown number and a change of +0x35, each rare; the capture points are visited
only on a pause change. This is read from the code; nothing was measured.

## Quest

Not applicable in this commit: the Quest has no broadcaster binding and no PAUSE button of this kind (ADR 0050 "What is not known"). The rules, the targets
header's layout and the core are platform-free and build for the Quest unchanged; its surface and binding are a later piece.

## Records

All are `[NEVR.COMBAT]` lines written through the port's `Log` (the edge adds the tag, the role and the run's header). No line carries a hash or a body.

| Level | Event and fields | When |
| --- | --- | --- |
| Info | `pause state changed from=<off\|on\|resuming> to=<...> unlogged_before=<n> consequence="..."` | a new PAUSE state is being done |
| Info | `pause event raised reason=<cease_fire_on\|cease_fire_off\|force_respawn\|force_respawn_again\|countdown\|pause_allowed> event=<word> number=<n> unlogged_before=<n>` | a raise was made (`number`: the respawn try or the countdown number, else 0) |
| Info | `pause capture points reason=<pause_began\|possession_announce> reset=<bool> announce=<bool> count=<n> unlogged_before=<n>` | the capture points were visited (`count` 0: none was ticking) |
| Info | `pause allowed changed value=<bool> unlogged_before=<n> consequence="..."` | +0x35 was written |
| Debug | `pause label set text=<word> labels=<n>` | the label was written to `labels` places |
| Debug | `page texts redrawn reason=page_texts` | the RULES page's rows were made again |
| Warning | `pause effect not done step=<raise_event\|capture_points\|set_label> reason=<token> event=<word\|none> status=<unavailable\|failed> suppressed=<n> consequence="..."` | a game call is not usable (`unavailable`) or did not complete (`failed`; after a failed raise the frame's other raises are skipped and the session is forgotten) |
| Warning | `pause target refused name=<function> va=<hex> expected=<hex> actual=<hex\|unreadable> first_difference=<index> consequence="..."` | `Install` found a function's entry neither stock nor detoured |

Bounds (ADR 0050 section 8): each Info kind is written at most 10 times in 10 s, the rest counted in the next one's `unlogged_before`; the `pause effect not done`
Warnings share one bound of 10 in 10 s, the rest counted in the next one's `suppressed`. A Debug record is not bounded. `pause target refused` is written once per
function at `Install`.
