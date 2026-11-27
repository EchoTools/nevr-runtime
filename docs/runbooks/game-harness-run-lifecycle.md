<!-- moved from ADR 0052, lines 138-147 (Q3): copy and prefix procedure steps 2 and 3 with commands -->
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

<!-- moved from ADR 0052, lines 155-164 (Q3): step 5 scope, sudo and display commands, Xvfb start, audio, lock; procedure -->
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

<!-- moved from ADR 0052, lines 165-166 (Q3): step 6 procedure: copy logs out before removal -->
   6. *Record*: the run's main log and `_local/r14logs` are copied out of the copy before anything is removed, and the
      result (decision 3) is written from the copy of the log.

Current step 6 (ADR 0052 amendment): the record step copies out the main logs, the crash reports under the nEVR root, the game's
own crash folders (`_temp/crashes` in the game folder and in `bin/win10`, when the redirect is not installed), the self-update's crash marker, pending and state files (`update/crashed`, `update/pending.json`, `update/state.json`), and the r14 logs
(`_local/r14logs`, redirected under the nEVR root or, when the redirect is not installed, in the game folder). The launcher saves a
refreshed sign-in back to the per-run store on a normal or trapped exit (#1469). The write-back takes the game's refreshed file
from the copy only when the launcher was killed before its trap ran: it renames that file over the per-run store, and when the
rename cannot be made the copy stays. The end step then removes the copy, unless `-keep-game` is set, a record step or the stop
step failed, or a game-written sign-in is still in it. `result.json` names the removed copy
(`removed_game`) or the reason it stayed (`game_kept`).
