# tools/

Scripts the build, the gate and the tests use. `just verify` runs the `verify_*.py` checks and the
unit tests in `tests/`; the rest are run by hand or by a `just` recipe.

## Gate checks (run by `just verify`)

| Script | What it checks |
| --- | --- |
| `verify_doc_paths.py` | Every repo path a current-state document claims resolves, and every `git show <sha>:<path>` citation resolves. |
| `verify_hook_invariants.py` | Static hook invariants: no address is both called through a live function pointer and detoured, hooked prologues match `hook_identity_manifest.json`, no detour that a plugin also installs. |
| `verify_log_rules.py` | The mechanically checkable rules of `docs/standards/logging.md` (for example, no INFO line in a per-frame path). |
| `verify_mode_patch_ground_truth.py` | Every plain byte rewrite in `mode_patches.cpp` has binary ground truth in `tests/system/mode_patches_test.go`. |
| `verify_scenario_control_absent.py` | A release `BugSplat64.dll` and `nevr-runtime.dll` carry no scenario-test control endpoint. |
| `check_fresh_test_programs.py` | The test programs `just test-scripting` runs are declared by the build it ran and on disk: a stale or undeclared program fails the run (run by `test-scripting` after each build). |

`tests/` holds the Python unit tests for these scripts and for the shell and Python tools below, plus
source-invariant tests over the C++ tree and the release contract
(`python3 tools/unittest_ceiling.py discover -s tools/tests -p 'test_*.py'`: unittest, each test held to the ceiling of `tools/test_shelf.json`; `just test-tools` runs the same tests under pytest).

## Run a game or the device

| Script | What it does |
| --- | --- |
| `../launch-client.sh` (repo root) | Client login test on the nested display; see AGENTS.md. Sources `lib/game_install.sh`. Needs `NEVR_GAME_ROOT=<a copy of the install>`; it refuses when that is unset (`NEVR_RUN_ON_INSTALL=1` names this checkout's own install instead). |
| `../verify-server.sh` (repo root) | Instrumented dedicated-server run that restores what it deployed. Sources `lib/game_install.sh`. |
| `lib/game_install.sh` | Shared by those two and `launch-server.sh`: game-root resolution (`NEVR_GAME_ROOT` required), the one-run-at-a-time lock, the running-game check. |
| `quest-install.sh` | Front end over `install-nevr-runtime quest install`: installs the signed release's APK and game data, or a local tester APK with `--artifact-dir` (run by `just quest-install`). |
| `quest_store_build.py` | The bookkeeping of `just quest-store-build` (ADR 0042): `require` stops, naming the variable, unless `NEVR_STORE_APK`, `NEVR_STORE_OBB` and the signing keystore are usable; `check` is the cache check (exit 0 hit, 3 miss, naming the input that changed); `collect` links the signed APK and the stock `_data` into `build/quest-store`, checks them against the pins and writes `store-build.json`. One JSON line per step. |
| `quest_store_install.py` | The headset step of the store build (`just quest-store-install`): `adb install -r`, then the stock `_data` is pushed to a staging folder, hashed on the device and moved over `/sdcard/Android/media/com.readyatdawn.r15/files/_data`. Refuses without exactly one ready device or when `build/quest-store` differs from its manifest; uninstalls nothing. |
| `scenario/` | One-client social scenarios and their runner (`just scenario NAME`). |
| `winvm/` | Run the built runtime on a native Windows VM; see `winvm/README.md`. |

## Generators and data

| Item | Purpose |
| --- | --- |
| `build_distribution.py` | Sign a staged runtime package and atomically publish verified archives. |
| `gen_symbol_corpus.py`, `symbol_candidates.txt` | Hash candidate symbol names and emit the reverse-lookup tables (CSymbol64 and SNS message hashes). |
| `symcache/` | Go tool that fetches the pinned `Dualgame/echo-symbols` `echo_vr-pc` and `echo_vr-quest` subsets (`tools/symbols.pin`), merges them (PC name wins a case-only collision), validates, and regenerates `src/runtime/log/symcache_data.cpp` deterministically (`just generate-symcache`). |
| `render_credits.py` | Render the README's "Built on, and thanks" block from `config/credits.json`, the one list the in-game CREDITS page also reads. `--check` fails when the block is not the rendering, `--write` regenerates it; `ingame_groups` is how a heading is chosen for the in-game half. `--ingame-source` and `--ingame-text` render that half and refuse, naming the entry and the field, any name or heading the game's font cannot draw (it draws printable ASCII and `©`; `ë` draws as `?`), a line over 64 bytes and a block over 200 lines. The file's `notes` list holds the rules for whoever edits it (never rendered); an unknown key is refused; a source is a github.com URL, an issue number, `named by the project owner`, or one of three exact texts, `echoApkPatch credit strings`, `tested in #nevr-runtime-testing (Discord)` and `echovrce.com website`. |
| `install_game_ndk.py`, `game_ndk.pin` | Install the game's NDK (r21b), pinned by the `.pin` file (release, build, URL, sha256, the exact `clang --version` line), outside the checkout and verified; `just toolchain-r21b`. The combat script libraries (`src/quest/combat_libs`, `just build-quest-combat-libs`) build on it. See `docs/reference/quest-game-ndk.md`. |
| `quest_stock_data.pin` | The store OBB that `just quest-stock-data` accepts (SHA-256 and size) and the exact tree it must hold, one `file <sha256> <bytes> <path>` line each (ADR 0042). The extractor (`nevr_quest_obb_extract`) and `quest_store_build.py` each read it. |
| `hook_identity_manifest.json` | The pinned prologues `verify_hook_invariants.py` checks. |
| `echomod/` | Standalone Echo VR modding scripts; see `echomod/README.md`. |

## Go tools

`go.mod` here is the one Go module of the tools (ADR 0044: tools and their tests are Go; Python only with a recorded reason).
`just go-tools` builds `cmd/*` into `build/go-tools/`.

| Path | What it is |
| --- | --- |
| `cmd/test-go-tools/` | Runs the Python half (the command after `--`), then `go test -json` over this module whatever the Python half did, keeps the stream as `<stem>-go.jsonl` beside the Python runner's log, records go_start and go_end in its `runs.jsonl`, names failing and skipped tests and each failed half; `just test-tools` and `just verify` run it. |
| `internal/testkit/` | The kit every Go test of a tool uses: `Env` (a hermetic environment), `Main` and `Fake` (fake commands that are the test binary), `WaitFor` and `WaitLines` (waits with a deadline, no sleeping), `Fifo`. |
| `internal/runlog/` | The durable log of a Go tool: one JSON line per event (`ts` in UTC, `level`, `event`, `tool`, `run`, `pid`, then the call's fields) in `$XDG_STATE_HOME/nevr-runtime/<tool>.jsonl`; a log that cannot be written is a line on standard error and a non-zero exit. |
| `internal/policy/` | The checks of ADR 0044: `python_to_port.txt` (the Python files still to port; it only shrinks), the table of Python that stays, the refusal of a new `.py` file whose header lacks the `ADR 0044 recorded reason:` marker, and the scan for `time.Sleep` used to wait. |

## Go tools

`go.mod` here is the one Go module of the tools (ADR 0044: tools and their tests are Go; Python only with a recorded reason).
`just go-tools` builds `cmd/*` into `build/go-tools/`.

| Path | What it is |
| --- | --- |
| `cmd/test-go-tools/` | Runs `go test -json` over this module, keeps the stream as `<stamp>-go.jsonl` beside the Python runner's log and names the failing tests; `just test-tools` and `just verify` run it. |
| `cmd/quest-keystore/` | The Quest APK signing key for one command at a time (`with`), its SHA-256 (`fingerprint`) and the check that it opens (`check`). The key is copied to a mode-600 file on tmpfs, shredded and removed on every exit path, including signals; the passphrase is read from the environment, never an argument. `tools/quest_keystore.sh` builds it and runs it (ADR 0044, rule 4). |
| `cmd/maps-probe/` | The custom-map probe package: `package` writes `nevr-probes-<date>.zip` from a `mingw-map-probes` build (`just probe-package`), `install` puts its three files over an existing nEVR install after backing each one up, `restore` puts them back from that backup. `install` and `restore` run on the Windows PC with the game and refuse while `echovr.exe` runs (ADR 0044; `docs/reference/maps-channel.md`, "Owner probes"). |
| `cmd/levelpack/` | Turns a level export (a repacked manifest and its packages) into the resource set a level plugin embeds (`docs/reference/plugin-resources.md`): the records the game does not have, stock copies dropped, edited stock records listed and carried as overrides only when `-override` names them. The set is checked with the runtime's rules and read back before it is kept. Uses `github.com/klauspost/compress/zstd`: the standard library has no zstd. |
| `cmd/cargo-extract/` | Turns a game data set (`rad15/<platform folder>/manifests` and `packages`, the game's own layout, read through `internal/radpack`) into the CDN's objects and manifest (`docs/adr/0045-cdn-texture-delivery.md`, `src/cdn/cdn_manifest.h`): each resource is one zstd frame of its own, named by the SHA-256 of the frame under `blobs/sha256/`, with one manifest entry. Zero-byte records are listed in the manifest's `empty`, and what the set breaks of the parser's rules is counted in the summary, never bent. `verify` decompresses every object and compares it with the stock bytes. Uses `github.com/klauspost/compress/zstd`: the standard library has no zstd. |
| `cmd/cargo-palletize/` | Lays the objects of a content manifest onto pallets (ADR 0055): files of whole zstd frames end to end, each byte-identical to the object's own blob, named by the SHA-256 of the file. Reads the manifest pinned by `-manifest-sha256`, places every object no entry places yet (grouped by `-group label` or `platform`, cut by `-max-pallet-bytes`, limited to one `-platform`), checks each blob against its name and size before it writes anything, and writes `<out>/manifest.json.zst` with `pallet` and `pallet_offset` on the placed entries beside the pallets and the placed blobs, as the set `cargo-publish -dir <out>` sends. Run it after `cargo-merge`. |
| `internal/testkit/` | The kit every Go test of a tool uses: `Env` (a hermetic environment), `Main` and `Fake` (fake commands that are the test binary), `WaitFor` and `WaitLines` (waits with a deadline, no sleeping), `Fifo`. |
| `internal/runlog/` | The durable log of a Go tool: one JSON line per event in `$XDG_STATE_HOME/nevr-runtime/<tool>.jsonl`; a log that cannot be written is a line on standard error and a non-zero exit. |
| `internal/policy/` | The checks of ADR 0044: `python_to_port.txt` (the Python files still to port; it only shrinks), the table of Python that stays, the refusal of a new `.py` file whose header lacks the `ADR 0044 recorded reason:` marker, and the scan for `time.Sleep` used to wait. |
