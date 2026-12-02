# B1 tac-mod scenario: the spec for the harness

The rows this spec reads are in the In-match table of `docs/testing/smoke-checklist.md`: I06 (the selection), I07 (the one detour on EquipInit), I08 (the local use of a tac mod), I09 (the skip line) and I10 (the stock ground truth). With the item-use cutover, I08's line is the relay's request, not VeilNet's `used here` line (see the `used` value below), and the criterion is stated there. I06 and I07 are the B1 rows of #2876; I08 to I10 extend them. The harness items below are tracked by #2875.

Nothing here has been run. Every line below is read from the code, and each value is written as the harness reads it.

The harness package is `tools/internal/harness`: `Expect` (harness.go:19) names one value and its query, `ReadPass` (harness.go:66) reads one pass, and `Check` (harness.go:34) is one value's result. A text value is compared exactly with `WantText` (harness.go:28-30). The query type is `gamelog.Query` (Tag, Event, Msg), and a pass is the window between two marker records (`Window(from, to Hit)`), both in `tools/internal/gamelog/find.go`. The run-level reader (item 6) is tracked by #2875.

## The values of a pass

Each value is a `gamelog.Query` with one named capture. `Capture` names the group the pass reads.

```go
// Read from the window of one pass. Each comment names the item of the list below that answers the value.
harness.Expect{Name: "selected", Capture: "selected", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `selected: (?P<selected>.+)$`}} // I06. Written once per pass at the pass end (src/runtime/combat/pass_records.h, `SelectedText`). Its name is compared as text with WantText (item 3)

harness.Expect{Name: "used", Capture: "used", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `item_use sent role=client kind=item_use peer=(?P<used>[0-9]+) bytes=[0-9]+ unlogged_before=[0-9]+`}} // I08. Written once per local use the relay sent (docs/quest/combat/item_use.md: the edge's `<kind> sent` record, one per request, and the host writes at most 10 per peer and kind in 10 s, `combat/combat_host_windows.cpp`, `LogMessage`); the line does not name the item, which is the request's body, so the `used` value is the peer the request went to (criterion change: it no longer carries the type; a scenario keeps one local use per pass, see below)

harness.Expect{Name: "skipped", Capture: "skipped", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `pass records: uses V=[0-9]+ P=[0-9]+ T=[0-9]+ O=[0-9]+ skipped=(?P<skipped>[0-9]+)$`}} // I09. Written once per pass at the pass end; the count is that pass's own (items 2 and 4; src/runtime/combat/pass_records.h, `CountsText`)
```

The `used` line is the relay's `item_use sent` record (one per local use the client's frame sent, at most 10 records written per peer and kind in 10 s; `src/combat/item_use/item_use.h`, `OnFrame`, and `combat/combat_host_windows.cpp`, `LogMessage`). It does not name the item, which is the request's body: the pass rule that compared the used type with the selected tac mod's type has no source in the line any more, and the spec records that criterion change rather than a fallback. The captured value is the peer the request was sent to; the pass does not compare it yet, because no expected text exists for it (item 5). The record is written once for each local use, and `ReadPass` errors when two records match one pass, so a scenario makes exactly one local use between its pass markers; a use is the relay's request for an item whose token the pass's effect line then shows. A use the relay could not send is the `message not sent kind=item_use` Warning, which the `used` query does not match. The scenario's steps make no local use (no step names one), so as the file stands a run of `tools/scenario/scenarios/b1_tac_mod.yaml` writes no `used` record and the harness reads that value absent, which is its ERROR, not a FAIL; the one-record rule is how a pass is judged once a run can make a use.

The effect lines of I08 (`a barrier wall took a token`, `a heal bubble took an overcharge token` and the others) read counters that the relayed uses of other players can also move: the item-use relay adds the tokens (`src/combat/item_use/item_use.h`, `AddToken` on the EC page), and `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`'s Tick still reads the effect counters. Whether a given effect counter moves for another player's use is not checked. The spec does not read the effect lines for the pass values.

## The pass window

```go
// Written by the pass-mark op (item 1; src/runtime/scenario/scenario_control.cpp, `kPassMark`).
from := gamelog.Query{Tag: "NEVR.SCENARIO", Msg: `pass start n=(?P<pass>[0-9]+)`}
to := gamelog.Query{Tag: "NEVR.SCENARIO", Msg: `pass end n=(?P<pass>[0-9]+)`}
```

## The path of the run

The lines below are written once: the install line when the binding installs at boot (the conditions of I06), and the stock line when the veil group is off, which is the install's completion line with veil in its off list. They are read over the whole log, not a pass window (item 6). Whether the install falls before the first pass marker is not checked.

```go
port := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `hook applied module=equip_init name=EquipInit`}     // I06, I07: the switched build
cat := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `hook applied module=veilnet name=\(PVOID\)HookedEquipInit`} // writes only in a build that is not this tree
stock := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `combat install complete .*\(off: [^)]*veil`} // I10: the ground truth (the completion line's off list names veil)
```

This tree has no VeilNet file (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp` is the last one) and nothing in it names `HookedEquipInit`, so a run of this tree writes no `cat` line. A run that finds `cat` was made from a build that is not this tree, and it is not judged against this spec.

## The rules

- **Run.** The path is PORT when `port` finds one record and `cat` none; STOCK when `stock` finds one and `port` none. Any other result is an error: the run is not judged.
- **Pass, on PORT.** PASS when `selected` names the tac mod the scenario selected, the pass has one `used` record (a local use was sent), and `skipped` does not rise within the pass. FAIL when `selected` names another tac mod or `skipped` rises. ERROR when a value has no record in the pass or more than one, which is the harness's own rule: an error is not a fail. The `used` text is the peer, which the line does not compare with a type, so no expected text exists for it yet (item 5): the pass does not compare it until one does.
- **Scope.** The `used` query matches only the Info form of the line, so a use made before a server connection is seen is not counted. The scenario does not use the translocator. A translocator use in a pass is one more `used` record, and two records make the pass an ERROR, since a value is read from one record; a translocator use alone cannot be told from another use, so the pass does not judge its type.
- **Ground truth.** The stock run gives the expected value of each pass, which the PORT run must match. A stock run writes no `selected` or `used` line (I10), so these expected values have no source yet (item 5).
- **Must fail.** Before the scenario is trusted, one copy with a wrong expected value must come back red on that value, naming its pass. The `selected` name is compared with `WantText` (item 3); `used` has no expected text yet (item 5).

## The lines the harness reads (#2876)

Each line states its state in the tree now, checked against release/v6.20.0.

1. **Pass boundaries: written.** `pass start n=<k>` and `pass end n=<k>` come from the pass-mark op (src/runtime/scenario/scenario_protocol.h, `PassMarkerText`, for the text; src/runtime/scenario/scenario_control.cpp, `kPassMark`, for the op). Once per pass.

2. **One record per value per pass: written at the pass end.** `PassEdge` writes one `selected: <name>` line and one `pass records: uses V=<n> P=<n> T=<n> O=<n> skipped=<n>` line (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, `PassEdge`; src/runtime/combat/pass_edge.h). The `used` line is written once for each local use the item-use relay sent, not at the pass end, and the host writes at most 10 `sent` records per peer and kind in 10 s (`combat/combat_host_windows.cpp`, `LogMessage`; `docs/quest/combat/combat_host.md`), so a burst of uses is counted and some of its records are not written.

3. **The value is text: answered in the harness.** A text capture is compared exactly with `WantText` (tools/internal/harness/harness.go, `Expect.WantText`). The selection is still written as a name, and the local record writes the name or the hex id when the name is unknown (src/runtime/scenario/ability_probe.cpp, `ReadLocalEquipForTest` through `FormatSymbolId`; the line's shape is src/runtime/scenario/local_equip_read.h, `LocalEquipLine`). The counts are decimal.

4. **Counts per pass: written.** The counts are differences of the game's counters between the two marks (src/runtime/combat/pass_records.h, `Pass`), so the skip count is the pass's own.

5. **No stock value: waived by the owner, 2026-11-27.** The local record reads the component that only the pick's EquipInit observer sets (src/runtime/combat/tac_pick.cpp, `OnEquipInit`). The pick starts only with `combat.equip_init` and `combat.veil` on (src/runtime/combat/combat.cpp, `Install`), so a stock run (equip_init off) has no local record: `LocalTacMod` returns false on a zero component (src/runtime/scenario/local_equip_read.h, `LocalTacMod`). The op (src/runtime/scenario/scenario_control.cpp, `kReadLocalEquip`) writes `local equipment record: ... source=local record` only when it reads one. Not run.

6. **The run path needs a whole-log read: waived by the owner, 2026-11-27.** It is a harness item. `port`, `cat` and `stock` are read over the run, not a window. No line is missing here.

7. **Caps: partly.** The counts come from the game's counters, not from log lines (src/runtime/combat/pass_records.h, `Pass`; `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, `PassCounters`), so a dropped line cannot change them. The `selected` and `pass records` lines go through veilnet's `Log`, whose Info lines stop after `kInfoCap` = 20000 (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, `kInfoCap`), so a very long run can drop them.

## Not checked

- Whether another player's use moves the four use counters that `WatchUses` reads (`src/runtime/patch/ec_rules.h`). The veil counter is written by this machine's send (`CountedSend`, `src/runtime/combat/barrier_copies.cpp`). The teleport counter is bumped by the translocator script's hook (`TeleportHook` in `src/runtime/combat/bindings/loc_script.cpp`, registered where the veil is, `src/runtime/combat/combat.cpp`). The point and overcharge counters are written by game scripts that are not in this tree. The `used` line assumes this machine's uses only.
- Whether the skip counter counts only this machine's uses, and whether it rises once per use. `skipped` assumes so.
- The `va=` value of the install line when the game image is relocated.
