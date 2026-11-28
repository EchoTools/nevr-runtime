---
name: nevr-game-harness
description: Use when a feature needs its in-game scenario, a ground-truth capture from the running game, or a run of the in-game harness (a scenario that launches the PC client under Wine, drives it and reads values from the runtime's log).
---

# The in-game harness

A scenario starts the game on a copy, drives it through the game's own entry points, and reads its verdict from what the
runtime already logs. This skill is the order of work for one scenario and its runs. Each rule it uses lives in one
home, named in the step: the steps are not copied here.

What the harness is today: the social scenario harness, `docs/reference/social-scenario-harness.md` (how it works,
and the scenario file's parts) and `docs/design/2026-10-01-social-scenario-harness.md` (why). The combat harness of #2875 builds on it: a `-windowed` boot on a per-run copy, driven by scenario ops
(ADR 0052, "The input path"); what it has not settled yet is listed under "Not known yet".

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
| 8 Video | Every run records its display; a video and its run text (`<stamp>-<label>.txt`) sit beside it | Section 8; ADR 0052 "Recording every run" |
| 9 Hands | Bit 20 of the game flags stays set; the hand path's tests of it are patched in stages, the poses and grips come from scenario ops | Section 9; ADR 0052 "The input path"; B008 row 7bn |
| 10 Quest | A Quest run starts with `just quest-run`, ends with `just quest-log`, and needs nobody in the headset; a headset that is a person's is used only with its owner's agreement | Section 10; `docs/reference/quest-unattended-run.md` |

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

Proof runs are `-windowed` runs: the command is `echovr.exe -gametype echo_combat_private -mp -windowed` (ADR 0052, M1.4). A run
without `-windowed` is not proof: it starts the Oculus runtime at boot and stops (run `20261126T0755Z-h3-gfx-1-vr-input`, main
log lines 172 and 173). A `-windowed` run shows the launch, the login and the level load; a feature is proved by the run's own
log lines and its video, as the scenario defines them.

1. The game copy, per run: the harness copies the install, read only and without its `.wineprefix`, as `nevr-build`,
   into the run's own copy under `<work root>/<seat>/`. This departs from AGENTS.md "The game install", where each run
   copies the whole install, `.wineprefix` included; its basis is the owner's ruling J127, and the harness ADR (#2875)
   records the departure. The rest of `run-on-a-copy` holds for the run copy: move out what a run must not start with,
   then `run-copy`. Not built yet (#2875).
2. As `nevr-build`. The run's copy, its prefix and the game run as the user `nevr-build`. A session that is `nevr-build`
   has a user manager, because lingering is on (`loginctl show-user nevr-build -p Linger` reads `Linger=yes`), and it starts
   the scope itself with the bus variables of the next paragraph set. A session of another account makes the scope and runs
   `sudo -n -u nevr-build` inside it (`sudo -n -u nevr-build true` must exit 0); the child stays in the scope (`cat
   /proc/self/cgroup` under it printed `.../nevr-live.slice/run-...scope`).
   The driver, and every gated command a `nevr-build` session runs, set `XDG_RUNTIME_DIR=/run/user/$(id -u)` and
   `DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$(id -u)/bus` before they run. Without the bus the build gate cannot read
   `nevr-builds.slice`, and its slot-build record carries no `peak_mib` or `anon_peak_mib`.
3. The prefix, per run, before the first launch. `launch-client.sh` makes no prefix: it sets `WINEPREFIX` to the copy's
   `echovr/.wineprefix` (`launch-client.sh:114`) and runs no `wineboot`. With `-prefix <template>` the prefix is that
   known-good template; without `-prefix` the harness makes a fresh one with `wineboot -i`, then `wineserver -w`, in the copy's
   `echovr/.wineprefix`. The harness:
   - copies the template, when one is given, into the run's copy (the source is read only; the copy is the run's);
   - removes the sign-in files the template holds (a sign-in of its own, which must not reach a run: a run's sign-in is the
     one step 5.4 copies in);
   - replaces each link under `drive_c/users/*/` (the template's Documents, Desktop, Downloads, Music, Pictures and Videos
     point into the owner's home directory; AGENTS.md "The game install", "Make it safe") with an empty directory; removing a link
     is not a tree delete;
   - checks that no link leaves the copy except under `dosdevices` (`run-copy`'s `leaves-copy:` lines, kept in the
     record). Whether `dosdevices/z:` stays is the harness ADR's decision (#2875).
   A fresh prefix is the default; whether it or the template crashes less is not measured. The measured differences are in
   ADR 0052 ("The run prefix").
   The driver that does this is scratch and not in the repo yet (#2875).
4. The sign-ins. The saved sign-ins, the server's and the client's, are kept under nevr-runtime-test's `secrets` in
   the work root (`nevr-build` can read and write each. A `nevr-build` session checks it with `test -r` and `test -w` itself;
   a session of another account checks it with `sudo -n -u nevr-build test -r` and `test -w`, which must exit 0).
   - Before launch, copy each into the run prefix's nevr root (`drive_c/users/nevr-build/AppData/Local/nevr/echovr`)
     at mode 0600. After the run, write each back to `secrets`, because a refresh during the run can rotate it.
   - Never print one, and never leave one in a run directory after the run.
   - Never ask for a device code: a failed sign-in is a finding, read from the run's log.
   The launch scripts exit 3 when the copy holds a sign-in at their start (AGENTS.md "The game install"); AGENTS.md
   "Client login test mechanics" and "A dev server on the production game service" say when a client and a server
   run take theirs. The exact moment the harness copies them is the harness ADR's decision. Not built yet (#2875).
5. The scope and the display: confirm `Xvfb :101` is in `ps` first. The runner starts Xephyr when `:101` is not
   ready (`ensure_xephyr`, `tools/scenario/run_scenario.py:431-436`), which opens a window on the owner's desktop.
   Then, from the run's session. A `nevr-build` session has no `sudo` (`sudo -n -u nevr-build true` exits 1 there: this
   account is not in sudoers). It sets the bus variables before `systemd-run`:

   ```sh
   XDG_RUNTIME_DIR=/run/user/$(id -u) DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$(id -u)/bus \
   systemd-run --user --scope --slice=nevr-live.slice \
     env -u WAYLAND_DISPLAY DISPLAY=:101 NEVR_GAME_ROOT=<run copy> NEVR_RUNTIME_WORK_ROOT=<work root> \
     <the harness command>
   ```

   A session of another account runs the game as `nevr-build` through `sudo`, inside the scope:

   ```sh
   systemd-run --user --scope --slice=nevr-live.slice \
     sudo -n -u nevr-build env -u WAYLAND_DISPLAY DISPLAY=:101 NEVR_GAME_ROOT=<run copy> NEVR_RUNTIME_WORK_ROOT=<work root> \
     <the harness command>
   ```

   In the `sudo` form, `sudo` passes the session's `DISPLAY=:0` through unless it is set again (`sudo -n -u nevr-build env`
   printed `DISPLAY=:0`), so `DISPLAY=:101` is set after `sudo`, never before it. Neither form has been run end to end:
   `not checked`.
6. One game run at a time; never judge a run before 45 s (AGENTS.md "Startup timing").
7. The run's end step removes its copy of the game, whatever the verdict, once the record step has copied the evidence out
   (the main logs; the self-update's crash marker, pending and state files (`update/crashed`, `update/pending.json`, `update/state.json`); the crash reports under the nEVR root, and the redirected `_temp` crash folders under it; the game's own `_temp`
   crash folders in the install folder and in `bin/win10`, when the redirect is not installed; and the r14 logs, redirected under
   the nEVR root or, when it is not installed, in the game folder). `-keep-game` keeps the copy, and so does a copy whose record
   or stop step failed, or that still holds a game-written sign-in; `result.json` names what was removed (`removed_game`) or why the copy stayed (`game_kept`). The
   run's output (its log, `result.json`, the record) waits for the commit that cites it (AGENTS.md "Everything in the work
   root has a named end").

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

## 8. The video and the run text (acceptance 10)

- Every harness run records its display from just before the launch until the launch returns: `ffmpeg -f x11grab` of `:101`
  (or of the watch-mode display), niced (`nice -n 10`), in the run's own scope (`nevr-three-rec-<stamp>`). The recorder runs
  outside the game process, so it changes nothing the run measures (ADR 0052, "Recording every run").
- One file per run: `$NEVR_RUN_VIDEO_DIR/<stamp>-<label>.mp4` (a per-machine input with no default; the run fails before launch with a line that names it when it is unset). The folder is
  group-writable by `nevr-src`, and the seat writes into it.
- Beside each video, `<stamp>-<label>.txt`, plain text, no ledger ids: the milestone, the build's commit, the flags, the prefix
  template, the `scenario.yaml` keys; how the run ended (passed, failed or crashed, and where in the video); and the key log
  lines, each with its video offset (mm:ss) and its line in the run's main log.
- A recording that cannot start is an `ERROR` line in the driver's log (`driver.log`) and in the run directory's `README.md`,
  and the run's text (`<stamp>-<label>.txt`) says there is no video. A video folder that is not writable fails the run before
  launch, with a line that names it, so no run is made without a place for its text. A recorder still running 30 s after the launch returns is
  killed: its driver log and `README.md` get an `ERROR` line, and the run's text says the video may be unfinished. A video that is missing or
  empty is named as such in the run's text. Nothing is skipped silently.
  A driver killed outright, rather than exiting, runs no exit handler: its run text is not written, and the video is then the
  only record of that run. The driver is started detached, so that a shell's end does not kill it.
- Every video is kept. Nothing is deleted without the owner's word. Runs from before the recorder have no video and are not
  re-run for one.

## 9. The hands (B008 row 7bn)

The harness drives a combat round's hands in the `-windowed` boot, the way ADR 0052 "The input path" records. The ops and keys
live in `src/runtime/scenario/` on the test branch `worktree-b008-7bn-scenario-hand-pose` (not on release/v6.20.0; test build only,
never shipped):

- `hand_pose` (`grip`, `track` with `connected`, `enable`, `hand`, `pose`, `rotation`, and `bind`) pins or logs the hand input of
  the one mouse-driven hand and masks the mouse while it pins; `mc_values` sets the motion-controller device's input values;
  `team_ready` sends a team's ready event so a combat round can go live.
- `scenario.yaml` `vr_hands: true` with `vr_hands_stage: 1 | 2 | 3` (cumulative) patches the hand path's tests of bit 20 of
  `[[0x1420A0478]+0x7AE0]` through `nevr_checked_patch` (bytes checked; a mismatch skips the site and logs it; one line per site
  and an N of M). Bit 20 itself stays set: the renderer, the init and every other reader see the stock windowed state.
- Run order: the baseline, then stage 1 with the track-both poses, and stage 2 only if stage 1 shows the hands and the grip or
  trigger does not register. Runs `20261126T0815Z-h3-hands-0-stock-baseline` to `-3-stage3`: every stage boots to in game with no
  exception, and stage 1 shows both hands (the windowed hand-pose writer no longer runs: no `hand pose pinned` and no `hand
  table` line). Not tested: the grip, the trigger, which hand index is the left one, and whether the weapon is drawn.
- Never clear bit 20 to get the hand path: with it clear the boot starts the real OVR init and stops, and the full VR state
  crashes the render passes (the runs are listed in ADR 0052, "The input path").
- Leave alone the mouse bindings (`0x140A00110`, `0x140A7B5A0`), the bit-23, bit-24 and bit-31 tests, and `fcn.140744A00`'s
  copies of the bit.

## 10. A Quest run

The harness above is the PC client under Wine. A Quest build is run on a headset over adb: `just quest-run` starts the game with
nobody wearing the headset and returns at the lobby, and `just quest-log` pulls the run's log (`tools/cmd/quest-run`,
`docs/reference/quest-unattended-run.md` is the one home of its commands, files, exit codes and what is measured). The
rest of this file holds: a scenario's value comes from a line the game or runtime already writes, the program's own log is read
first, and the run's record is kept. What differs: the Quest run log is `nevr-<timestamp>.jsonl` in the game's log folder on the
headset, a logcat dump taken after the run may have lost the game's lines (read the stream `quest-run launch` keeps), and a run
on a person's headset starts only with its owner's agreement.

## Not known yet

Each answer is recorded, when found, in the harness ADR (#2875), and this skill is changed to cite it.

| Question | Status |
| --- | --- |
| Whether the hand's grip and trigger reach the fire path under `vr_hands` (its container lookup, `FUN_14049D990`, is not traced to its writer), and which hand index is the left one (section 9) | Not known: untested; stage 1 shows both hands |
| Whether a fresh prefix (the default) or the install's `.wineprefix` template (`-prefix`) crashes less: a crash was reported, not measured by the seat | Not known: the measured differences are in ADR 0052 ("The run prefix"); the run that decides it is not run |
| Whether a `-windowed` round spawns the hands and weapon, so whether any input there can fire | Not known |
| The `-gametype` text that starts a combat match with `-offline -level mpl_combat_dyson` | Not known |
| The terminal and lobby the combat scenario uses, and N | Not decided |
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
| A prefix carried over from an earlier run | A new prefix per run: fresh with `wineboot -i` by default, or the template with `-prefix`, sign-ins removed, links replaced (step 5.3) |
| A run with no video, or a recorder that failed without a line | The `ERROR` line in the driver's log and the run directory's README; the run's text says there is no video (section 8) |
| The run copy removed by the harness, or kept until the commit lands | The end step removes it once the record step has copied the evidence out; `-keep-game`, or a failed record or stop step, keeps it, and `result.json` says why (`game_kept`) (step 7) |
| A device code asked for when a sign-in fails, or a sign-in printed or left in a run directory | A failed sign-in is a finding; sign-ins go back to `secrets` (step 5) |
| A green run with no record, or a record write that failed silently | The run fails (step 7) |
