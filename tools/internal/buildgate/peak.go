package buildgate

import (
	"fmt"
	"strconv"
	"strings"
)

const (
	// NotMeasured is the peak of a run nothing measured (no scope, or the scope was gone before it was read).
	NotMeasured = -1
	// BuildEvent is the `event` of the one record a gated command leaves when it ends (record.go).
	BuildEvent = "build"
	// ScopeSuffix ends the cgroup directory name of a scope.
	ScopeSuffix = ".scope"
	// peakFile is the file of a cgroup that holds its high-water memory (statFile, in slice.go, holds its memory breakdown).
	peakFile = "memory.peak"
	// anonKey is the line of memory.stat that holds the anonymous memory (the resident set that is not file cache).
	anonKey = "anon"
	// unifiedPrefix starts the line of /proc/<pid>/cgroup that names the cgroup of the unified hierarchy.
	unifiedPrefix = "0::"
)

// Sample is what one reading of a scope found, in MiB; NotMeasured for a figure that could not be read.
type Sample struct {
	// PeakMiB is the scope's memory.peak: its high-water mark of memory, page cache included.
	PeakMiB int64
	// AnonMiB is the scope's anonymous memory at this instant (memory.stat), which the poll keeps the maximum of.
	AnonMiB int64
}

// Max is the higher of each figure of the two samples; a figure only one of them could read is that one's.
func (s Sample) Max(o Sample) Sample {
	return Sample{PeakMiB: max(s.PeakMiB, o.PeakMiB), AnonMiB: max(s.AnonMiB, o.AnonMiB)}
}

// ScopeDir is the cgroup directory (as /proc/<pid>/cgroup names it, from the root of the hierarchy) of the scope called unit, when
// the process the text belongs to is in it. A process that has not entered its scope yet, or is in another, has none.
func ScopeDir(procCgroup, unit string) (string, bool) {
	for _, line := range strings.Split(procCgroup, "\n") {
		path, ok := strings.CutPrefix(line, unifiedPrefix)
		if !ok {
			continue
		}
		if strings.HasSuffix(path, "/"+unit+ScopeSuffix) { // a cgroup path starts with "/", so the scope is never the whole of it
			return path, true
		}
	}
	return "", false
}

// ParseMiB reads a cgroup file's byte count (`320745472\n`) as MiB, rounded up so a scope that held anything is never 0.
func ParseMiB(text string) (int64, bool) {
	n, err := strconv.ParseInt(strings.TrimSpace(text), decimal, wordBits)
	if err != nil || n < 0 {
		return 0, false
	}
	return (n + BytesPerMiB - 1) / BytesPerMiB, true
}

// AnonText is the byte count of the `anon` line of a memory.stat.
func AnonText(stat string) (string, bool) {
	for _, line := range strings.Split(stat, "\n") {
		if key, value, ok := strings.Cut(line, " "); ok && key == anonKey {
			return value, true
		}
	}
	return "", false
}

// samplePeak reads the memory of the scope that the process pid is in, when it is in the scope called unit. cgroupRoot is where
// the hierarchy is mounted; read is os.ReadFile on a machine. A scope that cannot be found or read leaves NotMeasured.
func samplePeak(read func(string) ([]byte, error), cgroupRoot string, pid int, unit string) Sample {
	got := Sample{PeakMiB: NotMeasured, AnonMiB: NotMeasured}
	proc, err := read(fmt.Sprintf("/proc/%d/cgroup", pid))
	if err != nil {
		return got
	}
	dir, ok := ScopeDir(string(proc), unit)
	if !ok {
		return got
	}
	if raw, err := read(cgroupRoot + dir + "/" + peakFile); err == nil {
		if mib, ok := ParseMiB(string(raw)); ok {
			got.PeakMiB = mib
		}
	}
	if raw, err := read(cgroupRoot + dir + "/" + statFile); err == nil {
		if text, ok := AnonText(string(raw)); ok {
			if mib, ok := ParseMiB(text); ok {
				got.AnonMiB = mib
			}
		}
	}
	return got
}
