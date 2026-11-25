package buildgate

import (
	"strconv"
	"strings"
)

const (
	// CgroupRoot is where the unified cgroup hierarchy is mounted.
	CgroupRoot = "/sys/fs/cgroup"
	// The systemd properties of the slice the gate reads. systemd reports a limit it was not given as "infinity".
	slicePropHigh  = "MemoryHigh"
	slicePropMax   = "MemoryMax"
	slicePropGroup = "ControlGroup"
	// The cgroup files of the slice: what it and everything under it holds now, and its two limits (the kernel writes "max" for a
	// limit that is not set).
	currentFile = "memory.current"
	highFile    = "memory.high"
	maxFile     = "memory.max"
)

// sliceShowArgs are the arguments of the one systemctl call that reads the slice's properties.
func sliceShowArgs() []string {
	return []string{"--user", "show", SliceName, "-p", slicePropHigh, "-p", slicePropMax, "-p", slicePropGroup}
}

// sliceDir is the directory of the cgroup systemd names (`/user.slice/.../nevr.slice/nevr-builds.slice`), under the cgroup root.
// Nothing is guessed: the path is the one systemd reports for the slice, and one that is not an absolute path without `.` or `..`
// elements is refused.
func sliceDir(controlGroup string) (string, bool) {
	if !strings.HasPrefix(controlGroup, "/") {
		return "", false
	}
	for _, element := range strings.Split(controlGroup, "/") {
		if element == "." || element == ".." {
			return "", false
		}
	}
	return CgroupRoot + controlGroup, true
}

// parseLimit reads a limit (`12884901888`) and says whether one is set: "max" and "infinity" are not, nor is a number that is not
// above 0 or is not a number.
func parseLimit(text string) (int64, bool) {
	n, err := strconv.ParseInt(strings.TrimSpace(text), decimal, wordBits)
	if err != nil || n <= 0 {
		return 0, false
	}
	return n, true
}

// sliceReadingFrom is the slice's use and limit from `systemctl --user show` output that carries MemoryHigh, MemoryMax and
// ControlGroup, and a reader of files. The use is memory.current of the cgroup directory systemd names. The limit is the lower of
// memory.high and memory.max that are set: the kernel throttles every task of a cgroup that holds more than memory.high (they stall
// in reclaim) long before memory.max kills one, so builds are kept under the lower. The two files are the kernel's word; where one
// cannot be read the systemd property stands for it. A slice with no control group is not running (no build holds it): it holds
// nothing, and the properties give its limits. A running slice whose use cannot be read is not taken as empty: Limited is false,
// and the machine's memory alone decides.
func sliceReadingFrom(props string, read func(string) ([]byte, error)) SliceReading {
	var highText, maxText, group string
	for _, line := range strings.Split(props, "\n") {
		if key, value, ok := strings.Cut(line, "="); ok {
			switch key {
			case slicePropHigh:
				highText = value
			case slicePropMax:
				maxText = value
			case slicePropGroup:
				group = strings.TrimSpace(value)
			}
		}
	}
	var current int64
	if group != "" {
		dir, ok := sliceDir(group)
		if !ok {
			return SliceReading{}
		}
		raw, err := read(dir + "/" + currentFile)
		if err != nil {
			return SliceReading{}
		}
		current, err = strconv.ParseInt(strings.TrimSpace(string(raw)), decimal, wordBits)
		if err != nil || current < 0 {
			return SliceReading{}
		}
		if raw, err := read(dir + "/" + highFile); err == nil {
			highText = string(raw)
		}
		if raw, err := read(dir + "/" + maxFile); err == nil {
			maxText = string(raw)
		}
	}
	high, haveHigh := parseLimit(highText)
	max, haveMax := parseLimit(maxText)
	switch {
	case haveHigh && (!haveMax || high <= max):
		return SliceReading{Limited: true, LimitBytes: high, CurrentBytes: current, LimitFrom: highFile}
	case haveMax:
		return SliceReading{Limited: true, LimitBytes: max, CurrentBytes: current, LimitFrom: maxFile}
	}
	return SliceReading{}
}
