package gameharness

import (
	"errors"
	"fmt"
	"os"
	"os/exec"
	"syscall"
	"time"
)

// outputMode is the mode of a started process's output file.
const outputMode = 0o644

// ExecRunner is the Runner that starts real processes with os/exec. A child's environment is this process's, then Env, then the
// Cmd's own entries (a later entry of a name wins); Cmd.Dir is its working directory.
type ExecRunner struct {
	Env []string
}

func (r ExecRunner) command(c Cmd) *exec.Cmd {
	x := exec.Command(c.Name, c.Args...)
	x.Dir = c.Dir
	x.Env = append(append(os.Environ(), r.Env...), c.Env...)
	return x
}

// Run starts the process, waits for it and returns its exit code and its standard output and error together. A process that ran
// and exited non-zero is not an error; one that could not be started is.
func (r ExecRunner) Run(c Cmd) (int, string, error) {
	out, err := r.command(c).CombinedOutput()
	var exit *exec.ExitError
	if errors.As(err, &exit) {
		return exit.ExitCode(), string(out), nil
	}
	return 0, string(out), err
}

// Start starts the process in a process group of its own and returns once it has started. Its exit is collected in the
// background, so it leaves no zombie, and the handle's Wait reads it. With Cmd.Output set, its standard output and error go to that
// file, made new.
func (r ExecRunner) Start(c Cmd) (Proc, error) {
	x := r.command(c)
	x.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	if c.Output != "" {
		out, err := os.OpenFile(c.Output, os.O_WRONLY|os.O_CREATE|os.O_EXCL, outputMode)
		if err != nil {
			return nil, err
		}
		defer out.Close() // the child holds its own copy of the descriptor once it has started
		x.Stdout, x.Stderr = out, out
	}
	if err := x.Start(); err != nil {
		return nil, err
	}
	p := &execProc{cmd: x, done: make(chan struct{})}
	go func() {
		p.err = x.Wait()
		close(p.done)
	}()
	return p, nil
}

// execProc is a started process and the result of its Wait once it has exited.
type execProc struct {
	cmd  *exec.Cmd
	done chan struct{}
	err  error // written before done is closed
}

func (p *execProc) Pid() int { return p.cmd.Process.Pid }

// Wait returns the exit as soon as the process has exited, or exited false when d passes first.
func (p *execProc) Wait(d time.Duration) (int, bool, error) {
	select {
	case <-p.done:
		return p.result()
	default:
	}
	timer := time.NewTimer(d)
	defer timer.Stop()
	select {
	case <-p.done:
		return p.result()
	case <-timer.C:
		return 0, false, nil
	}
}

// result is the exit code (-1 for a process a signal ended); an error only when the process could not be waited for.
func (p *execProc) result() (int, bool, error) {
	var exit *exec.ExitError
	if errors.As(p.err, &exit) {
		return exit.ExitCode(), true, nil
	}
	return 0, true, p.err
}

// Signal sends sig to the process group the process leads.
func (p *execProc) Signal(sig os.Signal) error {
	s, ok := sig.(syscall.Signal)
	if !ok {
		return fmt.Errorf("%v is not a signal a process group can be sent", sig)
	}
	return syscall.Kill(-p.Pid(), s)
}
