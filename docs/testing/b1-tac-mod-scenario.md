# B1 tac-mod scenario: the spec for the harness

The rows this spec reads are in the In-match table of `docs/testing/smoke-checklist.md`: I06 (the selection), I07 (the one detour on EquipInit), I08 (the local use of a tac mod), I09 (the skip line) and I10 (the stock ground truth). I06 and I07 are the B1 rows of #2876; I08 to I10 extend them. The harness items below are tracked by #2875.

Nothing here has been run. Every line below is read from the code, and each value is written as the harness reads it.

The harness package is `tools/internal/harness`: `Expect` (harness.go:19) names one value and its query, `ReadPass` (harness.go:66) reads one pass, and `Check` (harness.go:34) is one value's result. A text value is compared exactly with `WantText` (harness.go:28-30). The query type is `gamelog.Query` (Tag, Event, Msg), and a pass is the window between two marker records (`Window(from, to Hit)`), both in `tools/internal/gamelog/find.go`. The run-level reader (item 6) is tracked by #2875.

## The values of a pass

Each value is a `gamelog.Query` with one named capture. `Capture` names the group the pass reads.

```go
// Read from the window of one pass. Each comment names the item of the list below that answers the value.
harness.Expect{Name: "selected", Capture: "selected", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `selected: (?P<selected>.+)$`}} // I06. Written once per pass at the pass end (src/runtime/combat/pass_records.h:52-55). Its name is compared as text with WantText (item 3)

harness.Expect{Name: "used", Capture: "used", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `module=veilnet (?P<used>veil|point|overcharge|teleport) used here: token here, [0-9a-f]{8} sent to the server`}} // I08. Written once per counter change in a tick, not per pass; its type is text (item 3)

harness.Expect{Name: "skipped", Capture: "skipped", Query: gamelog.Query{Tag: "NEVR.COMBAT",
    Msg: `pass records: uses V=[0-9]+ P=[0-9]+ T=[0-9]+ O=[0-9]+ skipped=(?P<skipped>[0-9]+)$`}} // I09. Written once per pass at the pass end; the count is that pass's own (items 2 and 4; src/runtime/combat/pass_records.h:58-60)
```

The `used` line names the type of a use that `WatchUses` reads from the four use counters of this client (`src/runtime/patch/ec_rules.h`). `WatchUses` gives at most one use per counter per pass of the Tick loop (about every 10 ms: `Sleep(10)` plus the pass's work), and no line for a type the watcher does not carry, so the line is written once for each counter that changed in a pass, with an id that depends on that counter's value and index, so two counters that change in one pass give two lines; two uses of one type in one pass give one line. The selected name pairs with the type as follows: `UMBRAL VEIL (smoke)` with `veil`; `POINT (point)` with `point`; `OVERCHARGE (buff)` with `overcharge`.

The effect lines of I08 (`a barrier wall took a token`, `a heal bubble took an overcharge token` and the others) read counters that the relayed uses of other players can also move: the relay path adds tokens on the server (`AddToken` in `src/runtime/combat/veilnet.cpp`) and on a client (`AddToken` in `src/runtime/patch/ec_rules.h`). Whether a given effect counter moves for another player's use is not checked. The spec does not read the effect lines for the pass values.

## The pass window

```go
// Written by the pass-mark op (item 1; src/runtime/scenario/scenario_control.cpp:792).
from := gamelog.Query{Tag: "NEVR.SCENARIO", Msg: `pass start n=(?P<pass>[0-9]+)`}
to := gamelog.Query{Tag: "NEVR.SCENARIO", Msg: `pass end n=(?P<pass>[0-9]+)`}
```

## The path of the run

The lines below are written once: the install line when the binding installs at boot (the conditions of I06), and the stock line when the veil group is off. They are read over the whole log, not a pass window (item 6). Whether the install falls before the first pass marker is not checked.

```go
port := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `hook applied module=equip_init name=EquipInit`}     // I06, I07: the switched build
cat := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `hook applied module=veilnet name=\(PVOID\)HookedEquipInit`} // writes only in a build that is not this tree
stock := gamelog.Query{Tag: "NEVR.COMBAT", Msg: `feature off name="UMBRAL VEIL and the combat net" key=combat.veil`} // I10: the ground truth
```

This tree's `src/runtime/combat/veilnet.cpp` names no `HookedEquipInit`, so a run of this tree writes no `cat` line. A run that finds `cat` was made from a build that is not this tree, and it is not judged against this spec.

## The rules

- **Run.** The path is PORT when `port` finds one record and `cat` none; STOCK when `stock` finds one and `port` none. Any other result is an error: the run is not judged.
- **Pass, on PORT.** PASS when `selected` names the tac mod the scenario selected, every `used` record of the pass names that tac mod's type, and `skipped` does not rise within the pass. FAIL when one of those differs. ERROR when a value has no record in the pass or more than one, which is the harness's own rule: an error is not a fail.
- **Scope.** The `used` query matches only the Info form of the line, so a use made before a server connection is seen is not counted. The scenario does not use the translocator. A translocator use in a pass is one more `used` record: alone, it FAILs the pass rule (its type is not the selected type); next to another use, the pass is an ERROR, since a value is read from one record.
- **Ground truth.** The stock run gives the expected value of each pass, which the PORT run must match. A stock run writes no `selected` or `used` line (I10), so these expected values have no source yet (item 5).
- **Must fail.** Before the scenario is trusted, one copy with a wrong expected value must come back red on that value, naming its pass. A name or a type is compared with `WantText` (item 3). The expected values still need their source (item 5).

## The lines the harness reads (#2876)

Each line states its state in the tree now, checked against release/v6.20.0.

1. **Pass boundaries: written.** `pass start n=<k>` and `pass end n=<k>` come from the pass-mark op (src/runtime/scenario/scenario_protocol.h:32-33 for the text; src/runtime/scenario/scenario_control.cpp:792 for the op). Once per pass.

2. **One record per value per pass: written at the pass end.** `PassEdge` writes one `selected: <name>` line and one `pass records: uses V=<n> P=<n> T=<n> O=<n> skipped=<n>` line (src/runtime/combat/veilnet.cpp:2867-2881; src/runtime/combat/pass_edge.h:9-10). The `used` line is still written once per counter change in a tick, not per pass.

3. **The value is text: answered in the harness.** A text capture is compared exactly with `WantText` (tools/internal/harness/harness.go:28-30). The selection is still written as a name, and the local record writes the name or the hex id when the name is unknown (src/runtime/scenario/local_equip_read.h:56-57). The counts are decimal.

4. **Counts per pass: written.** The counts are differences of the game's counters between the two marks (src/runtime/combat/pass_records.h:5), so the skip count is the pass's own.

5. **No stock value: waived by the owner, 2026-11-27.** The local record reads the component that only the veil group's EquipInit observer sets (src/runtime/combat/veilnet.cpp:1983, in `OnEquipInit`). Veilnet starts only with `combat.veil` on (src/runtime/combat/combat.cpp:175-177), so a stock run has no local record: `LocalTacMod` returns false on a zero component (src/runtime/scenario/local_equip_read.h:25-28). The op (src/runtime/scenario/scenario_control.cpp:840) writes `local equipment record: ... source=local record` only when it reads one. Not run.

6. **The run path needs a whole-log read: waived by the owner, 2026-11-27.** It is a harness item. `port`, `cat` and `stock` are read over the run, not a window. No line is missing here.

7. **Caps: partly.** The counts come from the game's counters, not from log lines (src/runtime/combat/pass_records.h:6; src/runtime/combat/veilnet.cpp:2853), so a dropped line cannot change them. The `selected` and `pass records` lines go through veilnet's `Log`, whose Info lines stop after `kInfoCap` = 20000 (src/runtime/combat/veilnet.cpp:189-200), so a very long run can drop them.

## Not checked

- Whether another player's use moves the four use counters that `WatchUses` reads (`src/runtime/patch/ec_rules.h`). The veil counter is written by this machine's send (`CountedSend`, `src/runtime/combat/barrier_copies.cpp`). The teleport counter is bumped by the translocator script's hook (`TeleportHook` in `src/runtime/combat/bindings/loc_script.cpp`, registered where the veil is, `src/runtime/combat/combat.cpp`). The point and overcharge counters are written by game scripts that are not in this tree. The `used` line assumes this machine's uses only.
- Whether the skip counter counts only this machine's uses, and whether it rises once per use. `skipped` assumes so.
- The `va=` value of the install line when the game image is relocated.
