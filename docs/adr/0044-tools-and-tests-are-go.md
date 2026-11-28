---
# atwd read contract
read: whole
read_via: cat docs/adr/0044-tools-and-tests-are-go.md
audience: all
areas: [tooling-go]
summary: New tools and tests are Go; existing Python stays on the port list or in a table until ported (#2132).
---

# ADR 0044: tools and their tests are written in Go; Python only with a recorded reason

Status: accepted 2026-11-13. Applies to everything under `tools/` (tools, checks, code generators, test helpers), `tools/tests/`, and every test of a tool wherever it lives. Amends ADR 0041 rule 4 where it names Python. Tracked by #2132.

Reason: nothing a tool or test does needs Python when Go can do it, tests above all. A fake command costs 1.8 ms in Go against 37 ms as a Python shim, and the suite runs thousands. Python files are still being added under `tools/`, so rule 2 has a check that refuses a new one without a recorded reason.

Moved: `docs/audits/2026-11-13-python-tool-suite-cost.md`.

Parallel workers and removing server waits recover wall time in Python (#2132 phase A) but not the per-call interpreter cost of every tool run and fake command, and give a test no control of time: a Python timeout is tested by waiting it out or by a clock each tool carries by hand.

Go's standard library covers what the tools do most (PE and ELF via `debug/pe` and `debug/elf`, zip, JSON, HTTP, process control, signals); a tool builds to one static binary; `testing/synctest` gives a test a fake clock.

Moved: `docs/reference/python-to-go-tool-libraries.md`.

## Decision

1. **Go is the language of tools and their tests.** A new tool, check, code generator, test helper or test is Go.

2. **Python only with a recorded reason.** A Python file stays only as a row of "Where Python stays" with its reason and the event that ends it. A reason is one of: a library the tool needs has no maintained Go equivalent (named, with the Go candidates looked at); the file is being retired by a named issue; the port costs clearly more than it saves, with numbers (lines to port, test seconds saved, how often the file changes). "It works", "it is quicker to write in Python" and "the tests are already Python" are not reasons.

A Python file added under `tools/` since the merge-base with `origin/main` records its reason in a line within its first 20 lines: `ADR 0044 recorded reason: <reason, at least 10 characters>`. `tools/internal/policy` (`AddedPython`, `WithoutReason`) finds added files with git and `go test` fails each one without the line. The marker is in addition to the port-list entry or table row. Files already in the tree are not touched by this check.

A file to be ported is on the port list `tools/internal/policy/python_to_port.txt` (path, tab, why it is still Python). A file added later goes on the list in the change that adds it; the policy test fails an added file with no entry and an entry with no reason. The reason for a file that extends an existing Python test pattern is that it is ported with the #2132 units that own that pattern.

3. **Ports follow the units of #2132.** A Python tool not in the table is ported by its unit. Until then a fix may stay Python, and so may a change to a test's setup that adds no behaviour to a tool (an argument, an environment variable); a change that adds behaviour to a Python tool (new option, step or output) ports it first.

4. **Shell is for sequencing.** A shell script that runs commands one after another and reads back only their exit status may stay shell. A script that parses output, loops, polls, waits or times anything is a tool and is Go, except:
   - the game launch scripts and libraries they source stay shell: `launch-client.sh`, `launch-server.sh`, `verify-server.sh`, `tools/lib/game_install.sh`, `tools/lib/work_root.sh`. They start a game process, are read and changed as the sequence of commands they run, and each wait is a wait on a command they call. Their tests are Go and drive their waits through those commands (a fake `timeout`, a fake `wine`), not by changing the scripts;
   - PowerShell and shell that players run stay in their language: `install.ps1`, `uninstall.ps1`, `quest-diagnose.ps1` (in the Windows zip, `ZIP_MEMBERS` in `tools/package_release.py`), `quest-install.ps1` and `.sh` (the installers a player is handed, ADR 0023), and `tools/quest-diagnose.sh` (the zip script's twin for Linux and macOS). They run on players' machines, which have PowerShell or a shell and no Go. Their tests are Go.

5. **One module.** `tools/go.mod` (module `github.com/EchoTools/nevr-runtime/tools`) holds every Go tool; `tools/symcache` is a package of it. A command is `tools/cmd/<kebab-name>/` and the binary takes the directory's name. Shared code is `tools/internal/<package>/`; the test kit is `tools/internal/testkit/`. A third-party module needs a line in the commit message saying why the standard library does not do it.

6. **`main` is a shell around `run`.** `main` is `os.Exit(run(ctx, args, os.Getenv, os.Stdin, os.Stdout, os.Stderr))`. Tests call `run` in the test process and start the binary only where the process boundary is what is tested (exit status from a signal, a process group, an environment that must not leak to a child).

7. **Built by `go`, from `just`; run from a recipe or a script.** `just go-tools` runs `go -C tools build -trimpath -o ../build/go-tools/ ./cmd/...`. A `just` recipe that runs a tool depends on `go-tools` and runs `build/go-tools/<name>`. A shell script (launch scripts and `tools/lib/*.sh` included) may run a Go tool like any other command; it has no build step before it and must not run a stale binary, so it runs `go -C <tools dir> run ./cmd/<name>`, the tools directory found from the script's own location. Go serves the rest from its cache (0.04 to 0.16 s for a cached tool), so a script pays for a build only after the tool's source changed. A missing `go` or a tool that does not build fails the command like any other, reported in the script's own words; no script falls back to Python. CI runs `just go-tools` in the builder image. A generator that CMake runs during a build is a binary a CMake custom command makes with `go build`, imports only the standard library, and so needs no network.

8. **Tests are `go test`, standard library only.** Each test calls `t.Parallel()` or says in a comment why it cannot. State lives under `t.TempDir()`. A tool reads its environment through the `getenv` it is given, never `os.Getenv` below `main` (`testkit.EnvAt` takes it as a parameter), so no test needs `t.Setenv`, which forbids `t.Parallel()`.

9. **No sleeping to wait.** A test never calls `time.Sleep` to wait for something. A timeout, poll interval or delay a tool uses is a parameter whose default is the production value. A test that a timeout fires or not runs under `testing/synctest` against the fake clock. A test that waits for an event outside the test process blocks on that event with a deadline: `testkit.WaitLines` for a fifo, `cmd.Wait` for a child, `testkit.WaitFor` for state that cannot be waited on; each fails the test naming what it waited for when its budget (30 s unless the test gives another) runs out. `tools/internal/policy` scans the Go files under `tools/` for a `time.Sleep` that breaks this: a hit in a `_test.go` file is a violation unless inside a `synctest.Test` bubble; a hit in a tool is a violation unless its duration is a parameter.

10. **Fake commands are Go.** A fake external command is the test binary itself, linked into `t.TempDir()` under the command's name: `testkit.Main` in the package's `TestMain` runs the fake named by `os.Args[0]` and exits; the fake is ordinary Go in the test package. It records argv, working directory and the environment keys the test names as one JSON line per call (`testkit.Fake`, `Calls`), and can replace itself with the real program of the same name (`Call.Exec`). No fake is a script in an interpreter.

11. **A hermetic environment.** Every command a test starts gets `testkit.Env`: `GIT_CONFIG_GLOBAL=/dev/null`, `GIT_CONFIG_NOSYSTEM=1`, a fixed identity and `commit.gpgsign=false` through `GIT_CONFIG_COUNT`, `HOME`, `XDG_*_HOME`, `NEVR_RUNTIME_WORK_ROOT` and `TMPDIR` under `t.TempDir()`, the caller's `PATH`, `GOCACHE` and `GOMODCACHE` (build caches, not user configuration; an empty one makes every `go` a test starts build cold), no `DISPLAY`, `WAYLAND_DISPLAY` or `GNUPGHOME`, plus only what the test adds. Nothing of the user's configuration reaches a test. The Go half of `just test-tools` starts `go test` with the same environment (`testkit.EnvAt`), so a tool under test cannot reach a real credential through its own `PATH`.

12. **Toolchain tests are gated by their inputs.** A test that runs a real Wine, pwsh, JVM tool, compiler, `cargo`, `ninja` or a nested test suite is a toolchain test. The gate table, a Go package of the tools module that unit G1b of #2132 adds, names each one (a Go test, or a Python test class by pytest node id) and its inputs (paths and globs in the tree). The runner behind `just test-tools` computes the files that differ from the merge-base with `origin/main` (committed, staged, unstaged or untracked); a toolchain test whose inputs are all unchanged is skipped (Python class through `pytest --deselect`, Go test through `testkit.Toolchain`) and the run record names it with its inputs. It always runs under `just test-tools --all`, which `just verify` uses, and whenever the runner cannot compute the changed files. A table entry whose test or input no longer exists fails the gate's own test. Until G1b lands, every test runs.

13. **Logs.** A Go tool logs through `tools/internal/runlog` (`runlog.Run`): `log/slog` JSON handler, durable file `$XDG_STATE_HOME/nevr-runtime/<tool>.jsonl` (default `$XDG_STATE_HOME` when unset); a failure to open or write it is a line on standard error and a non-zero exit. A record has the keys the Python tools' logs have: `ts` (UTC, RFC 3339 with milliseconds and `Z`), `level` (lower case), `event`, then `tool`, `run` (the run's id, in the form of the test runner's file stem) and `pid`, then the call's fields. A port keeps the Python tool's log file name and fields, passing any field `runlog` does not add itself as a field of the call, so queries over the history keep working.

14. **A port proves itself.** A change that ports a tool:
    1. runs the Python tests that start the tool as a process against the Go binary, once, before deleting them, and shows them passing;
    2. runs `gremlins` over the ported packages, on the Go version the builder image pins, and lists each surviving or uncovered mutant with the test that now kills it, or why it is equivalent;
    3. adds the AGENTS.md hand mutants for what `gremlins` does not make: for each changed line that calls something or sets a constant, the line deleted or the constant changed, and the test that then fails.

## Where Python stays

| File(s) | Reason | Ends when |
| --- | --- | --- |
| `tools/echomod/**` (31 Python files, 8,708 lines) and the `generate-combat-overrides` recipe | Port cost against saving: no test in `tools/tests` names it, so a port saves no test time; 8,708 lines; five commits in its history, the last that changed behaviour is `2ef919f32c88738dae649a0c1bbb1924d2c1a8d5`, since then a 1-line path change, a mode bit and its README | a change alters its behaviour; that change ports what it alters |
| `tools/run_tool_tests.py` | Retired by unit G1a of #2132 | G1a merges |
| `tools/owned_remove.py`, `tools/tests/test_owned_remove.py`, `tools/tests/test_owned_sh.py`, `tools/tests/test_nevr_build_tree_remove_cmake.py`, `tools/tests/test_work_root_runs.py`, `tools/tests/test_quest_diagnose_cleanup.py` | The manifest-removal helper and the tests of the Python tools that import it, which the Go twin `tools/internal/owned` mirrors; importers stay Python until their #2132 units port them | Each importer is ported under #2132 |

`tools/winvm/` is not in the table: both of its libraries have a Go counterpart, and it ports in its own unit.

## Finding a violation

`git ls-files 'tools/*.py'` (git's pathspec `*` crosses directories): every file not in the table above is either on the #2132 port list (`tools/internal/policy/python_to_port.txt`) or a violation. The `tools/internal/policy` tests fail on a `.py` file neither listed nor in the table, a listed file no longer tracked, an entry with no reason, and an added `.py` file whose first 20 lines lack the `ADR 0044 recorded reason:` marker (`AddedPython`). They fail, rather than skip, when `origin/main` shares no history with HEAD (shallow clone: fetch more history), and name their skip when there is no `origin/main`.

## Alternatives

- **Keep Python and make it parallel.** pytest-xdist with plugin autoload off gives 95.7 s (#2132), a little under that without the server waits. An interpreter start stays in every tool run and fake command, thousands per run, and a timeout is still tested by waiting it out. It is phase A of #2132 and is kept; it does not replace this decision.
- **Fake commands as shell scripts.** 0.50 s for 200 calls against 0.36 s in Go; a script cannot share a type or helper with its test, record a call as a JSON line without parsing, or replace itself with the real program without `exec` plumbing in every script.
- **Go for the tests, Python for the tools.** A Go test of a Python tool starts it as a process per case (the interpreter cost again) and cannot reach inside it for time or a socket.

## Consequences

- `just test-tools` and `just verify` run both halves, Python and Go, whatever the first did, and end with one line naming each failed half; a red Python test never hides the Go tests.

- One language and one runner for the tool suite; pytest and pytest-xdist leave the quick check when the last unit lands, and `just verify` runs `go test` over `tools/`.
- A contributor needs Go 1.25 or later (for `testing/synctest`). Go is already needed to build: `configure` depends on `generate-symcache`, which runs `go run .` in `tools/symcache`. What goes is the need for Python and pytest.

- Test time on a change no longer grows with interpreter starts or fixed waits; a toolchain test costs time only on changes that touch its inputs.
- A regression a gated test would catch, made by a file not in its inputs, is found at the next `--all` run (the release cut), not on its change. Inputs are therefore declared wide (directories, not single files).
- Branches open when this ADR lands keep their Python tests; a Python file one adds goes on the port list (or is a row of "Where Python stays") with its reason and carries the recorded-reason marker in its header, which the policy tests require and a reviewer reads.

## Not claimed

- A wall time for the suite: target and per-unit effect are in #2132.
- That `github.com/masterzen/winrm`'s NTLM encryption works against the test VM's WinRM settings, or how much memory Delve's minidump reader needs for a full-memory dump of the game: the WinVM unit checks both on the VM.
- That every Python test has a one-to-one Go counterpart; a port may merge or split tests, and says so.

## References

- ADR 0041, rule 5: "A language with its own build tool is built by it. The Rust installer (`installer/`) is built by Cargo and the Go test modules (`tests/`) by `go`."
- `testing/synctest` (`go doc testing/synctest`): "Within a bubble, the time package uses a fake clock" and "Time in a bubble only advances when every goroutine in the bubble is durably blocked."
- AGENTS.md, C++ Mingw Addendum, "No jank": "No `Sleep()` for timing. Use waits on events or fences."
