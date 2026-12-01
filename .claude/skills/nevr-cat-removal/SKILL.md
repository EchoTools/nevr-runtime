---
name: nevr-cat-removal
description: Use when a seam removes ported EchoCombat code from the PC runtime (a cutover from one of Cat's files to its re-expressed components, the deletion of that file, its shim, or a workflow or test that exists only for it). Proves the successor carries every fix in the file's history, removes every reference to it, and adds the guard that keeps it gone.
---

# Removing ported EchoCombat code

The PC runtime carries he_is_the_cat's EchoCombat code, ported whole: three feature files and a compatibility shim
under `src/runtime/combat/` (`git grep -l -e 'plugin_compat' -- src/runtime/combat` lists the feature files, the shim,
`combat.cpp` and `shipped_settings.h`; `station_icon_keys.h` is found by step 1's reference sort). This skill names none
of them by path, so it stays true as they go. Each is replaced by components built beside it, inert until a cutover seam
switches the install and deletes the file. Removal is the riskiest step of the port: a fix that lives only in the
deleted file's history is lost silently. This skill is for that step and for removing anything that exists only
for that code.

## 1. Before any edit

1. **Every successor is folded.** The seam's "needs" names the components that replace the file; each is an ancestor
   of your base and has its tests in the map. If one is missing, stop.
2. **Read the history.** `git log --follow --format='%h %s' -- <file>` whole. For each commit that fixed a behaviour
   (a `fix:` subject, or a body naming a defect or an issue), name the successor's file and test that carries the same
   fix, or stop and report the one that does not. Paste the table in the commit message under "Siblings".
3. **List every reference.** `git grep -n -e '<file name>' -e '<stem>' -- . ':!*.jsonl'`, and separately the map
   rows (`git grep -n '<file name>' -- tools/test_map`). Sort each hit into one of:
   - build: a CMake source line, a source property line (`-Wclobbered` and the like), a link line;
   - recipe: a justfile `--target` word and its run block;
   - test: a GTest target, a Go wiring test in `tools/internal/combatwiring/`, a Python test, a policy list entry
     (`tools/internal/policy/`);
   - map: the file's own row, and each row that names a test id being deleted;
   - comment or doc: an origin note, a design note, a record doc under `docs/reference/logs/`, an ADR, RELEASING.md;
   - workflow: a `.github/workflows/` file or a comment in one.
4. Every hit is in the seam's file list. A hit the seam did not list is reported, and the seam is re-scoped before
   building, not widened silently.

## 2. The cutover

- One cutover seam per file. It edits `src/runtime/combat/combat.cpp` only at that file's install lines: the old
  install call goes, the successors' install calls come in, in the order the old install did its work.
- The settings the old code read (config keys, shipped defaults) are read by the successors under the same keys,
  or the change carries the former-key step naming.md requires for a renamed key a released build reads.
- The log lines the old code wrote that an operator or a test relies on have successors; a line that goes is named
  in the commit message with the line that replaces it.

## 3. The deletion

- Delete the file with `git rm <path>` (an exact path, never a pattern or a variable).
- Remove every build, recipe, test and map hit of step 1.3. A test that tested only the deleted code goes with it; the
  commit carries a `GTest-Drop: <reason>` trailer when it removes GTest cases.
- **Comments and docs cite the current tree** (AGENTS.md "Documentation, plans and findings": no citation of a deleted
  file). An origin note that cites the deleted file (Quest headers and rules headers do today) is rewritten to cite the
  upstream file and line at its commit, the form naming.md "The name" requires, not the path that no longer exists.
- A workflow removed with the code takes its references in RELEASING.md, `.github/workflows/build.yml` comments and
  the ADRs with it; changing an accepted ADR's text is reported to the foreman in the seam's report, with the
  sentence changed.

## 4. The guard

The last removal seam adds a Go test in `tools/internal/combatwiring/` that fails if the removed shape returns:
no `DetourAttach` outside `src/core/hooking.h`, no `NEVR_FAULT_TRY`, no `plugin_compat`. Prove it red by planting one of each in a
scratch commit, green after (`mutant-proof`).

## 5. Credit

Cat's work stays credited. A cutover commit re-expresses his behaviour, so it carries each credit trailer the file's
history shows: copy them exactly from the file's own history (`git log --format='%(trailers:key=Co-Authored-By)' -- <file>`), never from
memory. A pure deletion that re-expresses nothing carries none.

## 6. The proof

- `just test-changed` on the tip: every remaining test that named the file passes, a test the branch deletes prints
  `REMOVED <id>` (no failure, AGENTS.md "Builds"), and the map covers every path the branch changed.
- `git grep -n '<file name>'` on the tip prints nothing outside the commit messages; paste the empty output.
- For a cutover: the successors' tests named in the history table pass on the tip.

## Checklist

- [ ] Every successor folded and in the map.
- [ ] History read whole; every fix mapped to a successor test, table in "Siblings".
- [ ] Every reference found, sorted, and in the seam's file list.
- [ ] Cutover edits only this file's install lines in `combat.cpp`; keys and log lines have successors.
- [ ] File removed with `git rm` on an exact path; build, recipe, test and map hits gone; `GTest-Drop` when cases go.
- [ ] Origin notes rewritten to the upstream file at its commit; no comment cites the deleted path.
- [ ] Guard test (last seam): red with a planted shape, green without.
- [ ] Credit trailer copied from the file's history on a cutover.
- [ ] Empty `git grep` for the file name pasted.
