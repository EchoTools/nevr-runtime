# How a test is found for a changed file

`just test-changed` runs the fast tests that cover what a branch changed (AGENTS.md "Builds"). It gets a file's tests from two
places: the tree itself, and the committed map in `tools/test_map/`. This page says which file kinds are read from the tree
and need no row, and, for each thing that stays with the committed map, what it is and why discovery cannot derive it.

## Read from the tree

`tools/internal/treetests` reads the tracked files of the repository (`git ls-files`) and gives each file the ids of the tests
that cover it. A file of one of these kinds needs no row in the map; `treetests.Scope` names them.

| Kind of file | Its tests | Rule in |
| --- | --- | --- |
| A Go file under `tools/` (not under `testdata/`) | `go:<package path under tools/>` for every file of its package, the packages that depend on it (directly or through others), and the tests that name it | `tools/internal/treetests/gopkgs.go` |
| A pytest file `tools/tests/test_*.py` that defines a test | `pytest:<stem>`; it covers itself, the tools modules it imports, the fixtures it imports (a `test_*.py` that defines no test), and every tracked file its text names | `tools/internal/treetests/pytest.go`, `tools/internal/treetests/refs.go` |
| A root documentation file: `AGENTS.md`, a Markdown file under `docs/`, a skill's `SKILL.md` | the documentation checks (`doc-paths`, `go:cmd/one-home`, and `agents-imports` for `AGENTS.md`) and the tests that name it | `tools/internal/treetests/docs.go` |
| A file a fixed rule names: the suites under `tests/`, `release-headlines/`, a few files a named check reads | the rule's tests | `tools/internal/treetests/fixed.go` |
| A file whose kind has no test of its own: under `.github/`, `certs/`, `tools/echomod/`, `.claude/` or `docs/`, any Markdown file, the repository metadata files, the one-off tools the table names; never inside `src/`, `sdk/`, `third_party/` or `extern/` | none of its own; the scanners and walks below still apply | `tools/internal/treetests/reasons.go` |

A test names a file when its text holds the file's repository path; its basename, when the basename is unique among the tracked
files, at least seven characters long, and quoted or after a slash; a tracked directory that has a slash in its path, in quotes (every file under it); or a
chain of quoted parts that spells a path (`"docs", "standards", "x.md"`). Discovery also gives the `build` id to a source that
a runtime directory's `CMakeLists.txt` globs, but such a file is not in its scope: its gtest ids come from the build tree.

A changed path that is covered (it is in discovery's scope, or the committed map has a row for it) gets, besides its own tests,
what `test-changed` adds:

- the map's scanners that match it: a check that reads every file its globs match (`go-policy`, `one-home`, `doc-paths`, and the
  scanners of the Go packages that walk). A file of the map directory itself, `tools/test_map/`, selects only `go:internal/testmap`,
  which the loader gives it, and no scanner;
- the walks: a pytest test whose text walks the tree (`rglob`, `glob`, `iterdir`, `os.walk`, `git ls-files`) is selected for the
  files the walk reaches. The walk is read from the test's own text (`tools/internal/treetests/walks.go`), so a walking test added after the map was
  written is selected too (for a map file too).

A changed path that is neither in discovery's scope nor in a row of the map stops the run, naming the path ("not in the map"):
the fix is `just test-map`, or, for a kind in the table below, the rows written by hand.

A deleted path in discovery's scope selects at least what it selected at the merge-base: the row the map had for it, what
discovery gives it in the tree at the merge-base, and the scanners that match it.

## What stays with the committed map, and why

| What | Where | Why discovery cannot derive it |
| --- | --- | --- |
| The `gtest:<binary>` and `build` ids of C++ sources, headers and CMake files | the component files, `tools/test_map/components/` | The id is a fact of a configured build tree: ninja's inputs for the PC, Quest-host, Android and scripting trees say which binary compiles a file. No file names its own binary, and a tree that is not configured cannot be read. |
| The include closure: a header takes the C++ ids of each covered file that includes it | the same rows | It works on the ids above, so it needs the same trees. |
| The `just:<recipe>` ids: the Quest host groups and their tables, and the whole-tree ids `just:test-android` and `just:test-scripting` (every file the Android and scripting trees compile) | the same rows (`wholeTreeRows` in `tools/cmd/test-map/coverage.go`) | They come from the Quest preset trees' and the whole trees' inputs and the justfile's recipes. |
| The build rows of `tools/cmd/test-map/rules.go`: the CMake files, the host, the libovr stub, `src/scripting/`, `installer/` | the same rows | A build tree adds ids to those files beyond what the rule gives. |
| Every file inside `src/`, `sdk/`, `third_party/` and `extern/`, of any kind | the same rows | A build input can be any kind of file there (the Quest build lists a README as an input of a test), so no rule over the directory can tell the ones a tree lists from the others. |
| A file outside the five kinds in another directory: a tools module (`tools/*.py`), whether or not a test imports it, scenario data, a test fixture, a non-Go file in a Go package's directory, `tools/go.mod` and `tools/go.sum` | the same rows | Discovery gives most of them the ids their rows hold, but the scope is a rule over a kind of path, and none is written for these. A rule over a whole directory is safe only where no file in it is a build input, and that differs by directory: `tools/` holds `tools/render_credits.py`, a script the build runs to make a header. The regeneration with the build trees shows which of them carry build ids. |
| The targets, and the three scanners declared in `tools/cmd/test-map/rules.go` (`go-policy`, `one-home`, `doc-paths`) | `tools/test_map/map.json` | They are definitions the ids refer to (the commands an id names; the checks that read a kind of file), not rows. |
| The scanners of the Go packages that walk a tree, and the Go packages' `goWalks` declarations | `tools/test_map/map.json`, `goWalks` in `tools/cmd/test-map/walkers.go` | Which files such a walk reads is a decision a person makes; the generator refuses a package with a walk that is not declared. |

The scanners of the pytest tests that walk the tree are in `map.json` too, but discovery derives them from the tests' text
(`tools/internal/treetests/walkscan.go`), so a walking test needs no entry there.

The generator writes no row for a file discovery covers, so a directory that holds only such files has no component. The
committed map holds the rows of those files until the generator next runs with its build trees. KNOWN-WRONG #2881: until then
`just test-map -check` differs from the generator by exactly those rows; `just test-map -check -paths <files>` checks the named
paths and is clean for a path in discovery's scope.

## Adding a test

A Go test, a pytest test in `tools/tests`, a document, a file a fixed rule names, or a file with no test of its own: add the file
and nothing else. Any other file gets its rows by hand as `.claude/skills/nevr-test-row/SKILL.md` says (section 4), and
`just test-map -check -paths <the files>` checks them.

`just test-changed -n` prints the plan and runs nothing; each changed path's line says where its tests came from.
