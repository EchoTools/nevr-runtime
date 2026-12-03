---
# atwd read contract
read: whole
read_via: cat docs/adr/0052-in-game-harness.md
audience: all
areas: [harness, tooling-go, pc-combat]
summary: A Go harness is proposed to run a combat scenario on a per-run copy as the build user and read its values from the log.
---

# ADR 0052: the in-game harness runs a combat scenario on a per-run copy as the build user and reads its values from the runtime's log

Status: proposed (#2875). Decisions 1 to 8 are made; open points are under Open points. Built: decisions 1, 2, 3 and 5, as the command `tools/cmd/game-harness` (6 files) and the package `tools/internal/gameharness` (82 files: 20 sources, 32 tests, 30 test data files; run lifecycle `lifecycle.go`, result and record `result.go` and `record.go`, must-fail check `mustfail.go`), first landed in commit e10d0b0b6; the steps are in `docs/runbooks/game-harness-run-lifecycle.md`. The Python runner `tools/scenario/run_scenario.py` remains beside it (Consequences). Builds on ADR 0044 (tools are Go), ADR 0038 and ADR 0051 rule 3 (hot paths), ADR 0039 (one owner). Decision 8 records two departures from AGENTS.md.

## Context

No tool runs a combat test in the game without a person (#2875). The social scenario harness (`docs/reference/social-scenario-harness.md`, `tools/scenario/run_scenario.py`, endpoint `src/runtime/scenario/scenario_control.cpp`, `mingw-scenario` preset only) has no move, aim, trigger or equipment op (`Op` in `src/runtime/scenario/scenario_protocol.h`) and its `result.json` holds no value read per pass.

Owner's acceptance (#2875; brief 20): launch the game, join a lobby, move the player to the terminal, raise the hand, fire 40 s, idle 40 s, fire 40 s, repeat N times, read the values from the runtime's structured log on each pass. Input goes through the game's own input seam. One scenario with a deliberately wrong expected value is shown red before the harness is trusted. Ground truth comes in two classes. Capture never changes what it measures. The Wine prefix runs as the build user with no folder linked into a home; nothing deletes a tree. A run whose record cannot be written fails loudly.

Moved: `docs/audits/2026-11-25-harness-m1-launch-and-join.md`.

Measured (M1.2, 2026-11-25): without `-noaudio`, as `nevr-build` (no user session, no audio server), the game crashes in Wwise's XAudio2 start (`XAudio2_8.dll` +0x7987, `0xC0000005`); with it the baseline logs in in 13 s. Every harness run passes `-noaudio`.

Measured (M1.3): `-offline -gametype echo_combat -level mpl_combat_dyson` does not reach combat: the game starts the Dyson load, then loads `mnu_master`, logs in anyway (`-offline` still logs in, #728) and idles. `echo_combat` is a game type of `src/runtime/server/game_type_table.h`.

Measured (M1.4): the private-match route reaches a combat level: `fire invite_create` (experience `combat`, mode `capture`, map 1: Dyson via `nevr_invite::PlanRequest`), then `fire invite_resolve` with the returned code (never printed). The client joins and starts `Loading level 'mpl_combat_dyson'`; the load fails after 145.8 s on `CGLightMapResource` `0x1A6CA7CFC25A4940` (#2877; same failure on the owner's install with 6.18.1 on 2026-11-16).

Measured (M1.6): with `assets.labels.combat_content: off` in `config.yaml` Dyson loads (209608 ms, no `CGLightMapResource` error); with the live CDN set Dyson and Fission fail on `CGLightMapResource` `0x1A6CA7CFC25A4940`. The manifest carries seven `combat_content` records of that name and one `empty` record (type `0x7b9a4c9fd03f37eb`).

Measured (M1.6): in every joined run the veilnet line from its EquipInit detour (`LOADOUTS: own equipment (component 25)`, then `selected: Repair Matrix (heal)`) appears at the end of the `r14_glb_global_mp` load, before `lobby session success` and any combat level. B1's scenario (#2876) needs a join to `r14_glb_global_mp`, not a finished combat level; an arena or social join is not measured.

## Decision

1. **Go, ported.** New harness code is Go in `tools/` (ADR 0044 rule 1): command `game-harness` in `tools/cmd`, package `gameharness` under `tools/internal` (both exist, #2875). `tools/scenario/run_scenario.py` is ported, not wrapped (ADR 0044 rule 3: it gains per-pass values, a run record, prefix steps and the sign-in copy). The YAML format and step kinds (`wait_log`, `expect_log`, `state_until`, `inject`, `fire`) are kept so the 26 social scenarios run unchanged; the port proves itself by ADR 0044 rule 14. `launch-client.sh` and `tools/lib/game_install.sh` stay shell (ADR 0044 rule 4); the harness starts the game through `launch-client.sh`.

2. **Run lifecycle.** One run, in a fixed order; each step is a command the harness runs and logs; a failing step ends the run red naming it. The install is the read-only source (decision 8); nothing is written to it, deployed into it or run from it. Steps, commands and paths: `docs/runbooks/game-harness-run-lifecycle.md`.

Moved: `docs/runbooks/game-harness-run-lifecycle.md`.

   Sign-in: the saved client sign-in is copied, mode 0600 as `nevr-build`, into a per-run store (`<run>/wr/creds/client/.credentials.json`; `NEVR_RUNTIME_WORK_ROOT=<run>/wr`), which `launch-client.sh --creds client` links into the nevr root after making its own checks. Reason: the owner's ruled copy happens (decision 8), the launcher's refusals and save-back stay with no script change, and nothing races the launcher to place a file. The saved sign-in itself is never linked.

   After every run the per-run store is copied back over the saved sign-in (the token rotates on every login), compared byte for byte, and removed. A failed write-back fails the run and keeps the per-run file, named, for a person.

   The run copy is removed by the run's end step, not by the seat: the amendment below gives the rule.

3. **Result and record.** One JSON document per run, `<work root>/game-harness/runs/<UTC stamp>-<scenario>/result.json`: scenario, build (`NEVR-BUILD` literal and sha256), copy path, `leaves-copy:` lines, user, start, end, verdict, each step, and per pass the values read, each with log file, line number and line. The run record (who, what, when, outcome) is written with `runlog.Invocation` (`tools/internal/runlog`) under `XDG_STATE_HOME=<work root>/game-harness/state`, not under `nevr-build`'s home; a record that cannot be opened or written fails the run (ADR 0044 rule 13). Each command to the control endpoint is recorded before it is sent and its reply after, so none reaches the game unrecorded (`tools/scenario/control.py` records only after the reply, M1.4).

4. **Ground truth, two classes.** Stock behaviour we reproduce (B1's tac-mod selection at EquipInit, #2876): the same scenario with our feature switched off. A new feature (OVERCHARGE and the other EchoCombat additions): the same scenario on the EchoCombat author's working build. A value neither settles is the owner's call, written where the value is, dated. A value read from our port, its reconstruction or its tests is never ground truth.

   Use one `config.yaml` key per combat feature (table in `src/runtime/combat/combat_settings.h`) under AGENTS.md 'Config and service redirects'. Pass it through `launch-client.sh --config <config.json>`. Compare feature-on and feature-off runs with the same build and change only that key.

   Apply ADR 0039 decision 5 when a feature and a base-game replacement share an entry. The feature switch controls the feature input. To measure equivalence of the replacement itself, take ground truth from a run of the game's stock implementation.

5. **Must-fail check.** Before a scenario is trusted for a feature, a copy with one expected value no correct run can produce is run the same way and must come back red on that step, naming it; the red result is kept in the record. A copy that passes means the pattern or the read is wrong; fix the scenario before use.

6. **Capture rule, and how a count is measured.** No hook, probe or log line is added on a path the game runs per hit or per frame to read a value. A value comes from a line the behaviour already writes or from a read outside that path (the endpoint's `state` op, a per-event line, the end of a pass); a missing line is a runtime change of its own, reviewed for its call rate. A call rate or other count the harness needs is measured by a method that leaves the measured path untouched: a sampling profiler (for example `perf` on the Wine process, resolving the game's addresses) or a count or line the game or runtime already writes; never a counting hook or detour on the measured path. Scope: this rule covers the harness's own measurements and no others. ADR 0052 decision 6 amends ADR 0038 counting for the harness's own measurements ONLY; ADR 0038 stays the rule for every other measurement.

   First measurement owed: calls per frame of `DispatchComponentEvent` (`0x140510060`, B008 7bg, owner B2), for #2869's filter.

7. **Input seam.** Scenario ops on the game's own hand path in a `-windowed` boot (see 'The input path'), in `src/runtime/scenario/`, compiled only by the `mingw-scenario` preset. The equipment setters (`src/runtime/patch/equipment_refire.h`) and `ability_activate` drive state, not input: they may serve a pass's set-up, never count as the input seam.

8. **Two departures from AGENTS.md 'The game install' and 'Client login test mechanics'.** (a) AGENTS.md has each run copy the whole install, `.wineprefix` included; here each run copies the install without its `.wineprefix`, read only, as `nevr-build`, and makes its prefix per run (template copied, sign-ins removed, home links replaced by empty directories). (b) AGENTS.md links a test client's sign-in (`--creds`) and never copies it; here the saved sign-in is copied in at 0600 and written back after the run.

   When this ADR is accepted, AGENTS.md 'The game install' and 'Client login test mechanics' name this procedure as the harness's, so the two documents do not disagree.

## Amendment: step kinds, the join, the create retry, the wait

- **Step kinds (decision 1): six, not five.** `op` sends one named control op with its fields (`op: {name: <op>, ...}`, #2875). The other five are `wait_log`, `expect_log`, `state_until`, `inject` and `fire`. `op`, `inject` and `fire` send control commands to the game; `wait_log` and `expect_log` only read the log, and `state_until` only asks the control endpoint for its state.
- **The join (decision 2).** A scenario header `join: invite` (the only value accepted) makes the harness wait for the logged-in line, create an invite, resolve it and wait for the service's grant, before the scenario's own steps. A join-declared scenario is launched without `-mp` (#2875).
- **The create retry (#2919).** The invite create is sent again every 30 s while the service answers `503 unavailable`, for the run's wait budget. A try starts only before the budget ends. The endpoint hands each answer over once, so the answers waiting before a send are read first. Any other answer ends the step at once. When no try can start, the step is red and names the 503 on every try.
- **The refusal classification (#2923).** A timed-out step names a lobby refusal given by the service, and otherwise says whether the game was loading or stalled. The label names the timeout that ended the wait.
- **`-config` and the wait budget.** `-config <file.yaml>` stages a game configuration for a run in a directory beside the runs, its path and sha256 recorded. `-wait-budget` is the timeout of each waiting step (`wait_log`, `expect_log`, `state_until`, and the join's invite create) that names none; 15 minutes by default.
- **Scope of decision 6 (ruled 2026-11-27).** The amendment of ADR 0038 decision 2's counting covers the harness's own measurements only. ADR 0038 decision 2 is the rule for every other measurement.
- **The run's copy of the game (default).** A run's end step removes its copy of the game, whatever the verdict, once the record step has copied out the main logs, the crash reports (the nEVR root's, and the game folder's own `_temp` crash folders), the self-update's crash marker, pending and state files (`update/crashed`, `update/pending.json`, `update/state.json`), and the r14 logs (redirected, or in the game folder when the redirect is not installed). A sign-in the game refreshed in the copy is the one written back. `result.json` and the launcher's log are outside the copy. `-keep-game` keeps the copy; so does a copy whose record or stop step failed, or that still holds a game-written sign-in. The removal and its bytes are in the result (`removed_game`) and in one end record; the reason a copy stayed is in `game_kept`.
- **Open (the stock side of the B1 pair).** The stock start is not recorded: no run of the stock side (`tools/scenario/scenarios/b1_tac_mod.yaml` with its veil group off, as its header states) has been judged green, and no equipment-update line is written in its window. The select half has no stock source yet.

## Watch mode (acceptance 9)

The same scenario, run unattended, is shown on the owner's main display (his sway session). One command starts it and it runs as `nevr-build`; the display is set up and recorded here, not worked around by running as the owner's account.

The owner's runtime directory (his Wayland socket) is `drwx------`, so `nevr-build` can open neither his Wayland display nor his X cookie. Whether `nevr-build` may connect to `/tmp/.X11-unix/X0` (his XWayland) is not measured.

Chosen: A, the game draws on a display `nevr-build` owns (`Xvfb :101`) and the owner watches from his own session with a viewer he runs (for example `x11vnc` on `:101`, or `xpra attach`). B (an ACL on his Wayland socket and a copy of his `XAUTHORITY` cookie, so `nevr-build` could read and send input to his desktop) is a trust decision not made here. C (the owner runs the harness as himself) is rejected: acceptance 9 says the display is set up for `nevr-build`. A changes nothing in his session and opens no window on his desktop from `nevr-build`, so the AGENTS.md rule against Xephyr on his desktop does not apply. Acceptance 9 requires measuring that the viewer renders the game's D3D12 output under Wine; not measured yet.

Moved: `docs/audits/2026-11-26-display-gpu-access-for-watch-mode.md`.

## The input path

A proof run starts `echovr.exe -gametype echo_combat_private -mp -windowed` in a run copy (decision 2); main log of `20261126T0805Z-h3-block-0-stock-baseline`, line 167 (`CL Args`) and line 553 (`Requesting creation of a private session of gametype echo_combat_private`). A run that is not `-windowed` is not proof (see 'Proof runs are `-windowed` runs').

Bit 20 of the dword at `[[0x1420A0478]+0x7AE0]` is the game's 'not in VR' flag. Set: the boot stays off the Oculus runtime, renders to the desktop window, and the hand code takes its mouse-driven branch. Clear: the game starts OVR init and stops (`Failed to initialize OVR library: Unable to load LibOVRRT DLL`). Forced fully into the VR state (config word, `InitInternal` stub, canvas flag `0x142020928` = 1): the renderer crashes in its render passes 20 to 60 ms after `Regenerating draw PSOs for 5 RT layouts`, at a different address per variant. The stock windowed baseline has the canvas flag at 0. The harness keeps bit 20 set and changes only what the hand path reads.

The endpoint takes one JSON line per op (`src/runtime/scenario/scenario_protocol.h`). In a `-windowed` boot the game never polls the OVR input state: `CR15Game::ConfigureClocks` (`0x140127960`) tests `pGame+0x7ae0 & 0x10100000` at `0x14012796f` and jumps over the `CALL 0x14072eb50` at `0x14012797b`, the one function that calls `ovr_GetInputState` (call at `0x14072edf4`), so `press_buttons` (the input filter on that call) does nothing there. A script reads the hand from the motion-controller device 'mc' (`CInputExpression`, name `0x313d0759bc6b8129`), which is unbound in `-windowed`. The tac mod's script `mp_combat_ability_core` (`4b65d1b009973281`) reads `LeftIndexTriggerAnalog` or `RightIndexTriggerAnalog` from it (the hand by the byte at state+0x11c, compared with the float at state+0xd0; `func_c150` `0x18001c150` is one of the ten functions that load `0x313d0759bc6b8129` in that binary). The `mc_values` op scripts those two reads from the class's own vtable (ADR 0034, `PatchSlot` on vtable `0x141DC0D90` slots 1, 4 and 7), so only an 'mc' object reaches a handler; the functions in those slots are referenced from that vtable only. The calls per frame of the three slots are not measured. The hand-pose ops that remain are in `src/runtime/scenario/` on branch `worktree-b008-7bn-scenario-hand-pose`, not on release/v6.20.0 (test build only, B008 row 7bn; not for landing). Op semantics: `docs/reference/scenario-hand-ops.md`.

Moved: `docs/reference/scenario-hand-ops.md`.

Moved: `docs/audits/2026-11-26-vr-hands-stages.md`.

Stage 1 (live pose and writer guard) shows both hands; stage 2 is for a grip or trigger that does not register (it sends bindings to the container lookup, whose fill is not traced). Untested: grip, trigger, weapon, and that the hand path fires. The input seam stays hooks and byte patches in a test build, not the game's own input device: acceptance 4 of brief 20 (the game's own seam, no hook on a per-frame path) is met only for the byte patches, and the pose readers' calls per frame are measured nowhere.

### The run prefix

The prefix template's path is the per-machine input `NEVR_INSTALL_PREFIX_TEMPLATE` (no default), read only; the prefix is made as decision 2 says and `run-copy` must pass.

Moved: `docs/audits/2026-11-26-run-prefix-template-vs-fresh.md`.

The certificates are not needed for login (the M1 runs logged in on a fresh prefix), so the template's 123 certificate blobs are a candidate for the 'sometimes crashes' report, not a demonstrated cause. Not measured: a run per prefix variant (template, fresh, template without its certificates) under the same launch, counted for crashes. Until then the harness uses the template, because a fresh prefix was reported to crash under the Wine setups; this does not claim the template is why it works.

### Recording every run (acceptance 10)
Every harness run records its display (`:101`, or the watch-mode display) from just before the launch until the launch returns, with `ffmpeg -f x11grab`, niced (`nice -n 10`), in the run's own `nevr-live.slice` scope (`nevr-three-rec-<stamp>`). The recorder runs outside the game process, so it changes nothing the run measures (capture rule, decision 6).

One file per run: `$NEVR_RUN_VIDEO_DIR/<stamp>-<label>.mp4`. The folder is group-writable by `nevr-src`, mode 2775; nevr-build writes into it.

A recording that cannot start or finish is an `ERROR` line in the run's driver log and its README. The run continues and its record says there is no video.

Moved: `docs/reference/game-harness-run-video.md`.

The driver's log names the video path. Retention: keep all; nothing is deleted without the owner's word.

## Proof runs are `-windowed` runs
A run without `-windowed` is not proof: it starts the Oculus runtime at boot and stops when it cannot load `LibOVRRT` (M2 run `runs/20261125T182359Z-m2-nowindowed`, `evidence/game-log.jsonl:173`), and the harness has no VR runtime. A `-windowed` run shows the launch, the login and the level load; a feature is proved by the run's own log lines and its video, as its scenario defines them.

## Open points
1. Input seam (decision 7): decided ("The input path"); `vr_hands` stage 1 shows both hands. Open: the grip and trigger values the fire path reads, which hand index is the left one, and the pose readers' calls per frame (not measured).

2. Combat entry. `-offline -gametype echo_combat -level mpl_combat_dyson` does not reach combat (M1.3, #728). The private-match route joins a combat match and starts the Dyson load (M1.4), which fails on #2877. M2 cannot read a pass until a combat level finishes loading on PC under Wine. With the CDN's `combat_content` label off Dyson loads (M1.6), so the failing record is in the live CDN set; the candidate pack, Combustion and Gauss have no result yet (service answered `503`).

3. Which terminal and lobby the scenario uses, and N: proposed by the seat at M2, confirmed by the owner.

4. B1's stock switch. `combat.veil: false` removes veilnet's EquipInit hook and also turns off `combat.match_control` (`src/runtime/combat/combat_settings.h`): two variables. B1's change (#2876) needs its own key for the EquipInit binding, or the stock run is not one variable from the feature run (decision 4).

5. Closed: decision 6 amends ADR 0038 decision 2's counting (a counting measurement build) for the harness's own measurements only; ADR 0038 decision 2 stays the rule for every other measurement, and ADR 0051 rule 3, which relies on it, is unchanged. The first measurement (`DispatchComponentEvent`) is a harness measurement and uses a sampling profiler (decision 6); whether `perf` resolves the game's frames under Wine is not measured.

6. A second create while the first match is held was answered `503`. Not established: whether the service allocates a fresh private combat match for every run, and how long a finished run's match holds a server.

7. Audio is off in every harness run (`-noaudio`); a value that depends on audio cannot be read.

8. No SteamVR and no EchoXR route is planned: the regular install is the only game source.

## Consequences
- The Go harness replaces `run_scenario.py`. Until the social scenarios move to it, `just scenario` still runs `tools/scenario/run_scenario.py` (`justfile`); the change that moves them deletes the Python runner (#2875).

- The harness depends on `nevr-build`, `systemd-run --user` and `Xvfb`, and on `sudo -n` for a session of another account; a machine without them cannot run it.

- Run scope (AGENTS.md "Builds"): every live run starts in its own `nevr-live.slice` scope through `systemd-run --user`, which needs the user manager and user bus of the account that starts the run. The harness starts no run without them and does not run outside the scope. Lingering gives an account its user manager when no session is open; if off, a person with root runs `loginctl enable-linger <account>`. A session running as `nevr-build` must set `XDG_RUNTIME_DIR=/run/user/1014` and `DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1014/bus`; without them `systemd-run --user --scope` fails with "Failed to connect to user scope bus" and the build gate cannot read `nevr-builds.slice` (its end record in `logs/slot-build.jsonl` then lacks `peak_mib` and `anon_peak_mib`).

## Not claimed
- That decisions 4 and 6 are enforced: they bind a scenario's author and the harness's own measurements, and no check reads them. M1 used `launch-client.sh` and `tools/scenario/control.py` by hand.
- That a combat match is playable on PC under Wine in desktop mode, or that desktop mode spawns the hands and weapons.
