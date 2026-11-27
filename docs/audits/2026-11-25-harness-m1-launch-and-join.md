<!-- moved from ADR 0052, lines 35-59 (Q3): M1 run conditions and M1.1 copy/prefix measurements; evidence -->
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


<!-- moved from ADR 0052, lines 66-68 (Q3): log-line evidence of the passing baseline run -->
- Run 0b (one change: `--game-arg -noaudio`): PASS, `client reached logged in` in 13 s. Lines 324
  (`[NEVR.SCENARIO] control listening on 127.0.0.1:38493 (test build only)`), 434 (`[NEVR.WS] LOGIN SUCCESS`), 451
  (`NetGame switching state (from logging in, to logged in)`), 400 (`[NEVR.MIC] capture off reason=game_audio_off`).
