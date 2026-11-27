package gameharness

import (
	"os"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"syscall"
	"testing"
	"time"
)

// Values of the ExecRunner tests.
const (
	childExit = 3
	fifoMode  = 0o600
	// longWait bounds a Wait for a process that is about to exit; the Wait returns as soon as it does.
	longWait = 10 * time.Second
	// askRepeats is how many zero Waits ask an exited process, so a Wait that picked at random would show.
	askRepeats = 64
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
	if _, err := (ExecRunner{}).Start(Cmd{Name: filepath.Join(t.TempDir(), "no-such-program")}); err == nil {
		t.Fatal("a program that does not exist started without an error")
	}
}

// startReporting starts sh with script, which writes a pid into the fifo "$0" first, and returns the handle and that pid.
func startReporting(t *testing.T, script string) (Proc, int) {
	t.Helper()
	fifo := filepath.Join(t.TempDir(), "pid")
	if err := syscall.Mkfifo(fifo, fifoMode); err != nil {
		t.Fatal(err)
	}
	p, err := (ExecRunner{}).Start(Cmd{Name: "sh", Args: []string{"-c", script, fifo}})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { syscall.Kill(-p.Pid(), syscall.SIGKILL) })
	data, err := os.ReadFile(fifo) // returns when the child has written and closed its end
	if err != nil {
		t.Fatal(err)
	}
	pid, err := strconv.Atoi(strings.TrimSpace(string(data)))
	if err != nil {
		t.Fatalf("pid %q: %v", data, err)
	}
	return p, pid
}

func TestExecRunnerStartReturnsWhileTheProcessRunsInAGroupOfItsOwn(t *testing.T) {
	linuxOnly(t)
	// the child writes its pid into the fifo, then waits on a read of it that never ends
	p, pid := startReporting(t, `echo $$ > "$0"; exec cat "$0"`)
	if pid != p.Pid() {
		t.Fatalf("the handle's pid %d is not the child's %d", p.Pid(), pid)
	}
	if err := syscall.Kill(pid, 0); err != nil {
		t.Fatalf("the started process %d is not running: %v", pid, err)
	}
	if pgid, err := syscall.Getpgid(pid); err != nil || pgid != pid {
		t.Fatalf("the process group is %d (%v), want its own, %d", pgid, err, pid)
	}
	if _, exited, err := p.Wait(0); exited || err != nil {
		t.Fatalf("a running process reads as exited (%v, %v)", exited, err)
	}
}

func TestExecRunnerProcWaitReadsTheExitCode(t *testing.T) {
	linuxOnly(t)
	p, err := (ExecRunner{}).Start(Cmd{Name: "sh", Args: []string{"-c", "exit " + strconv.Itoa(childExit)}})
	if err != nil {
		t.Fatal(err)
	}
	if exit, exited, err := p.Wait(longWait); !exited || exit != childExit || err != nil {
		t.Fatalf("exit %d exited %v err %v", exit, exited, err)
	}
	for i := 0; i < askRepeats; i++ { // a zero Wait on an exited process always says so, never the timer's "not yet"
		if exit, exited, _ := p.Wait(0); !exited || exit != childExit {
			t.Fatalf("ask %d: exit %d exited %v", i, exit, exited)
		}
	}
}

// notASignal is an os.Signal that is not a syscall.Signal.
type notASignal struct{}

func (notASignal) String() string { return "not a signal" }
func (notASignal) Signal()        {}

func TestExecRunnerProcSignalRefusesASignalThatIsNotASyscallSignal(t *testing.T) {
	linuxOnly(t)
	p, _ := startReporting(t, `echo $$ > "$0"; exec cat "$0"`)
	if err := p.Signal(notASignal{}); err == nil || !strings.Contains(err.Error(), "not a signal a process group can be sent") {
		t.Fatalf("err %v", err)
	}
}

func TestExecRunnerProcSignalReachesTheWholeGroup(t *testing.T) {
	linuxOnly(t)
	// the shell catches SIGTERM and lives on; its child sleep does not. The shell exits only when the child has ended: a signal to
	// the shell alone interrupts its first wait and leaves the second one blocked on the child, and the test times out
	p, _ := startReporting(t, `trap : TERM; sleep 1000 & c=$!; echo $c > "$0"; wait $c; wait $c; exit 0`)
	if err := p.Signal(syscall.SIGTERM); err != nil {
		t.Fatal(err)
	}
	if exit, exited, err := p.Wait(longWait); !exited || exit != 0 || err != nil {
		t.Fatalf("exit %d exited %v err %v, want the shell's own exit 0", exit, exited, err)
	}
}

func TestExecRunnerStartSendsOutputAndErrorToANewFile(t *testing.T) {
	linuxOnly(t)
	out := filepath.Join(t.TempDir(), "launcher.log")
	p, err := (ExecRunner{}).Start(Cmd{Name: "sh", Args: []string{"-c", "echo out; echo err >&2"}, Output: out})
	if err != nil {
		t.Fatal(err)
	}
	if _, exited, err := p.Wait(longWait); !exited || err != nil {
		t.Fatalf("exited %v err %v", exited, err)
	}
	if b, err := os.ReadFile(out); err != nil || string(b) != "out\nerr\n" {
		t.Fatalf("%q %v", b, err)
	}
	if _, err := (ExecRunner{}).Start(Cmd{Name: "sh", Args: []string{"-c", "exit 0"}, Output: out}); err == nil {
		t.Fatal("a second process wrote over the first one's output file")
	}
}
