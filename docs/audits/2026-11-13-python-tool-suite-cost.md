<!-- moved from ADR 0044, lines 17-31 (Q3): measured Python suite cost: evidence for #2132, dated audit -->
## Context

`just test-tools` runs on every change (AGENTS.md, "Builds": "Every change, whatever it touches, also runs
`just test-tools`"). It is 223 Python test files (`tools/tests/test_*.py`, 51,136 lines, about 3,900 cases) over 103
Python files of tools (27,776 lines, `git ls-files 'tools/*.py'` outside `tools/tests`). Measured for #2132 on a 16-core,
32-thread Linux machine:

- 911 to 1,135 s serial, in each full run kept in `runs.jsonl` under the work root.
- 95.7 s under pytest-xdist (16 workers) with plugin autoload off, using 1,055 CPU-seconds.
- Where the time is: interpreter starts (`test_rollback_beta` makes 729 successful `execve`, about 700 of them
  Python: 354 fake `gh` and 252 fake `release-signer`, both Python scripts, and 93 more `python3` starts); nested pytest
  starts (5.2 to 5.9 s each with the machine's 22 auto-loaded plugins, 0.8 s without); fixed waits (an idle
  `serve_forever` takes 0.49 s to shut down, two `time.sleep(11)`, a 15 s kill-after); and real external toolchains
  (Wine, pwsh, JVM tools, compilers).


<!-- moved from ADR 0044, lines 37-47 (Q3): measured Go costs, synctest and gremlins run: evidence, dated audit -->
What the same work costs in Go, measured on the same machine at the same load:

- A fake command as a compiled Go program: 200 calls in 0.36 s (1.8 ms a call). As the Python shim the tests use
  today (`#!/usr/bin/python3` importing a module): 200 calls in 7.45 s (37 ms a call). As a bash script: 0.50 s.
- `go run` of a tool whose build is cached: 0.04 to 0.06 s, about one Python start.
- A test that a socket read gives up after 130 s and not before, under `testing/synctest`: 0.003 s, where the Python
  test of a 10 s patience sleeps 11 s.
- `gremlins` v0.6.0, a mutation tool, runs on Go 1.27.3 against that test: 5 mutants, 4 killed, 1 not covered (a
  constant expression), in 1.2 s. It makes operator mutants only (arithmetic, comparisons, increments, negations); it
  does not delete a call or change a constant.
