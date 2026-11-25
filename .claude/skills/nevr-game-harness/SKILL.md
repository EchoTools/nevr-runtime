---
name: nevr-game-harness
description: Use when a feature needs its in-game scenario, a ground-truth capture from the running game, or a run of the in-game harness (a scenario that launches the PC client under Wine, drives it and reads values from the runtime's log).
---

# The in-game harness

A scenario starts the game on a copy, drives it through the game's own entry points, and reads its verdict from what the
runtime already logs. This skill is the order of work for one scenario and its runs. Each rule it uses lives in one
home, named in the step: the steps are not copied here.

What the harness is today: the social scenario harness, `docs/reference/social-scenario-harness.md` (how it works,
and the scenario file's parts) and `docs/design/2026-10-01-social-scenario-harness.md` (why). The combat harness of #2875 builds on it; what it has not settled yet is listed under "Not known yet".

## Quick reference

| Step | Rule | Home |
| --- | --- | --- |
| 1 Write | Steps and ops the runner knows; values from lines the game or runtime already writes | `tools/scenario/run_scenario.py` `STEP_KINDS`; `src/runtime/scenario/scenario_protocol.h` `Op` |
| 2 Capture | No hook on a per-hit or per-frame path to read a number | ADR 0038 decision 2, ADR 0051 rule 3 |
| 3 Ground truth | Stock: our feature off. New feature: Cat's build. Neither: the owner's call, written down | Below |
| 4 Must fail | One run with a wrong expected value, shown red, before the scenario is trusted | Below; `mutant-proof` for the code |
| 5 Run | A per-run copy of the install, as `nevr-build`, prefix without home links, sign-ins in and back, own scope in `nevr-live.slice`, Xvfb `:101` | J127 (a departure from AGENTS.md "The game install"); `run-on-a-copy`; AGENTS.md "Builds", "Client runs go on the nested display" |
| 6 Read | The program's own log first, then the run's result | AGENTS.md "Analysis: read what the program wrote, before anything else" |
| 7 Record | Who, what, when, outcome; a record that cannot be written fails the run | ADR 0044 rule 13 (`tools/internal/runlog`) |

## 1. Write the scenario

1. Name the player action and the line that proves it in `docs/testing/smoke-checklist.md` first (its "How to use"
   says what a row holds). The scenario automates that row; a feature with no row has no scenario yet.
2. Use only the step kinds the runner has: `wait_log`, `expect_log`, `state_until`, `inject`, `fire`
   (`STEP_KINDS`, `tools/scenario/run_scenario.py:71`). A `fire` or `inject` uses only an op the endpoint has (`Op`,
   `src/runtime/scenario/scenario_protocol.h:17-19`); a step's fields are those `tools/scenario/smoke.yaml` and
   `docs/reference/social-scenario-harness.md` ("Parts", "Scenarios") show. The endpoint is compiled only into the
   `mingw-scenario` preset (`CMakePresets.json:70`), which `just scenario NAME` builds (`just preset=mingw-scenario
   build`) before it runs the scenario. An op that does not exist is new runtime code: it goes through `nevr-builder` and its seam
   skills, not into the scenario.
3. Every value the scenario checks comes from a line the behaviour already writes (the runtime's JSONL log, Rule 17 of
   `docs/standards/logging.md`), or from a read made outside the measured path (step 2). Write the pattern so it
   captures the value, not only its presence.
4. A scenario of N passes yields one structured result per run: per pass, each value read and the log line it came
   from (file and line number of the run's log). Not built yet (#2875): `result.json` today holds the verdict, the
   steps and the state changes, with no per-pass values (`build_report`, `tools/scenario/run_scenario.py:112-116`).
5. New harness code is Go (ADR 0044 rule 1). Whether `tools/scenario` is wrapped or ported is the harness ADR's
   decision (#2875); until it lands, a scenario is a YAML file under `tools/scenario/scenarios/`.

## 2. Capture never changes what it measures

- No hook, probe or log line is added on a path the game runs per hit or per frame in order to read a number. A
  function is hot when ADR 0038 decision 2's measurement records one call per frame or more; ADR 0051 rule 3 forbids a
  wrapper or byte patch on it. When a path's call rate is not plainly per event, measure it first (ADR 0038 decision 2).
- Read a value from a line the behaviour already writes, or from a read outside that path (a per-event line, the
  endpoint's `state` op, the end of a pass).
- If no such line exists, the missing line is a runtime change of its own, reviewed for its call rate, never a
  side effect of the scenario.

## 3. Ground truth: where an expected value comes from

| The behaviour is | Its ground truth | The run |
| --- | --- | --- |
| Stock game behaviour we reproduce (B1, tac-mod selection at EquipInit, #2876) | The game's own code: the same scenario on nevr-runtime with our version of the feature switched off | The stock run, recorded beside the feature's run |
| A new feature (OVERCHARGE, Cat's other additions) | Cat's working build, run through the same harness and scenario | The Cat-build run, recorded beside ours |
| A value neither run settles | The owner's call, written down where the value is (the test, the scenario, the issue) with the date | No run decides it |

- The reconstruction agreeing with itself never counts: a value read from our port, our reconstruction or its tests
  is not ground truth.
- A record layout follows the class of the record it is in.
- The ground-truth run and the feature run differ in one variable only (the feature switched, or the build), same
  scenario, same copy shape, same passes.

## 4. The must-fail check

Before a scenario is trusted for a feature:

1. Copy the scenario with one expected value deliberately wrong (a value no correct run can produce).
2. Run it the same way as the real one (step 5).
3. It must come back red, on that value, naming the step. Keep the red result and the line it names in the record.
4. A scenario whose wrong copy passes proves nothing: fix the pattern or the read, and run the check again.

This is about the scenario. A change to code the scenario covers also carries its mutants (`mutant-proof`).

## 5. Run it

1. The game copy, per run: the harness copies the install, read only and without its `.wineprefix`, as `nevr-build`,
   into the run's own copy under `<work root>/<seat>/`. This departs from AGENTS.md "The game install", where a human
   makes a pristine copy and each run copies that; its basis is the owner's ruling J127, and the harness ADR (#2875)
   records the departure. The rest of `run-on-a-copy` holds for the run copy: move out what a run must not start with,
   then `run-copy`. Not built yet (#2875).
2. As `nevr-build`. The run's copy, its prefix and the game run as the user `nevr-build`, through `sudo -n -u
   nevr-build` (`sudo -n -u nevr-build true` exits 0 for the seat). `nevr-build` has no user
   manager (`loginctl show-user nevr-build`: "not logged in or lingering"), so the seat makes the scope and `sudo` runs
   inside it; the child stays in the scope (`cat /proc/self/cgroup` under it printed `.../nevr-live.slice/run-...scope`).
3. The prefix, per run, as `nevr-build`, before the first launch. `launch-client.sh` makes no prefix: it sets
   `WINEPREFIX` to the copy's `echovr/.wineprefix` (`launch-client.sh:114`) and runs no `wineboot`. The harness:
   - makes the prefix with `wineboot -i`, as `tools/lib/wine_prefix.sh` does for the tests;
   - replaces each link under `drive_c/users/nevr-build/` (Documents, Desktop, Downloads, Music, Pictures, Videos,
     Templates: a Wine prefix links them into the home directory, AGENTS.md "The game install", "Make it safe") with an
     empty directory;
   - checks that no link leaves the copy except under `dosdevices` (`run-copy`'s `leaves-copy:` lines, kept in the
     record). Whether `dosdevices/z:` stays is the harness ADR's decision (#2875).
   Not built yet (#2875).
4. The sign-ins. The saved sign-ins, the server's and the client's, are kept under nevr-runtime-test's `secrets` in
   the work root (`nevr-build` can read and write each: `sudo -n -u nevr-build test -r` and `test -w` exit 0).
   - Before launch, copy each into the run prefix's nevr root (`drive_c/users/nevr-build/AppData/Local/nevr/echovr`)
     at mode 0600. After the run, write each back to `secrets`, because a refresh during the run can rotate it.
   - Never print one, and never leave one in a run directory after the run.
   - Never ask for a device code: a failed sign-in is a finding, read from the run's log.
   The launch scripts exit 3 when the copy holds a sign-in at their start (AGENTS.md "The game install"); AGENTS.md
   "Client login test mechanics" and "A dev server on the production game service" say when a client and a server
   run take theirs. The exact moment the harness copies them is the harness ADR's decision. Not built yet (#2875).
5. The scope and the display: confirm `Xvfb :101` is in `ps` first. The runner starts Xephyr when `:101` is not
   ready (`ensure_xephyr`, `tools/scenario/run_scenario.py:431-436`), which opens a window on the owner's desktop.
   Then, from the seat:

   ```sh
   systemd-run --user --scope --slice=nevr-live.slice \
     sudo -n -u nevr-build env -u WAYLAND_DISPLAY DISPLAY=:101 NEVR_GAME_ROOT=<run copy> NEVR_RUNTIME_WORK_ROOT=<work root> \
     <the harness command>
   ```

   `sudo` passes the seat's `DISPLAY=:0` through unless it is set again (`sudo -n -u nevr-build env` printed
   `DISPLAY=:0`), so `DISPLAY=:101` is set after `sudo`, never before it. That the whole run works this way end to end
   is `not checked`.
6. One game run at a time; never judge a run before 45 s (AGENTS.md "Startup timing").
7. The harness deletes no tree. The run copy ends when its run ends; only the run's output (its log, `result.json`,
   the record) waits for the commit that cites it (AGENTS.md "Everything in the work root has a named end"). The copy
   is removed as `nevr-build`, by its exact path, the way AGENTS.md "Scratch is per agent" says.

## 6. Read it

Read the run's own JSONL log first, then `result.json`. Quote each value with its log line. A run that went red is
explained from its log before anything is changed (AGENTS.md "Analysis").

## 7. The run's record

Every harness run writes a record: who (`USER`), what (the scenario, the build, the copy), when, and the outcome. A Go
harness writes it with `runlog.Invocation` (`tools/internal/runlog/runlog.go:212-225`: an `invoked` record with the
user and arguments, a `finished` record with the outcome), whose failure to open or write the log is a line on
standard error and a non-zero exit (ADR 0044 rule 13). A run whose record cannot be written fails, whatever the game
did. Where the record lives for a run as `nevr-build` (its default state directory is under that user's home) is the
harness ADR's decision (#2875).

## Not known yet

Each answer is recorded, when found, in the harness ADR (#2875), and this skill is changed to cite it.

| Question | Status |
| --- | --- |
| The input seam: the controller-state struct, a fake `LibOVRRT64_1.dll`, or the DirectInput pad (054c:0268, 0810:0001, `src/runtime/patch/dinput_enumerate_rules.h`) | Not known |
| Whether desktop mode (`-windowed`, No VR) spawns the hands and weapon, so whether any input there can fire | Not known |
| The `-gametype` text that starts a combat match with `-offline -level mpl_combat_dyson` | Not known |
| The terminal and lobby the combat scenario uses, and N | Proposed by the seat, confirmed by the owner |
| Whether `dosdevices/z:` stays in the run prefix | The harness ADR decides |
| Where a `nevr-build` run's record lives | The harness ADR decides |
| The moment the harness copies the sign-ins into the run prefix | The harness ADR decides |
| The harness command that step 5 runs, and how a feature is switched off for its stock run | The harness ADR decides |

## Common mistakes

| Mistake | What to do instead |
| --- | --- |
| The expected value read from the port, its reconstruction or a test of it | The stock run or Cat's build (step 3) |
| A probe or hook added on the per-hit path to read the value | A line the behaviour already writes, or a read outside the path (step 2) |
| The must-fail check done by mutating the port only | A wrong expected value, run, shown red (step 4) |
| The game run as the seat, or with `DISPLAY` set before `sudo` | `sudo -n -u nevr-build env -u WAYLAND_DISPLAY DISPLAY=:101` inside the scope (step 5) |
| A prefix whose `drive_c/users` folders link into a home | Replace each link with an empty directory before the first launch (step 5) |
| The run copy or prefix removed by the harness, or kept until the commit lands | It ends with its run; the scratch rule removes it, by exact path (step 5) |
| A device code asked for when a sign-in fails, or a sign-in printed or left in a run directory | A failed sign-in is a finding; sign-ins go back to `secrets` (step 5) |
| A green run with no record, or a record write that failed silently | The run fails (step 7) |
