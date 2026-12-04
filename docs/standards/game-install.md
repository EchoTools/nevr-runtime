# nEVR Runtime Game Install and System Test Standards

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

This file is extracted from and contractually part of `AGENTS.md`. Where the two disagree, `AGENTS.md` wins.

### The game install

> The rules hold everywhere. Contributors: see also "For contributors", "Your game install".

- **No agent runs a deploy script or writes into the owner's install.** Before any run, follow the skill `run-on-a-copy`. The main checkout's
  `echovr/` may be a symlink to the owner's install (`echovr` is git-ignored and untracked, so the repo does not
  guarantee what it is). The install and `echovr/**` in the main checkout are never a deploy target. Each writer below writes into the tree it is
  pointed at, and none has a default: the scripts refuse without `NEVR_GAME_ROOT` (exit 2, naming it),
  `just generate-combat-overrides` stops without it, and the Go tests in `tests/system` skip without `EVR_GAME_DIR`.
  `NEVR_RUN_ON_INSTALL=1` makes `launch-client.sh` and `launch-server.sh` fall back to the main checkout's `echovr/`
  (through that link): it is for a person running their own install, and no agent sets it (`verify-server.sh` refuses
  the install whatever it says). Point each at a copy:
  - `verify-server.sh` deploys `BugSplat64.dll` into `echovr/bin/win10` of `$NEVR_GAME_ROOT`, `nevr-runtime.dll` into the nevr root of
    its Wine prefix (`echovr/.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr`) and, when
    `build/mingw-release/bin/plugins` exists, its files into that root's `plugins`, and, when
    the install has none, a `config.yaml` into that root.
  - `launch-client.sh` deploys `nevr-runtime.dll` (the one beside `--dll`, or `--runtime-dll`) into the nevr root and leaves the
    game folder's `BugSplat64.dll` as the install ships it (ruling 7bl; its sha256 is logged before and after), and aborts (exit 3) when `plugins/*` (the game folder's or the nevr root's) is non-empty, `nevr-runtime.dll` exists,
    `_local/config.yaml`, `_local/config.json` or the nevr root's `config.yaml` exists, or (with `NEVR_GAME_ROOT` set) any `.credentials.json*`
    exists under `echovr/`, or the game folder's host is a release host (`NEVR-HOST-BUILD release`) and the runtime an unsigned development build (`NEVR-PLUGIN-TRUST dev`), which the release host would refuse with exit 78. `--print-game-root` and `--help` exit before any write.
  - `launch-server.sh` copies `BugSplat64.dll` into `echovr/bin/win10`, `nevr-runtime.dll` into the nevr root of the Wine prefix and, when
    `build/mingw-release/bin/plugins/*.dll` exist, that directory's files into
    that root's `plugins`, and restores
    nothing; any other script that copies a DLL into a game directory is the same kind of writer.
  - `just scenario` and `just scenario-all` (`tools/scenario/run_scenario.py` runs `launch-client.sh`).
  - `just test-system` and `just test-system-verbose` (`tests/system/helpers_test.go`: `deployDLL`
    writes and `cleanupDLLs` does `os.Remove` under `$EVR_GAME_DIR/bin/win10`). They also start the game:
    `shutdown_test.go` runs `wine` in `$EVR_GAME_DIR/bin/win10` with `WINEPREFIX=$EVR_GAME_DIR/.wineprefix`. `test-system-short` and
    `test-system-dll` pass `-short`, which skips every test that deploys or starts the game.
    `tests/system/login_test.go` also writes (with
    `NEVR_LIVE_TESTS=1` it runs `wine ./echovr.exe` in `$EVR_GAME_DIR/bin/win10` with `$WINEPREFIX`
    when set, else `$EVR_GAME_DIR/.wineprefix`; unset `WINEPREFIX` or set it to
    `<copy>/echovr/.wineprefix` for a Go test run).
  - `just generate-combat-overrides` (writes `_overrides/combat` in the nevr root of `$NEVR_GAME_ROOT`'s Wine prefix, `echovr/.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr`; the runtime reads no override from the game folder).

  Not writers: `just test-plugins`, `just test-plugins-verbose` and `just test-plugins-short` (the plugin
  tests only read `$EVR_GAME_DIR/.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr/_overrides/combat`), `just test-plugins-groundtruth` and
  `just test-auth-groundtruth` (they need no game binary and name no game directory).
  `just test-winvm` deploys into a throwaway rig on the guest VM (`tools/winvm/systest.py`:
  `C:\nevr-systest`) and reads the guest's install (`C:\echovr`) through junctions it makes in the
  rig; whether the game writes through them is not verified.

  Point the scripts, the scenario recipes and the combat generator at the copy with `NEVR_GAME_ROOT=<copy>`, and the
  Go tests with `EVR_GAME_DIR=<copy>/echovr`. A writer that cannot be pointed at the
  copy is not run; the change lands on its quick check and the run is named as not run.
- **The copy** lives under `<work root>/<agent>/` (named per agent, never another
  agent's). `<copy>` below is `<that directory>/game-copy`, the run's own copy.
  - **Make it.** Dereference only the top-level link, and keep every link inside as a link (no `-L`):
    ```sh
    SRC=$(readlink -f <main checkout>/echovr)
    mkdir -p <copy>/echovr && cp -a --reflink=auto "$SRC"/. <copy>/echovr/
    ```
    `cp -aL` is wrong: a Wine prefix holds links to `/`, to other drives and to the home directory
    (`.wineprefix/dosdevices/z:`, drive letters, `drive_c/users/*/` folders), and `-L` would copy
    all of it.
  - **Size.** The copy is the whole install including `.wineprefix`. Measure the install read-only
    with `du -sh "$SRC"` (disk usage; apparent size under-reports the many small files of a Wine
    prefix) and compare it with `df -h /var/tmp`; free space must exceed the figure times the number of copies
    the run makes while it is live (one for a script run, two for the dev server's server and client copies).
    A full disk truncates the file being copied.
  - **Make it safe.** Move out what a run must not start with, list every sign-in file, then list every link that
    leaves the copy:
    ```sh
    mkdir -p <copy>/to-delete   # move every path this block names into it; the last line removes that directory (Scratch is per agent)
    mv <copy>/echovr/_local/config.yaml <copy>/echovr/_local/config.json <copy>/to-delete/
    for d in <copy>/echovr/bin/win10/plugins <copy>/echovr/.wineprefix/drive_c/users/*/AppData/Local/nevr/echovr/plugins; do if [ -d "$d" ]; then mv "$d" "<copy>/to-delete/$(echo "$d" | tr / _)"; fi; done
    find <copy>/echovr -name '.credentials.json*' ! -type d -print
    find <copy>/echovr -name '.credentials.json*' ! -type d -exec sh -c 'd=$1; shift; for f; do mv -- "$f" "$d/$(printf %s "$f" | tr / _)"; done' sh <copy>/to-delete {} +
    COPY=$(readlink -f <copy>) find <copy> -type l -exec sh -c 'for l; do t=$(readlink -f "$l"); case "$t" in "$COPY"/*) ;; *) echo "$l -> $t";; esac; done' sh {} +
    rm -r -- <copy>/to-delete
    ```
    The first `find` lists the sign-in files: those in `_local` (with their `.bak` and `.prod-bak` backups) and the
    nevr root cache in the Wine prefix (`.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr/`). The last
    `find` prints nothing. `launch-client.sh`, `launch-server.sh` and `verify-server.sh` exit 3, before they take the
    lock or deploy anything, when `NEVR_GAME_ROOT` names a root that holds one, and name each file by path.
    A Wine prefix has its own device and home links, which this check prints: on the owner's
    install, `.wineprefix/dosdevices/com1` to `com32` (to `/dev/ttyS*`), `d::` (to a block device),
    `z:` (to `/`), and `drive_c/users/<user>/{Documents,Desktop,Downloads,Music,Videos,Pictures}` and
    `Templates` (to the home directory), 41 lines, plus `OC_ASSET_FILES/content` and
    `OC_ASSET_FILES/_data` (relative links to `../ready-at-dawn-echo-arena/...`, which do not exist in
    the copy, so they print with an empty target): 43 lines in all. The scripts start the game with its working
    directory inside the copy. That the runtime never writes through those links is not verified, so a
    run on the copy is isolated from the install, not from the rest of the filesystem. A line that
    resolves into the install or `$SRC` fails the check: `rm` that link, run the check again, and
    only then start a run. A dangling link leads where its text says (`open(2)` with `O_CREAT` on it
    creates the file it names): `run-copy` follows its text (`tools/internal/linkreach`), refuses one that lands in
    the install and lists one that leaves the copy, and an empty target in this check's output means the link is dangling, which run-copy reads from its text.
  - **Shape.** The scripts differ:
    - `launch-client.sh` needs `echovr/bin/win10/echovr.exe` and the original
      `echovr/bin/win10/BugSplat64.dll` (it reads its hash and refuses to start without it; it never
      writes it), no `echovr/_local/config.yaml` or `config.json` (a missing `_local` passes), no `config.yaml` in the nevr root, no `.credentials.json*`
      anywhere under `echovr/` and `bin/win10/plugins` and the nevr root's `plugins` empty.
      It reads the run's log from `echovr/.wineprefix`.
    - `verify-server.sh` needs `echovr/bin/win10/echovr.exe`. It tolerates an absent
      `BugSplat64.dll` and `nevr-runtime.dll` (it adds them and removes them on exit), needs no `.credentials.json*`
      anywhere under `echovr/`, and uses a nevr-root `config.yaml` that is present as it is (the runtime reads no `_local/config.yaml` in the game folder). It sets
      `WINEPREFIX` to
      `echovr/.wineprefix`.
  - **Who makes it, and reuse.** No seat and no human makes a copy that outlives its run. A run copies the install itself, read-only, with `cp -a`, into its own run copy, which it deletes when the run ends. A run writes into whatever copy it uses: the Wine
    registry under `echovr/.wineprefix`, the files it deploys, and logs. `launch-client.sh` reads the
    run's log under `echovr/.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr/logs`;
    `verify-server.sh` reads its own run's capture, `$OUT/server.log` (the summary names the file), and exits 1 unless
    the game ran its whole window and the capture holds the required boot line (`Finished initializing engine`, plus
    `LOGIN SUCCESS` and `registration successful` for an install config). It refuses to run without `NEVR_GAME_ROOT`.
    `launch-client.sh` and `verify-server.sh` put back what they deploy on a normal or trapped exit,
    not after a SIGKILL: `launch-client.sh` only prints ERROR when its cleanup fails; after a SIGKILL the nevr-root runtime it
    deployed stays, and the next run refuses to start (exit 3), while `verify-server.sh` recovers from its backup directory. `launch-server.sh` and the Go tests put nothing back (they leave the test
    DLLs, or delete `BugSplat64.dll`; `launch-server.sh` also leaves plugins and `nevr-runtime.dll`, which make
    `launch-client.sh` abort, as a leftover `nevr-runtime.dll` does). `verify-server.sh` keeps its
    backup at one fixed place, `$NEVR_RUN_SCRATCH_ROOT/verify-server-deploy-backup` (default
    the work root), and restores it into the current copy. It also deletes, by the absolute paths it recorded, the
    files the earlier run added (`BugSplat64.dll`, `nevr-runtime.dll`, `plugins/*`, the nevr root's `config.yaml`). Clear or
    inspect that directory before a run against a different copy than the last. When the install is absent or the copy cannot be made, the run
    is not made; the change lands on its quick check, and the report names the run as not done.
- **A live run needs the owner's word for that run.** The word names the run: its display, its sign-in and its gametype or
  scenario. A word for one run is not a word for the next. A seat posts the exact command to the coordinator before it
  launches, and the command starts from the run's copy, never the install.
- **A milestone watch reuses the harness's matcher.** The matching is `ConsoleLog` and the `wait_log` steps of
  `tools/scenario/run_scenario.py`, with the scenario file's patterns; a seat writes no second matcher. The harness fails a
  `wait_log` step when its timeout passes with no matching line (`tools/scenario/run_scenario.py:520-525`), and a fatal
  line or the game's exit fails it sooner. A hand-run watch reports its timeout as a failed step and does not stop the
  game: a run is stopped on a fatal line, on the game's exit, or on the owner's word.
- **A criterion changed after a run is stated plainly.** When a pattern, a step or a timeout is changed after a run has
  produced output, the report gives the original criterion, its result on that output, and the changed criterion, and says
  that the change followed the result. A pass on the changed criterion is never reported as a pass on the original.

## System test for runtime and auth changes

> **Maintainers only.** The production server and its logs, and the display numbers, are the owner's machine. Contributors: see "For contributors", "Maintainers only, and what to do instead".

- **Run the login test of "Client login test mechanics" against the production server, on a copy of the install (see "The
  game install"),** on main after each release cut, never on a branch ("Verification before landing"). A main run that
  does not log in is a red main.
- **Client runs go on the nested display, never `:0`.** `:0` is the owner's main display. Run plain `wine` (no `gamescope`) as `env -u WAYLAND_DISPLAY DISPLAY=:101 wine ./echovr.exe …` against a headless `Xvfb :101 -screen 0 1920x1080x24` (Xephyr opens a window on the owner's desktop, so it is only for a run the owner asks to watch), and confirm `Xvfb :101` is in `ps` first. `DISPLAY` alone is not enough: under Wayland (`WAYLAND_DISPLAY=wayland-1`) gamescope ignores it and opens on the owner's desktop (`xdg_backend: Initted Wayland backend`, seat `Hyprland`). Any run without `WAYLAND_DISPLAY` unset and `DISPLAY=:101` is a violation.
- **Hand/mouse input does not reach menu buttons in the tested Xephyr setup.** Find Arena, Find Combat and Private did not send requests under `Xephyr :101`; boot, login and lobby joins need no input and work nested. A check that needs input requires the owner's explicit go for a main-display run, stated for that run; it never becomes the default.
- **Check production Nakama logs** when login fails. The server logs the exact parse error. Guessing from the client side is waste.
- **A dev server on the production game service.** The game service is production, so a server run for a test registers under a dev region, never `default` (public matchmaking needs `default`, so a dev server is never offered to players), with the `novalidation` tag (the service skips its reachability probe for it). The run uses two game copies (a server copy and a client copy), each copied from the install for that run as "The game install" says and deleted when the run ends.
  - **Build.** A scratch clone of the commit, a local tag `v<X.Y.Z>` that exists only in the clone, and `GITHUB_ACTIONS=true GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v<X.Y.Z>`, so the build carries a release stamp (a build that signs in to the service never carries a `-dev` version). Preset `mingw-plugin-dev`; the host stays `NEVR-HOST-BUILD dev`, because a release host refuses the unsigned runtime. `verify-server.sh` deploys only `build/mingw-release/bin`, so in the clone link `build/mingw-release` to `build/mingw-plugin-dev`.
  - **Server config** (`config.yaml` in the server copy's nevr root): `version: 1`; `services.serverdb_uri: "wss://<socket host>/nevr?tags=novalidation"` (the token route keeps this query and appends `regions=`; no config key carries tags, so the query is the only way to set them); `network.regions: "dev-<seat>-<unit>"`.
  - **Sign-in.** The stored server credential, copied at mode 0600 into `<server copy>/echovr/.wineprefix/drive_c/users/<user>/AppData/Local/nevr/echovr/.credentials.json` right after `verify-server.sh` prints `=== Starting echovr.exe` (it exits 3 when one is present at the start). Never print it, and never ask a person to approve a device code for a run.
  - **Server.** `systemd-run --user --scope --slice=nevr-live.slice env -u DISPLAY -u WAYLAND_DISPLAY NEVR_GAME_ROOT=<server copy> NEVR_RUN_SCRATCH_ROOT=<scratch dir> ./verify-server.sh <run name> default 600`; wait for `registration successful` in its `server.log`.
  - **Session.** A registered server holds no session until one is allocated: `POST <auth.http_uri>/v2/rpc/match/allocate?unwrap` with `Authorization: Bearer <access token from device/auth/refresh>` and the body `{"group_id":"<group id>","region":"dev-<seat>-<unit>","mode":"echo_arena_private","level":"mpl_arena_a","expiry_time":{"seconds":<now+600>}}`. The caller must be the guild's allocator or the server's operator. The `match` RPC with the query `+label.broadcaster.region_codes:<region>` returns the group id. The response carries the session's lobby id.
  - **Client.** The session starts only when a client joins it. Start it by hand on the headless display (`launch-client.sh` exits 4 while any `echovr.exe` runs): `env -u WAYLAND_DISPLAY DISPLAY=:101 WINEPREFIX=<client copy>/echovr/.wineprefix wine ./echovr.exe -windowed -mp -lobbyid <lobby id, upper case>`, in its own `nevr-live.slice` scope, with the sign-in linked as `launch-client.sh --creds` does.
  - **Stop and clean up.** The server exits when its session ends (a client that loads slowly under Wine can be dropped for communication timeout, so allocate and join close together); otherwise send SIGINT to the game processes. Confirm no `echovr.exe` and no wineserver of either copy remain, then remove only the credential and the deployed DLLs from the copies.
- **A green build and tests are necessary but not sufficient.** They catch C++ compile and test errors (`just verify`, which runs on main after the release cut, adds the pattern sensors). None of them catches wire-format bugs, login failures, or rendering regressions. The system test covers what they cannot.
