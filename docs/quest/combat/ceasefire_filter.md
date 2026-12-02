# Cease-fire filter: PAUSE holds back the events that would lift the cease fire

Files: `src/combat/match_control/ceasefire_filter_rules.h` (the decision, the own-raise scope, the install check and the log lines),
`src/combat/match_control/ceasefire_filter_targets.h` (the address, the prologue and the three event symbols),
`src/combat/match_control/ceasefire_filter.h` and `ceasefire_filter.cpp` (the PC detour),
`src/combat/match_control/tests/ceasefire_filter_rules_test.cpp` and `ceasefire_filter_test.cpp` with their `.cmake` fragments (targets
`test_ceasefire_filter_rules` and `test_ceasefire_filter`).

## What it does

While PAUSE is shown (the RULES mailbox byte +0x2E is not 0: paused, or the 5 s resume countdown), a component event that would lift the
cease fire is not delivered to the game, so nothing can end the pause's cease fire early. The three events are the game-mode script's
`nevt_to_server_disable_combat_cease_fire` and the capture point's `evt_disable_combat_local_cease_fire` and
`evt_toggle_combat_local_cease_fire`. Every other event, and these three while PAUSE is off, reach the game's `DispatchComponentEvent`
(`echovr.exe` RVA 0x510060) with the arguments they were given.

This is the PAUSE branch of `HookedDCE` in `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, re-expressed. `HookedDCE`'s other work (the map-switch
watcher) is not carried: MAP SWITCH is cut in this release.

## The own-raise contract (for the PAUSE effects piece, #2868)

The pause lifts the cease fire itself when the resume countdown ends. That raise must reach the game, so its raiser opens an `OwnRaise`
(`ceasefire_filter_rules.h`) on the stack around the one call that raises the event:

```cpp
{
  const nevr_combat::match_control::ceasefire_filter::OwnRaise raise;  // the filter lets the three events through while it lives
  dispatch(netgame, kEventCeaseFireOff, ...);
}
```

- It is the replacement for `g_own_cease = 1` before and `= 0` after the dispatch in `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`.
- It is a depth counter, not a bool: nested scopes end in order. It is process-wide, as `g_own_cease` is.
- It is not copyable and not movable. It needs no installed hook: with the filter not installed it only changes a counter.
- Keep the scope to the one call. A scope that outlives the raise also lets a game-raised cease-fire-off through during PAUSE.

## Inert

Nothing in the runtime calls `Install`, and `ceasefire_filter.cpp` is compiled by its own test only. Brief 19 step B2 installs it in the same
change that removes `HookedDCE`, so `DispatchComponentEvent` has one owner at every commit (ADR 0039). The write gate would refuse it beside
`HookedDCE`.

## Hot or not

`DispatchComponentEvent` carries every component event. No ADR 0038 measurement of its calls per frame exists in the tree, so it is not known
whether it is hot (ADR 0051 rule 3). The binding is the wrapper form and carries a debt row (ADR 0051 rule 5) in the commit message. B2 measures
calls per frame over 60 s with a method that leaves the path untouched (a sampling profiler such as perf under Wine, or a count the game
already exposes), never a counting hook on 0x510060; at one call per frame or more it replaces the wrapper with the full-replacement form
before installing it (debt row B008 7bg).

## Records

Tag `[NEVR.COMBAT]`, module `ceasefire_filter`, hook name `DispatchComponentEvent`; each line starts `<event> module=ceasefire_filter name=DispatchComponentEvent`.

| Event | Level | Fields | Written |
| --- | --- | --- | --- |
| `hook applied` | Info | `va`, `rva` | the detour is in place |
| `hook refused` | Warning | `va`, `rva`, `reason` (`prologue_mismatch`, `unresolved`, `overlap`, `detour_failed`), `expected`, `actual`, `first_difference` (prologue mismatch), `status` (detour failed), `consequence` | the install wrote nothing |
| `hook removed` | Info | `va`, `rva`, `status` | the detour is out and the game's bytes are back |
| `hook not removed` | Warning | `va`, `rva`, `status`, `consequence` | the hook manager refused the removal |
| `component event dropped` | Debug | `event`, `pause`, `consequence` | each dropped event |
| `component event drops summary` | Info | `dropped`, `consequence` | removal, and when the caller asks (`LogSummary`) |

## Not established

- That a live process holds the pinned eight bytes. The PC binary `echovr.exe` does (file offset 0x50f460, equal to `kDispatchComponentHead`); the install checks them again and writes nothing on a mismatch.
- The call rate of `DispatchComponentEvent` (above).
- Quest: the filter is PC only in this piece. `src/quest` holds no cease-fire code (`git grep -n -i 'cease_fire\|ceasefire\|cease fire' -- src/quest` finds nothing), so no Quest edge is written; the rule
  header is platform-free and a Quest edge needs only the address and the prologue of its own binary.
