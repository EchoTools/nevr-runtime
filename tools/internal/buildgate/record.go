package buildgate

import (
	"bytes"
	"fmt"
	"path/filepath"
	"regexp"
	"strings"
	"time"
)

// StatsEnv is the variable that makes ccache write one line for each counter update of a command to the file it names
// (ccache manual, stats_log / CCACHE_STATSLOG). The gate gives each command its own file, so a command's hits and misses
// are its own even when another build runs at the same time.
const StatsEnv = "CCACHE_STATSLOG"

// StatsDir is where those files are written, under the work root. Each file is removed when its command ends.
const StatsDir = "logs/ccache-stats"

// BuildRecord is the one line a gated command leaves in slot-build.jsonl, written when the command ends (a command killed
// before it ends leaves no line). It embeds the Record the command started with (who, where, which slot, how many jobs,
// how long it waited, the slice's figures) and adds what the command did: its exit, its wall time, the edges ninja ran and
// the objects it compiled (read from the command's output), and the ccache hits and misses of those compiles (read from
// ccache's stats file for this command alone). The peak figures are left out when nothing measured them, never written as 0.
type BuildRecord struct {
	Record
	Event           string `json:"event"`
	StartTs         string `json:"start_ts"`
	Preset          string `json:"preset"`
	Light           bool   `json:"light"`
	Exit            int    `json:"exit"`
	DurationMs      int64  `json:"duration_ms"`
	DurationS       int    `json:"duration_s"`
	EdgesRun        int    `json:"edges_run"`
	ObjectsCompiled int    `json:"objects_compiled"`
	CcacheHits      int    `json:"ccache_hits"`
	CcacheMisses    int    `json:"ccache_misses"`
	PeakMiB         *int64 `json:"peak_mib,omitempty"`
	AnonPeakMiB     *int64 `json:"anon_peak_mib,omitempty"`
}

// Progress counts, in a command's output, the edges ninja ran and the objects it compiled. ninja prints one "[n/N] <what>"
// line for each edge it runs; a compile says "Building CXX object" or "Building C object". Progress is an io.Writer: the
// host writes the command's output through it, so the counts are read while the output still reaches the terminal.
type Progress struct {
	EdgesRun        int
	ObjectsCompiled int
	partial         []byte
}

var edgeLine = regexp.MustCompile(`^\[[0-9]+/[0-9]+\] `)

// Write counts the complete lines in b; the rest waits for its newline (or for Flush).
func (p *Progress) Write(b []byte) (int, error) {
	p.partial = append(p.partial, b...)
	for {
		i := bytes.IndexByte(p.partial, '\n')
		if i < 0 {
			return len(b), nil
		}
		p.line(string(p.partial[:i]))
		p.partial = p.partial[i+1:]
	}
}

// Flush counts a last line that had no newline.
func (p *Progress) Flush() {
	if len(p.partial) > 0 {
		p.line(string(p.partial))
		p.partial = nil
	}
}

func (p *Progress) line(s string) {
	if edgeLine.MatchString(s) {
		p.EdgesRun++
	}
	if strings.Contains(s, "Building CXX object ") || strings.Contains(s, "Building C object ") {
		p.ObjectsCompiled++
	}
}

// CcacheCounts reads a ccache stats file. A compile that hits says direct_cache_hit or preprocessed_cache_hit once; one
// that misses says cache_miss once. The other counters (the direct_cache_miss, the storage lines) are not counted here.
func CcacheCounts(stats []byte) (hits, misses int) {
	for _, l := range strings.Split(string(stats), "\n") {
		switch strings.TrimSpace(l) {
		case "direct_cache_hit", "preprocessed_cache_hit":
			hits++
		case "cache_miss":
			misses++
		}
	}
	return hits, misses
}

// PresetOf is the CMake preset a command names: the word after --preset, or the value of --preset=, else "".
func PresetOf(argv []string) string {
	for i, a := range argv {
		if a == "--preset" && i+1 < len(argv) {
			return argv[i+1]
		}
		if v, ok := strings.CutPrefix(a, "--preset="); ok {
			return v
		}
	}
	return ""
}

// statsPath is the stats file of one command: unique to the gate's process and the time the command started.
func statsPath(workRoot string, pid int, now time.Time) string {
	return filepath.Join(workRoot, StatsDir, fmt.Sprintf("%d-%d.stats", pid, now.UnixNano()))
}
