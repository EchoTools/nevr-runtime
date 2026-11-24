---
name: merge-fold
description: Use when a MERGE-verified piece is folded onto the local release branch (release/v6.20.0), or a fold is gated, red or rolled back. Cherry-picks one piece onto the release tip in its own batch worktree, regenerates the test map with just test-map, runs the fold gate, fast-forwards the release branch behind a backup ref, and writes the batch record. Local only: never a push, never just land.
---

# merge-fold

Folds one reviewed piece into the local `release/v6.20.0`, one piece per batch, oldest first. It is the one home of
the fold procedure: the merge seat's state file points here, and the batch record format is the one in batch 064's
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
   the nevr-test-row skill, section 4). Nobody edits a row by hand.
5. **Conflicts.** Resolved only in `tools/test_map/` (by regenerating) and in the justfile's `test-auth-unit` list line
   (replay the piece's token insertions and check the token multiset). Any other conflict: stop, and send the piece back.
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
- `git worktree add --no-track -b "$BR" "$B" release/v6.20.0`. The start is the local release tip, not `origin/main`:
  the release line is local, so AGENTS.md "Branch lifecycle" (which cuts from origin/main) does not apply to it.
- `git worktree lock --reason "nevr-runtime-merge-handler: batch NNN, delete when folded or when red evidence is filed" "$B"`
  and `git config "branch.$BR.description" "<the same reason>"`.
- A ledger row in `<work root>/LEDGER.md`: the artifact cell `"$B (branch $BR)"`, owner `nevr-runtime-merge-handler`,
  the purpose, and the remove-when.
- `just worktree-setup` in `$B`. Without it `test_verify_doc_paths` is red.

## 3. Replay the piece

- `git -C "$B" -c rerere.enabled=false -c core.commentChar=';' cherry-pick -x <piece>`. On a conflict that invariant 5
  does not allow: `git -C "$B" cherry-pick --abort`, then stop.
- `git show <piece> | git patch-id --stable` and `git -C "$B" show HEAD | git -C "$B" patch-id --stable` print the same
  id. Record both.

## 4. Gate, in the batch worktree

Run in this order. Each exit code goes in the batch record.

a. `just go-tools`, then `build/go-tools/commit-evidence -rev HEAD`. Exit 0 is required. Exit 1 lists what the message
   lacks; exit 2 is a usage error.
b. `go -C tools test ./cmd/test-map ./internal/testmap ./internal/policy ./cmd/one-home`.
c. `just test-map`. A tree it cannot find fails and names the recipe that makes it. Then do not hand-write rows: name the
   tree and its recipe, hold the batch at this step, and report. If it writes anything, `git -C "$B" status --porcelain`
   shows only `tools/test_map/`; any other path is a stop.
d. `just test-map -check` exit 0, and `just test-map -check -paths <paths>` exit 0, where `<paths>` is every path the
   batch changed outside `tools/test_map/`:
   `git -C "$B" diff --name-only --no-renames "$PREV" HEAD -- . ':(exclude)tools/test_map'`.
e. Mapped tests: `just test-changed -n -base "$PREV"` prints the plan. Its last line reads
   `test-changed: N test(s), in this order: ...`, and names the ids. Run each `go:` and `pytest:` id, and skip `build`,
   `doc-paths` and `gtest:` ids (the build and the gtest ids are the build recipe's own check; batch 064 ran the
   others):
   - `go:<pkg>` runs `go -C tools test ./<pkg>`.
   - `pytest:<name>` runs `python3 tools/run_tool_tests.py tools/tests/<name>.py`.
   Print each id with its exit code. Every one must exit 0.
f. A batch that changes `patch/` or `src/runtime/CMakeLists.txt` also runs `python3 tools/verify_patch_source_inventory.py`
   (exit 0).

Any non-zero exit makes the batch RED: record it (section 8), and stop. Do not fold.

## 5. Rows-only commit

Only when step 4c wrote rows.

- `git -C "$B" add tools/test_map` and commit those paths alone. Its subject is `build(test-map): regenerate the map rows for batch NNN`.
- Its body names the piece's issue exactly as the piece's message does (`Closes #N`, `Refs #N`, or `No-Issue: <why>`).
  A seat does not choose No-Issue for a piece that has an issue.
- The sections `## Search statement` (the command that found the rows), `## Symbols` (none edited), `## Mutants` (the rows
  are data: no behaviour, no mutant), `## Platform parity` (not applicable: map rows), `## Commands and results` (each
  command of step 4c and 4d with its exit code), and the trailer `Co-Authored-By: nevr-runtime-merge-handler <agents@sprock.io>`.
- `git -C "$B" show --stat HEAD` must list `tools/test_map/` paths only. Then `build/go-tools/commit-evidence -rev HEAD` exit 0.

## 6. Review, when the content is new

- A piece folds on its MERGE verdict. The cherry-pick is the reviewed commit, its patch-id equal (step 3).
- A rows-only commit is generated and is proved by step 4d. It is not reviewed by hand.
- A skill, a document or a rule that this seat writes is new content. It gets a fresh review before it folds
  (AGENTS.md "Review, verification and landing"): a reviewer that did not write it, given the diff, the claims and the
  file to write, ends its report with one `Verdict: MERGE <sha>` or `Verdict: FIX <sha>` line for the tip. Only MERGE
  folds. Check that line yourself, then check the sha matches the tip.

## 7. Fast-forward and clean up

1. Backup: `BK=backup/release-v6.20.0/$(date -u +%Y%m%dT%H%M%SZ)`, then `git branch "$BK" release/v6.20.0`.
2. `git -C "<release worktree>" status --porcelain` prints nothing.
3. `git -C "<release worktree>" merge --ff-only "$BR"`. A refusal means the release tip moved: return to step 3 on the
   new tip. The backup stays.
4. `git -C "<release worktree>" rev-parse HEAD` equals `git -C "$B" rev-parse HEAD`.
5. `just remove-worktree "$B" && git branch -D "$BR"`. The ledger row becomes `REMOVED` with the tip.
6. Host smoke, in the release worktree: `env -u DISPLAY -u WAYLAND_DISPLAY just test-native-unit`. Record the exit code
   and the count of binaries it reports.

## 8. Records

- `<work root>/batches/NNN/BATCH.md`: the base tip `PREV`, the tip, the piece and its verdict line, the gate with every
  exit code, the backup ref, the host smoke. A red batch records the verdict and the failing command.
- One line in `<work root>/batches/ramp.jsonl`: `batch`, `pieces`, `verdict`, `folded_at`, `release_tip_before`,
  `release_tip_after`, `backup_ref`, `conflicts` (`count` and `files`), `smoke`. A red batch sets `backup_ref` to null.
- The ledger row, updated to `REMOVED` (step 7.5).
- The new tip and the backup ref, reported to the PM seat and to the piece's foreman, by the channel the machine
  provides for seat messages.

## 9. Stop, do not fold

- The review file does not end in one `Verdict: MERGE <sha>` line for this piece.
- Any gate exit is non-zero (RED).
- A tree the generator needs is missing (name it and its recipe, and hold).
- A conflict outside invariant 5, or the release worktree is not clean.
- The PM seat says hold.

## Checklist

- [ ] Verdict line read in the file; its sha equals the piece.
- [ ] Batch worktree locked, with its description and its ledger row; `just worktree-setup` run.
- [ ] Patch-id equal (or the fold is a fast-forward at the piece).
- [ ] commit-evidence, the four tool packages, `just test-map -check`, `-check -paths` and every mapped id: exit 0, each printed.
- [ ] The rows-only commit touches only `tools/test_map/` and names the piece's issue.
- [ ] New content (not a generated rows commit) has a fresh review ending in MERGE on the tip.
- [ ] Backup ref; ff-only; tips equal; batch removed; host smoke run.
- [ ] Batch record, ramp line, ledger row, and the report to the PM seat.
