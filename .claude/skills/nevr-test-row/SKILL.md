---
name: nevr-test-row
description: Use when a seam adds or changes a GTest, a Go or Python test, or any file the test map must cover. Writes the test so it fails without the change, wires its target where the tree builds it, adds the map rows by hand where the tree does not already give the file its tests, and proves it with mutants.
---

# A test and its rows

Every seam ships one test that fails without the change, finishes well inside the 30 s ceiling
(`tools/test_shelf.json`, `ceiling_s`), and is found by `just test-changed` through the map. This skill is the
procedure for that test; `mutant-proof` is the procedure for its proof.

## 1. Name the result first

Write down, before any code: the target name, the cases, what each asserts, and the one result that would show the
change is missing. A case that passes on the base is not a test of the change; cut it or make it fail first.

## 2. Write the test

- File name `<stem>_test.cpp` beside the code's own directory's `tests/` (naming.md "File roles"). The stem is the
  component's name, never a third party's.
- Test pure code (a rules header, a codec) directly. Test an edge through the port's fake, or a hook through a
  fake image: the model is `src/runtime/tests/test_combat_bullet_spawn.cpp`, which places the real prologue at its
  real RVA in a buffer and installs over it.
- Assert behaviour, not text copies: a log case reads the line the code wrote (capture `Log()` as
  `src/runtime/tests/peer_message_test.cpp` does) and checks the tag, the event and each field.
- A number that lives in two files (a size bound, a message id, a VA) gets a case, or a `static_assert`, that includes
  both and compares them. A number checked against itself through the same function proves nothing: compare a hash
  with its literal value from the source the seam names.
- No sleeps and no real network. A time rule is tested with an injected clock.
- No magic numbers: every literal other than 0 and 1 is a named `constexpr` (AGENTS.md "Conventions").

## 3. Wire the target

Where the code lives decides where its target goes. Read the seam's "shares" line: it names the convention.

- **Under the combat core** (src/combat/<dir>/, the layout of ADR 0050 section 10): one fragment
  src/combat/<dir>/tests/<stem>_test.cmake holding the `add_executable`, its include directory, its libraries and
  `gtest_discover_tests(<target> DISCOVERY_MODE PRE_TEST)`, and appending the target's name to the global property
  `NEVR_COMBAT_TESTS`. The scaffold `src/combat/CMakeLists.txt` globs every fragment and stops the configure when one
  appends nothing. Do not edit the justfile or any CMakeLists.txt; the configure writes `combat_tests.list` and
  `just test-auth-unit` runs each binary it names.
- **Under `src/runtime/`**: a block in `src/runtime/CMakeLists.txt` modelled on its neighbour (`add_executable`,
  `SKIP_PRECOMPILE_HEADERS`, `target_compile_options(<t> PRIVATE -Werror)`, include `${CMAKE_SOURCE_DIR}/src`, the
  libraries, `gtest_discover_tests`), and in the justfile's `test-auth-unit` recipe both the `--target <t>` word on
  its whole-suite build line and a run block for the binary, copied from a neighbour. Those two lines are shared with
  every other runtime test: on a conflict keep both words and both blocks.
- **Go** tests go in the package they test (`tools/...`, `go test` per package, ADR 0044). **Python** is not added under
  `tools/` without the ADR 0044 reason line.

Binaries land in `build/<preset>/bin` (root `CMakeLists.txt`, `CMAKE_RUNTIME_OUTPUT_DIRECTORY`).

## 4. Add the map rows by hand

A Go file under `tools/`, a pytest file in `tools/tests`, a root documentation file (`AGENTS.md`, a Markdown file under
`docs/`, a skill's `SKILL.md`), a file a rule of `tools/internal/treetests/fixed.go` names (the suites under `tests/`,
`release-headlines/`) and a file whose kind has no test of its own (`tools/internal/treetests/reasons.go`: a file under
`.github/`, `certs/`, `tools/echomod/`, `.claude/` or `docs/`, any Markdown file, the repository metadata files and the three
one-off tools that file names, outside `src/`, `sdk/`, `third_party/` and `extern/`) need no row (a `testdata/` file,
`conftest.py` and a helper module under `tools/` that reasons.go does not name still need theirs): `just test-changed`, `just test-map -check -paths` and the map's coverage test read
their tests from the tree (`tools/internal/treetests`). Add no row for those files, and leave a row that is already there as it
is. Every other file gets its rows by hand, as below.

The map is one file per directory, `tools/test_map/components/<dir with / written ~>.jsonl`: a header line
`{"component":"<dir>","dir":"<dir>"}`, then one row per tracked file, sorted by path. AGENTS.md "Builds" says `just test-map`
writes the map. A seat with no build trees (a builder) writes only its own rows by hand, and the foreman's or the test
agent's batch checks them (`go -C tools test ./internal/testmap`).

- **Line-exact** means the bytes `just test-map` would write: one compact JSON object per line, no spaces, the form of
  `json.dumps(row, separators=(",", ":"), ensure_ascii=False)`; rows in path order; and each `tests` list in the
  generator's order, the `build` target first, then the map's other targets, then the ids by kind (gtest, just, go,
  pytest), each group alphabetical (`Map.Order` in `tools/internal/testmap/testmap.go`). A row out of order is a finding
  the batch's `go -C tools test ./internal/testmap` reports.
- For each file you add, copy the row of its nearest sibling in the same file and change the path and the test ids.
  A test file's own row names its `gtest:<target>`; the code file's row names `build` and the gtest that compiles it.
- A new directory gets a new component file with its header line (copy the header of an existing file).
- A deleted file's row goes, and every row that names a deleted test id loses that id. `just test-changed` prints a
  deleted test's id as `REMOVED <id>: <why>; not run`: that is no failure (AGENTS.md "Builds").
- A file with no test of its own (a doc, a skill) gets a `"none":"<why>"` row, as its siblings do.
- Insert in path order. Two seams that add rows at the same place conflict harmlessly: keep both, sorted.
- A builder runs `just test-map -check -paths <the paths of its files>` before handing in (the files must be tracked:
  `git add` them first). It checks only those rows: the order and form of each row and its component file, and every id
  the present build trees give the path. An id only an absent tree gives is named `skipped`, not failed; the batch's
  full `just test-map -check` is the judge. Quote its output in the commit's "Commands and results". The order of a row
  is `Map.Order`'s, which reads (`tools/internal/testmap/testmap.go`, the comment above `func (m *Map) Order`): "the build
  target, the map's other targets, then each kind in turn (gtest, just, go, pytest), each group sorted. An id of an
  unknown kind comes last." So the map's other targets (the names of its `targets` entries, not `build`) rank between
  `build` and `gtest:`, and `go:` comes after `just:`.

`just test-changed` fails on a changed path the map does not cover, other than the files above, and names it: that is the check of this step.

## 5. Prove it

1. Commit the change.
2. Run the seam's test through the quick check the seat gives you: green.
3. For each changed line of behaviour, one mutant (delete or alter that line alone), the test red with its failing
   case quoted; restore from the commit, never with `git checkout` over uncommitted work.
4. The restored tree green again.
5. Time: quote the binary's run time from the output. Over a few seconds for a unit test means a sleep, a real wait or
   a real socket crept in; fix it, do not shelve it.

Paste the mutants and the timings in the commit message's "Mutants" and "Commands and results" sections.

## Checklist

- [ ] Result that shows the change missing written before the test.
- [ ] Test red on the base for that reason; green on the tip.
- [ ] Every literal other than 0 and 1 named; no sleeps; no network.
- [ ] Numbers in two homes tied by a case; log records read back from what the code wrote.
- [ ] Target wired by the convention the seam names; justfile and CMakeLists.txt untouched under the combat core.
- [ ] One map row per new file the tree does not already cover (not a Go file under `tools/`, a pytest file in `tools/tests`, a root document, or a file `treetests/fixed.go` or `treetests/reasons.go` names), by hand, line-exact and sorted; deleted files' rows and ids gone; `just test-map` left to the seat that has the build trees.
- [ ] One mutant per changed line, each red, quoted; restored tree green; run time quoted.
