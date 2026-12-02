# nEVR Runtime Build and Test Standards

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

This file is extracted from and contractually part of `AGENTS.md`. Where the two disagree, `AGENTS.md` wins.

## Build Commands

```sh
just                    # Show available recipes
just configure          # Configure CMake only
just build              # Build all components
just dist               # Build + create the stripped distribution packages
just verbose-build      # Build with full compiler output
just clean              # Remove build/ and dist/
just preset=mingw-debug build  # Use a specific preset
just proto                     # Regenerate protobuf from BSR (requires buf CLI)
just worktree-setup            # Make a fresh git worktree buildable (copies extern/ and gen/ from the build checkout, the git-ignored inputs from the main checkout, and stops without a build checkout; seeds build/<preset> from the build checkout's, whatever commit it was built at; a refused seed stops it)
just install-hooks             # Once per clone: link the tracked post-checkout hook so a new linked worktree gets the files .worktreeinclude lists (.mcp.json, .claude/settings.local.json)
just release-preflight           # Refuse unless this clone is exactly origin/main: no local-only tag, no uncommitted or untracked change, nothing unpushed, not behind (read-only; run before any release step)
just package-dev                 # LOCAL dev package from a clean tree: Windows zip + Quest APK in build/package-dev/<sha>/, stamped -dev (a release is only a CI build of a v<x.y.z> tag; never tags or publishes); the Quest APK is signed with the keystore file `NEVR_QUEST_KEYSTORE` names; its passphrase is the file `<keystore>.pass` beside it (mode 0600, owned by the signer, ADR 0053), and `NEVR_QUEST_KEYSTORE_PASS` is the fallback, read only while no such file exists
just reap-merged         # Dry run: worktrees whose work has landed and the proofs each passes or fails; add --apply to remove them (skill: merge-cleanup)
just sign               # Code-sign all DLLs/EXEs in dist/ (requires certs/)
just generate-certs     # Generate CA hierarchy for code signing
```

### Quest APK

Set these in the shell, never as arguments (a passphrase on the command line shows in `ps`). The passphrase is a file beside the keystore (ADR 0053), not a variable: write it there, mode 0600, owned by you; the variable is the fallback:

```sh
export ANDROID_NDK_HOME=<NDK r30 directory>            # the one that holds toolchains/llvm (tools/ndk.pin; `just toolchain-ndk` installs it)
export VCPKG_ROOT=<vcpkg checkout>                   # optional: unset, the Quest configure fetches the pinned vcpkg (tools/vcpkg_root.sh, J1771)
export NEVR_STORE_APK=<unmodified store APK>         # release-quest-reference-apk takes NEVR_QUEST_REFERENCE_APK, the reference build (#1994)
export NEVR_QUEST_KEYSTORE=<the persistent keystore file>
# the passphrase: write it to <keystore>.pass beside the keystore (mode 0600, owned by you; ADR 0053). The file wins.
export NEVR_QUEST_KEYSTORE_PASS=<its store passphrase>   # the fallback: read only when no <keystore>.pass exists
```

The build also needs `config/public-defaults.env` (`just worktree-setup` copies it from the main checkout, and warns when the main checkout lacks it; or copy `config/public-defaults.env.example`) and an nlohmann/json include tree, which `just preset=mingw-dev _vcpkg-mingw` installs. The repack needs `unzip patchelf zip zipalign apksigner aapt2 readelf nm keytool python3` on PATH.

Tester APK of the working tree (the sentinel is a development build; no Windows build):

```sh
just build-android
just android-repack-apk "$NEVR_STORE_APK"
just quest-keystore-fingerprint       # compare with the signer of the app on the headset before installing
just quest-install build/android-arm64/repack/r15_nevr-sentinel_signed.apk
```

The signed APK is `build/android-arm64/repack/r15_nevr-sentinel_signed.apk`. `just quest-install` takes its path as argument.

Observe APK (the sentinel carries the observe mark, in its own tree; the repack stamps the variant `observe` and refuses it without the mark).
KNOWN-WRONG #2895: `just build-android-observe` exits 1 in the shim's static-init check after it has built the libraries:

```sh
just build-android-observe
just android-repack-apk "$NEVR_STORE_APK" build/android-observe/sentinel/libovrplatformloader.so build/android-observe/repack "" "" "" "" "" "" "" "" "" "" observe
```

The observe build samples the game's input and pose words on a poller thread (`nevr-observe`, `src/quest/sentinel/observe_sampler.h`) at most every 17 ms (about 59 Hz; the start line says `sample_interval_ms`), so a press shorter than one interval can be missed (`missed_short_press_limit_ms` in the same line); it hooks nothing.

Local package, Windows zip and Quest APK together: `just package-dev` (its line under "Build Commands"; the tree must be clean
and at `origin/main`, and `just release-preflight` runs first). Output: `build/package-dev/<sha7>/`, and the APK at
`build/android-dev/repack/r15_nevr-sentinel_signed.apk`.

Every release follows RELEASING.md: its flow table is the only statement of the steps and of their order. A release is published as a
pre-release and is never left a draft.

A release is the tag's version plus GitHub's pre-release flag. The version is exactly the tag (`v5.0.0` is `5.0.0`); every other build
stamps `<next>-dev.<N>+<sha>`, which sorts after the tag it descends from and before the next release. The build goes through one
packaging path (the sealed Windows zip, attested, and the Quest library; the release body (a header, a player line and one line per file, no hash) is written after signing; the `.tar.zst` archives stay a workflow artifact). Nothing in a file depends on the pre-release flag:
promote with `gh release edit v<x.y.z> --prerelease=false`; it fires no workflow and changes no byte. `BugSplat64.dll` (the host) and `nevr-runtime.dll` (the runtime) each carry one
identity literal, `NEVR-BUILD <version> <commit40>` (NUL-bounded, exactly one), that binds its version and its commit; the two literals are equal, and only the runtime carries the plugin-trust literal and the embedded defaults.
The `dist` package and the Windows zip's DLLs are both the stripped build (players get stripped builds only); `just dist` splits each shipped PE's debug info into `dist/symbols/<name>/<file>.dbg` first and links the
stripped file to it (`.gnu_debuglink`: name and CRC32; PE has no build-id). `build.yml` checks the pair with `tools/verify_symbols.py`,
keeps the `.dbg` files as the `symbols` workflow artifact (not a release asset) and attests them. A build with symbols is the
ordinary `build/<preset>/bin/` output.

**A build's bytes depend on its build directory.** Two builds of one commit in two directories never produce the same
`nevr-runtime.dll`: the `installer` Rust static library's import symbols carry the build directory and a per-build suffix
(`…build_<dir>_installer_lib_x86_64_pc_windows_gnu_release_deps_rust<hash>_…`), so the bytes differ even though the code is
the same (measured at one commit: two directories 18 bytes and one sha256 apart, and the `strings` diff between the two
DLLs is exactly those symbols, nothing else; `BugSplat64.dll` was byte-identical). Within one directory at one commit a relink
is deterministic (measured: delete the DLL and rebuild with ninja -> 0 differing bytes). A release's artifact is therefore
reproduced only by building in the same directory at the same commit; a published file is identified by its own sha256, and
`NEVR-BUILD <version> <commit40>` names the commit either way. The `dev.<N>` counter is the commit distance, so it moves when
the commit does, not when the directory does.

KNOWN-WRONG #1865: this paragraph describes what `build.yml` does today, which is to attach the signed files to a draft; a release is never left a draft (RELEASING.md, step 4), so the paragraph and the `drafts` job go when the build stops using drafts. `tools/release_draft.sh` decides what the build does: a tag with exactly one draft, no published release, and none of the release's names on the draft is
built and attached; no release, or a published one, is a dry run (nothing is uploaded); a draft that already carries any of the
release's names fails the run red, so a second dispatch never overwrites signed files. Publishing the filled draft fires `published`,
which `tools/release_already_built.sh` turns into a green no-op (both read `tools/release_asset_names.sh`). The `drafts` job
(a dispatch on a tag only, no checkout, one `gh api` call) holds `contents: write` because a read-only token cannot list drafts;
`guard` keeps `contents: read` and gets the listing as JSON on stdin of `tools/release_draft.sh`. Hand-publishing the draft while
a dispatch is running makes that run upload to the published release. The signed Windows zip lives on the GitHub release; the Quest APKs and dry
runs are published outside GitHub.

`just release-quest-apk vX.Y.Z` runs `tools/release_preflight.py --tag vX.Y.Z` instead, which takes HEAD at that tag's commit rather
than at origin's tip (clean tree, the tag on origin at the same commit; every other check unchanged), so an older tag still builds.
`just release-preflight` also runs first inside `just package-dev`. It is step 0 of the flow in RELEASING.md, before anything is staged,
tagged or published: the manual gate. It is not in `build.yml` (CI checks out the tag itself) and not in `just verify`
(it must work in a dirty tree).

Build presets: `mingw-debug`, `mingw-release` (Linux default), `debug`, `release` (Windows default), and `linux-native-debug` (the host compiler, only the logic-only unit tests: `just test-native-unit`).

Build output lands in `build/<preset>/bin/`.

The `justfile` puts `ccache` in front of the compiler when it is installed, so every worktree shares one cache
(`tools/ccache.conf`: 60 GB cap (`max_size`); the cache directory is `CCACHE_DIR`, else `<work root>/ccache`). CMake reads the launcher on a build tree's first configure, so a tree configured before
ccache keeps building without it. `NEVR_CCACHE= just build` configures a tree without it. The Quest build uses it
too: `src/quest/CMakeLists.txt` maps the repository root and the build tree out of every object (`-ffile-prefix-map`), so
its objects carry no checkout path and are shared across worktrees.

## Testing

A branch's check is `just test-changed` once, before it lands, and nothing else; an agent never picks tests ("Builds").
The recipes below are what its map runs, and the whole suites among them (`just test-full`, `just verify`,
`just test-tools` with no file, `just test-auth-unit` with no binary and no `GTEST_FILTER`) are the owner's alone; only the
owner runs them, at the owner's choice. `just test-tools` with no argument that names test files: options, their values
and directories leave it whole; a file narrows only the Python half, since `just test-tools <file>` still runs `go test`
over all of `tools/`: the clean form for one file is `python3 tools/run_tool_tests.py <file>`. Every test is held to the
ceiling of `tools/test_shelf.json`, and a test over it is shelved there ("Builds").

```sh
just test-changed             # The fast unit tests that cover this branch's change, from the map in tools/test_map/ (-n: the plan only; -heavy: the heavy suites too)
just test-map                 # Write the map, the directory tools/test_map/, from the build trees (-check: compare, write nothing; -check -paths <files>: check only those rows, naming what absent trees leave unverified)
just test-full                # The full suite: verify and the suites verify does not run (owner only)
just test-auth-unit test_x    # Build and run the named GTest binaries only
just test-native-unit         # The logic-only GTest binaries, built with the host compiler and run natively (no MinGW, no Wine)
python3 tools/run_tool_tests.py tools/tests/test_x.py   # The named Python tool tests only; `just test-tools <file>` runs them and then the whole Go half of tools/ (test-go-tools), so it is not a file's check
```

Go-based system tests in `tests/system/` and `tests/plugins/`:

```sh
just test-system              # All system tests
just test-system-short        # Quick tests only
just test-system-dll          # DLL loading tests only
just test-system-verbose      # No cache, verbose
cd tests/system && EVR_GAME_DIR=<copy>/echovr go test -v -run TestName ./...  # Single test, on a copy ("The game install")
cd tests/system && EVR_GAME_DIR=<copy>/echovr go test -v ./...   # deploys into and starts the game in the copy ("The game install")
cd tests/system && go test -v -short -run ".*DLL.*" ./...
cd tests/plugins && go test -v -run "TestGroundTruth" ./...

just test-plugins-groundtruth # Plugin ground truth tests (no game binary needed)
just test-plugins             # All plugin tests (needs game binary + MCP harness)
just test-plugins-short       # Ground truth only, skip integration

just test-auth                # All auth tests (ground truth + unit)
just test-auth-groundtruth    # Auth ground truth (no game binary, no network)
just test-auth-unit           # C++ GTest under Wine (build with -DBUILD_TESTING=ON)
just test-auth-integration    # Auth integration (needs game binary + MCP harness)

just scenario invite          # One social scenario end to end, unattended (docs/design/2026-10-01-social-scenario-harness.md)
just scenario-all             # Every social scenario in turn, one PASS/FAIL table (tools/scenario/run_all.py)
just test-winvm               # Built runtime on a native Windows VM (needs WINVM_USER/WINVM_PASS; tools/winvm/README.md)
```

Tests require: Echo VR game binary, Go toolchain. Environment variables: `NEVR_BUILD_DIR` (build output), `EVR_GAME_DIR` (the `echovr/` directory of a copy of the install, never the owner's install; it has no default, and the tests that deploy or start the game skip without it; see "The game install").

### Builds

> **Maintainers only.** The shared live-run slice is configured on the maintainers' machine. Contributors: see "For contributors", "Maintainers only, and what to do instead".

- **A build tree, vcpkg install or generated file a task needs is built, fetched or generated by the seat,** on this machine or on another build host it can reach,
  without asking ("What a task needs, it makes"). It is not a decision for the owner.
- **A build, verify or test runs the plain recipe** (`just build`, `just build-android`, `just android-repack-apk`,
  `just package-dev`). Every recipe that compiles, links or runs a test runs that command through the memory gate
  (`tools/cmd/build-gate`, built by `just go-tools`; the justfile's `gate` variable), so the plain recipe is gated and a seat
  has no way to run one outside it. The gate runs the command in its slice and sets its job count. The agent passes no
  slice, no `MemoryMax` and no job count, and does not wrap a recipe in anything (the gate is described below).
- **An agent MUST NOT run a hand-typed build or compile line.** No `cmake`, `ninja`, `make` or `go build`, and no compiler or linker run by hand (`g++`, `gcc`, `clang`, `x86_64-w64-mingw32-g++`), with flags of the agent's own choosing. A build goes through a `just` recipe, which calls CMake, and a test binary is built by the recipe that owns it (`just build`, `just test-auth-unit <names>`, `just test-changed`). A build the task needs that no recipe covers is reported as a missing recipe (rule 1 of "How an agent works here"), not typed out. Reason: a hand-typed line skips the preset, the toolchain file, the flags and the ccache and build-checkout rules that the recipe carries, so the binary it makes is not the one the tests and the land check run.
- **Every live game run gets its own scope in `nevr-live.slice`:** `launch-client.sh`, `launch-server.sh`, `verify-server.sh`, scenario runs and a hand-launched client or server. `systemd-run --user --scope --slice=nevr-live.slice <cmd>`. The slice is transient: it has no unit file, and systemd creates it with the first scope.
- **Memory pressure pauses builds, not live runs.** While a live run is active, a build waits for it to exit. A live run is never stopped to make room for a build.
- **Never interrupt another agent's build.**
- **Every build, verify or test a seat runs, and every builder it dispatched, goes through the memory gate,** which the
  recipes call themselves (`tools/cmd/build-gate`, `tools/internal/buildgate`; `tools/internal/buildgate/justfile_test.go`
  fails on a justfile line that compiles or tests outside it), so the usage window and memory both hold. The gate holds one of
  4 slots (`<work root>/compile-pool/slot.N`) with `flock` while the command runs, hands a freed slot to the waiter that began
  waiting first (a ticket file under `compile-pool/queue/` held with `flock`; a killed gate's ticket is dead and is removed), runs the command in `nevr-builds.slice`
  when that slice is loaded (no slice anywhere else), and waits until the memory allows at least 4 jobs (a running build's `-j`
  cannot be raised; after 10 minutes it starts with the jobs it has and says so). It sizes the job count from the memory there is
  when it takes its slot, sets `CMAKE_BUILD_PARALLEL_LEVEL`, `VCPKG_MAX_CONCURRENCY`, `GOMAXPROCS` and `GOFLAGS=-p=<n>` itself (a recipe with no gate job count falls back to `$(nproc)`, the justfile default), and appends one line
  to `<work root>/logs/slot-build.jsonl` ONE line when the command ends (`event` `build`: `ts` (the end), `start_ts`, `who`,
  `cwd`, `slot`, `jobs`, `mem_headroom_mib`, `waited_s`, `slot_wait_s`, `cmd`, `preset`, `light`, `exit`, `duration_ms`,
  `duration_s`, `edges_run` (the `[n/N]` lines ninja printed), `objects_compiled` (the `Building CXX/C object` lines),
  `ccache_hits` and `ccache_misses` (read from the command's own ccache stats file, `CCACHE_STATSLOG`, removed when the command
  ends), and, when its scope could be read, `peak_mib` (the scope's `memory.peak`, page cache included) and `anon_peak_mib`).
  A command killed before it ends leaves no line. A light command (`commit-evidence`, `test-map`) takes no slot. A gate started by a gated command (it is inside
  `nevr-builds.slice`, or a process above it holds a slot) passes straight through, so a recipe that runs a recipe never waits
  for a fifth slot. A command that is no recipe and compiles or tests (the fold's `go -C tools test` set below, a mutant
  driver's test runs, `go -C tools test ./<package>` by hand) runs as `build/go-tools/build-gate <command>`, built by
  `just go-tools`; `build/go-tools/commit-evidence` and `build/go-tools/test-map` are light and take no slot either way.
  Nobody passes a job count, `-j` or `--parallel` of their own. A bare `ninja`, `make` or `cmake --build` is never run (a bare
  `ninja` uses every core).
- **Cached builds come from one fixed, clean checkout.** The build checkout is `<work root>/build-checkout/nevr-runtime`
  (`$NEVR_BUILD_CHECKOUT`), moved to the commit with `just build-checkout <rev>`, and a build there refuses unless
  `git status --porcelain` is empty (`tools/build_checkout.py guard`). The path never changes. The Quest build uses the
  launcher here as in every other checkout (see "Builds"). Nobody edits
  that checkout. One config (`tools/ccache.conf`, copied into the cache directory) is read by every build; `just ccache-stats` shows
  the cache as the builds see it, where a bare `ccache -s` shows ccache's 5 GiB default (#1736).
- **Each worktree has its own vcpkg root** (`build/vcpkg-root`, created by `just worktree-setup`).
  Never point a build at `~/.vcpkg` directly.
- **The branch's check is the one in "Testing", once, before it lands.** It is
  `env -u DISPLAY -u WAYLAND_DISPLAY just test-changed` on the branch's tip. It reads `git diff --name-only --no-renames $(git merge-base <base> HEAD)`, where `<base>` is
  the nearest of origin/main and the local `release/*` branches that share history with HEAD (the one with the fewest
  commits up to HEAD; a tie goes to origin/main), or the ref `-base` names; the base it chose is printed on its `base`
  line (a moved file is its old path and its new one), looks each path up in the map, the directory `tools/test_map/` (the path, then the component
  of its directory, then that file's tests: the build, the GTest binaries that compile it, the Quest and scripting
  groups, the Go packages and pytest files that read it, the checks such as `verify_pe_contract.py` for
  `src/runtime/host/`, and the scanners that read every file of its kind), and runs those that are fast unit tests, one at a
  time, each printed with its exit code (`tools/cmd/test-changed`). A test the change itself removes (its pytest file or Go package deleted, or every file the map ties to its GTest binary) is printed `REMOVED <id>: <why>; not run`, is no failure and is never run (`testmap.Removed`); a deleted path that is not a test's own still plans its component's tests. A land runs the unit tests for the changed code and
  finishes in about a minute, and skips two kinds of id, each printed on its own line (a gtest id whose command is the Wine recipe `just test-auth-unit` is a shelved one even when the shelf file does not name it: `splitWine` in `tools/cmd/test-changed`) and recorded in the run log
  (`testmap.Plan`, `tools/internal/testmap/skip.go`, asks the shelf first, so an id is one kind). A **shelved** id (the shelf
  below) is `SHELVED <id>: not run: <reason>`; it is never run, `-heavy` included, and comes back only by being rewritten
  to run fast and removed from the shelf. A **heavy** id, which the shelf does not name, is `skipped heavy <id>` with its
  fastest recorded time and the reason: the `just test-android` and `just test-quest-*` recipes and any id whose fastest
  recorded run is over 10 s (`tools/internal/testmap/heavy.go`, which holds no id the shelf names); `test-changed -heavy`
  runs it, for the runs that call for it, and it stays in the map and the repo. The build step stays, because the gtests
  read what it builds. Quote its output, the plan lines and the summary, in the commit message. A
  changed path the map does not cover fails the command, naming the path, except a Go file under `tools/`, a pytest file in
  `tools/tests`, a root documentation file (`AGENTS.md`, a Markdown file under `docs/`, a skill's `SKILL.md`) and a file a rule
  of `tools/internal/treetests/fixed.go` names (the suites under `tests/`, `release-headlines/`), and a file whose kind has no test of its own
  (`tools/internal/treetests/reasons.go`: a file under `.github/`, `certs/`, `tools/echomod/`, `.claude/` or `docs/`, any
  Markdown file, the repository metadata files and the three one-off tools that file names, outside `src/`, `sdk/`,
  `third_party/` and `extern/`): the tests of
  those are read from the tree (`tools/internal/treetests`) and need no row (a root documentation file selects the documentation
  checks, the tests that name it and the scanners and walks that read it; a `testdata/` file, `conftest.py` and a helper
  module under `tools/` still need theirs), and a pytest test that walks the tree is selected for the files its text walks, even when the map was
  written before it (`docs/reference/test-map.md` says what is read from the tree and what stays with the map, and why). For any
  other path the fix is `just test-map` run in the branch and
  the map it writes committed in the same branch. The map is one file for each component (`tools/test_map/components/<directory with each / written ~>.jsonl`, one tracked file to a line) and a header (`tools/test_map/map.json`), so two branches that add tests for different code edit different files and their landings do not conflict on the map; a branch commits only the lines of the files it adds or changes. The map is written by `just test-map` (`tools/cmd/test-map`) from the
  build trees, never by hand: the mingw-release, quest-host-<group>, android-arm64 and scripting trees, looked for in the
  build checkout, then the main checkout, then the branch's own `build/`; a missing one stops it, naming the recipe
  that makes it, and the map's own test (`tools/internal/testmap`) fails on a tracked file with no entry. A
  change that removes tests on purpose puts a `GTest-Drop: <reason>` trailer on the commit that removes them. The PC login
  test is not part of a branch's check. No workflow runs on a push to `main` except `vcpkg-cache.yml`, when a vcpkg input
  changes; start the rest by hand.
- **No test takes more than 30 s, and the ceiling is never raised for a test.** The ceiling is `ceiling_s` in
  `tools/test_shelf.json`, the one file every runner reads (`tools/internal/testshelf`, `tools/shelf_reader.py`,
  `cmake/TestShelf.cmake`; the justfile's `test_ceiling_s` is held equal to it by `tools/tests/test_test_shelf.py`, because a
  recipe that read the file would fail every test that runs a copy of the justfile on its own). What it bounds depends
  on the runner, and a runner that can only bound a program says so:
  - **pytest** (`tools/run_tool_tests.py`): each test, by pytest-timeout (`--timeout`, method `thread`); the run is refused
    without the plugin, and an argument cannot set or switch off the timeout. **unittest** (the Python half of
    `just verify`, `tools/unittest_ceiling.py`): each test; a test over it stops the run with exit 124, naming it.
  - **gtest** under Wine (`just test-auth-unit`): each test, by `gtest-deadline`, which reads gtest's RUN and OK lines and
    kills the program's process group when one test runs past the ceiling; it runs in the Wine prefix `tools/lib/wine_prefix.sh` decides (the caller's `WINEPREFIX`, else a prefix of its own with a `z:` drive under the work root, never `~/.wine`) and logs it. **ctest** (`src/quest/host_tests`): each ctest
    test, which is one whole program, by its TIMEOUT property; a test passes no limit of its own. A program run by a
    recipe directly (`timeout` with the ceiling): that program.
  - **go test**: each package's test binary (`-timeout`), not each test: go has no per-test timeout, so every test in a
    package is held to the ceiling, and a package whose tests together pass it fails. **cargo test** (`just
    test-installer`): all the built test programs together, because libtest has no per-test timeout on stable Rust.
  - **A test over the ceiling is shelved, not rewritten**: it stays in the repo and is listed, with its reason (what was
    measured, over how many runs) and the date, in `tools/test_shelf.json`, the one list. The runner that reads the file
    skips it (`conftest.py` and `unittest_ceiling.py` for Python, `-skip` for go, a gtest filter, a DISABLED ctest
    property), and `just test-changed` prints it as the "Builds" bullet says. A test comes off the shelf only when someone rewrites it to run fast (the
    aim for a unit test is milliseconds; the ceiling is only the limit). No test file carries a skip of its own for a
    test the shelf names, and an entry for a test that does not exist fails `go -C tools test ./internal/testshelf`.
- **The local release line folds on a fixed cheap set, the one named exception to "an agent never picks tests" ("Testing").**
  A piece folds onto the local release line by a fast-forward, never a push, when its patch-id equals the reviewed
  piece's (or, where the full ids differ, its code-only patch-id, excluding `tools/test_map`, equals the reviewed piece's,
  per commit) and every gate command in section 4 of `.claude/skills/merge-fold/SKILL.md` that is not waived passes. Those
  commands are: `just go-tools`, then `build/go-tools/commit-evidence -rev HEAD`. The test gates (gate b, with the map's
  coverage check; the changed-package tests; the plan's go and pytest ids; the native-unit smoke) are waived for a fold
  unless `FOLD_RUN_TESTS=1` is set, and each waived gate is recorded as WAIVED in the batch's fold.log. For a CODE change,
  `just build` runs at every fold, forced, in the batch worktree (gated by its recipe), so a
  Windows-only translation unit, a PC binding, is compiled before it folds, and its non-zero exit is a red fold; a DOCS or
  TOOLS change records the skip (the classes are in `.claude/skills/merge-fold/SKILL.md` section 4). `just test-changed -n`
  is a dry run: it is recorded as NOT RUN, and the fold runs the ids its class selects. The GTest ids stay with the branch's
  quick check, because the rest of `just test-changed` runs the Wine GTests and the heavy suites, which the fold
  leaves to the branch's own quick check. A branch that lands on `main` still runs the check once, as "Testing" says.
  On the local release line the fold's runtime check is the host smoke (waived by default, see `.claude/skills/merge-fold/SKILL.md` section 4), not the GTest ids of `just test-changed`, which
  run under Wine and are not part of the fold's gate. The Windows runtime is proven by the owner's live run of the PC
  login test (the system test for runtime and auth changes), not by a branch's or the release line's check.
- **No agent runs the full suite or any whole suite** (the list and the one-file form are in "Testing"; only the owner
  runs them, at the owner's choice). Each run of one is recorded in
  `<work root>/test-runs/suite-run.jsonl` (the time, the process, the agent session it came from and its directory, the
  command, the exit code; `tools/cmd/suite-run`), and an agent's run calls the alert hook: the program
  `NEVR_SUITE_ALERT` names, as `$NEVR_SUITE_ALERT --from nevr-runtime "<session directory> ran <recipe>"`, unless the
  session directory is one of `NEVR_SUITE_ALERT_EXEMPT` (colon-separated). Both are empty unless a machine sets them, so a
  clone elsewhere alerts nobody. A red whole suite on main is bisected and reverted (batch, then bisect). `just verify`'s
  log starts with `verify: HEAD <sha>` and `verify: tree clean|DIRTY`; a log with the tip's sha and `tree clean` that ends
  `verify: OK` is the proof for that tip, and nobody runs verify again for it.

