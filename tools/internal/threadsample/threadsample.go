// Package threadsample reads one process's threads from /proc (read only): the facts the thread map of the game needs
// (tid, comm, creation time, per-thread CPU seconds, the cpu a thread last ran on). Source: proc_pid_stat(5), proc(5).
package threadsample

import (
	"fmt"
	"strconv"
	"strings"
)

const (
	// ClockTicksPerSecond is USER_HZ, 100 on Linux (sysconf(_SC_CLK_TCK); proc_pid_stat(5) counts in it).
	ClockTicksPerSecond = 100
	// Field numbers of /proc/<pid>/task/<tid>/stat, 1-based as proc_pid_stat(5) numbers them; the fields after the
	// ")" that closes comm start at field 3 (state).
	fieldFirstAfterComm = 3
	fieldUtime          = 14
	fieldStime          = 15
	fieldStarttime      = 22
	fieldProcessor      = 39
)

// Stat is one thread's line of /proc/<pid>/task/<tid>/stat.
type Stat struct {
	Comm      string
	State     string
	UtimeTick uint64
	StimeTick uint64
	StartTick uint64
	CPU       int
}

// ParseStat parses a stat line. comm may hold spaces and parentheses, so the fields after it start at the LAST ")".
func ParseStat(line string) (Stat, error) {
	open, closeIdx := strings.Index(line, "("), strings.LastIndex(line, ")")
	if open < 0 || closeIdx < open {
		return Stat{}, fmt.Errorf("no comm in stat line %q", line)
	}
	rest := strings.Fields(line[closeIdx+1:])
	at := func(n int) (string, error) {
		i := n - fieldFirstAfterComm
		if i < 0 || i >= len(rest) {
			return "", fmt.Errorf("stat line has no field %d", n)
		}
		return rest[i], nil
	}
	u := func(n int) (uint64, error) {
		s, err := at(n)
		if err != nil {
			return 0, err
		}
		return strconv.ParseUint(s, 10, 64)
	}
	st := Stat{Comm: line[open+1 : closeIdx]}
	var err error
	if st.State, err = at(fieldFirstAfterComm); err != nil {
		return Stat{}, err
	}
	if st.UtimeTick, err = u(fieldUtime); err != nil {
		return Stat{}, err
	}
	if st.StimeTick, err = u(fieldStime); err != nil {
		return Stat{}, err
	}
	if st.StartTick, err = u(fieldStarttime); err != nil {
		return Stat{}, err
	}
	cpu, err := u(fieldProcessor)
	if err != nil {
		return Stat{}, err
	}
	st.CPU = int(cpu)
	return st, nil
}

// CPUSeconds is utime+stime in seconds.
func (s Stat) CPUSeconds() float64 {
	return float64(s.UtimeTick+s.StimeTick) / ClockTicksPerSecond
}

// StartSeconds is the thread's creation time in seconds after boot.
func (s Stat) StartSeconds() float64 { return float64(s.StartTick) / ClockTicksPerSecond }
