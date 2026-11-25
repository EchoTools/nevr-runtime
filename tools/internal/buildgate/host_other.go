//go:build !linux

package buildgate

import (
	"os"
	"os/exec"
)

// RunUngated runs argv with the process's own streams and returns its exit code. The memory gate reads /proc, flocks and a
// systemd slice, which only a Linux build machine has: on any other system the command runs as it is.
func RunUngated(argv []string) int {
	cmd := exec.Command(argv[0], argv[1:]...)
	cmd.Stdin, cmd.Stdout, cmd.Stderr = os.Stdin, os.Stdout, os.Stderr
	if err := cmd.Run(); err != nil {
		if ee, ok := err.(*exec.ExitError); ok {
			return ee.ExitCode()
		}
		return ExitNotStarted
	}
	return 0
}
