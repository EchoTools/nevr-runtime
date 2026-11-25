// Tests of the test-auth-unit recipe's run_test (justfile), the function that judges each test binary run under Wine (#2152).
// Each case takes the real function text from the justfile and runs it under bash, with a fake wine, a fake gtest-deadline
// and a fake systemd-run on PATH, so no Wine starts and no test binary runs. A binary that exits 0 with no verdict of its
// own is a failure: the GTest summary for a GTest binary (directly under bin/), the PASS line for a child-process harness
// (one directory below bin/).
package runtestverdict_test

import (
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"testing"
)

const (
	// The function starts at this line of the justfile and ends at the first line that is exactly this closing brace.
	runTestStart = "    run_test() {"
	runTestEnd   = "\n    }\n"
	// The recipe's own preset placeholder, replaced by a preset name of this test.
	presetToken = "{{ preset }}"
	// The recipe's memory gate: this test proves the verdict of run_test, so the gate is no command here (it runs the fake).
	gateToken  = "{{ gate }} "
	testPreset = "mingw-test"
	// The ceiling the recipe holds every test to (tools/test_shelf.json); the timeout case names it.
	ceilingSeconds = "900"
	// The exit codes run_test maps to a named failure (gtest-deadline's "over the ceiling" and the memory cap).
	overCeilingCode = 124
	memoryCapCode   = 137
	// The verdict words of the failure names.
	noGTestResult = "no GTest result"
	noHarness     = "no harness result"
	gtestFailures = "GTest reported failures"
	// File modes of what a test writes.
	scriptPerm = 0o755
	filePerm   = 0o644
	dirPerm    = 0o755
)

// gtestPassed is GTest's own summary of a run that passed: the tail of a binary's output.
const gtestPassed = "[==========] 5 tests from 2 test suites ran. (3 ms total)\n[  PASSED  ] 5 tests.\n"

// gtestFailed is GTest's summary of a run in which one test failed.
const gtestFailed = "[==========] 5 tests from 2 test suites ran. (3 ms total)\n[  PASSED  ] 4 tests.\n" +
	"[  FAILED  ] 1 test, listed below:\n[  FAILED  ] Suite.Case\n\n 1 FAILED TEST\n"

// harnessPassed is the PASS line a child-process harness prints when every scenario passed (attach_test.cpp,
// host_crash_test.cpp, rendezvous_test.cpp): its verdict in place of a GTest summary.
const harnessPassed = "bootstrap attach test: PASS: all 3 dynamic scenarios\n"

// harnessPartial is a PASS line of one step of a harness, printed before the harness's own "PASS: all" line.
const harnessPartial = "rendezvous test: PASS: NEVR_SetGameModule supported (launcher path)\n"

type verdictCase struct {
	name    string
	harness bool   // the binary sits one directory below bin/: a child-process harness, judged by its own PASS line
	out     string // what the binary prints (its stdout)
	rc      int    // the binary's exit code, as gtest-deadline returns it
	// want is the failure name run_test records, without the binary's path: "" for a pass.
	want string
}

var verdictCases = []verdictCase{
	// A binary that exits 0 with no summary is the crash of #2152: it must fail, named with its exit code.
	{name: "exit 0 with no summary", out: "", rc: 0, want: noGTestResult + ", exit 0"},
	{name: "exit 0 with GTest's pass summary", out: gtestPassed, rc: 0},
	{name: "singular test count", out: "[  PASSED  ] 1 test.\n", rc: 0},
	{name: "CRLF output from wine", out: "[  PASSED  ] 4 tests.\r\n", rc: 0},
	{name: "zero tests run", out: "[==========] 0 tests ran.\n[  PASSED  ] 0 tests.\n", rc: 0, want: noGTestResult + ", exit 0"},
	{name: "a failed test with exit 0", out: gtestFailed, rc: 0, want: gtestFailures + ", exit 0"},
	{name: "a failed test with exit 1", out: gtestFailed, rc: 1, want: "exit 1"},
	{name: "a non-zero exit with a pass summary", out: gtestPassed, rc: 3, want: "exit 3"},
	{name: "over the ceiling", out: gtestPassed, rc: overCeilingCode, want: "a test over " + ceilingSeconds + "s"},
	{name: "memory cap", out: gtestPassed, rc: memoryCapCode, want: "memory cap"},
	// The child-process harnesses: their PASS line is the verdict, and GTest's summary is not one of theirs.
	{name: "harness passed", harness: true, out: harnessPassed, rc: 0},
	{name: "harness with exit 0 and no line", harness: true, out: "", rc: 0, want: noHarness + ", exit 0"},
	{name: "harness with a partial pass line", harness: true, out: harnessPartial, rc: 0, want: noHarness + ", exit 0"},
	{name: "harness with a pass line and exit 1", harness: true, out: harnessPassed, rc: 1, want: "exit 1"},
	{name: "GTest-style output is no harness verdict", harness: true, out: gtestPassed, rc: 0, want: noHarness + ", exit 0"},
	{name: "harness line is no GTest verdict", harness: false, out: harnessPassed, rc: 0, want: noGTestResult + ", exit 0"},
}

// binPath is the path the recipe hands run_test, relative to the checkout that run_test's recipe runs in: a GTest binary
// sits directly under bin/, a child-process harness one directory below it.
func binPath(c verdictCase) string {
	if c.harness {
		return "build/" + testPreset + "/bin/rendezvous/test_rendezvous.exe"
	}
	return "build/" + testPreset + "/bin/test_case.exe"
}

// runTestText is the recipe's run_test as the justfile holds it, with the preset placeholder filled in.
func runTestText(t *testing.T) string {
	t.Helper()
	text, err := os.ReadFile(filepath.Join(repoRoot(t), "justfile"))
	if err != nil {
		t.Fatal(err)
	}
	start := strings.Index(string(text), runTestStart)
	if start < 0 {
		t.Fatalf("justfile has no %q: the recipe's run_test moved; update this test", runTestStart)
	}
	end := strings.Index(string(text[start:]), runTestEnd)
	if end < 0 {
		t.Fatalf("run_test in the justfile has no closing brace line")
	}
	block := string(text[start : start+end+len(runTestEnd)-1])
	return strings.ReplaceAll(strings.ReplaceAll(block, gateToken, ""), presetToken, testPreset)
}

// repoRoot is the checkout this file is in (tools/internal/runtestverdict/ is three levels below it).
func repoRoot(t *testing.T) string {
	t.Helper()
	_, file, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("runtime.Caller failed")
	}
	return filepath.Join(filepath.Dir(file), "..", "..", "..")
}

// fakeSystemd is the stand-in for systemd-run. Its probe (`-- true`) fails when the case has no user manager, which sends
// run_test to its time-limit-only branch; otherwise it runs what follows `--`, as systemd-run does with a scope.
const fakeSystemd = `#!/bin/sh
while [ "$1" != "--" ]; do shift; done
shift
if [ "$1" = "true" ] && [ -n "$FAKE_NO_SYSTEMD" ]; then exit 1; fi
exec "$@"
`

// fakeDeadline is the stand-in for gtest-deadline: it drops its `-binary NAME --` words and runs the program.
const fakeDeadline = `#!/bin/sh
shift 3
exec "$@"
`

// fakeWine prints the case's output and exits with the case's code.
const fakeWine = `#!/bin/sh
cat "$FAKE_OUT"
exit "$FAKE_RC"
`

// runCase runs run_test once for one case. It returns the failures run_test recorded, its last_rc, and the function's stderr.
func runCase(t *testing.T, block string, c verdictCase, systemd bool) (failures []string, lastRC string, stdout string, stderr string) {
	t.Helper()
	dir := t.TempDir()
	bin := filepath.Join(dir, "bin")
	if err := os.MkdirAll(bin, dirPerm); err != nil {
		t.Fatal(err)
	}
	for name, body := range map[string]string{"wine": fakeWine, "systemd-run": fakeSystemd, "fake-gtest-deadline": fakeDeadline} {
		if err := os.WriteFile(filepath.Join(bin, name), []byte(body), scriptPerm); err != nil {
			t.Fatal(err)
		}
	}
	outFile := filepath.Join(dir, "out.txt")
	if err := os.WriteFile(outFile, []byte(c.out), filePerm); err != nil {
		t.Fatal(err)
	}
	script := "set -euo pipefail\nceiling_s=" + ceilingSeconds + "\ngtest_deadline=" + filepath.Join(bin, "fake-gtest-deadline") +
		"\ntest_failures=()\nlast_rc=0\n" + block + "\nrun_test " + binPath(c) +
		"\nprintf 'last_rc=%s\\n' \"$last_rc\"\nfor f in ${test_failures[@]+\"${test_failures[@]}\"}; do printf 'failure=%s\\n' \"$f\"; done\n"
	scriptPath := filepath.Join(dir, "run_test.sh")
	if err := os.WriteFile(scriptPath, []byte(script), filePerm); err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command("bash", scriptPath)
	cmd.Dir = dir // the recipe's paths are relative to the checkout: the case's own tree
	env := []string{"PATH=" + bin + ":" + os.Getenv("PATH"), "FAKE_OUT=" + outFile, "FAKE_RC=" + strconv.Itoa(c.rc)}
	if !systemd {
		env = append(env, "FAKE_NO_SYSTEMD=1")
	}
	cmd.Env = env
	var so, se strings.Builder
	cmd.Stdout, cmd.Stderr = &so, &se
	if err := cmd.Run(); err != nil {
		t.Fatalf("run_test script failed to run: %v\nstdout:\n%s\nstderr:\n%s", err, so.String(), se.String())
	}
	// The script's own result lines are the last ones it prints; everything before them is what the binary wrote through run_test.
	output := so.String()
	resultAt := strings.Index(output, "last_rc=")
	if resultAt < 0 {
		t.Fatalf("run_test printed no last_rc line:\n%s\nstderr:\n%s", output, se.String())
	}
	stdout = output[:resultAt]
	for _, line := range strings.Split(strings.TrimSpace(output[resultAt:]), "\n") {
		switch {
		case strings.HasPrefix(line, "last_rc="):
			lastRC = strings.TrimPrefix(line, "last_rc=")
		case strings.HasPrefix(line, "failure="):
			failures = append(failures, strings.TrimPrefix(line, "failure="))
		}
	}
	return failures, lastRC, stdout, se.String()
}

func TestRunTestJudgesEveryBinaryByItsOwnVerdict(t *testing.T) {
	block := runTestText(t)
	if !strings.Contains(block, "run_test() {") || !strings.Contains(block, "gtest_deadline") {
		t.Fatalf("the extracted run_test is not the recipe's function:\n%s", block)
	}
	for _, systemd := range []bool{true, false} {
		mode := "systemd-scope"
		if !systemd {
			mode = "time-limit-only"
		}
		for _, c := range verdictCases {
			t.Run(mode+"/"+c.name, func(t *testing.T) {
				failures, lastRC, stdout, stderr := runCase(t, block, c, systemd)
				// The binary's output reaches the terminal as well as the verdict's log (run_test tees it): a run that loses it is silent.
				if c.out != "" && !strings.Contains(stdout, c.out) {
					t.Fatalf("the binary's output must reach run_test's stdout (the terminal), got %q", stdout)
				}
				if c.want == "" {
					if len(failures) != 0 || lastRC != "0" {
						t.Fatalf("want a pass, got failures %q last_rc=%s\nstderr:\n%s", failures, lastRC, stderr)
					}
					return
				}
				wantFailure := binPath(c) + " (" + c.want + ")"
				if len(failures) != 1 || failures[0] != wantFailure {
					t.Fatalf("want exactly the failure %q, got %q (last_rc=%s)\nstderr:\n%s", wantFailure, failures, lastRC, stderr)
				}
				if lastRC == "0" {
					t.Fatalf("a failed binary records last_rc 0: test-changed would count it as passed (NEVR_GTEST_RESULTS)")
				}
			})
		}
	}
}
