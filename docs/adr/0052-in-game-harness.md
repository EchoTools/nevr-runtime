---
# atwd read contract
read: whole
read_via: cat docs/adr/0052-in-game-harness.md
audience: all
---

# ADR 0052: the in-game harness runs a combat scenario on a per-run copy as the build user and reads its values from the runtime's log

Status: proposed (#2875). Decisions 1 to 6 and 8 are made. Decision 7 (the input seam) is made: the hands are driven through
the scenario control endpoint on a `-windowed` boot ("The input path"). Every
point still open is listed under "Open points". Builds on ADR 0044 (tools are Go), ADR 0038 and ADR 0051 rule 3
(hot paths) and ADR 0039 (one owner). Records two departures from AGENTS.md that the owner ruled (decision 8).

## Context

No tool runs a combat test in the game without a person (#2875). What exists is the social scenario harness
(`docs/reference/social-scenario-harness.md`): `tools/scenario/run_scenario.py` launches the client through
`launch-client.sh` on a copy of the install, on the nested display, drives it through the test-only control endpoint
(`src/runtime/scenario/scenario_control.cpp`, compiled only by the `mingw-scenario` preset, `CMakePresets.json`) and
judges the run from lines in the game's console log. Its op set (`Op` in `src/runtime/scenario/scenario_protocol.h`) has
no move, aim, trigger or equipment op, and its `result.json` (`build_report` in `tools/scenario/run_scenario.py`) holds
the verdict, the steps and the state changes, with no value read per pass.

The owner's acceptance for the harness (#2875; brief 20 of the project's plan): it launches the game, joins a lobby,
moves the player to the terminal, raises the hand, fires 40 s, idles 40 s, fires 40 s, repeats N times, and reads the
values from the runtime's structured log on each pass; input goes through the game's own input seam; one scenario with a
deliberately wrong expected value is shown red before the harness is trusted; ground truth comes in two classes; capture
never changes what it measures; the Wine prefix runs as the build user with no folder linked into a home, and nothing
deletes a tree; a run whose record cannot be written fails loudly.

M1 (launch and join) was measured before this record was written. Its facts are under "What M1 measured" and each
decision cites the ones it rests on.

## What M1 measured

All runs on 2026-11-25: the `mingw-scenario` build of release/v6.20.0 at `eccd986d6` (`NEVR-BUILD
6.20.0-dev.312+eccd986d6`, host `NEVR-HOST-BUILD dev`), Wine 11.21, Xvfb `:101`, as the user `nevr-build`, each run in its
own `systemd-run --user --scope --slice=nevr-live.slice` scope, one run copy made as decision 2 says. Log lines are
quoted from each run's own main log (`<nevr root>\logs\nevr-<start>.jsonl`, Rule 17 of `docs/standards/logging.md`),
kept in the seat's scratch.

**M1.1 The copy and the prefix.**
- The install copied without `.wineprefix` is 5.0 GiB (`du -sh`), copied in 26 s. As `nevr-build`, `rsync` could not
  read `bin/win10/_local` of the install (exit 23, "Permission denied"); the copy holds it as an empty directory of mode
  0700, which `tools/cmd/run-copy` refused as unreadable until it was made 0775.
- The install's `bin/win10` holds no `BugSplat64.dll`, only `BugSplat64.dll.gameorig`, which is a 6.18.1 release host
  (`NEVR-BUILD 6.18.1 8bc235d77...`, `NEVR-HOST-BUILD release` in its strings), not the stock BugSplat.
  `launch-client.sh` saves and restores `BugSplat64.dll` and stops without one, so the run copied `.gameorig` to that name.
- The install's `_local` holds two sign-in backups (`.credentials.json.bak`, `.credentials.json.prod-bak`); they were
  moved out and removed before any run.
- `wineboot -i` as `nevr-build` made the prefix in 9.8 s. Under `drive_c/users/nevr-build/` every folder (Desktop,
  Documents, Downloads, Music, Pictures, Videos and the rest) is a plain directory, not a link: Wine 11.21 made no link
  into the home, because `nevr-build`'s home has none of the XDG folders. The only links that leave the copy are
  `dosdevices/com1` to `com32` (to `/dev/ttyS*`) and `dosdevices/z:` (to `/`): `run-copy` printed 33 `leaves-copy:`
  lines and exited 0.
- The game runs from the copy through `z:`: `CL Args: "Z:\srv\...\game\echovr\bin\win10\echovr.exe" -windowed -noaudio`,
  and the runtime redirects the game's `_temp` from `\\?\z:\srv\...\_temp\` into the nevr root.

**M1.2 Experiment 0, the baseline: `launch-client.sh --dll <scenario build> --exit-after-login --creds client`.**
- Run 0 (no `-noaudio`): FAIL, no login. The game crashed while Wwise started XAudio2, 0.03 s after
  `NetGame switching state (from logged out, to loading root)`: `[NEVR.CRASH] >>> EXCEPTION code=0xC0000005 ... rip=0x6FFFF3A57987`
  (log line 382), which the crash dump places in `XAudio2_8.dll` at offset `0x7987`; the readable report's backtrace runs
  through `?GetWwiseXAudio2Interface@AK@@` and `mmdevapi.dll`. In that run `nevr-build` had no user session: `/run/user/1014`
  did not exist and no audio server was reachable.
- Run 0b (one change: `--game-arg -noaudio`): PASS, `client reached logged in` in 13 s. Lines 324
  (`[NEVR.SCENARIO] control listening on 127.0.0.1:38493 (test build only)`), 434 (`[NEVR.WS] LOGIN SUCCESS`), 451
  (`NetGame switching state (from logging in, to logged in)`), 400 (`[NEVR.MIC] capture off reason=game_audio_off`).
- The refreshed sign-in: after each run `launch-client.sh` printed `refreshed sign-in saved back to the store`, so the
  runtime rotates the token on every login, and the saved sign-in must be written back after every run.

**M1.3 Experiment A, direct combat launch: `--game-arg -noaudio -offline -gametype echo_combat -level mpl_combat_dyson`.**
The gametype text is `echo_combat`, the community service's combat game type (`src/runtime/server/game_type_table.h`;
`echo_combat_private` and `echo_combat_tournament` are the others there). The game parses `-gametype`, `-level` and
`-region` itself (all three are strings in `echovr.exe`'s argument table).
- Line 195: `[NEVR.PATCH] offline mode: 7 of 7 patch sites written`.
- Line 387: `Loading level 'mpl_combat_dyson'` (16:53:40.653). No `Finished loading level 'mpl_combat_dyson'` and no
  `level_load` record for its hash `0x43e2da7914642604` follows: at 16:54:21.514 the game loads `mnu_master`, logs in
  (`[NEVR.WS] LOGIN SUCCESS`, line 492) and idles in `r14_glb_global_mp` until the run's timeout. No combat-ready line.
  `-offline` still logs in, as #728 says; the second sighting is drafted for #728.

**M1.4 Experiment A3, the private-match route through the scenario endpoint** (`fire invite_create` with experience
`combat`, mode `capture`, map 1, which `nevr_invite::PlanRequest` maps to Dyson; then `fire invite_resolve` with the
returned code; the code never printed).
- The invite service answered and the client joined a private combat match: `[NEVR.INVITE] answer op=resolve status=200`,
  `join started route=stage lobby=91A443DF-...`, `[NEVR.WS] lobby session success conn=2 ...` (line 568),
  `NetGame switching state (from lobby, to server loading)`, `(from server loading, to loading level)`, and
  `Loading level 'mpl_combat_dyson'` (line 612). The lobby says `MatchIsPrivate: 1`.
- The level load failed after 145.8 s: `Failed to serialize resource (type: 'CGLightMapResource', name: '0x1A6CA7CFC25A4940')`,
  `Offset is past the end of the stream`, then `NetGame switching state (from loading level, to load failed)` (line 680)
  and `Ending multiplayer`. The same resource failed on the owner's install with 6.18.1 on 2026-11-16 in the combat lobby.
  Filed as #2877.
- The create was sent twice. The first `tools/scenario/control.py` calls, run as the seat, sent their command and then
  failed to write their record (`PermissionError` on the per-run work root, which belongs to `nevr-build`), so the create
  at 16:57:10.075 (`200`, a match id) has no line in `control-log.jsonl`; the same call repeated as `nevr-build` sent a
  second create at 16:57:14.989, which the service answered `503` (`unavailable`: no match allocated). The route joined
  the first create's match. `control.py` records a command only after its reply, so a command can reach the game with no
  record of it.
- The veilnet module logged a tac-mod selection in the lobby before the join: `[NEVR.COMBAT] module=veilnet selected:
  Repair Matrix (heal)` and `LOADOUTS: own equipment (component 25): ...`. Such a line is what B1's pass reads (#2876).

**M1.6 The #2877 experiments** (same build and join route, one run copy each, removed after; each run's main log is kept
in the seat's scratch as `runs/<stamp>-<name>/evidence/game-log.jsonl`). The CDN manifest every run fetched (sha256
prefix `16cac0305c4c314d`) carries seven `combat_content` records named `0x1a6ca7cfc25a4940` and one `empty` record of
that name (type `0x7b9a4c9fd03f37eb`).
- *r1-label-off-2* (one change: `config.yaml` `assets.labels.combat_content: off`, passed through `launch-client.sh
  --config`, which also loaded an empty `config.json` as the game config): `cdn_plan label=combat_content state=off`
  (line 324), `Loading level 'mpl_combat_dyson'` (line 600), `Finished loading level 'mpl_combat_dyson' in 209608 ms`
  (line 675), no `CGLightMapResource` error. Dyson loads with the CDN's combat set off.
- *r2-fission* (live set, payload map 1): `Loading level 'mpl_combat_fission'` (line 626), `Failed loading resource
  CGLightMapResource:0x1A6CA7CFC25A4940` (line 675), `NetGame switching state (from loading level, to load failed)` (line 679).
- *r2-combustion*, *r2-gauss*, *r3-pack-label-off* (the candidate pack served: `content pack served id=combat
  version=6.20.0`, line 158), *r3b*, *r4-arena*: no join; every create was answered `503 unavailable` (r3b: lines 465,
  492, 500), so these runs say nothing about the level. Not yet run to a result.
- *EquipInit*: in every run that joined (A3, r1, r1-label-off-2, r2-fission), the veilnet line written from its EquipInit
  detour (`LOADOUTS: own equipment (component 25)`, then `selected: Repair Matrix (heal)`) appears at the end of the
  `r14_glb_global_mp` load on the join, before `lobby session success` and before any combat level (r1-label-off-2 lines
  537, 557, 600). So B1's scenario needs a join to reach `r14_glb_global_mp`, not a combat level to finish; whether an
  arena or social join also reaches it is not measured (r4-arena got no match).

**M1.5 Graphics.** Wine's GL renderer is `llvmpipe` on Xvfb (`wined3d_guess_card ... GL_RENDERER "llvmpipe"`), for the
seat's own runs as for these; `vulkaninfo --summary` as `nevr-build` on `:101` lists the NVIDIA RTX 3070 and llvmpipe. The
GPU's `/dev/nvidia*` nodes are world-writable; `/dev/dri/card1` is not open to `nevr-build`.

## Decision

1. **Where new code lives, and in what language.** New harness code is Go, in `tools/` (ADR 0044 rule 1): a command
   named `game-harness` in `tools/cmd` with its logic in a package `gameharness` under `tools/internal` (neither exists yet: #2875). `tools/scenario/run_scenario.py` is
   **ported**, not wrapped: ADR 0044 rule 3 says a change that adds behaviour to a Python tool ports it first, and the
   harness adds behaviour the runner does not have (per-pass values, a run record, the prefix steps, the sign-in copy).
   The YAML scenario format and its step kinds (`wait_log`, `expect_log`, `state_until`, `inject`, `fire`) are kept, so
   the 26 social scenarios run unchanged on the Go runner; the port proves itself by ADR 0044 rule 14. `launch-client.sh`
   and `tools/lib/game_install.sh` stay shell (ADR 0044 rule 4 names them) and the Go harness starts the game through
   `launch-client.sh`, as the Python runner does; a change the harness needs in those scripts is a change of its own.
2. **The run lifecycle.** One run, in this order; each step is a command the harness runs and logs, and a step that
   fails ends the run red with that step named.
   1. *Source*: the install, read only (decision 8). Nothing is written to it, deployed into it or run from it.
   2. *Copy*: as `nevr-build`, the install without `.wineprefix`, into `<work root>/<seat>/runs/<UTC stamp>/game/echovr/`
      (`rsync -a --exclude=/.wineprefix`, no `--delete`). Before it, `df` of the work root must show free space above
      twice the install's size without its prefix. Then the AGENTS.md "Make it safe" moves (`_local/config.*`, every
      `plugins` directory's files, every `.credentials.json*`, removed by the scratch rule), a `BugSplat64.dll` in
      `bin/win10` when the install has none (M1.1), and any directory of the copy `nevr-build` cannot read made readable.
   3. *Prefix*: as `nevr-build`, the install's known-good prefix template copied into `<copy>/echovr/.wineprefix`, its sign-in
      files removed and each link under `drive_c/users/*/` into a home replaced by an empty directory ("The run prefix"; a fresh
      `wineboot -i` prefix, which M1.1 measured to hold no home link, is the comparison variant, not the harness's). Then
      `go -C tools run ./cmd/run-copy -copy <copy> -src <install>` must exit 0, and its `leaves-copy:` lines go into the
      run's record: only `dosdevices` may leave the copy. `z:` stays: the game runs from the copy through it (M1.1).
   4. *Sign-in in*: the saved client sign-in is copied, mode 0600 as `nevr-build`, into a store that belongs to the run
      (`<run>/wr/creds/client/.credentials.json`), and the run's `NEVR_RUNTIME_WORK_ROOT` is `<run>/wr` while
      `NEVR_LAUNCH_LOCK` names the shared game-run lock. `launch-client.sh --creds client` then makes all its own checks
      (no sign-in in the copy, exit 3 otherwise) and links that per-run copy into the nevr root. Reason: the copy the
      owner ruled happens (decision 8), `launch-client.sh`'s refusals and its save-back stay as they are with no change to
      the script, and nothing has to race the launcher to put a file in place after its checks. The saved sign-in itself
      is never linked.
   5. *Scope and display*: the run's session starts the scope, and the game runs as `nevr-build`. A `nevr-build` session
      has no `sudo` (`sudo -n -u nevr-build true` exits 1 there) and sets the bus variables before `systemd-run`:
      `XDG_RUNTIME_DIR=/run/user/$(id -u) DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$(id -u)/bus systemd-run --user --scope
      --slice=nevr-live.slice env -u WAYLAND_DISPLAY DISPLAY=:101 NEVR_GAME_ROOT=<copy> ...`. A session of another account runs
      `systemd-run --user --scope --slice=nevr-live.slice sudo -n -u nevr-build env -u WAYLAND_DISPLAY DISPLAY=:101
      NEVR_GAME_ROOT=<copy> ...`; there `sudo` passes the session's `:0` through, so DISPLAY is set after `sudo`. Neither form
      is run end to end yet (not checked). `Xvfb :101` is started when `pgrep -f 'Xvfb :101'`
      finds none, and the harness never starts Xephyr. The game is started with `-noaudio` (M1.2: as `nevr-build` there is
      no audio server and Wwise's XAudio2 start crashes the game). One game at a time (the shared lock); no verdict before
      45 s.
   6. *Record*: the run's main log and `_local/r14logs` are copied out of the copy before anything is removed, and the
      result (decision 3) is written from the copy of the log.
   7. *Sign-in out*: after every run, the per-run store is copied back over the saved sign-in (M1.2: the token rotates on
      every login), compared byte for byte, and the per-run store is removed. A failed write-back fails the run and
      keeps the per-run file, named, for a person.
   8. *End*: the run copy is removed by its exact path under AGENTS.md "Scratch is per agent" (moved into a holding
      directory, `rm -r --` of that path), by the seat, as a step after the harness; the harness itself deletes no tree.
3. **The result format.** One JSON document per run, `<work root>/game-harness/runs/<UTC stamp>-<scenario>/result.json`:
   the scenario, the build (its `NEVR-BUILD` literal and sha256), the copy path, the `leaves-copy:` lines, the user, the
   start and end, the verdict, each step as today, and for each pass the values read, each with the log file, the line
   number and the line it came from. The run's record (who, what, when, outcome) is written with `runlog.Invocation`
   (`tools/internal/runlog`) with `XDG_STATE_HOME=<work root>/game-harness/state`, so it lands in
   `<work root>/game-harness/state/nevr-runtime/game-harness.jsonl` and not under `nevr-build`'s home; a record that cannot
   be opened or written fails the run (ADR 0044 rule 13). Each command to the control endpoint is recorded before it is
   sent and its reply after, so no command reaches the game unrecorded (M1.4).
4. **The two ground-truth classes, and the switch.**
   - *Stock behaviour we reproduce* (B1's tac-mod selection at EquipInit, #2876): the same scenario on nevr-runtime with
     our feature switched off. *A new feature* (OVERCHARGE and the other EchoCombat additions): the same scenario on the
     EchoCombat author's working build. A value neither run settles is the owner's call, written where the value is,
     with the date. A value read from our port, its reconstruction or its tests is never ground truth.
   - The switch is `config.yaml`, never an environment variable (AGENTS.md "Config and service redirects"): each combat
     feature has its key (`combat.drone`, `combat.overcharge`, `combat.medigun`, `combat.veil`, `combat.match_control`,
     `combat.clean_exit`, the table in `src/runtime/combat/combat_settings.h`), and a run's `config.yaml` reaches the game
     through `launch-client.sh --config <config.json>`, which passes `-config-file` for the `config.yaml` beside it. A
     build preset is not the switch: two builds differ in more than one variable. The feature run and its stock run
     differ in that one key and nothing else.
5. **The must-fail check.** Before a scenario is trusted for a feature, a copy of it with one expected value that no
   correct run can produce is run the same way, and must come back red on that step, naming it; the red result is kept
   in the record. A copy that passes means the pattern or the read is wrong, and the scenario is fixed before it is used.
6. **The capture rule, and how a count is measured.** No hook, probe or log line is added on a path the game runs per hit
   or per frame to read a value. A value comes from a line the behaviour already writes, or from a read outside that path
   (the endpoint's `state` op, a per-event line, the end of a pass); a missing line is a runtime change of its own,
   reviewed for its call rate.
   - A call rate or other count the harness needs is measured by a method that leaves the measured path untouched: a
     sampling profiler (for example `perf` on the Wine process, resolving the game's addresses), or a count or a log line
     the game or the runtime already writes. Never a counting hook or detour on the path being measured.
   - The first such measurement owed: the calls per frame of `DispatchComponentEvent` (`0x140510060`, B008 7bg, owner
     B2), for #2869's filter.
7. **The input seam: scenario ops on the game's own hand path, in a `-windowed` boot.** Decided; the path and the runs behind it are
   under "The input path". Ops that write input state or patch the hand path's tests live in `src/runtime/scenario/` and
   are compiled only by the `mingw-scenario` preset. The equipment setters (`src/runtime/patch/equipment_refire.h`) and
   `ability_activate` drive state, not input; they can serve a pass's set-up but never count as the input seam.
8. **J127: the source and the sign-in, against AGENTS.md "The game install" and "Client login test mechanics".**
   - AGENTS.md has a human make a pristine copy of the install, and each run copy it with its prefix. J127 instead has each
     run copy the install itself, read only, without `.wineprefix`, as `nevr-build`, and make its prefix per run (decision 2
     step 3: the template copied with its sign-ins removed and its home links replaced by empty directories, so the run's prefix
     holds no link into a home and no sign-in of the template).
   - AGENTS.md links a test client's stored sign-in into the run (`--creds`) and never copies it. The owner's ruling has
     the saved sign-in copied in at 0600 and written back after the run. Decision 2 step 4 does both: the copy is the
     run's own store, which `launch-client.sh --creds` links, so its checks stay.
   - When this ADR is accepted, AGENTS.md "The game install" and "Client login test mechanics" name this procedure as the
     harness's, so the two documents do not disagree.

## Watch mode (acceptance 9)

The same scenario, run unattended, shown on the owner's main display (his sway session) so he can watch it play. One
command starts it. It runs as `nevr-build`. What the display needs is set up and recorded here, not worked around with a
run as the owner's account.

What `nevr-build` can reach today, checked read-only on this machine:
- The owner's runtime directory (where the owner's Wayland socket lives) is owner-only (`drwx------`).
  `nevr-build` cannot read it, so it cannot open the owner's Wayland display or read his session's X cookie.
- `/tmp/.X11-unix/X0` exists (the owner's XWayland). Whether `nevr-build` may connect to it is not measured.

Options for the owner to choose between:
- A. The game draws on a display `nevr-build` owns (the harness's nested `Xvfb`, `:101` today), and the owner watches it
  from his own session with a viewer he runs as himself (for example `x11vnc` on `:101` with a VNC client, or
  `xpra attach`). `nevr-build` gets no access to his session. Needs the scope in Consequences, and a viewer on his side.
  Not measured: whether a viewer renders the game's D3D12 output under Wine.
- B. Grant `nevr-build` access to the owner's session: an ACL on the owner's Wayland socket and a copy of his `XAUTHORITY`
  cookie, so the game window opens on his desktop. `nevr-build` could then read and send input to his desktop. A
  trust decision for the owner; not made here.
- C. The owner runs the harness as himself. Rejected: acceptance 9 says the display is set up for `nevr-build`.

Chosen: A. It changes nothing in the owner's session and keeps the headless
run's setup. Acceptance 9 requires measuring that the viewer renders the game's output under Wine; that is not measured yet. The AGENTS.md rule
against Xephyr on the owner's desktop covers only a run the owner did not ask to watch; acceptance 9 asks for this one, and
option A does not open a window on his desktop from `nevr-build` at all.

### Renderer on the display GPU (read-only checks)

The watched run renders on the GPU that drives the display: a requirement of the watch mode. Facts, read on this
machine without changing anything of his session:
- The display GPU is an NVIDIA GeForce RTX 3070 at PCI `0000:09:00.0` (`nvidia-smi` index 0, driver 615.78.08). Its DRM node
  is `card1` (`boot_vga=1`, the connected output is `card1-DP-3`). Its render node is `/dev/dri/renderD128`
  (`/sys/class/drm/renderD128/device` resolves to `0000:09:00.0`).
- A second card, a GTX 1060 at `03:00.0`, is bound to `vfio-pci` and has no DRM node. The harness does not use it.
- nevr-build can open `/dev/dri/renderD128` read and write (`crw-rw-rw-`), and `/dev/nvidia0`, `/dev/nvidiactl`,
  `/dev/nvidia-modeset` and `/dev/nvidia-uvm` are world-writable. It cannot open `/dev/dri/card1` (`root:video` with an ACL;
  nevr-build is not in `video`), so it cannot take the display's modesetting node.
- Consequence: a display server that drives the GPU's outputs (Xorg on `card1`, or a compositor that modesets it) needs the
  `video` group or root. A headless compositor on the render node does not; that is the path to try first.
- Installed: `sway`, `wayvnc`, `weston`, `Xwayland`, `Xorg`, `x11vnc`, `vulkaninfo`, `glxinfo`; Vulkan ICDs `nvidia_icd.json`,
  `nouveau_icd.json` and `lvp_icd.json`.
- Planned selection, not built or measured: the headless compositor takes its renderer and device from `renderD128` (wlroots
  `WLR_RENDERER` and `WLR_DRM_DEVICES`), and the game under Wine takes the same card through Vulkan device selection by PCI
  bus (`0000:09:00.0`) on the NVIDIA ICD.
- Not measured yet: the game's frame rate on this device, whether `wayvnc` serves the headless output, and whether Wine's
  Vulkan path reaches the NVIDIA ICD as nevr-build. The first measurement is the M2 run's, on Xvfb (software).

## The input path

A proof run starts `echovr.exe -gametype echo_combat_private -mp -windowed` in a run copy ("Decision", step 2): the arguments are
line 167 of the main log of `20261126T0805Z-h3-block-0-stock-baseline` (`CL Args: ... -gametype echo_combat_private -mp -windowed`),
and line 553 of the same log reads `Requesting creation of a private session of gametype echo_combat_private`. A run that is not `-windowed` is not proof ("Proof runs are
`-windowed` runs").

What a windowed boot is. Bit 20 of the dword at `[[0x1420A0478]+0x7AE0]` is the game's "not in VR" flag, and it has two jobs:
with it set the boot stays off the Oculus runtime and renders to the desktop window, and the hand code takes its mouse-driven
branch. With it clear the game starts the real OVR init and stops (`runs/20261126T0755Z-h3-gfx-1-vr-input`: main log line 172
`Initializing OVR session...`, line 173 `Failed to initialize OVR library: Unable to load LibOVRRT DLL`); and when the boot is
pushed fully into the VR state (the config word, an `InitInternal` stub, the canvas flag at `0x142020928` at 1) the renderer
crashes in its render passes 20 to 60 ms after `Regenerating draw PSOs for 5 RT layouts`, at a different address in each
variant (`20261126T0645Z-h3-damager-1-vr-zeroed` line 401, `0x1415265E0`; `20261126T0655Z-h3-reader-1-vr-zeroed` line 391,
`0x1405B1433`; `20261126T0715Z-h3-lookup-1-vr-full` line 400, `0x1405B051D`). The stock windowed baseline of the same build reaches
the game (`20261126T0805Z-h3-block-0-stock-baseline` line 751) and has the canvas flag at 0 (`20261126T0625Z-h3-canvas`).
The harness therefore keeps bit 20 set and changes only what the hand path reads.

The scenario control endpoint takes one JSON line per op (`src/runtime/scenario/scenario_protocol.h`). The hand ops, in `src/runtime/scenario/` on the
branch `worktree-b008-7bn-scenario-hand-pose` and not on release/v6.20.0 (test build only, B008 row 7bn; not for landing):
- `hand_pose` pins or logs the hand input of the game's single mouse-driven hand and masks the mouse while it pins
  (hand_pose.cpp); its `track` fields write the pose the two VR pose readers (`0x14072C6D0`
  orientation, `0x14072C780` position) return, and its `bind` field binds the motion-controller input device at index 0;
- `mc_values` sets the values the motion-controller device's `InputState` answers for its six input names
  (mc_device.cpp). The hand's own grip and trigger reads do not go through that array: they look up
  `FUN_14049D990`'s container (echovr.exe, read in ReVault), and with bit 20 set the grip getter `FUN_14073FB30` returns 1.0
  when `[rec+0x6A4]` is nonzero, which is the word `hand_pose`'s `grip` field writes;
- `team_ready` sends the team's ready event on the game's broadcaster, which a combat round needs to go live.
- `vr_hands: true` with `vr_hands_stage: 1 | 2 | 3` (cumulative) patches the hand path's tests of bit 20 so that those functions
  read the game as in VR while the renderer, the init and every other reader see bit 20 set (vr_hands.cpp,
  16 sites, each applied through `nevr_checked_patch`: bytes checked, a mismatch skipped and logged, one line per site and an N of
  M). The site list and its bytes are a read of echovr.exe's listing, each byte string confirmed with a memory read in ReVault; the
  replacement bytes are derived from them, not read.
  Results (runs `20261126T0815Z-h3-hands-0-stock-baseline`, `-1-stage1`, `-2-stage2`, `-3-stage3`, a table of 18 sites, two more than
  the 16 of the table now: the two turning sites): every stage boots to in game with no exception. The stock baseline shows one arm at the
  lower right and logs the hand table (`count=1`, one pinned record). At stage 1 (3 of 3 sites applied) the windowed hand-pose writer
  no longer runs (no `hand pose pinned` and no `hand table` line), both arms are in the picture before any pose op, and after the
  `track` ops for hand 0 and hand 1 the left hand is at the lower left and the right hand at the lower right with a large gauntlet-like
  object; stages 2 and 3 look the same. Not tested: whether the grip or trigger registers, which hand index is the left one, and whether
  the weapon is drawn.

Stage 1 (the live pose and the writer guard) is the one that shows the hands; stage 2 is for a grip or trigger that does not
register, because stage 2 sends the bindings to the container lookup, whose fill (who writes its entries) is not traced. Not claimed: that the hand path fires with these ops; stage 1 shows both hands, and the grip, the trigger and the weapon are untested. The input
seam stays a set of hooks and byte patches in a test build, not the game's own input device; acceptance 4 of brief 20 (input
through the game's own seam, no hook on a per-frame path) is met only for the byte patches, and the pose readers are measured
nowhere for calls per frame.

### The run prefix

Every run's prefix is a copy of the install's known-good template (the path is the per-machine input
`NEVR_INSTALL_PREFIX_TEMPLATE`, with no default), read-only: rsync'd into the run's copy, then its sign-in files removed and its home links under
the owner's account folder under `drive_c/users` (Documents, Desktop, Downloads, Music, Pictures, Videos, which point into the owner's home directory) replaced by empty
directories before launch. `run-copy` then passes, with the dosdevices links the copy is allowed to keep.

Measured against a fresh `wineboot -i` prefix made by the host's wine-11.21 (the diff summary is not committed):
- The D3D DLLs (`dxgi`, `d3d11`, `d3d12`, `d3d12core`) are byte-size identical in both. `user.reg` has a `DllOverrides` section
  with no values, so no DLL is overridden.
- The template has 28 system DLLs a fresh prefix lacks, mostly legacy runtimes (`msvcr70`, `msvcr71`, `msvcrt20`, `msvcrt40`,
  `msvcrtd`, `d3d8`, `dplay`, `unicows` and others).
- `system.reg` has 1,297 keys the fresh prefix lacks (878 under `System\ControlSet001`, 224 under `Software\Classes`, 194 under
  `Software\Microsoft`). The fresh prefix has 13 keys the template lacks (Wine's own bus enumerations).
- `system.reg` holds 123 certificate blobs in the system certificate stores; the fresh prefix holds none.
- `user.reg` has twelve empty certificate-store keys (four stores, each with Certificates, CRLs and CTLs subkeys) and the game's
  crash-reporter state, which the fresh prefix lacks.

What the measurements show about the cause: the certificates are not needed for login (the M1 runs logged in on a fresh prefix:
`x31/STATE.md`, "Baseline login with -noaudio: PASS"). So the 123 blobs are a candidate for the "sometimes crashes" report, not a
demonstrated cause. What decides it is not measured: a run per prefix variant (the template, the fresh prefix, the template with
its certificates removed) under the same launch, counted for crashes. Until then the harness uses the template, because a fresh
prefix was reported to crash under the Wine setups and the template is the install's known-good prefix; this section does not
claim the template is why it works.

### Recording every run, and the run record (acceptance 10)

- Every harness run records its display (`:101`, or the watch-mode display) from just before the launch until the launch returns,
  with `ffmpeg -f x11grab`, niced (`nice -n 10`), in the run's own `nevr-live.slice` scope (`nevr-three-rec-<stamp>`). The recorder
  runs outside the game process, so it changes nothing the run measures (amendment 4).
- One file per run: `$NEVR_RUN_VIDEO_DIR/<stamp>-<label>.mp4` (for example
  `20261125T191008Z-m2-nowindowed.mp4`). The folder is group-writable by `nevr-src`, mode 2775; nevr-build writes into it.
- A recording that cannot start, or cannot be finished, is an `ERROR` line in the run's driver log and in its README. The run
  continues, and the run record says there is no video.
- Beside each video, `<stamp>-<label>.txt` (plain text, no ledger ids): what the run tried (the milestone, the build's commit, the
  flags, the prefix template, the `scenario.yaml` keys); how it ended (passed, failed or crashed, and where in the video); and the key
  log lines, each with its offset (mm:ss from the recording start, about a second of precision) and its line in the run's main log.
- The driver's log names the video path. Retention: keep all; nothing is deleted without the owner's word.
- Runs before this section have no video (for example `20261125T183006Z-m2-nowindowed`): they were not recorded and are not
  recorded afterwards.
- The harness skill (`nevr-game-harness`, acceptance 10) must say the same. The skill is
  `.claude/skills/nevr-game-harness/SKILL.md`, section 8.

## Proof runs are `-windowed` runs

A run without `-windowed` is not proof: it starts the Oculus runtime at boot and stops when it cannot load `LibOVRRT` (M2 run
`runs/20261125T182359Z-m2-nowindowed`: `evidence/game-log.jsonl:173`), and the harness has no VR runtime. A `-windowed` run shows
the launch, the login and the level load; a feature is proved by the run's own log lines and its video, as its scenario defines
them. The harness skill (section 5) states the same rule.

## Open points

1. The input seam (decision 7): decided, see "The input path"; `vr_hands` stage 1 shows both hands. Open: the grip and trigger
   values the fire path reads, which hand index is the left one, and the pose readers' calls per frame (not measured).
2. Combat entry. `-offline -gametype echo_combat -level mpl_combat_dyson` does not reach combat (M1.3, #728). The
   private-match route joins a combat match and starts the Dyson load (M1.4), which then fails on #2877. M2 cannot
   read a pass until a combat level finishes loading on PC under Wine; with the CDN's `combat_content` label off Dyson
   loads (M1.6), so the failing record is in the live CDN set; the candidate pack, Combustion and Gauss have no result
   yet (the service answered `503`).
3. Which terminal and lobby the scenario uses, and N: proposed by the seat at M2, confirmed by the owner.
4. B1's stock switch. `combat.veil: false` removes veilnet's hook on EquipInit and also turns off `combat.match_control`
   (`src/runtime/combat/combat_settings.h`), which is two variables. B1's change (#2876) needs a key of its own for the
   EquipInit binding, or the stock run is not one variable from the feature run.
5. ADR 0038 decision 2 counts calls in a measurement build, which is a counting hook on the path; decision 6 forbids
   that for the harness's numbers. Whether decision 6 amends ADR 0038 decision 2 for every measurement or only the
   harness's is for the owner to settle; until then the first measurement (`DispatchComponentEvent`) uses a sampling
   profiler, and whether `perf` resolves the game's frames under Wine is not measured.
6. A second create while the first match is held was answered `503`; whether the service allocates a fresh private
   combat match for every run, and how long a finished run's match holds a server, is not established.
7. Whether `z:` can be replaced by a drive that maps only the copy is not measured; `z:` stays (decision 2 step 3).
8. Audio is off in every harness run (`-noaudio`); a value that depends on audio cannot be read.
9. No SteamVR and no EchoXR route is planned: the regular install is the only game source.

## Consequences

- The Go harness replaces `run_scenario.py`; the social scenarios move with it, and the Python runner is deleted by the
  port's change.
- Every harness run leaves a result and a record under `<work root>/game-harness/`, and writes the client sign-in back.
- The harness depends on `nevr-build`, `systemd-run --user` and `Xvfb`, and on `sudo -n` for a session of another account; a
  machine without them cannot run it.
- Run scope (AGENTS.md "Builds"). Every live run starts in its own `nevr-live.slice` scope through `systemd-run --user`, which
  needs the user manager and the user bus of the account that starts the run. The harness starts no run without them, and does
  not run outside the scope. Lingering gives an account its user manager when no session is open; if it is off, a person with
  root runs `loginctl enable-linger <account>`. Status: lingering is enabled for `nevr-build` (`loginctl show-user nevr-build -p
  Linger` reads `Linger=yes`) and `/run/user/1014/bus` exists. A session that runs as `nevr-build` must set
  `XDG_RUNTIME_DIR=/run/user/1014` and `DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1014/bus`, because without them
  `systemd-run --user --scope` fails with "Failed to connect to user scope bus". The build gate reads `nevr-builds.slice`
  through that bus: a gated run with both variables wrote `peak_mib` 55 and `anon_peak_mib` 42 on its end record, and the same
  command without them wrote neither field (the end records of the work root's shared `logs/slot-build.jsonl`, which every seat
  writes to).

## Not claimed

- That the harness exists: nothing of decisions 1 to 6 is built; M1 used `launch-client.sh` and `tools/scenario/control.py`
  by hand.
- That a combat match is playable on PC under Wine in desktop mode, or that desktop mode spawns the hands and weapons.
- That the private-match route allocates a server on demand for every request: one create was answered `503`.
- That the grip or trigger registers through `vr_hands`, or that a weapon is drawn: stage 1 to 3 runs show hands only.
