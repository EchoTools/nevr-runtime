package gameharness

import (
	"fmt"
	"strings"
	"syscall"
	"time"
)

// The stop step: the game the scope step started is ended before the record step copies its logs out, the way
// tools/scenario/run_scenario.py's teardown ends it (the launcher waited for, then its group sent SIGTERM, then SIGKILL, then
// any echovr.exe left killed), and the display server this run started is stopped.

// Waits and names of the stop step, from run_scenario.py's teardown.
const (
	// launcherExitWait is how long the launcher may take to exit by itself (run_scenario.py: self.launcher.wait(timeout=90)).
	launcherExitWait = 90 * time.Second
	// termWait is how long a process group has to exit after a signal (run_scenario.py: wait(timeout=30) after SIGTERM).
	termWait = 30 * time.Second
	// pkillNoMatch is pkill's exit when no process matched: nothing was left to kill, which is not a failure.
	pkillNoMatch = 1
	// stopStepName names the step in the run.
	stopStepName = "stop the game"
)

// signalNames are the names kill(1) gives the signals the stop step sends, for the record's command line.
var signalNames = map[syscall.Signal]string{syscall.SIGTERM: "TERM", syscall.SIGKILL: "KILL"}

// stopGame ends the launcher, kills any echovr.exe left, and stops the display server this run started. Each part runs whatever
// the one before it did; the step fails naming every part that could not be done.
func (r *run) stopGame() error {
	var failed []string
	if r.launcher != nil {
		if err := r.stopLauncher(); err != nil {
			failed = append(failed, err.Error())
		}
	}
	exit, out, err := r.command(Cmd{Name: "pkill", Args: []string{"-9", "-f", gameProcess}})
	switch {
	case err != nil:
		failed = append(failed, fmt.Sprintf("pkill could not run: %v", err))
	case exit != 0 && exit != pkillNoMatch:
		failed = append(failed, fmt.Sprintf("pkill exit %d: %s", exit, strings.TrimSpace(out)))
	}
	if r.display != nil {
		if err := r.terminate("the display server", r.display); err != nil {
			failed = append(failed, err.Error())
		}
	}
	if len(failed) > 0 {
		return failf("%s", strings.Join(failed, "; "))
	}
	return nil
}

// stopLauncher waits for the launcher to exit by itself; one that outlives the wait is terminated. A launcher that exited
// by itself with a non-zero code failed its run (launch-client.sh: a login that never came, a lock another run holds).
func (r *run) stopLauncher() error {
	exit, exited, err := r.launcher.Wait(launcherExitWait)
	if err != nil {
		return fmt.Errorf("waiting for the launcher: %v", err)
	}
	if !exited {
		return r.terminate("the launcher", r.launcher)
	}
	if exit != 0 {
		return fmt.Errorf("the launcher exit %d", exit)
	}
	return nil
}

// terminate sends the process group SIGTERM, waits termWait, then sends SIGKILL and waits termWait again.
func (r *run) terminate(what string, p Proc) error {
	for _, sig := range []syscall.Signal{syscall.SIGTERM, syscall.SIGKILL} {
		if err := r.signal(p, sig); err != nil {
			return fmt.Errorf("%s: %v", what, err)
		}
		_, exited, err := p.Wait(termWait)
		if err != nil {
			return fmt.Errorf("waiting for %s: %v", what, err)
		}
		if exited {
			return nil
		}
	}
	return fmt.Errorf("%s (pid %d) did not exit after SIGKILL", what, p.Pid())
}

// signal sends sig to a process group and records it on the step and in the run record. The signal is sent even when its record
// cannot be written: a game left running is worse than an unrecorded kill, and the failed record already makes the run red.
func (r *run) signal(p Proc, sig syscall.Signal) error {
	line := fmt.Sprintf("kill -%s -%d", signalNames[sig], p.Pid())
	r.cur.Commands = append(r.cur.Commands, line)
	r.emit(Event{Step: r.cur.Name, Phase: PhaseStart, Command: line})
	err := p.Signal(sig)
	e := Event{Step: r.cur.Name, Phase: PhaseEnd, Command: line, Detail: "sent"}
	if err != nil {
		e.Detail, e.Err = "", err.Error()
	}
	r.emit(e)
	return err
}
