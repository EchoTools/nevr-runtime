---
name: merge-fold
description: Use when a MERGE-verified piece is folded onto the local release branch (release/v6.20.0), or a fold is gated, red or rolled back. Cherry-picks one piece onto the release tip in its own batch worktree, runs the cheap fold gate (commit-evidence and the mingw build of step e, for a CODE change; the test gates are waived unless FOLD_RUN_TESTS=1), fast-forwards the release branch behind a backup ref, and writes the batch record. Local only: never a push, never just land.
---

# merge-fold

**Precedence.** Where a step below names a test gate (gate b, the changed-package tests, the plan's go or pytest ids, the
host smoke, or the native-unit smoke), section 4's "Test gates waived" paragraph decides: unless `FOLD_RUN_TESTS=1` is set,
fold.sh records that gate as WAIVED, and it is neither a red nor a requirement of the fold. The gates that still run are
the ones that paragraph lists.

Folds one reviewed piece into the local `release/v6.20.0`, one piece per batch, oldest first. It is the one home of
the fold procedure, and the batch record format is the one in batch 064's
`BATCH.md` under the work root.

`<work root>` is `$NEVR_RUNTIME_WORK_ROOT`, else the per-user cache root `$XDG_CACHE_HOME/nevr-runtime-work`, else `$HOME/.cache/nevr-runtime-work` (AGENTS.md "Working
practices"). `<release worktree>` is the linked worktree that has `release/v6.20.0` checked out (`git worktree list`).
`<batch>` is the batch worktree of step 2.

The steps below are run by `.claude/skills/merge-fold/fold.sh`: `fold.sh <batch N> <piece tip> <review file> <foreman>`.
Its machine inputs are the work root (`NEVR_RUNTIME_WORK_ROOT`, else the per-user cache root `$XDG_CACHE_HOME/nevr-runtime-work`, else `$HOME/.cache/nevr-runtime-work`) and an
optional notifier (`FOLD_NOTIFY`, a command run as `<notifier> <mailbox> <message>`; unset, nothing is sent), and the
extra notification mailboxes (`FOLD_NOTIFY_TO`, space-separated). Two switches exist for hand-made batches: `FOLD_RESUME=1`
skips the worktree and the replay (they were done by hand), and the CODE build is not switchable: it runs for every CODE batch.

## Invariants

1. **Local only.** This seat is the only writer of `release/v6.20.0`, and it writes by fast-forward alone. Never
   `git push`, never `just land`, never a merge commit, a squash, a rebase of the release branch or `--force`. The
   release line is unpublished by decision: publishing it is a release step, not a fold.
2. **One piece per batch.** A batch number is the next free directory under `<work root>/batches/`. Pieces fold
   oldest first, in the order the PM seat gives.
3. **Replays run with** `-c rerere.enabled=false -c core.commentChar=';'`, so a cached resolution never applies
   silently and a `;` line is not taken for a comment.
4. **Map rows are generated, never typed.** `tools/test_map/` is written by `just test-map` alone (AGENTS.md "Builds";
   the nevr-test-row skill, section 4). Nobody edits a row by hand, including to resolve a conflict.
5. **Conflicts.** Resolved in `tools/test_map/` and in the justfile's `test-auth-unit` list line. In `tools/test_map/`: a
   row file that only one piece adds or changes is taken as its commit has it. A row file that two pieces both add is
   resolved by a line union of their row lines, deduplicated: never a hand-written row, and never `just test-map` at a
   fold (that needs the build trees). A row file left imperfect is a row gap, recorded in the batch for the periodic
   regeneration (section 5). In the justfile's `test-auth-unit` list line, replay the piece's token insertions and check
   the token multiset. Any other conflict: stop, and send the piece back.
6. **A red gate is recorded, not folded.** The batch worktree stays until the PM seat has the evidence.
7. **The gate below is the whole gate.** No wait for another seat's green run.
8. **One backup at a time.** `backup/release-v6.20.0/*` holds exactly one ref after each fold: the tip before the latest
   fold (section 7). A fold deletes the previous one; a red or sent-back batch deletes its own (section 9). The one
   exceptions: a previous backup that cannot be deleted after a fast-forward (section 7, step 6), where the batch still lands;
   and a red after the fast-forward (section 7, step 5), where the release tip has moved and `$BK` and the previous backup both
   stay, to be removed by hand or by the next fold.

## 1. Check the piece

- Its review file names it. `grep -n 'Verdict:' <review file>` must show one line, `Verdict: MERGE <full sha>`, and the
  sha must equal the piece (`git rev-parse <piece>`). Read the file yourself. A FIX, a second verdict or the sha of
  another commit: stop, the piece goes back to its foreman.
- `git show --stat <piece>`, and read it.
- Record `PREV=$(git rev-parse release/v6.20.0)`, the release tip before this fold. Every later base uses it.
- If the piece's parent is `PREV`, the fold is a fast-forward: start the batch at the piece in step 2 and skip step 3.

## 2. Batch worktree

- `NNN` is the batch number, `BR=batch/v6.20.0/NNN`, `B=<work root>/worktrees/nevr-runtime-merge-handler/batch-NNN`.
- `git worktree add --no-track -b "$BR" "$B" release/v6.20.0`, or, in the fast-forward case of step 1, the same command with
  `<piece>` as the start point instead of `release/v6.20.0`. The start is the local release tip, not `origin/main`:
  the release line is local, so AGENTS.md "Branch lifecycle" (which cuts from origin/main) does not apply to it.
- `git worktree lock --reason "nevr-runtime-merge-handler: batch NNN, delete when folded or when red evidence is filed" "$B"`
  and `git config "branch.$BR.description" "<the same reason>"`.
- A ledger row in `<work root>/LEDGER.md`: the artifact cell `"$B (branch $BR)"`, owner `nevr-runtime-merge-handler`,
  the purpose, and the remove-when.
- The setup in `$B`: `just worktree-setup` for classes CODE and TOOLS (the full seed: the host smoke, step 4c, and the TOOLS pytest files that read `build/mingw-release/bin` need it); `tools/worktree-setup.sh --gen-extern` for DOCS (`gen/` and `extern/` only, which its one gate, `doc-paths`, reads; issue #2893).

## 3. Replay the piece

- `git -C "$B" -c rerere.enabled=false -c core.commentChar=';' cherry-pick -x <the piece's commits>`, where the commits are the
  commits of `PREV..<piece>` that `git cherry PREV <piece>` marks `+` (not already on the release line), oldest first (one
  commit, or a stack of several). A stacked piece's parent that an earlier batch already folded (another sha, the same patch,
  marked `-`) is not replayed again: `fold.sh` prints the commits it leaves out (#2900). On a conflict that invariant 5
  does not allow: `git -C "$B" cherry-pick --abort`, then stop.
- For each piece commit, oldest first: `git show <piece commit> | git patch-id --stable`, and the batch commit at the same
  position (`git -C "$B" rev-list --reverse PREV..HEAD`) through the same command, print the same id. Record both.
- Where the full ids differ, the check is the code-only id: `git show --format= <commit> -- . ':(exclude)tools/test_map' | git patch-id --stable`,
  for the piece's commit and for the batch's commit, one pair per commit, oldest first, and each pair must be equal. The
  full ids differ whenever a row file was unioned (invariant 5), and also when an auto-merged row file's context moved
  (batch 191 had no union and differing full ids). An empty code-only id on both sides (a rows-only commit) is equal. A
  code difference is RED. A difference only in `tools/test_map` is recorded in the batch, not RED. Full-id equality is
  checked first, and a replay whose full ids match needs no code-only check.

## 4. Gate, in the batch worktree

**Test gates waived.** A reviewed piece folds without a test run: the merge rule, while the test gates cannot run before the
cutover. Unless `FOLD_RUN_TESTS=1` is set, fold.sh does not run gate b (with the map coverage check), the changed-package
tests, the plan's go and pytest ids, or the native-unit smoke; each is recorded `WAIVED` in fold.log. Still run: the
verdict check (section 1), the patch-id checks (section 3), go-tools, commit-evidence (a), the host syntax check of the
Quest config test (a2, `just quest-config-syntax`), the mingw build of step e for a CODE change,
doc-paths where the plan selects it, the backup, the fast-forward and the record. The rest of this section
describes each gate as it was written before the waiver; the list above is what fold.sh runs by default.

The gate is the cheap set: patch-id equal, or code-only equal where the full ids differ (section 3), commit-evidence, the
host syntax check of the Quest config test (a2), the twelve Go packages (the six map/build ones and the six that read the
tree or its source text: `internal/combatwiring`, `cmd/standards-audit`, `internal/treetests`, `internal/questwiring`,
`internal/logwiring`, `internal/afkdefaulton`), the host smoke and the mingw build of step e
(for a CODE change; the change class below sets the rest). The CODE build runs `just configure-tests` first: the presets do not set
`BUILD_TESTING`, so a tree configured without it has no test target and the build compiles none of them — a fold that adds or
breaks one passed green that way on 2026-12-01. With it, the build is honest about the test targets the tree has. The six packages include the coverage
check of `internal/testmap` (every tracked file is in a component's files or none): a piece that adds a tracked file
without its own map rows is RED at this gate, because AGENTS.md "Builds" requires a branch to commit the rows for the
files it adds. A rebuild of the map trees is not a fold gate: in the batch records 031, 033, 062 and 065 its reds were row
drift (row order, a missing id, rows a base shift left stale), and none was a code defect. The rows are regenerated
periodically (section 5). `just test-changed` is not the fold gate either: the fold records the plan and runs `just build` for a CODE change whatever the plan says (step e), and its other
ids (the Wine GTests and the heavy suites) are not on the cheap set; the branch's own quick check runs them. Run in this order: a (go-tools, commit-evidence), a2 (the host syntax check), b (gate b), then the mingw build of step e for a CODE change, then the plan's ids, then c (the host smoke and the other class gates). The build comes before the plan's ids (a ruling after batch 225): a build-reading test (a pytest or a go test that reads build/) then reads the piece's own configure, not the tree the setup seeded (the #2894 class). Each exit code goes in the batch record.

**The change class.** The paths the piece changes set the class, through one function, `piece_class` in `fold.sh`, read
before the seed and checked again on the replay. DOCS: every path is a `*.md`, under `docs/`, or under `.claude/skills/` and
not a `*.sh` script. TOOLS: every path is DOCS or TOOLS, and some is TOOLS; the TOOLS paths are a Go file under `tools/`,
`tools/go.mod`, `tools/go.sum`, the `justfile`, a map row under `tools/test_map/` (only the Go tools read it, and no compiled
input names it), a `.sh` script under `.claude/skills/` (the fold's own scripts compile nothing), or Python or shell under
`tools/` that no build file names (a `CMakeLists.txt`, a `*.cmake` file or `CMakePresets.json` at the release base; a script
a build file names is a build input, a generator or a stamp, and is CODE). CODE: anything else and an empty set. CODE gets the whole gate (c, e). The setup fills `gen/` and `extern/` for every class (`just worktree-setup` for CODE and TOOLS, `tools/worktree-setup.sh --gen-extern` for DOCS; the DOCS gate `doc-paths` reads them). DOCS runs a, b and
the doc scanners the plan selects (`doc-paths`, `go:cmd/one-home`). TOOLS runs a, b and the build and test of the changed Go
packages. Each skip (c and e for DOCS and TOOLS) goes into the batch record with its reason, never silently. Practice: the
path filters of GitHub Actions (`on.<event>.paths`: a job runs only when a matching file changes), and AGENTS.md "Builds"
(a branch runs the tests its map picks for the changed paths). Departure: the fold's classes are coarser than the map.

**The plan is a dry run.** `build/go-tools/test-changed -n` runs nothing, as `make -n` and `ninja -n` print commands without
running them. Its selected ids are recorded as NOT RUN, never as a pass, and the fold runs the ids its class selects:
`doc-paths`, the `go:` ids (for CODE and TOOLS), and the `pytest:` ids of CODE and TOOLS where the file exists (a TOOLS piece's Python tests are its tests). A `gtest:` id is NOT RUN
in the fold (a Wine GTest; the branch's own quick check runs it), and the record says so. Departure: as before, the fold does
not run GTests. An id with no runner in this procedure (`host-seams`, `pe-contract`, `log-rules`, `agents-imports`,
`crash-ingest-vet`, or any other) is recorded NOT RUN with the id until it gets one. That departs from "run what the plan
selects" for those ids, and it is named here on purpose. A plan with no ids is recorded NOT RUN; the class gate still runs.

**A red plan id that the release base already has.** A `go:` or `pytest:` id that exits non-zero on the piece is RED, unless
the fold proves it pre-existing on the release base. Three checks, kept in no list. (a) `go:` only: the piece's diff is empty
for the package directory, for the tools packages it imports (followed through their imports: `go_scope` in `fold.sh`), and
for `tools/go.mod` and `tools/go.sum`. `pytest:` has no scope check: checks (b) and (c) are its rule, because a piece that
changes a test's behaviour changes that test's failing names or its exit (the ruling for batch 213, round 2). A file a test
reads by path, such as the justfile, is therefore not checked by (a) for a `pytest:` id; (c) is the check that sees its effect.
(b) the same id exits non-zero when run in the release worktree at the release tip before the fast-forward. (c) The same tests
fail on the piece and on the base: each side names at least one failing test (a `--- FAIL` line for `go:`, a `_ name _` failure
header for `pytest:`), the sorted names of the two outputs are equal, and a collection error (`ERROR collecting`) is refused on
either side. When the checks hold, the id is recorded as PRE-EXISTING and does not stop the fold; the piece's exit and the
base's exit are in `fold.log` (and so in BATCH.md), and the names are in the two output files, `plan-<key>.txt` and
`base-<key>.txt` (the `go:` package's `/` written as `~`). A build, vet, collection or timeout failure that names no test is
RED. A `native-unit` binary and the other kinds of id are not covered and stay RED. Departure: the rule is the ruling for
batch 213 (a red the base already carries is not the piece's, so it blocks nothing), named here because the fold otherwise
has no way to record such a red.

**One go build per fold.** `just go-tools` builds the tools once; the later steps run those binaries, and no other recipe
rebuilds them for a dry run. Practice: the Go build cache (`go help build`) makes an unchanged package cheap to rebuild, but
each call still re-runs its own steps, so the fold makes one call.

a. `just go-tools`, then `build/go-tools/commit-evidence -rev HEAD`. Exit 0 is required. Exit 1 lists what the message
   lacks; exit 2 is a usage error.
e. `just configure-tests`, then the mingw build (`just build`) for a CODE change. The configure is about a second and puts
   the test targets in the graph; the build's own `configure` keeps the cached value, so the build compiles them. Without it
   every test target is absent and a fold that adds a test, or breaks one, builds green. `fold.sh` records each stage's exit
   and wall time as one line in `fold.log` (`configure-tests=… ms`, `build=… ms`, `gate-b=… ms`, `doc-paths=… ms`, and a UTC
   stamp on every line), so a fold's cost is read from its log rather than remembered. A change to `fold.sh` itself is
   **CODE**, not TOOLS: the gate's own change must run the gate. The batch is seeded from `NEVR_BUILD_CHECKOUT` (default
   `$WORK_ROOT/build-checkout/nevr-runtime`), and the script refuses at start, naming the variable, when that checkout has not
   built `mingw-release`.
a2. `just quest-config-syntax`, after a. It builds the CMake target `quest_config_syntax` (`src/quest/config_syntax`), which
   compiles `src/quest/tests/quest_config_test.cpp` on the host g++ with `-std=c++17 -fsyntax-only`. The file is built by the `test-quest-shared` host group and by the Android build,
   but no fold gate runs either, so a member it takes after the tree deletes it goes unseen (the break that sat on main from
   `867f754c9` to `05acf02b4`). The whole host group is not a usable gate line today (red on main for `tls_ca_test.cpp`'s
   OpenSSL const error); it needs no NDK and no vcpkg tree, every class runs it, and a non-zero exit is RED. It
   is a syntax check, not the Android build: a Quest-side file compiled only by a target no gate runs still needs the file
   added to the recipe's list.
b. `build/go-tools/build-gate go -C tools test -count=1 ./cmd/test-map ./internal/testmap ./internal/policy ./cmd/one-home ./internal/buildgate ./cmd/build-gate`
   (not a recipe, so it is gated by hand; the gate is `build/go-tools/build-gate`, built by `just go-tools`).
   Every package prints `ok`, with no test skipped by name. The set includes `TestTheRepositoryMapCoversEveryTrackedFile`
   (every tracked file is in a component's files or none) and `TestTheRepositoryMapNamesRealTests` (stale rows, component
   directories, and names that exist: tests, targets, recipes, Go packages and pytest files). Neither reads a build tree,
   so the gate runs in the batch worktree with no `-trees` argument. A failing line `tracked file ... is in neither files
   nor none` names a tracked file the piece adds or moves without its rows: the piece is RED and goes back to its
   foreman, which commits the rows from `just test-map` on its own branch (AGENTS.md "Builds"). The fold never runs
   `just test-map` to repair it (section 5). A red line here is the batch's evidence; it is recorded with the exit code.
c. Host smoke (CODE only; a DOCS or TOOLS batch records the skip), in the batch worktree, before the fast-forward: `env -u DISPLAY -u WAYLAND_DISPLAY just test-native-unit`.
   Exit 0 is required. Record three numbers: the native test binaries that exit 0, the ones that exit non-zero (required:
   0), and the test count the piece's own binary reports, read from that binary's output header before its
   `test-native-unit: <name> exit=` line. A total is never taken from one binary's header. If the piece has no native
   binary of its own, record `none` for that number.
e. The mingw build, CODE only, gated by its recipe (`tools/cmd/build-gate`): `just build` in the batch worktree, always, whatever the plan selects, because a PC binding is never folded uncompiled. Its exit 0 is required, so a red names its piece. A DOCS or TOOLS batch records `build: skipped (<class> change: no mingw compile)`.

Any non-zero exit of gate command a, b or c, or of the build of step e, makes the batch RED: record it (section 8), and
stop. Do not fold. A non-zero exit of the `-n` command is not RED: it is recorded, and the class gate runs (for CODE, the build too). The coverage and
names checks are part of gate b, so a red there is RED like any other gate exit.

## 5. Map rows

A fold writes no map rows and runs no `just test-map`. The rows under `tools/test_map/` are regenerated periodically, on
the build host, from the build trees (the reason is in section 4). A piece that adds tests commits its own rows, and its
review reads them. A row the coverage or names checks of step 4b find wrong (an uncovered tracked file, a stale name) is a
red at step 4b: the piece's own rows fix it, and the fold does not. Rows that drift without tripping those checks are
accepted until the next regeneration: the host smoke proves the code. A red `just test-map -check` is a row finding for
that regeneration, not a fold stop, and the batch record names it. A row gap is a row the piece changes, whose release row the union kept and whose piece version it did not write (by the
union's rule). A resolver line that is the piece's base context, the same line in the piece's parent, is not a piece
change and is not a gap: it is checked against the base and recorded in the batch. Each row gap a fold keeps is listed
as owed in `<work root>/batches/RESUME.md`, with its batch number, for the regeneration.

## 6. Review, when the content is new

- A piece folds on its MERGE verdict. The cherry-pick is the reviewed commit, its patch-id equal, or code-only equal (step 3).
- Map rows are not reviewed by hand (section 5).
- A skill, a document or a rule that this seat writes is new content. It gets a fresh review before it folds
  (AGENTS.md "Review, verification and landing"): a reviewer that did not write it, given the diff, the claims and the
  file to write, ends its report with one `Verdict: MERGE <sha>` or `Verdict: FIX <sha>` line for the tip. Only MERGE
  folds. Check that line yourself, then check the sha matches the tip.

## 7. Fast-forward, backup lifecycle and clean up

Backups follow one rule: a backup kept forever has no lifecycle, so at any time exactly one backup exists, the tip before
the latest fold. A fold makes its backup before the tip moves, and deletes the previous fold's backup once the
fast-forward is proven.

1. Gates green (section 4) is the precondition. Record the backups that exist now: `PREV_BKS=$(git -C "<release worktree>" for-each-ref --format='%(refname:short)' 'refs/heads/backup/release-v6.20.0/')`.
   Normally it is one ref, the tip before the previous fold.
2. `git -C "<release worktree>" status --porcelain` prints nothing. Otherwise the batch is red (section 9).
3. Backup, before the tip moves: `BK=backup/release-v6.20.0/$(date -u +%Y%m%dT%H%M%SZ)`, then `git branch "$BK" release/v6.20.0`.
   Its ledger row (AGENTS.md "Ownership and cleanup"): artifact `$BK`, owner `nevr-runtime-merge-handler`, purpose "the tip
   before batch N", remove-when "at the next fold, once its gates are green". For the length of steps 4 to 6 two backups exist.
4. `git -C "<release worktree>" merge --ff-only "$BR"`. A refusal means the release tip moved: the batch is red, and section 9
   deletes `$BK`. A new batch starts from the new tip (section 2), replays the piece (section 3) and runs the gate again.
5. Once the fast-forward has succeeded, the tip has moved and `$BK` is the backup of the tip it moved from: from here a red
   does not delete it. `git -C "<release worktree>" rev-parse HEAD` must equal `git -C "$B" rev-parse HEAD`; if not, the
   batch is red, `$BK` stays, and the previous backups stay too (they are not deleted before this check passes).
6. Delete the previous backup: `git branch -D` each name in `PREV_BKS`, and mark its ledger row `REMOVED`. If one cannot be
   deleted, the batch still lands: the batch record says so and the deletion is done by hand. That is the only case where two
   backups exist after a fold. Exactly one backup remains, `$BK`.
7. `just remove-worktree "$B" && git branch -D "$BR"`. The ledger row becomes `REMOVED` with the tip.
8. Host smoke: taken in step 4c, before this fast-forward, so the release tip moves only to a tree that passed it. Do not
   run it again here; the batch record carries its numbers.

## 8. Records

- After a fold, the seat moves the build checkout to the release tip (`just build-checkout <tip>`). It builds it there (`just build`) only after a CODE fold: a DOCS or TOOLS fold changes no compiled input, so the checkout needs no rebuild for the fold (a new commit changes only the identity stamp, which the next CODE build refreshes). The move and any build are the seat's steps after the fold, not fold gates.
- Each run keeps its own records in `<work root>/batches/NNN/run-K/` (K the first free number): `BATCH.md`, `fold.log`,
  `RESULT.txt` and every gate file. A later run never writes into an earlier run's files.
- `<work root>/batches/NNN/run-K/BATCH.md`: the base tip `PREV`, the tip, the piece and its verdict line, the gate with every
  exit code, the backup ref, the host smoke numbers of step 4c. A red batch records the verdict and the failing command.
  The step 4b output: its exit code and each `tracked file ... is in neither files nor none` line, one per line, when there is one.
- One line in `<work root>/batches/ramp.jsonl`: `batch`, `pieces`, `verdict`, `folded_at`, `release_tip_before`,
  `release_tip_after`, `backup_ref`, `conflicts` (`count` and `files`), `smoke`. A red batch sets `backup_ref` to null.
- The ledger row, updated to `REMOVED` (step 7.5).
- The new tip and the backup ref, reported to the PM seat and to the piece's foreman, by the channel the machine
  provides for seat messages.

## 9. Stop, do not fold

- The review file does not end in one `Verdict: MERGE <sha>` line for this piece.
- Any gate exit is non-zero (RED), except a `go:` or `pytest:` plan id proven pre-existing on the release base (section 4).
- A conflict outside invariant 5, or the release worktree is not clean.
- The PM seat says hold.
- The batch has taken its backup (section 7, step 3) and stops before the tip moves (a refused fast-forward at step 4, or any
  earlier red): `git -C "<release worktree>" branch -D "$BK"`, and its ledger row becomes `REMOVED`. The previous backup
  stays, so exactly one backup still exists. A red after the fast-forward (step 5) keeps `$BK` and the previous backup: see
  invariant 8 and step 6.

## Checklist

- [ ] Verdict line read in the file; its sha equals the piece.
- [ ] Batch worktree locked, with its description and its ledger row; the setup run (`just worktree-setup` for CODE and TOOLS, `--gen-extern` for DOCS).
- [ ] Patch-id equal, or code-only equal where the full ids differ (step 3); or the fold is a fast-forward at the piece.
- [ ] commit-evidence, the six Go packages, the host smoke and the mingw build of step 4e: exit 0, each printed, with the binary counts of step 4c.
- [ ] The step 4b output (its exit and any uncovered-file line) is in the batch record.
- [ ] The fold writes no map rows (section 5).
- [ ] New content (a skill, a document or a rule this seat writes) has a fresh review ending in MERGE on the tip.
- [ ] Backup ref; ff-only; tips equal; batch removed.
- [ ] Batch record, ramp line, ledger row, and the report to the PM seat and the foreman.
- [ ] Backups: the previous one deleted after the fast-forward; exactly one left (section 7).
