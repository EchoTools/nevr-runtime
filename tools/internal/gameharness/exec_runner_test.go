package gameharness

import (
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"testing"
)

// Values of the ExecRunner tests.
const (
	childExit = 3
	fifoMode  = 0o600
)

func linuxOnly(t *testing.T) {
	t.Helper()
	if runtime.GOOS != "linux" {
		t.Skip("the ExecRunner tests start sh, which this test runs only on linux")
	}
}

func TestExecRunnerRunReturnsTheExitCodeAndTheCombinedOutputWithNoError(t *testing.T) {
	linuxOnly(t)
	exit, out, err := ExecRunner{}.Run(Cmd{Name: "sh", Args: []string{"-c", "echo out; echo err >&2; exit " + strconv.Itoa(childExit)}})
	if err != nil || exit != childExit || !strings.Contains(out, "out") || !strings.Contains(out, "err") {
		t.Fatalf("exit %d output %q err %v", exit, out, err)
	}
	exit, _, err = ExecRunner{}.Run(Cmd{Name: "sh", Args: []string{"-c", "exit 0"}})
	if err != nil || exit != 0 {
		t.Fatalf("exit %d err %v", exit, err)
	}
}

func TestExecRunnerRunGivesTheChildItsEnvironmentAndDirectory(t *testing.T) {
	linuxOnly(t)
	dir, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv("NEVR_TEST_PARENT", "p")
	r := ExecRunner{Env: []string{"NEVR_TEST_RUNNER=r", "NEVR_TEST_BOTH=runner"}}
	_, out, err := r.Run(Cmd{Name: "sh", Args: []string{"-c", `printf '%s %s %s %s' "$NEVR_TEST_PARENT" "$NEVR_TEST_RUNNER" "$NEVR_TEST_BOTH" "$(pwd)"`},
		Env: []string{"NEVR_TEST_BOTH=cmd"}, Dir: dir})
	if want := "p r cmd " + dir; err != nil || out != want {
		t.Fatalf("output %q err %v, want %q", out, err, want)
	}
}

func TestExecRunnerRunOfAMissingProgramIsAnError(t *testing.T) {
	linuxOnly(t)
	if _, _, err := (ExecRunner{}).Run(Cmd{Name: filepath.Join(t.TempDir(), "no-such-program")}); err == nil {
		t.Fatal("a program that does not exist ran without an error")
	}
	if err := (ExecRunner{}).Start(Cmd{Name: filepath.Join(t.TempDir(), "no-such-program")}); err == nil {
		t.Fatal("a program that does not exist started without an error")
	}
}

func TestExecRunnerStartReturnsWhileTheProcessRuns(t *testing.T) {
	linuxOnly(t)
	fifo := filepath.Join(t.TempDir(), "pid")
	if err := syscall.Mkfifo(fifo, fifoMode); err != nil {
		t.Fatal(err)
	}
	// the child writes its pid into the fifo, then waits on a read of it that never ends; the test kills it
	if err := (ExecRunner{}).Start(Cmd{Name: "sh", Args: []string{"-c", `echo $$ > "$0"; exec cat "$0"`, fifo}}); err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(fifo) // returns when the child has written and closed its end
	if err != nil {
		t.Fatal(err)
	}
	pid, err := strconv.Atoi(strings.TrimSpace(string(data)))
	if err != nil {
		t.Fatalf("pid %q: %v", data, err)
	}
	t.Cleanup(func() { syscall.Kill(pid, syscall.SIGKILL) })
	if err := syscall.Kill(pid, 0); err != nil {
		t.Fatalf("the started process %d is not running: %v", pid, err)
	}
}
