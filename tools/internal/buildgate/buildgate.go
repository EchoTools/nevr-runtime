// Package buildgate is the memory gate every build and test of this repository goes through (AGENTS.md "Builds"; cmd/build-gate
// is its command line, and every compiling or testing line of the justfile runs through that command).
//
// A gated command holds one of Slots slot files under <work root>/compile-pool for as long as it runs, runs niced in the
// slice nevr-builds.slice when systemd has that slice loaded (no slice anywhere else), and gets its job count from the memory
// there is when it takes its slot. One record per run goes to <work root>/logs/slot-build.jsonl, so every build is attributable.
//
// Nothing in the package reads the machine directly: everything it asks of the machine goes through Host, so a test supplies a
// machine of its own (memory, slots, a clock, the cgroup and lock tables) and the decisions are checked with no real slice, no
// real sleep and no real build.
package buildgate

import (
	"encoding/json"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

const (
	// Slots is how many builds run at once. The limit that matters is memory, and a build tree is the unit of it: with 4,
	// small commands (go, test-map) stop queueing behind long compiles (the queue measured 19 commands for 2 slots while the
	// CPU was 80% idle).
	Slots = 4
	// MemPerJobMiB is what one compile job is sized at: the measured cc1plus resident set, average 444 MiB and maximum 766
	// MiB over a build, rounded to a figure that keeps the average build inside it.
	MemPerJobMiB = 512
	// ReserveMiB is kept out of the headroom before it is divided into jobs.
	ReserveMiB = 512
	// FamilyFloorMiB is the memory of the machine that a build never takes: MemAvailable minus this is what the machine can
	// give (the agents that share the machine run in what is left).
	FamilyFloorMiB = 4096
	// WaitMaxSeconds is how long a light command waits for the memory for one job before it runs anyway: nothing blocks.
	WaitMaxSeconds = 1800
	// MinUsefulJobs is the fewest jobs a heavy command is started with. A ninja's -j cannot be raised once it runs, so a
	// build that took its slot in a memory shortage and got 1 job held the slot for 51 minutes at `ninja -j 1` while 14
	// commands queued behind it (measured, a full build of a quick check). The gate waits for the room instead.
	MinUsefulJobs = 4
	// MemWaitMaxSeconds is how long a heavy command waits for the room for MinUsefulJobs before it starts with the jobs it
	// has, and says so: nothing blocks for ever.
	MemWaitMaxSeconds = 600
	// MemPollSeconds is the step of the wait for memory.
	MemPollSeconds = 5
	// WaitLogEverySeconds is how often the wait for memory says it is waiting.
	WaitLogEverySeconds = 60
	// SlotPoll is how long a build waits before it tries the slots again.
	SlotPoll = 5 * time.Second
	// SliceName is the systemd slice a build runs in when systemd has it loaded: its MemoryMax and zero swap make an
	// out-of-memory kill take a build, never an agent.
	SliceName = "nevr-builds.slice"
	// Niceness is the nice(1) value of every gated command, so a build never starves the agents' own work.
	Niceness = 10
	// LightJobs is the job count of a light command, which compiles nothing heavy.
	LightJobs = 2
	// JobShareDivisor takes half of the headroom a build sees when it gets its slot, so the next build still fits (the slice
	// and MemAvailable already count the builds running).
	JobShareDivisor = 2
	// BytesPerMiB turns a cgroup's bytes into MiB.
	BytesPerMiB = 1 << 20
	// KiBPerMiB turns /proc/meminfo's kB into MiB.
	KiBPerMiB = 1 << 10
	// MaxAncestors bounds the walk up the process tree; a real chain is a handful deep.
	MaxAncestors = 64
	// ExitUsage is the exit code of a bad command line (EX_USAGE).
	ExitUsage = 64
	// ExitNoWorkRoot is the exit code of a gate that cannot name the work root (EX_CONFIG).
	ExitNoWorkRoot = 78
	// ExitNotStarted is the exit code of a command that could not be started.
	ExitNotStarted = 127
	// ExitSignalBase is added to a signal's number for the exit code of a command a signal ended.
	ExitSignalBase = 128

	// PoolDir is the slot files' directory, under the work root.
	PoolDir = "compile-pool"
	// LogRel is the record file, under the work root.
	LogRel = "logs/slot-build.jsonl"
	// SlotFilePrefix is the name of a slot file before its number.
	SlotFilePrefix = "slot."
	// TimeLayout is the record's timestamp: UTC, to the second.
	TimeLayout = "2006-01-02T15:04:05Z"
	// Tool is the program's name: the prefix of its lines.
	Tool = "build-gate"
	// cgroupFields is the field count of a /proc/<pid>/cgroup line: hierarchy id, controllers, path.
	cgroupFields = 3
	decimal      = 10
	wordBits     = 64
	// unreadableHeadroomMiB is the headroom the gate reports when it cannot read the machine's memory: the room for MinUsefulJobs.
	unreadableHeadroomMiB = ReserveMiB + MinUsefulJobs*MemPerJobMiB*JobShareDivisor
	// UnitPrefix starts the name of every scope the gate starts.
	UnitPrefix = "nevr-build-"
	// LightSlot is the slot number the record of a light command carries.
	LightSlot = 0
)

// Lock is a held slot; Release lets it go.
type Lock interface{ Release() }

// Host is what the gate asks of the machine. The real one is in host_linux.go; a test writes its own.
type Host interface {
	// OnlineCPUs is the number of cores online (not nproc, which a seat's cpuset can lower to a fraction of the machine).
	OnlineCPUs() int
	// MemAvailableMiB is MemAvailable of /proc/meminfo, in MiB.
	MemAvailableMiB() (int64, error)
	// SliceLoaded says whether systemd has SliceName loaded for the user.
	SliceLoaded() bool
	// SliceMemory is what the slice limits builds to and what it holds now.
	SliceMemory() SliceReading
	// CgroupText is /proc/self/cgroup.
	CgroupText() string
	// LocksText is /proc/locks.
	LocksText() string
	// FileInode is the inode of the file at path.
	FileInode(path string) (uint64, error)
	// Ancestors is this process's parent, its parent's parent, and so on up to the first process.
	Ancestors() []int
	// Pid is this process's id.
	Pid() int
	// ListDir is the names of the entries of the directory at path; a directory that does not exist has none.
	ListDir(path string) ([]string, error)
	// Remove deletes the file at path; a file that is not there is no error.
	Remove(path string) error
	// ReadFile is the contents of the file at path.
	ReadFile(path string) ([]byte, error)
	// MakeDir makes the directory at path and its parents.
	MakeDir(path string) error
	// TryLock takes the exclusive lock of the file at path (creating it) without waiting; it returns a nil Lock and a nil error
	// when another holder has it.
	TryLock(path string) (Lock, error)
	// Sleep waits for d.
	Sleep(d time.Duration)
	// Now is the time.
	Now() time.Time
	// UnitName is a systemd unit name no other call has returned, in this process or another: the scope of a gated command is
	// started under it. Without one, systemd names the scope from the caller's pid, and two gates started from one process
	// tree ask for the same name (#2843).
	UnitName() string
	// Who is the user's name, and Cwd the working directory, for the record.
	Who() string
	Cwd() string
	// AppendLine appends line to the file at path, making its directory.
	AppendLine(path string, line []byte) error
	// Run starts argv with the process's own environment and the extra variables KEY=VALUE, passes SIGINT, SIGTERM and SIGHUP to
	// it, waits, and returns its exit code (128 plus the signal that ended it) and what was measured of it. unit is the systemd
	// scope argv starts the command in ("" for none): while the command runs, the host reads the scope's memory, which it cannot
	// do once the command has ended and systemd has removed the scope.
	Run(argv []string, extraEnv []string, unit string) RunResult
}

// RunResult is how a command ended.
type RunResult struct {
	// Code is the command's exit code.
	Code int
	// PeakMiB is the highest memory the command's scope held (memory.peak, page cache included) and AnonPeakMiB the highest anonymous
	// memory any reading of it found, both NotMeasured when nothing could be read.
	PeakMiB, AnonPeakMiB int64
	// Progress is what the host counted in the command's output: the edges ninja ran and the objects it compiled.
	Progress Progress
}

// SliceReading is a reading of the build slice's memory.
type SliceReading struct {
	// Limited is false when the slice has no limit the gate can use, or its use could not be read: the machine's memory alone decides.
	Limited bool
	// LimitBytes is the lower of the slice's memory.high and memory.max that are set (the kernel throttles a cgroup that holds more
	// than memory.high, long before memory.max), CurrentBytes its memory.current, and LimitFrom the knob LimitBytes came from.
	LimitBytes, CurrentBytes int64
	LimitFrom                string
	// InactiveFileBytes is the inactive_file of the slice's memory.stat, and InactiveKnown says it was read. Use is what the gate
	// counts as the slice's use.
	InactiveFileBytes int64
	InactiveKnown     bool
}

// Use is the slice's use as the gate counts it: its working set, memory.current less the inactive file cache (the standard
// working-set measure of a cgroup v2, as kubelet and cAdvisor take it). The kernel reclaims inactive file cache first, so it is
// not use: an idle slice that holds only page cache from earlier builds has all of its limit free. Active file cache (the headers
// and ccache objects read lately) stays counted, so a busy slice is still measured conservatively. Without inactive_file the use is
// memory.current, and it is never below 0.
func (s SliceReading) Use() int64 {
	if !s.InactiveKnown {
		return s.CurrentBytes
	}
	return max(s.CurrentBytes-s.InactiveFileBytes, 0)
}

// Options are the parts of a run that the command line and the environment decide.
type Options struct {
	WorkRoot string
	// Getenv reads the caller's environment (nil: os.Getenv). The gate gives a command the shared cache directory only when it is unset.
	Getenv func(string) string
	// Debug writes the one line a nested pass-through writes.
	Debug  bool
	Stderr io.Writer
}

// Record is one line of the run log. The keys and their order are the ones of the script this tool replaced.
type Record struct {
	Ts             string `json:"ts"`
	Who            string `json:"who"`
	Cwd            string `json:"cwd"`
	Slot           int    `json:"slot"`
	Jobs           int    `json:"jobs"`
	MemHeadroomMiB int64  `json:"mem_headroom_mib"`
	WaitedS        int    `json:"waited_s"`
	SlotWaitS      int    `json:"slot_wait_s"`
	Cmd            string `json:"cmd"`
	// The slice's figures behind MemHeadroomMiB, when the slice was read: its use, its limit and the knob the limit is. A run with
	// no slice (or one the gate could not read) has none of the three.
	SliceCurrentMiB *int64 `json:"slice_current_mib,omitempty"`
	SliceLimitMiB   *int64 `json:"slice_limit_mib,omitempty"`
	SliceLimitFrom  string `json:"slice_limit_from,omitempty"`
	// SliceInactiveFileMiB is the inactive file cache the gate did not count (absent when memory.stat could not be read), and
	// SliceUseMiB the use it did count: memory.current less that cache.
	SliceInactiveFileMiB *int64 `json:"slice_inactive_file_mib,omitempty"`
	SliceUseMiB          *int64 `json:"slice_use_mib,omitempty"`
}

// withSlice puts the slice's figures on the record.
func (r *Record) withSlice(sl SliceReading) {
	r.SliceCurrentMiB, r.SliceLimitMiB, r.SliceLimitFrom = nil, nil, ""
	r.SliceInactiveFileMiB, r.SliceUseMiB = nil, nil
	if !sl.Limited {
		return
	}
	cur, limit, use := sl.CurrentBytes/BytesPerMiB, sl.LimitBytes/BytesPerMiB, sl.Use()/BytesPerMiB
	r.SliceCurrentMiB, r.SliceLimitMiB, r.SliceLimitFrom, r.SliceUseMiB = &cur, &limit, sl.LimitFrom, &use
	if sl.InactiveKnown {
		inactive := sl.InactiveFileBytes / BytesPerMiB
		r.SliceInactiveFileMiB = &inactive
	}
}

// Headroom is the memory a build can still use, in MiB: the smaller of the slice's room (its MemoryMax less what it holds)
// and the machine's MemAvailable less the floor kept for everything else. sliceLoaded false (no slice) leaves only the second.
func Headroom(memAvailableMiB int64, sliceLoaded bool, sliceMax, sliceCurrent int64, sliceLimited bool) int64 {
	room := memAvailableMiB - FamilyFloorMiB
	if sliceLoaded && sliceLimited {
		if s := (sliceMax - sliceCurrent) / BytesPerMiB; s < room {
			room = s
		}
	}
	return room
}

// JobsFor is the job count of a build that holds a slot: half the headroom's jobs (the next build still fits), at least 1 and
// at most cap, the build's share of the cores.
func JobsFor(headroomMiB int64, jobCap int) int {
	j := int((headroomMiB - ReserveMiB) / MemPerJobMiB / JobShareDivisor)
	if j > jobCap {
		j = jobCap
	}
	if j < 1 {
		j = 1
	}
	return j
}

// JobCap is a build's share of the cores: all of them twice over, split between the slots (a build is not CPU-bound all the
// time), at least 1.
func JobCap(cpus int) int {
	c := cpus * JobShareDivisor / Slots
	if c < 1 {
		c = 1
	}
	return c
}

// IsLight says whether argv is a light command: one that compiles nothing heavy and so takes no slot. They are the commit
// check and the test map's writer, which waited up to 213 s behind full builds. Only the leading words of the command count:
// the program itself (`build/go-tools/commit-evidence`, `build/go-tools/test-map`), `just test-map`, or `go [-C dir] run
// ./cmd/commit-evidence` (or ./cmd/test-map). A name further along (`go test ./cmd/test-map`, which compiles) is a heavy command.
func IsLight(argv []string) bool {
	if len(argv) == 0 {
		return false
	}
	light := map[string]bool{"commit-evidence": true, "test-map": true}
	words := argv[1:]
	switch filepath.Base(argv[0]) {
	case "just":
		for _, a := range words {
			if strings.HasPrefix(a, "-") {
				continue
			}
			return light[a]
		}
		return false
	case "go":
		for len(words) > 0 && strings.HasPrefix(words[0], "-") {
			skip := 1
			if words[0] == "-C" {
				skip = 2 // the directory is the flag's value
			}
			if len(words) < skip {
				return false
			}
			words = words[skip:]
		}
		const goRunWords = 2 // `run` and the package
		if len(words) < goRunWords || words[0] != "run" {
			return false
		}
		pkg := words[1]
		return strings.HasPrefix(strings.TrimPrefix(pkg, "./"), "cmd/") && light[filepath.Base(pkg)]
	}
	return light[filepath.Base(argv[0])]
}

// InSlice says whether the cgroup file (/proc/self/cgroup) puts the process inside the slice: a command the gate started is
// in a scope under it, so a gate that finds itself there was started by a gated command and must not take a slot of its own.
func InSlice(cgroupText, slice string) bool {
	for _, line := range strings.Split(cgroupText, "\n") {
		// hierarchy-ID:controller-list:path; the path is after the second colon and may hold colons.
		parts := strings.SplitN(line, ":", cgroupFields)
		if len(parts) < cgroupFields {
			continue
		}
		for _, element := range strings.Split(parts[cgroupFields-1], "/") {
			if element == slice {
				return true
			}
		}
	}
	return false
}

// LockHolders returns the pid of every flock in the lock table (/proc/locks) held on a file whose inode is in inodes. A line is
// `<n>: FLOCK  ADVISORY  WRITE <pid> <major>:<minor>:<inode> <start> <end>`; the device is not compared, because a btrfs
// subvolume reports another device in stat than the superblock's in the table.
func LockHolders(locksText string, inodes map[uint64]bool) []int {
	var pids []int
	for _, line := range strings.Split(locksText, "\n") {
		f := strings.Fields(line)
		const (
			kindField  = 1
			pidField   = 4
			inodeField = 5
			fieldCount = 6
		)
		if len(f) < fieldCount || f[kindField] != "FLOCK" {
			continue
		}
		pid, err := strconv.Atoi(f[pidField])
		if err != nil {
			continue
		}
		id := strings.Split(f[inodeField], ":")
		ino, err := strconv.ParseUint(id[len(id)-1], decimal, wordBits)
		if err != nil || !inodes[ino] {
			continue
		}
		pids = append(pids, pid)
	}
	return pids
}

// HeldByAncestor says whether any holder is in the chain of ancestors: a gated command's own children are inside its slot, and a
// sibling that holds another slot is not an ancestor, so its lock does not count.
func HeldByAncestor(holders, ancestors []int) bool {
	for _, h := range holders {
		for _, a := range ancestors {
			if h == a {
				return true
			}
		}
	}
	return false
}

// sliceMemo asks systemd whether the slice is loaded once per run: every use of the answer (the nesting check, the memory
// headroom, the command's wrapper) would otherwise start systemctl again.
type sliceMemo struct {
	Host
	asked, loaded bool
}

func (m *sliceMemo) SliceLoaded() bool {
	if !m.asked {
		m.asked, m.loaded = true, m.Host.SliceLoaded()
	}
	return m.loaded
}

func slotPath(workRoot string, n int) string {
	return filepath.Join(workRoot, PoolDir, SlotFilePrefix+strconv.Itoa(n))
}

// nested says whether this gate was started by a gated command, and why: the process is inside the slice, or an ancestor holds
// one of the slot locks. No marker in the environment is read: both facts are what the process tree already is.
func nested(h Host, workRoot string) (bool, string) {
	if h.SliceLoaded() && InSlice(h.CgroupText(), SliceName) {
		return true, "in_slice"
	}
	inodes := map[uint64]bool{}
	for i := 1; i <= Slots; i++ {
		if ino, err := h.FileInode(slotPath(workRoot, i)); err == nil {
			inodes[ino] = true
		}
	}
	if len(inodes) > 0 && HeldByAncestor(LockHolders(h.LocksText(), inodes), h.Ancestors()) {
		return true, "ancestor_holds_slot"
	}
	return false, ""
}

// writeRecord appends one line (a Record) to the run log; a failure is a warning, never a different exit code.
func writeRecord(h Host, opts Options, rec any) {
	path := filepath.Join(opts.WorkRoot, LogRel)
	line, err := json.Marshal(rec)
	if err == nil {
		err = h.AppendLine(path, append(line, '\n'))
	}
	if err != nil {
		fmt.Fprintf(opts.Stderr, "%s: WARN cannot write %s: %v\n", Tool, path, err)
	}
}

// Run gates argv: it returns the command's exit code, or a code of its own when the command cannot be started.
func Run(h Host, opts Options, argv []string) int {
	if len(argv) == 0 {
		fmt.Fprintf(opts.Stderr, "%s: usage: %s [-debug] [-work-root <dir>] [--] <command> [args...]\n", Tool, Tool)
		return ExitUsage
	}
	h = &sliceMemo{Host: h}
	if is, why := nested(h, opts.WorkRoot); is {
		if opts.Debug {
			fmt.Fprintf(opts.Stderr, "%s: debug; nested pass-through reason=%s cmd=%q\n", Tool, why, strings.Join(argv, " "))
		}
		return h.Run(argv, nil, "").Code
	}
	cpus := h.OnlineCPUs()
	if cpus < 1 {
		cpus = 1
	}
	jobCap := JobCap(cpus)
	light := IsLight(argv)

	// The wait for memory: a command starts when the resources are there. A light command needs the room for one job; a
	// heavy one the room for MinUsefulJobs (or for all the jobs its core share allows, when that is fewer). After the bound
	// it starts with what it has: nothing blocks.
	need, bound := minJobs(jobCap), MemWaitMaxSeconds
	if light {
		need, bound = 1, WaitMaxSeconds
	}
	waited := 0
	// A heavy command takes its place in the queue when it begins to wait, and takes a freed slot only when no live waiter arrived
	// before it. The place is kept through the memory wait too: the wait for memory is waiting.
	var ticket *queue
	if !light {
		ticket = joinQueue(h, opts.WorkRoot, opts.Stderr)
		defer ticket.Leave()
	}
	read := waitForMemory(h, opts, jobCap, need, bound, &waited, light)

	t0, waitedBefore := h.Now(), waited
	rec := Record{Who: h.Who(), Cwd: h.Cwd(), Cmd: strings.Join(argv, " ")}
	if light {
		rec.Ts, rec.WaitedS = h.Now().UTC().Format(TimeLayout), waited
		rec.Slot, rec.Jobs, rec.MemHeadroomMiB = LightSlot, LightJobs, read.head
		rec.withSlice(read.slice)
		return runRecorded(h, opts, rec, argv, jobEnv(LightJobs, false), true)
	}
acquire:
	for {
		if !ticket.First() {
			h.Sleep(SlotPoll)
			continue
		}
		for i := 1; i <= Slots; i++ {
			lock, err := h.TryLock(slotPath(opts.WorkRoot, i))
			if err != nil {
				fmt.Fprintf(opts.Stderr, "%s: FAIL slot file %s: %v\n", Tool, slotPath(opts.WorkRoot, i), err)
				return ExitNotStarted
			}
			if lock == nil {
				continue
			}
			// The jobs are fixed when the slot is taken, from the memory then: a build that waited for a slot may find the
			// room gone. Short of the minimum, with wait left, it gives the slot back and waits for the room again.
			read = headroom(h)
			jobs := JobsFor(read.head, jobCap)
			if jobs < need && waited < bound {
				lock.Release()
				read = waitForMemory(h, opts, jobCap, need, bound, &waited, false)
				continue acquire // the wait took time: try the slots from the first again, with no poll first
			}
			defer lock.Release()
			ticket.Leave() // the slot is the place now
			rec.Ts, rec.WaitedS = h.Now().UTC().Format(TimeLayout), waited
			rec.Slot, rec.Jobs, rec.MemHeadroomMiB = i, jobs, read.head
			rec.withSlice(read.slice)
			rec.SlotWaitS = int(h.Now().Sub(t0)/time.Second) - (waited - waitedBefore)
			if jobs < need {
				fmt.Fprintf(opts.Stderr, "%s: WARN memory headroom %d MiB after %ds; starting with %d job(s), under the %d it wants: the room did not come\n", Tool, read.head, waited, jobs, need)
			}
			return runRecorded(h, opts, rec, argv, jobEnv(jobs, true), false)
		}
		h.Sleep(SlotPoll)
	}
}

// millisPerSecond converts a record's duration to the whole seconds of duration_s.
const millisPerSecond = 1000

// runRecorded runs argv (in the slice's scope when the slice is loaded) and leaves its one record, when the command ends. ccache
// writes the command's stats to a file of its own (StatsEnv), which is read here and removed.
func runRecorded(h Host, opts Options, start Record, argv, env []string, light bool) int {
	line, unit := wrap(h, argv)
	env = append(append([]string(nil), env...), cacheEnv(opts)...)
	stats := statsPath(opts.WorkRoot, h.Pid(), h.Now())
	if err := h.MakeDir(filepath.Dir(stats)); err != nil {
		fmt.Fprintf(opts.Stderr, "%s: WARN cannot make %s: %v; this build's ccache counts are not recorded\n", Tool, filepath.Dir(stats), err)
		stats = ""
	}
	if stats != "" {
		env = append(append([]string(nil), env...), StatsEnv+"="+stats)
	}
	startTs := start.Ts
	began := h.Now()
	res := h.Run(line, env, unit)
	ended := h.Now()
	hits, misses := 0, 0
	if stats != "" {
		if data, err := h.ReadFile(stats); err == nil {
			hits, misses = CcacheCounts(data)
		}
		_ = h.Remove(stats)
	}
	start.Ts = ended.UTC().Format(TimeLayout)
	ms := ended.Sub(began).Milliseconds()
	rec := BuildRecord{Record: start, Event: BuildEvent, StartTs: startTs, Preset: PresetOf(argv), Light: light, Exit: res.Code,
		DurationMs: ms, DurationS: int(ms / millisPerSecond), EdgesRun: res.Progress.EdgesRun, ObjectsCompiled: res.Progress.ObjectsCompiled,
		CcacheHits: hits, CcacheMisses: misses}
	if res.PeakMiB != NotMeasured {
		rec.PeakMiB = &res.PeakMiB
	}
	if res.AnonPeakMiB != NotMeasured {
		rec.AnonPeakMiB = &res.AnonPeakMiB
	}
	writeRecord(h, opts, rec)
	return res.Code
}

// minJobs is the fewest jobs a heavy command waits for: MinUsefulJobs, or the core share when that is less.
func minJobs(jobCap int) int {
	if jobCap < MinUsefulJobs {
		return jobCap
	}
	return MinUsefulJobs
}

// waitForMemory sleeps until the headroom gives the command need jobs (a light command: room for one), or until *waited reaches
// bound seconds; it adds each wait to *waited and returns the reading it last took.
func waitForMemory(h Host, opts Options, jobCap, need, bound int, waited *int, light bool) reading {
	for {
		read := headroom(h)
		head := read.head
		enough := JobsFor(head, jobCap) >= need
		if light {
			enough = (head-ReserveMiB)/MemPerJobMiB >= 1
		}
		if enough {
			return read
		}
		if *waited >= bound {
			if light {
				fmt.Fprintf(opts.Stderr, "%s: WARN memory headroom %d MiB after %ds; running with 1 job\n", Tool, head, *waited)
			}
			return read
		}
		if *waited%WaitLogEverySeconds == 0 {
			fmt.Fprintf(opts.Stderr, "%s: waiting for memory: headroom %d MiB, need %d for %d job(s)\n", Tool, head, ReserveMiB+need*MemPerJobMiB*JobShareDivisor, need)
		}
		h.Sleep(MemPollSeconds * time.Second)
		*waited += MemPollSeconds
	}
}

// reading is the headroom the gate computed and the slice reading it came from.
type reading struct {
	head  int64
	slice SliceReading
}

func headroom(h Host) reading {
	avail, err := h.MemAvailableMiB()
	if err != nil {
		// No reading of the machine: report the room for a heavy command's minimum, so the gate never blocks on a missing /proc.
		return reading{head: unreadableHeadroomMiB}
	}
	var sl SliceReading
	if h.SliceLoaded() {
		sl = h.SliceMemory()
	}
	return reading{head: Headroom(avail, sl.Limited, sl.LimitBytes, sl.Use(), sl.Limited), slice: sl}
}

// CacheDirEnv names ccache's cache directory. The gate gives every command the shared one, <work root>/ccache, when its caller
// named none, so a gated build never uses ccache's private default (the cache under the user's home).
const CacheDirEnv = "CCACHE_DIR"

// CacheSubdir is the shared cache's directory under the work root.
const CacheSubdir = "ccache"

// cacheEnv is the cache directory variable the gate adds to a command, or none when the caller named a cache.
func cacheEnv(opts Options) []string {
	getenv := opts.Getenv
	if getenv == nil {
		getenv = os.Getenv
	}
	if getenv(CacheDirEnv) != "" {
		return nil
	}
	return []string{CacheDirEnv + "=" + filepath.Join(opts.WorkRoot, CacheSubdir)}
}

// jobEnv is the job count a command gets, in every variable the build tools read; a light command gets only the two of Go.
func jobEnv(jobs int, full bool) []string {
	n := strconv.Itoa(jobs)
	env := []string{"GOMAXPROCS=" + n, "GOFLAGS=-p=" + n}
	if full {
		env = append(env, "CMAKE_BUILD_PARALLEL_LEVEL="+n, "VCPKG_MAX_CONCURRENCY="+n)
	}
	return env
}

// wrap is the command line that runs argv niced, in the slice when systemd has it loaded, and the unit name of the scope it starts
// ("" when there is none).
func wrap(h Host, argv []string) ([]string, string) {
	out := []string{"nice", "-n", strconv.Itoa(Niceness)}
	unit := ""
	if h.SliceLoaded() {
		unit = h.UnitName()
		out = append([]string{"systemd-run", "--user", "--scope", "--unit=" + unit, "--slice=" + SliceName, "-q"}, out...)
	}
	return append(out, argv...), unit
}
