package gameharness

import (
	"errors"
	"os"
	"os/exec"
)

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

// Start starts the process and returns once it has started; it is left running (a display server) and its exit is collected in
// the background, so it leaves no zombie.
func (r ExecRunner) Start(c Cmd) error {
	x := r.command(c)
	if err := x.Start(); err != nil {
		return err
	}
	go x.Wait() //nolint:errcheck // the process outlives the step; its exit status is not the run's
	return nil
}
