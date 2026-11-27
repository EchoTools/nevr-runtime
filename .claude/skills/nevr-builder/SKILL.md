---
name: nevr-builder
description: Use when you are a builder handed one seam (one entry of a seam list, with its files, test and log record) to build on its own branch for the merge seat, and before the stack reviewer reads an area. The order of work, the known traps of this tree, the commit, and the checks a stack review makes across pieces.
---

# Building one seam

A seam is one small piece of a release, written up front with its files, its test, its log record and the files it
shares. You build exactly that piece on its own branch; the merge seat batches it with others, a test seat runs the
big builds, and a reviewer reads your area's pieces as one stack. Load `nevr-work` first; this skill adds what that
skill does not say for a seam.

## Before the first edit

1. Read your seam entry whole: id, area, kind, size, needs, files, test, log, shares, reconstruction.
2. Every seam named under "needs" is folded: its commit is an ancestor of your base
   (`git merge-base --is-ancestor <sha> HEAD`). If one is not, stop and report it; do not build its part yourself.
3. Load the skill the seam's kind names (`nevr-test-row` for any test, plus one of `nevr-combat-message`,
   `nevr-combat-rule`, `nevr-hook-bind`, `nevr-reconstruct`, `nevr-cat-removal`).
4. Look each file up in `docs/standards/n-rules.md` (AGENTS.md "The N-rules index") and keep every rule it names.
5. Your worktree is the path the seat's brief gives (the seat makes it with `just new-worktree -base <the brief's base> <seat>/<slug>`, for a release-line seam the release branch the brief names); do not make another.
6. Size check: a seam marked L, or one whose files you cannot hold at once, is not built. Report it for a split.
7. Documented practice first (AGENTS.md rule 1: a change that writes maps to a documented pattern). Every change starts from
   the documented pattern of the tool or field it touches: the tool's own manual, or its upstream best-practice guide. The
   plan cites each passage (file and heading, or the `--help-command` / `--help-manual` name) and names every place the
   tree departs from it, with the reason. What the tree already does and the builder's own habit are not sources. A build-system
   change (a CMake file, a target's sources, a generated file, a build identity, ninja or ccache settings) also measures
   before it changes: cmake-buildsystem(7) and `cmake --help-command <name>`, the ninja manual (the `.ninja_log` command
   rule, the dirty rule), the ccache manual (`man ccache`: `base_dir`, `hash_dir`). Worktree and
   branch removal follows git-worktree(1).

## Order of work

1. Write the test first and run it red against the base: it must fail for the reason the seam names, and its failing case names are quoted (trap 20).
2. Write the smallest code that turns it green. Touch only the files the seam lists; a file it does not list is a
   finding to report, not an edit to make.
3. Add the log record the seam names, with the tag, event, level and fields it names, and a test case that asserts
   the record (the test reads the line the code wrote, not a copy of the format string).
4. Prove each changed line of behaviour with a mutant (`mutant-proof`; traps 21 to 23). One mutant batch runs at a time
   per seat, and none starts while another mutant batch of your seat is still running: check first with `pgrep -af` for the
   batch's script or its scratch path. A stop mid-run leaves the tree mutated, so a batch is never cut short to make room.
   Runs that gate a ready note go ahead of a mutant batch.
5. Run the quick check the seat was given, once, on the tip. Never a whole suite. Before that, the map rows of your
   own files: `just test-map -check -paths <your tracked files, comma-separated>` (`nevr-test-row`, section 4); quote its
   output. It runs with the trees you have; an id only an absent tree gives is named `skipped`, and the batch judges it.
6. Commit (below), then run the pre-gate on the tip: `just go-tools` once, then `build/go-tools/commit-evidence -rev HEAD`,
   then the native gate: `env -u DISPLAY -u WAYLAND_DISPLAY just test-native-unit`. Both must exit 0 before you send the
   ready note. The commit-evidence check is what the merge-handler runs at a fold, and the native gate builds and runs
   the host-only test binaries, so a fold is never the first time either one sees the piece. Save each run's output to
   a log in your scratch directory. The ready note carries these lines, each with its exit code and its log path, and it
   is not sent without them: the branch, the tip sha, the tree, `commit-evidence -rev HEAD` exit 0, `test-native-unit`
   exit 0, and the quick-check output. You do not land unless the brief says so.

## The traps (each has bitten a builder in this tree)

1. **The typed envelope costs 17 bytes for a body of 128 to 1007 bytes.** One home: `nevr-combat-message`, section 2. A
   body limit derived from one varint size is wrong; the arithmetic is there.
2. **A deleted copy constructor ends aggregate initialisation.** Since C++20 a struct with a user-declared (even
   deleted) constructor is not an aggregate, so `Handle h{x}` stops compiling. Give the type an explicit constructor.
3. **`<atomic>` under C++23 pulls in winpthreads' pthread.h.** Include `<pthread.h>` and use its declarations,
   with a named cast where one is needed. Never declare `pthread_mutex_lock` or any pthread function by hand.
4. **`u8path` is deprecated and `path::u8string()` returns `std::u8string`.** Convert through `std::u8string`
   with the tree's shared test helper when it exists (`git grep -n path_utf8 -- src/runtime/tests`), else a
   two-line helper in your own test file. Never a C-style cast between `char8_t` and `char`.
5. **A by-value `const std::pair` loop variable fails `-Werror=range-loop-construct`.** Write
   `for (const auto& [key, value] : map)`.
6. **The test map is written by `just test-map` (AGENTS.md "Builds").** The generator needs every build tree the map reads
   (the PC tree, the Quest host and scripting trees, the Android tree), so it is the foreman's or the test agent's. A builder
   writes only its own rows by hand, line-exact (`nevr-test-row`, section 4, says what that means); the batch checks them
   with `go -C tools test ./internal/testmap`. `just test-changed` measures your branch from its nearest base, so a missing
   row for one of your files fails it, naming the file (not for a Go file under `tools/`, a pytest file in `tools/tests`, a
   root documentation file or a file `tools/internal/treetests/fixed.go` or `reasons.go` names: the tree gives those their tests, `nevr-test-row`, section 4).
7. **Git's `strip` cleanup deletes lines that start with `#`.** The evidence headings start with `##`. Write the
   message to a file and commit with `git commit --cleanup=whitespace -F <file>` (measured: it keeps `##` and `#`
   lines; `--cleanup=strip`, which an editor-typed message gets, deletes them). After any rebase, read the message
   back (`git log -1 --format=%B`) and restore it the same way.
8. **Delete only by a literal path.** Every `rm` in a skill, a script or a brief takes the literal absolute path of a file
   your own command made under your own scratch directory, or a `"${VAR:?}"`-guarded path; never a bare `$VAR`, `$VAR/*` or
   a glob. A directory goes by AGENTS.md "Working practices"
   (Scratch is per agent): move the finished items into a holding directory under your own scratch root, list it, then
   `rm -r -- <literal holding dir>`; that is the one recursive removal.
9. **Build-host limits.** The limit is per seat, and a builder is part of the seat that dispatched it. Every build, verify
   or test a builder runs is the plain `just` recipe: the recipes call the memory gate themselves (`tools/cmd/build-gate`,
   built by `just go-tools`), which holds one of its 4 slots while the command runs, runs the command in `nevr-builds.slice`
   when that slice is loaded, and sets the job count itself (`CMAKE_BUILD_PARALLEL_LEVEL`, `VCPKG_MAX_CONCURRENCY`,
   `GOMAXPROCS`, `GOFLAGS=-p=<n>`). A builder wraps no recipe in anything (a wrapper around a recipe is harmless, since a
   gate started by a gated command passes straight through, but it is not needed). A command that is no recipe and compiles
   or tests (`go -C tools test ./<package>`, a mutant driver's test runs) is gated by hand as `build/go-tools/build-gate
   <command>` (`just go-tools` builds it); `build/go-tools/commit-evidence` and `build/go-tools/test-map` need no wrapper. Nobody passes a job count of their own:
   no `-j`, no `--parallel`, no `CMAKE_BUILD_PARALLEL_LEVEL`, no `-p`. The gate is a lock: while it waits for a slot a
   builder reads, writes code and prepares its message; it does not start a build outside the recipes. Never run a bare
   `ninja`, `make` or `cmake --build` (a bare `ninja` uses every core). A build, verify or test runs through a `just` recipe
   only (`just test-native-unit`, `just test-changed`, or the recipe the brief names). A target or a `cmake --build` line
   typed by the builder is a hand-typed build line (AGENTS.md "Builds": "An agent MUST NOT run a hand-typed build or
   compile line"), and its output is not evidence; a builder that did so re-runs the check through the recipe and records
   the re-run. Never interrupt another agent's build (AGENTS.md "Builds"). Never run `echovr.exe` yourself; for `wine`, see
   trap 17.
10. **NOT_READY is not NOT_OFFERED.** One home: `nevr-combat-message`, section 5 (the retry rule of plugin API v10).
11. **Release-line commit rules.** Every commit of the seam passes `build/go-tools/commit-evidence -rev <sha>` (build it with
    `just go-tools`). The evidence is written once, after the last rebase, from measurements on that final tree, and the
    message names that tree (`git rev-parse HEAD^{tree}`); a reword needs `git -c core.commentChar=';'` or
    `--cleanup=whitespace`, because `strip` deletes the `## ` headings (trap 7). The tree line holds the literal
    40-hex output of `git rev-parse HEAD^{tree}`, run AFTER the last rebase or amend; never a shell variable's name or an
    escaped `$TREE` (`commit-evidence` does not catch that). A cherry-pick onto a moved base changes the tree, so the
    line is rewritten after it.
12. **Run test binaries in place.** Run a GTest binary from `build/<preset>/bin`, or through `just test-auth-unit <bin>` with
    `GTEST_FILTER`. A copy of the executable elsewhere misses its plugin fixture DLLs and fails for no reason of yours.
13. **The shell's greps are not the system's.** In a script use `/usr/bin/grep`, not an interactive alias. Wine logs end each line in CR (`tr -d '\r'`). In zsh `$REF:path` is a history modifier: write `${REF}:path`.
14. **A worktree needs its inputs once.** A new worktree, or one made before a change to the worktree inputs, needs
    `just worktree-setup` once before `just build` or any check that reads `gen/` or `extern/`. Scratch goes under the
    work root, never in `/tmp`.
15. **A verdict survives a rebase only when the patch does.** `git patch-id --stable` equal before and after means the
    reviewed patch is unchanged; a conflict resolution that changes a hunk is a new patch and needs a new review.
16. **A deleted or renamed path must leave the docs.** A piece that deletes or renames a path searches the tree for
    the old one (`git grep -n -F <path>`) and fixes every doc line that names it, a path in backticks included. Before
    you commit run `just worktree-setup` in the new worktree, THEN `python3 tools/verify_doc_paths.py`: without `gen/` and
    `extern/` the tool prints one hint line saying so and exits 1, which is a checkout state and not a docs seam. The
    release can have FAIL lines of its own, so compare with the base and fix the ones your piece adds. A reviewer's
    `git grep` does not run that check; the test agent's batch does.
17. **Wine under a GTest has a prefix of its own.** `just test-auth-unit` and `just test-scripting` run in the prefix
    `tools/lib/wine_prefix.sh` decides (the one home; AGENTS.md "Builds" states the contract): the caller's `WINEPREFIX`
    when it is set and has a `z:` drive, else a prefix the recipe makes once under the work root
    (`$NEVR_RUNTIME_WORK_ROOT/wine-prefix/gtest`) and reuses across runs. A builder never runs `wine` by hand and never
    touches the system default prefix. A test whose paths go through `z:` fails or crashes in a prefix without it, for a
    reason that is not the code's (`tools/lib/wine_prefix.sh`, its header). Run through the recipe; when it stops with a
    message naming a prefix that has lost `z:`, report that message and do not repair the prefix by hand: the message
    names that directory.
18. **A change of language standard or of a shared header proves itself on every tree that compiles it.** A piece that
    changes `CMAKE_CXX_STANDARD`, a compiler flag or a header another target includes builds each of: the PC tree
    (`just build`), the plugin-dev tree (`just preset=mingw-plugin-dev build`), the Quest build (`just build-android`), and
    every Quest host and scripting tree the map names for the changed paths (`grep -n 'test-quest-' justfile`;
    `tools/test_map`). The commit's "Commands and results" lists each tree with its exit code, and names each tree it could
    not build (store files, an NDK that is not installed) with the reason. A chosen few is the miss that lets a compile
    regression into a release.
19. **The report says what the builder left and could not measure.** The report ends with: the scratch files and
    directories the piece made, and the `ls` of their parent after the removal of trap 8; each claim it could not measure,
    with the reason; and a "Drift" section listing every fact of the brief or of a skill that the tree contradicted (the
    claim, the command that showed it, what it would have broken). An empty section says "none found" and names what was
    checked.
20. **Every test the piece adds fails on the parent for the reason the piece exists, and the builder shows it.** Before the
    implementation is written, or with it absent (the parent's files, or a stub that returns the wrong answer), run each
    new test and paste the names of the cases that fail under "red on the parent" in the commit's "Commands and results".
    A test that compiles only against the new API shows its failure as "the stub with the feature missing fails case X":
    a missing symbol is a build error, not a failed case. A case that passes on the parent tests nothing of the piece;
    make it fail there or cut it. A docs-only or generated-file piece writes "not applicable: <reason>" in its place.
21. **Every line that makes a decision has a mutant, killed by a named case.** A decision is a bound, a field's type or
    width, a refusal's token, a status, a branch or a comparison. Mutate each such line alone and name the case that
    fails with the mutant in place, in its `- M<n> ... -> FAIL <case>` line of the "## Mutants" block. A surviving mutant
    is given a test and mutated again, or recorded as equivalent with its reason in the form `mutant-proof` step 3 gives;
    a survivor with no reason is not equivalent.
22. **A build error is a kill only when it names the check, and no check is deleted because no test kills it.** A mutant
    that stops the build counts as killed only when the compiler message names the check it refused (a `static_assert`
    and its message, for example). An unused variable, an undeclared name or a type error that the mutation itself caused
    is not a kill: give that line a case that fails at run time, or record it as equivalent (trap 21). A check that no
    case kills (a `static_assert`, a prologue compare, a refusal branch) stays in the code; the builder adds the case.
23. **A test of a mask, a shift, a stride, an index or a receiver is exhaustive, and its fixture cannot hide a mutant.**
    The reviews of the reconstruction imports found the same survivors again and again; write the test so they cannot
    exist. (a) A mask, shift, stride or index is covered over EVERY bit: a loop over all single-bit values and the
    all-bits value, each with its own distinct expected result, a `SCOPED_TRACE` naming the bit. (b) Every buffer a
    mutated offset or index can reach is a real object big enough for it, so a mutant fails an `EXPECT` and does not
    crash or fail only on `-Werror=array-bounds`. (c) Every fake records its arguments AND `this` in its OWN variables;
    a variable that two fakes write and a case asserts hides a mutant. (d) Values that could be swapped have DISTINCT
    constants, and two objects of one type (two game-space pointers, two tables) are DISTINCT objects in the fixture,
    never one object under two names. (e) The test includes the body path-qualified from `src/` (never `../`).
24. **Only a file the project has proven is evidence, and the brief names its commit and grade.** The reconstructions kept
    in nevr-giveyouup include old unproven copies; a decision, a header or a test never cites one as evidence. A reconstruction is used
    through the proven source the brief names (the nevr-giveyouup commit and its grade: ACCEPT, or a REVIEW file the
    brief says the loop may use, with the number that authorizes it); a file with no such import is "unproven, not
    evidence". The commit message names the source commit and the grade.
25. **A feature or test piece changes source files and test-map rows only — never a build file.** It does not touch
    `justfile`, any `CMakeLists.txt`, any `*.cmake` fragment, a toolchain file, or any other build-orchestration file,
    except the two combat fragments ADR 0050 section 10 names (see the build-file rule below).
    Adding a test is adding a `*_test.cpp` (or the kind's equivalent) plus its generated map row — never a new
    `.cmake` fragment outside those two, and never a new `justfile` recipe line; validation or check logic that a piece needs belongs in a
    Go tool or a Go/pytest test, not in a recipe body. If, partway through a piece, your diff would need to touch a
    build file, STOP before hand-in and escalate to the foreman instead of making the edit: it is either (a) a
    mistake, and the logic belongs in source/Go/test instead, or (b) a genuine build-config change, which is its own
    separate, scoped, dispatched seam, never smuggled into a feature piece. Reason: a build-cost-audit run measured
    a build-file touch forcing every build tree's CMake configure to rebuild, plus a second map-check — roughly
    257s of irrelevant tree builds, against roughly 155s for a piece that stays on the cheap mapped-tree path.
26. **Before filing about an unproven body, find its debt record in the tree.** A body the reconstruction marks UNGRADED
    or unproven is owed a debt row, which ADR 0051 rule 5 writes in a `## Decisions` section of the commit message that
    carries the departure (`docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md`).
    Look in two places: the commits that touched the body (`git log --format='%h %s' -- <the body's file>`, then the
    `## Decisions` section of each), and the ADRs that name the body (`git grep -n -F '<body name>' -- docs/adr`). If you
    find the row, the issue names its commit by sha, and the issue's work follows the row: a record that keeps the body
    in use unproven is not overruled by a removal item in the issue. If you find no row, file the issue, quote the
    body's grade as the tree states it (the status line in its header, such as `Status: unproven`), and say that no row
    was found. Do not put a ledger id, or any id that exists only outside the tree, in a tracked file or commit message;
    the issue number and the commit sha are the references in the tree. Reason: an issue filed without the row can ask
    for work that the record does not allow.
27. **A signal to a list of pids is sent from a file or literal pids, and is read back before it is reported.** In zsh an
    unquoted string that holds several pids is one word, so `kill -KILL $pids` sends one illegal-pid argument; with
    `2>/dev/null` on the line the failure is silent and every process keeps running. Write the pids to a file, one per
    line, and run `xargs -r kill -TERM < <file>`, or pass literal pids. Then read each pid back with `[ -d /proc/<pid> ]`.
    A process in uninterruptible sleep (state `D`) may not exit until it leaves that sleep, so a read-back that still shows
    it is not a kill; say so in the report, with the state, and do not call the signal sent until the read-back is clean.
28. **A binding test that includes a Windows header or links `nevr_combat` carries a mark in its own source.** The host
    build (`just test-native-unit`) builds every `src/combat/**/tests/*_test.cpp`; one that needs `<windows.h>`,
    `<winsock2.h>`, MinHook or `nevr_combat` cannot compile there. Put one line in that test's own `.cpp`, first line of the
    file: `// NEVR-NATIVE-UNIT-EXCLUDED: <reason>`. The reason names the first compile error's key words and holds no `;` and
    no `|`. The configure reads the marks (`file(STRINGS ...)` in the root `CMakeLists.txt`) and skips a marked source, and
    `NativeMarkCheckTest` in `tools/tests/test_werror_live.py` refuses a mark with no reason, a `;` or `|`, or one outside a
    combat `*_test.cpp`. There is no shared list to add a line to: a piece edits no file another piece edits.

## The commit

- Conventional subject, one logical change (AGENTS.md "Commits, versions and requirement words").
- Author from the repo's git config, unsigned, and one `Co-Authored-By` trailer that names the agent or skill that did the work, in
  the form the release's AGENTS.md "Commit identity" bullet gives (`Co-Authored-By: <agent or skill name> <email>`), for
  example `Co-Authored-By: nevr-builder <agents@sprock.io>`. Read the bullet in the release's own AGENTS.md, not
  in the main checkout's: that file writes a house trailer that names a person, which is wrong on this line. A seam that re-expresses
  someone's work adds that person's credit trailer too (copy it from the file's history:
  `git log --format=%B -- <file>`).
- The message carries the sections `landed-commit-evidence` lists, built with that skill and checked with its consumer
  until it exits 0. Paths in it are repo-relative; scratch is `<scratch>`.
- Verify: `git log --format='%h %G? %an %ae %(trailers:key=Co-Authored-By,valueonly)' -1`.

## The area stack review (for the reviewer)

One reviewer reads every seam of an area at once, on the stacked tip. A single-piece review has already passed each
piece; the stack review looks only for what lies between pieces:

- **One number, two homes.** A constant written in two files (a size bound, a message id, a VA, a prologue) is tied by
  one test that includes both and compares them. Find each such pair in the stack and the test that ties it.
- **One record, two pieces.** A log record written by one piece and relied on by another (a test, a doc, the
  record doc `docs/reference/logs/<tag>.md` the tag's row points to) has the same tag, event and field names in all of them.
- **One ABI, three faces.** A field of the plugin ABI, its host wiring and its reference doc say the same thing:
  status values, retry rule, ownership, limits.
- **One owner.** No two pieces hook the same VA or decide the same behaviour (ADR 0039).
- **Inert until cutover.** No feature piece is installed by `src/runtime/combat/combat.cpp` before its area's cutover
  seam.
- **No build-file touch outside a dispatched build-config seam (trap 25).** A feature or test piece whose diff touches
  `justfile`, a `CMakeLists.txt`, a `*.cmake` fragment or a toolchain file is a FIX, not a MERGE — unless the piece
  was explicitly dispatched AS a build-config seam (the brief says so), or the fragment is one ADR 0050 section 10
  names: a test's `<stem>_test.cmake` beside its `<stem>_test.cpp` in a `tests/` directory under `src/combat/`
  (`src/combat/<dir>/tests/` or `src/combat/tests/`, which `src/combat/CMakeLists.txt` globs as `*/tests/*.cmake` and
  `tests/*.cmake`), and a binding's `<stem>.cmake` beside its `src/runtime/combat/bindings/<stem>.cpp`. ADR 0050 governs over this skill; a skill that disagrees with an ADR is a
  defect. Any other touch of a build file is still a FIX. Quote the touched build file and its path in the verdict
  line's surrounding text.

Read the area's entry in the seam list for its own checks. A stack review writes one `Verdict: MERGE|FIX <full sha>` line per piece, in stack order.

## Checklist

- [ ] Seam entry read whole; every "needs" is an ancestor of the base.
- [ ] Kind's skill loaded; n-rules rows read for each file.
- [ ] Worktree is the one the seat's brief names.
- [ ] A build-system change cites the documented passage it follows (step 7), names each departure with its reason, and
      shows its before numbers measured before the change.
- [ ] Each new test red on the parent for the stated reason, failing case names quoted (trap 20); green on the tip.
- [ ] Only the listed files changed (`git diff --name-only <base>..HEAD`).
- [ ] A path the piece deletes or renames is named in no doc: after `just worktree-setup`, `python3 tools/verify_doc_paths.py`
      adds no FAIL line.
- [ ] Log record present and asserted by a test.
- [ ] One mutant per decision line, each killed by a named case; survivors tested or recorded as equivalent; no generic build error counted as a kill (traps 21 to 23); restored tree green.
- [ ] No trap of the 27 in the diff (grep the diff for `u8path`, `const std::pair<`, `pthread_mutex_lock(`, `{` on a
      move-only type, and for any touched `justfile`, `CMakeLists.txt` or `*.cmake` path outside a dispatched build-config seam and outside the two combat fragments ADR 0050 section 10 names).
- [ ] Map rows added by hand, line-exact, for each new file the tree does not already cover (`nevr-test-row`, section 4); `just test-map -check -paths <your files>` run and its output quoted (`nevr-test-row`, section 4); the full `just test-map` is left to the seat that has the build trees.
- [ ] A language-standard or shared-header change: every tree of trap 18 built, or named with its reason.
- [ ] Quick check run once on the tip, output quoted.
- [ ] Commit identity verified; the pre-gate `build/go-tools/commit-evidence -rev HEAD` exits 0 on the tip before the ready
      note (step 6); the tree line is the literal `git rev-parse HEAD^{tree}`; message read back after any rebase.
- [ ] Scratch removed by literal path; the report names what could not be measured and any drift (trap 19).
- [ ] Branch and tip sha reported; nothing pushed unless the brief says so.
