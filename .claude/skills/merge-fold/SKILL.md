---
name: merge-fold
description: Use when a MERGE-verified piece is folded onto the local release branch (release/v6.20.0), or a fold is gated, red or rolled back. Cherry-picks one piece onto the release tip in its own batch worktree, runs the cheap fold gate (commit-evidence, the Go tool packages, the host smoke, and the mingw build that step e calls for), fast-forwards the release branch behind a backup ref, and writes the batch record. Local only: never a push, never just land.
---

# merge-fold

Folds one reviewed piece into the local `release/v6.20.0`, one piece per batch, oldest first. It is the one home of
the fold procedure, and the batch record format is the one in batch 064's
`BATCH.md` under the work root.

`<work root>` is `$NEVR_RUNTIME_WORK_ROOT`, else `nevr-runtime-work` beside the main checkout (AGENTS.md "Working
practices"). `<release worktree>` is the linked worktree that has `release/v6.20.0` checked out (`git worktree list`).
`<batch>` is the batch worktree of step 2.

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
- `just worktree-setup` in `$B`, so that the host smoke (step 4c) can build from the batch's own build inputs.

## 3. Replay the piece

- `git -C "$B" -c rerere.enabled=false -c core.commentChar=';' cherry-pick -x <piece>`. On a conflict that invariant 5
  does not allow: `git -C "$B" cherry-pick --abort`, then stop.
- `git show <piece> | git patch-id --stable` and `git -C "$B" show HEAD | git -C "$B" patch-id --stable` print the same
  id. Record both.

## 4. Gate, in the batch worktree

The gate is the cheap set: patch-id equal, commit-evidence, the
four Go packages, the host smoke and the mingw build that step e calls for (step e). One test function of `internal/testmap`, the coverage check named in step b, is
carved out of the gate until the build host regenerates `tools/test_map/`; the batch record names the files it leaves
uncovered. The carve-out exists because pieces reach the fold without their own map rows: AGENTS.md "Builds" requires a
branch to commit the rows for the files it adds, and a piece that did not is the case the carve-out covers. A rebuild of the map trees is not a fold gate: in the batch records 031, 033, 062 and 065 its reds were row
drift (row order, a missing id, rows a base shift left stale), and none was a code defect. The rows are regenerated
periodically (section 5). `just test-changed` is not the fold gate either: the fold reads only the plan's `build` id from it (step e), and its other
ids (the Wine GTests and the heavy suites) are not on the cheap set; the branch's own quick check runs them. Run in this order. Each exit code goes in the batch record.

a. `just go-tools`, then `build/go-tools/commit-evidence -rev HEAD`. Exit 0 is required. Exit 1 lists what the message
   lacks; exit 2 is a usage error.
b. `go -C tools test -count=1 -skip '^TestTheRepositoryMapCoversEveryTrackedFile$' ./cmd/test-map ./internal/testmap ./internal/policy ./cmd/one-home`.
   Every package prints `ok`. The `-skip` takes out only `TestTheRepositoryMapCoversEveryTrackedFile`, the coverage check
   of every tracked file against the map. The names checks of the map (stale rows, component directories, and names that
   exist: tests, targets, recipes, Go packages and pytest files) are in `TestTheRepositoryMapNamesRealTests` and stay in
   the gate. Reason: the rows are a periodic build-host job (section 5), and a fold must not force a build of the map
   trees. The carve-out ends when the build host has regenerated `tools/test_map/` on the release line; the `-skip` is
   then removed. Record it, which is not a gate command: its exit code goes in the batch record and does not make the
   batch RED. It reports the uncovered files on this tree: `go -C tools test -count=1 -run '^TestTheRepositoryMapCoversEveryTrackedFile$' ./internal/testmap`,
   its exit code, and each `tracked file ... is in neither files nor none` line. Those lines are the uncovered files the
   batch record names. When the carve-out ends (the `-skip` is removed), a piece that adds a tracked file must already
   carry its own rows (AGENTS.md "Builds"); a piece without them is RED and goes back to its foreman.
c. Host smoke, in the batch worktree, before the fast-forward: `env -u DISPLAY -u WAYLAND_DISPLAY just test-native-unit`.
   Exit 0 is required. Record three numbers: the native test binaries that exit 0, the ones that exit non-zero (required:
   0), and the test count the piece's own binary reports, read from that binary's output header before its
   `test-native-unit: <name> exit=` line. A total is never taken from one binary's header. If the piece has no native
   binary of its own, record `none` for that number.
d. A batch that changes `patch/` or `src/runtime/CMakeLists.txt` also runs `python3 tools/verify_patch_source_inventory.py`
   (exit 0).
e. The mingw build, through the shared slot wrapper, when step e calls for it. In the batch worktree,
   `just test-changed -n` (the plan only, it runs nothing) decides:
   - exit 0, and its `N test(s), in this order:` line lists the id `build`: run `<work root>/slot-build.sh just build` in the
     batch worktree; its exit 0 is required.
   - exit 0, and that line does not list `build`: skip the build.
   - non-zero (the plan is unknown, for example a changed path with no map row: `tools/cmd/test-changed` exits 3): run the
     build the same way.
   A piece that changes a Windows-only translation unit, a PC binding, is otherwise never compiled before it folds.

Any non-zero exit of gate command a, b, c or d, or of the build of step e, makes the batch RED: record it (section 8), and
stop. Do not fold. A non-zero exit of the `-n` command is not RED: it only decides that the build runs. The record run of
step b is not one of those gate commands; section 8 records its exit.

## 5. Map rows

A fold writes no map rows and runs no `just test-map`. The rows under `tools/test_map/` are regenerated periodically, on
the build host, from the build trees (the reason is in section 4). A piece that adds tests commits its own rows, and its
review reads them. Rows that are stale between regenerations are accepted: the host smoke proves the code. A red
`just test-map -check` is a row finding for the next regeneration, not a fold stop, and the batch record names it.

## 6. Review, when the content is new

- A piece folds on its MERGE verdict. The cherry-pick is the reviewed commit, its patch-id equal (step 3).
- Map rows are not reviewed by hand (section 5).
- A skill, a document or a rule that this seat writes is new content. It gets a fresh review before it folds
  (AGENTS.md "Review, verification and landing"): a reviewer that did not write it, given the diff, the claims and the
  file to write, ends its report with one `Verdict: MERGE <sha>` or `Verdict: FIX <sha>` line for the tip. Only MERGE
  folds. Check that line yourself, then check the sha matches the tip.

## 7. Fast-forward and clean up

1. Backup: `BK=backup/release-v6.20.0/$(date -u +%Y%m%dT%H%M%SZ)`, then `git branch "$BK" release/v6.20.0`. Its ledger row
   (AGENTS.md "Ownership and cleanup"): artifact `$BK`, owner `nevr-runtime-merge-handler`, purpose "fold safety net for
   the piece", remove-when "at the release cut". Kept until then.
2. `git -C "<release worktree>" status --porcelain` prints nothing.
3. `git -C "<release worktree>" merge --ff-only "$BR"`. A refusal means the release tip moved: make a new batch worktree
   from the new tip (step 2), replay the piece (step 3) and run the gate again (step 4). The backup stays. The refused
   batch's worktree and branch stay until the new batch folds or goes red; the new batch records the new `PREV`.
4. `git -C "<release worktree>" rev-parse HEAD` equals `git -C "$B" rev-parse HEAD`.
5. `just remove-worktree "$B" && git branch -D "$BR"`. The ledger row becomes `REMOVED` with the tip.
6. Host smoke: taken in step 4c, before this fast-forward, so the release tip moves only to a tree that passed it. Do not
   run it again here; the batch record carries its numbers.

## 8. Records

- `<work root>/batches/NNN/BATCH.md`: the base tip `PREV`, the tip, the piece and its verdict line, the gate with every
  exit code, the backup ref, the host smoke numbers of step 4c. A red batch records the verdict and the failing command.
  The record run of step 4b: its exit code (marked as not a gate exit) and each uncovered file it names, one per line.
- One line in `<work root>/batches/ramp.jsonl`: `batch`, `pieces`, `verdict`, `folded_at`, `release_tip_before`,
  `release_tip_after`, `backup_ref`, `conflicts` (`count` and `files`), `smoke`. A red batch sets `backup_ref` to null.
- The ledger row, updated to `REMOVED` (step 7.5).
- The new tip and the backup ref, reported to the PM seat and to the piece's foreman, by the channel the machine
  provides for seat messages.

## 9. Stop, do not fold

- The review file does not end in one `Verdict: MERGE <sha>` line for this piece.
- Any gate exit is non-zero (RED).
- A conflict outside invariant 5, or the release worktree is not clean.
- The PM seat says hold.

## Checklist

- [ ] Verdict line read in the file; its sha equals the piece.
- [ ] Batch worktree locked, with its description and its ledger row; `just worktree-setup` run.
- [ ] Patch-id equal (or the fold is a fast-forward at the piece).
- [ ] commit-evidence, the four Go packages, the host smoke and the mingw build that step 4e calls for: exit 0, each printed, with the binary counts of step 4c.
- [ ] The step 4b record run: its exit and the uncovered files it names are in the batch record (not a gate).
- [ ] `verify_patch_source_inventory.py` exit 0 when `patch/` or the runtime CMake list changed.
- [ ] The fold writes no map rows (section 5).
- [ ] New content (a skill, a document or a rule this seat writes) has a fresh review ending in MERGE on the tip.
- [ ] Backup ref; ff-only; tips equal; batch removed.
- [ ] Batch record, ramp line, ledger row, and the report to the PM seat and the foreman.
