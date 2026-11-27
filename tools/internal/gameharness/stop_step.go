package gameharness

import (
	"bytes"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
)

// The stop step: the game the scope step started is ended before the record step copies its logs out, in the order of
// tools/scenario/run_scenario.py's teardown: the Wine server of the copy's prefix is told to end (wineserver -k), any echovr.exe of
// that prefix still there is killed (wait_for_game_exit's kill -9), then the launcher is waited for (launcher.wait(timeout=90)),
// sent SIGTERM (os.killpg) and waited for again (wait(timeout=30)). Only this copy's processes are touched: a game is this run's
// when its environment's WINEPREFIX is this copy's prefix, so another seat's game, in another copy, is never signalled. The display
// server this run started is stopped last.

// Waits and names of the stop step, from run_scenario.py's teardown.
const (
	// launcherExitWait is how long the launcher may take to exit once its game is gone (run_scenario.py: launcher.wait(timeout=90)).
	launcherExitWait = 90 * time.Second
	// termWait is how long a process group has to exit after a signal (run_scenario.py: wait(timeout=30) after SIGTERM).
	termWait = 30 * time.Second
	// stopStepName names the step in the run.
	stopStepName = "stop the game"
	// gameExe is the game's executable, as a command line names it.
	gameExe = "echovr.exe"
	// winePrefixVar is the variable whose value names the prefix a Wine process belongs to.
	winePrefixVar = "WINEPREFIX="
	// wineLoader is how a Wine loader's name begins (wine, wine64, wine64-preloader).
	wineLoader = "wine"
)

// signalNames are the names kill(1) gives the signals the stop step sends, for the record's command line.
var signalNames = map[syscall.Signal]string{syscall.SIGTERM: "TERM", syscall.SIGKILL: "KILL"}

// stopGame ends this run's game and launcher, when the launcher started, and stops the display server this run started. Each part
// runs whatever the one before it did; the step fails naming every part that could not be done.
func (r *run) stopGame() error {
	var failed []string
	note := func(err error) {
		if err != nil {
			failed = append(failed, err.Error())
		}
	}
	if r.launcher != nil {
		note(r.killWineServer())
		note(r.killGames())
		note(r.stopLauncher())
	}
	if r.display != nil {
		note(r.terminate("the display server", r.display))
	}
	if len(failed) > 0 {
		return failf("%s", strings.Join(failed, "; "))
	}
	return nil
}

// killWineServer runs wineserver -k for the copy's prefix. Its exit is recorded and is not read as a failure: the kill of this
// prefix's games that follows is what decides whether a game is left.
func (r *run) killWineServer() error {
	_, _, err := r.command(Cmd{Name: "wineserver", Args: []string{"-k"}, Env: []string{winePrefixVar + r.cfg.prefixOfCopy()}})
	if err != nil {
		return fmt.Errorf("wineserver -k could not run: %v", err)
	}
	return nil
}

// killGames sends SIGKILL to every echovr.exe whose environment holds this copy's WINEPREFIX exactly. A process whose environment
// cannot be read (another account's) is not this run's, and one that is gone by the kill (ESRCH) needed none.
func (r *run) killGames() error {
	pids, err := gamesOfPrefix(r.cfg.ProcRoot, r.cfg.prefixOfCopy())
	if err != nil {
		return fmt.Errorf("listing this copy's games: %v", err)
	}
	for _, pid := range pids {
		err := r.send(fmt.Sprintf("kill -%s %d", signalNames[syscall.SIGKILL], pid), func() error {
			if err := r.cfg.Kill(pid, syscall.SIGKILL); err != nil && !errors.Is(err, syscall.ESRCH) {
				return err
			}
			return nil
		})
		if err != nil {
			return fmt.Errorf("killing this copy's game %d: %v", pid, err)
		}
	}
	return nil
}

// gamesOfPrefix lists the pids under root (a /proc) whose command line is the game (gameArgv) and whose environment holds
// WINEPREFIX=prefix exactly.
func gamesOfPrefix(root, prefix string) ([]int, error) {
	entries, err := os.ReadDir(root)
	if err != nil {
		return nil, err
	}
	want := []byte(winePrefixVar + prefix)
	var pids []int
	for _, e := range entries {
		pid, err := strconv.Atoi(e.Name())
		if err != nil {
			continue // not a process
		}
		cmdline, err := os.ReadFile(filepath.Join(root, e.Name(), "cmdline"))
		if err != nil || !gameArgv(strings.Split(strings.TrimSuffix(string(cmdline), "\x00"), "\x00")) {
			continue
		}
		environ, _ := os.ReadFile(filepath.Join(root, e.Name(), "environ")) // one that cannot be read (another account's) holds no entry
		for _, v := range bytes.Split(environ, []byte{0}) {
			if bytes.Equal(v, want) {
				pids = append(pids, pid)
				break
			}
		}
	}
	return pids, nil
}

// gameArgv is run_scenario.py is_game_process: argv[0] is echovr.exe, or argv[0] is a Wine loader and argv[1] is echovr.exe, each
// word's last element split on / or \.
func gameArgv(argv []string) bool {
	name := func(word string) string { return word[strings.LastIndexAny(word, `/\`)+1:] }
	if len(argv) == 0 {
		return false
	}
	if name(argv[0]) == gameExe {
		return true
	}
	return len(argv) > 1 && strings.HasPrefix(name(argv[0]), wineLoader) && name(argv[1]) == gameExe
}

// stopLauncher waits for the launcher to exit, which it does once its game is gone; one that outlives the wait is terminated. A
// launcher that exited by itself with a non-zero code failed its run (launch-client.sh: a login that never came, a lock another run
// holds).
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

// signal sends sig to a process's group. A group that is gone (ESRCH) because the process exited between the last wait and the
// signal had nothing left to signal: the signal counts as delivered when Wait says the process has exited.
func (r *run) signal(p Proc, sig syscall.Signal) error {
	return r.send(fmt.Sprintf("kill -%s -%d", signalNames[sig], p.Pid()), func() error {
		err := p.Signal(sig)
		if errors.Is(err, syscall.ESRCH) {
			if _, exited, werr := p.Wait(0); werr == nil && exited {
				return nil
			}
		}
		return err
	})
}

// send runs one kill and records it on the step and in the run record. The kill is made even when its record cannot be written: a
// game left running is worse than an unrecorded kill, and the failed record already makes the run red.
func (r *run) send(line string, kill func() error) error {
	r.cur.Commands = append(r.cur.Commands, line)
	r.emit(Event{Step: r.cur.Name, Phase: PhaseStart, Command: line})
	err := kill()
	e := Event{Step: r.cur.Name, Phase: PhaseEnd, Command: line, Detail: "sent"}
	if err != nil {
		e.Detail, e.Err = "", err.Error()
	}
	r.emit(e)
	return err
}
