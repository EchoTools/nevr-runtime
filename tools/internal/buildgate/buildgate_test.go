package buildgate

import (
	"bytes"
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"
)

const (
	testCPUs      = 32
	testAvailMiB  = 20000
	testStartUnix = 1700000000
	testSlotWaits = 3
	// maxFakeSleeps ends a test whose gate would wait for ever; the longest legitimate wait is the memory limit.
	maxFakeSleeps = WaitMaxSeconds/MemPollSeconds + Slots
	// maxFakeTries ends a test whose gate would try the slots for ever with no wait between the tries.
	maxFakeTries = 1000
)

// fakeHost is a machine of the test's own: a clock that only Sleep moves, slots held in memory, tables as text.
type fakeHost struct {
	now           time.Time
	cpus          int
	availMiB      int64
	sliceOn       bool
	sliceMax      int64
	sliceCur      int64
	sliceInactive int64
	sliceFrom     string        // the knob the fake's limit is
	sliceCurAt    map[int]int64 // sleep count -> the slice's use after that sleep
	cgroup        string
	locks         string
	inodes        map[string]uint64
	ancestors     []int
	held          map[string]bool
	sleeps        int
	tries         int
	releaseAt     map[int]string // sleep count -> slot path freed when that sleep happens
	memFreeAt     map[int]int64  // sleep count -> availMiB after that sleep
	ran           [][]string
	ranEnv        [][]string
	exit          int
	lines         map[string][]byte
	heldDuring    []string // slots held at the moment the command ran
	appendErr     error
	availErr      error
	units         int
	listErr       error
	lockErr       map[string]error  // paths whose lock cannot be asked for
	files         map[string]bool   // every file made by TryLock and not removed: the slot files and the tickets
	contents      map[string][]byte // the files the fake's command wrote (the ccache stats file) and ReadFile reads
	statsText     []byte            // what the fake command writes to the ccache stats file it is given (nil: nothing)
	progress      Progress          // what the fake command's output counts as
	mkdirErr      error
	dirs          []string
	ranUnit       []string
	runFor        time.Duration // how long the command runs on the fake clock
	peakMiB       int64         // what the machine measured of the run: NotMeasured for nothing
	anonMiB       int64
}

func newFake() *fakeHost {
	return &fakeHost{now: time.Unix(testStartUnix, 0), cpus: testCPUs, availMiB: testAvailMiB, held: map[string]bool{},
		inodes: map[string]uint64{}, files: map[string]bool{}, contents: map[string][]byte{}, sliceCurAt: map[int]int64{}, peakMiB: NotMeasured, anonMiB: NotMeasured, releaseAt: map[int]string{}, memFreeAt: map[int]int64{}, lines: map[string][]byte{}}
}

type fakeLock struct {
	h    *fakeHost
	path string
}

func (l fakeLock) Release() { delete(l.h.held, l.path) }

func (f *fakeHost) OnlineCPUs() int                 { return f.cpus }
func (f *fakeHost) MemAvailableMiB() (int64, error) { return f.availMiB, f.availErr }
func (f *fakeHost) SliceLoaded() bool               { return f.sliceOn }
func (f *fakeHost) SliceMemory() SliceReading {
	from := f.sliceFrom
	if from == "" {
		from = "memory.max"
	}
	return SliceReading{Limited: f.sliceMax > 0, LimitBytes: f.sliceMax, CurrentBytes: f.sliceCur, LimitFrom: from, InactiveFileBytes: f.sliceInactive, InactiveKnown: f.sliceInactive > 0}
}
func (f *fakeHost) CgroupText() string { return f.cgroup }
func (f *fakeHost) LocksText() string  { return f.locks }
func (f *fakeHost) FileInode(p string) (uint64, error) {
	if ino, ok := f.inodes[p]; ok {
		return ino, nil
	}
	return 0, os.ErrNotExist
}
func (f *fakeHost) Ancestors() []int { return f.ancestors }
func (f *fakeHost) TryLock(p string) (Lock, error) {
	f.tries++
	if f.tries > maxFakeTries {
		panic("the gate spins for ever: it tries the slots with no wait between")
	}
	if err := f.lockErr[p]; err != nil {
		return nil, err
	}
	if f.held[p] {
		return nil, nil
	}
	f.held[p] = true
	f.files[p] = true
	return fakeLock{f, p}, nil
}

// testPid is the pid the fake machine reports.
const testPid = 4000

func (f *fakeHost) Pid() int { return testPid }

func (f *fakeHost) ListDir(dir string) ([]string, error) {
	if f.listErr != nil {
		return nil, f.listErr
	}
	var names []string
	for p := range f.files {
		if filepath.Dir(p) == dir {
			names = append(names, filepath.Base(p))
		}
	}
	return names, nil
}

func (f *fakeHost) Remove(p string) error { delete(f.files, p); delete(f.contents, p); return nil }

// ReadFile is what the fake wrote to p, or no such file.
func (f *fakeHost) ReadFile(p string) ([]byte, error) {
	if d, ok := f.contents[p]; ok {
		return d, nil
	}
	return nil, os.ErrNotExist
}

// MakeDir records the directory the gate made.
func (f *fakeHost) MakeDir(p string) error { f.dirs = append(f.dirs, p); return f.mkdirErr }
func (f *fakeHost) Sleep(d time.Duration) {
	f.sleeps++
	if f.sleeps > maxFakeSleeps {
		panic("the gate waits for ever: a slot or the memory never came")
	}
	f.now = f.now.Add(d)
	if p, ok := f.releaseAt[f.sleeps]; ok {
		delete(f.held, p)
	}
	if m, ok := f.memFreeAt[f.sleeps]; ok {
		f.availMiB = m
	}
	if c, ok := f.sliceCurAt[f.sleeps]; ok {
		f.sliceCur = c
	}
}
func (f *fakeHost) Now() time.Time   { return f.now }
func (f *fakeHost) UnitName() string { f.units++; return UnitPrefix + "fake-" + strconv.Itoa(f.units) }
func (f *fakeHost) Who() string      { return "tester" }
func (f *fakeHost) Cwd() string      { return "/work/tree" }
func (f *fakeHost) AppendLine(p string, line []byte) error {
	if f.appendErr != nil {
		return f.appendErr
	}
	f.lines[p] = append(f.lines[p], line...)
	return nil
}
func (f *fakeHost) Run(argv, env []string, unit string) RunResult {
	f.ran = append(f.ran, argv)
	f.ranEnv = append(f.ranEnv, env)
	f.ranUnit = append(f.ranUnit, unit)
	for p := range f.held {
		f.heldDuring = append(f.heldDuring, p)
	}
	f.now = f.now.Add(f.runFor)
	for _, kv := range env {
		if p, ok := strings.CutPrefix(kv, StatsEnv+"="); ok && f.statsText != nil {
			f.contents[p] = f.statsText
		}
	}
	return RunResult{Code: f.exit, PeakMiB: f.peakMiB, AnonPeakMiB: f.anonMiB, Progress: f.progress}
}

const root = "/wr"

func opts(stderr *bytes.Buffer) Options {
	return Options{WorkRoot: root, Stderr: stderr, Getenv: func(string) string { return "" }}
}

// records are the build records of the run log: one line for each gated command, written when it ended.
func records(t *testing.T, f *fakeHost) []BuildRecord {
	t.Helper()
	var out []BuildRecord
	for _, l := range logLines(f) {
		var r BuildRecord
		if err := json.Unmarshal([]byte(l), &r); err != nil {
			t.Fatalf("record %q is not JSON: %v", l, err)
		}
		out = append(out, r)
	}
	return out
}

// logLines are the lines of the run log, one record each.
func logLines(f *fakeHost) []string {
	var out []string
	for _, l := range strings.Split(strings.TrimSpace(string(f.lines[filepath.Join(root, LogRel)])), "\n") {
		if l != "" {
			out = append(out, l)
		}
	}
	return out
}

// endRecords are the build records: a record is written when its command ends, so they are the records.
func endRecords(t *testing.T, f *fakeHost) []BuildRecord {
	t.Helper()
	return records(t, f)
}

// The acceptance: a gated stub command leaves one record with every key, in the slot it held, and runs with the job count set.
func TestRunWritesRecordWithKeysAndSlot(t *testing.T) {
	f := newFake()
	var stderr bytes.Buffer
	if code := Run(f, opts(&stderr), []string{"stubcmd", "arg"}); code != 0 {
		t.Fatalf("exit %d, stderr %s", code, stderr.String())
	}
	raw := string(f.lines[filepath.Join(root, LogRel)])
	keys := []string{`"ts":`, `"who":"tester"`, `"cwd":"/work/tree"`, `"slot":1`, `"jobs":`, `"mem_headroom_mib":`, `"waited_s":0`, `"slot_wait_s":0`, `"cmd":"stubcmd arg"`}
	pos := 0
	for _, k := range keys {
		i := strings.Index(raw[pos:], k)
		if i < 0 {
			t.Fatalf("record %q lacks %s in order", raw, k)
		}
		pos += i
	}
	r := records(t, f)[0]
	wantHead := int64(testAvailMiB - FamilyFloorMiB)
	if r.MemHeadroomMiB != wantHead {
		t.Errorf("headroom %d, want %d", r.MemHeadroomMiB, wantHead)
	}
	wantJobs := int((wantHead - ReserveMiB) / MemPerJobMiB / JobShareDivisor) // 15
	if wantJobs > testCPUs*JobShareDivisor/Slots {
		wantJobs = testCPUs * JobShareDivisor / Slots
	}
	if r.Jobs != wantJobs {
		t.Errorf("jobs %d, want %d", r.Jobs, wantJobs)
	}
	n := strconv.Itoa(wantJobs)
	env := strings.Join(f.ranEnv[0], " ")
	for _, want := range []string{"CMAKE_BUILD_PARALLEL_LEVEL=" + n, "VCPKG_MAX_CONCURRENCY=" + n, "GOMAXPROCS=" + n, "GOFLAGS=-p=" + n} {
		if !strings.Contains(env, want) {
			t.Errorf("command env %q lacks %s", env, want)
		}
	}
	if got := strings.Join(f.ran[0], " "); got != "nice -n 10 stubcmd arg" {
		t.Errorf("command line %q, want nice -n 10 stubcmd arg", got)
	}
	if len(f.heldDuring) != 1 || f.heldDuring[0] != filepath.Join(root, PoolDir, "slot.1") {
		t.Errorf("slots held while the command ran: %v", f.heldDuring)
	}
	if len(f.held) != 0 {
		t.Errorf("slots still held after the run: %v", f.held)
	}
}

// The cores bound the job count (a build gets its share of them), and a machine that reports no core counts as one.
func TestJobsAreBoundedByTheCoreShare(t *testing.T) {
	const smallCPUs = 8 // the cap is 8*2/4 = 4 jobs, under the 15 the memory would give
	f := newFake()
	f.cpus = smallCPUs
	Run(f, opts(&bytes.Buffer{}), []string{"x"})
	if got, want := records(t, f)[0].Jobs, smallCPUs*JobShareDivisor/Slots; got != want {
		t.Errorf("jobs %d, want the core share %d", got, want)
	}
	g := newFake()
	g.cpus = 0
	Run(g, opts(&bytes.Buffer{}), []string{"x"})
	if got := records(t, g)[0].Jobs; got != 1 {
		t.Errorf("no cores reported: jobs %d, want 1", got)
	}
}

// The job count is sized when the slot is taken, from the memory then, not from the memory the wait for memory saw.
func TestJobsAreSizedWhenTheSlotIsTaken(t *testing.T) {
	f := newFake()
	for i := 1; i <= Slots; i++ {
		f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
	}
	f.releaseAt[1] = filepath.Join(root, PoolDir, "slot.2")
	later := availFor(MinUsefulJobs + 1) // memory left once another build has started
	f.memFreeAt[1] = later
	Run(f, opts(&bytes.Buffer{}), []string{"x"})
	r := records(t, f)[0]
	if r.MemHeadroomMiB != later-FamilyFloorMiB || r.Jobs != MinUsefulJobs+1 || r.Slot != 2 {
		t.Errorf("record %+v: want the headroom and jobs of the moment the slot was taken", r)
	}
}

// A machine whose memory cannot be read does not block a build: the gate starts it at the minimum at once.
func TestUnreadableMemoryDoesNotBlock(t *testing.T) {
	f := newFake()
	f.availErr = os.ErrNotExist
	Run(f, opts(&bytes.Buffer{}), []string{"x"})
	if r := records(t, f)[0]; f.sleeps != 0 || r.Jobs != MinUsefulJobs {
		t.Errorf("sleeps %d record %+v", f.sleeps, r)
	}
}

func TestRunPassesExitCode(t *testing.T) {
	f := newFake()
	f.exit = 7
	if code := Run(f, opts(&bytes.Buffer{}), []string{"x"}); code != 7 {
		t.Fatalf("exit %d, want 7", code)
	}
}

func TestRunUsesTheSliceWhenLoaded(t *testing.T) {
	f := newFake()
	f.sliceOn = true
	f.sliceMax, f.sliceCur = 16<<30, 0
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if got := strings.Join(f.ran[0], " "); got != "systemd-run --user --scope --unit=nevr-build-fake-1 --slice=nevr-builds.slice -q nice -n 10 stubcmd" {
		t.Errorf("command line %q", got)
	}
}

// All 4 slot files are held: a fifth run waits, takes the slot that frees, and its record says how long it waited.
func TestFifthRunWaitsForASlot(t *testing.T) {
	f := newFake()
	for i := 1; i <= Slots; i++ {
		f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
	}
	freed := filepath.Join(root, PoolDir, "slot.3")
	f.releaseAt[testSlotWaits] = freed
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if f.sleeps != testSlotWaits {
		t.Fatalf("slept %d times, want %d", f.sleeps, testSlotWaits)
	}
	r := records(t, f)[0]
	if r.Slot != 3 {
		t.Errorf("slot %d, want the freed slot 3", r.Slot)
	}
	if want := int((testSlotWaits * SlotPoll) / time.Second); r.SlotWaitS != want {
		t.Errorf("slot_wait_s %d, want %d", r.SlotWaitS, want)
	}
	if r.WaitedS != 0 {
		t.Errorf("waited_s %d: memory was there, so the memory wait is 0", r.WaitedS)
	}
}

// A build with less than one job of memory waits for it, and runs with one job once the wait is over.
func TestMemoryWaitThenRuns(t *testing.T) {
	f := newFake()
	f.availMiB = FamilyFloorMiB + ReserveMiB // headroom: nothing for a job
	f.memFreeAt[2] = testAvailMiB
	var stderr bytes.Buffer
	Run(f, opts(&stderr), []string{"stubcmd"})
	r := records(t, f)[0]
	if want := 2 * MemPollSeconds; r.WaitedS != want {
		t.Errorf("waited_s %d, want %d", r.WaitedS, want)
	}
	if !strings.Contains(stderr.String(), "waiting for memory: headroom 512 MiB, need 4608 for 4 job(s)") {
		t.Errorf("no wait line: %q", stderr.String())
	}
}

// A light command waits for the room for one job and, after its bound, runs anyway with a warning.
func TestLightCommandWaitGivesUpAfterTheLimit(t *testing.T) {
	f := newFake()
	f.availMiB = FamilyFloorMiB
	var stderr bytes.Buffer
	Run(f, opts(&stderr), []string{"commit-evidence"})
	r := records(t, f)[0]
	if r.WaitedS != WaitMaxSeconds || r.Slot != LightSlot {
		t.Errorf("waited_s %d slot %d, want %d and %d", r.WaitedS, r.Slot, WaitMaxSeconds, LightSlot)
	}
	if !strings.Contains(stderr.String(), "WARN memory headroom 0 MiB after 1800s; running with 1 job") {
		t.Errorf("no give-up line: %q", stderr.String())
	}
	if n := strings.Count(stderr.String(), "waiting for memory"); n != WaitMaxSeconds/WaitLogEverySeconds {
		t.Errorf("%d wait lines, want one a minute (%d)", n, WaitMaxSeconds/WaitLogEverySeconds)
	}
}

// The question whether the slice is loaded costs a systemctl: it is asked once per run, whatever uses the answer.
func TestSliceIsAskedOnceAndHeldToIt(t *testing.T) {
	f := newFake()
	f.sliceOn = true
	f.sliceMax = 16 << 30
	c := &countingSlice{fakeHost: f}
	Run(c, opts(&bytes.Buffer{}), []string{"x"})
	if c.asked != 1 {
		t.Errorf("SliceLoaded asked %d times, want once", c.asked)
	}
	if got := strings.Join(f.ran[0], " "); !strings.HasPrefix(got, "systemd-run --user --scope --unit=nevr-build-fake-1 --slice=nevr-builds.slice") {
		t.Errorf("command line %q: the answer must still reach the wrapper", got)
	}
}

type countingSlice struct {
	*fakeHost
	asked int
}

func (c *countingSlice) SliceLoaded() bool { c.asked++; return c.fakeHost.SliceLoaded() }

// A go test of the light tools' packages compiles: it takes a slot like any build, whatever the package is named.
func TestGoTestOfALightToolsPackageTakesASlot(t *testing.T) {
	f := newFake()
	Run(f, opts(&bytes.Buffer{}), []string{"go", "-C", "tools", "test", "-count=1", "./cmd/test-map", "./internal/testmap"})
	if r := records(t, f)[0]; r.Slot != 1 || r.Jobs <= LightJobs {
		t.Errorf("record %+v: want slot 1 and a heavy job count", r)
	}
	if env := strings.Join(f.ranEnv[0], " "); !strings.Contains(env, "CMAKE_BUILD_PARALLEL_LEVEL=") {
		t.Errorf("env %q: a heavy command gets every job variable", env)
	}
}

// A light command is not held to the minimum: room for one job starts it at once.
func TestLightCommandIsNotHeldToTheMinimum(t *testing.T) {
	f := newFake()
	f.availMiB = FamilyFloorMiB + ReserveMiB + MemPerJobMiB
	Run(f, opts(&bytes.Buffer{}), []string{"commit-evidence"})
	if r := records(t, f)[0]; f.sleeps != 0 || r.WaitedS != 0 {
		t.Errorf("sleeps %d record %+v", f.sleeps, r)
	}
}

// availFor is the MemAvailable that leaves room for exactly this many jobs of a heavy command.
func availFor(jobs int) int64 {
	return FamilyFloorMiB + ReserveMiB + int64(jobs)*MemPerJobMiB*JobShareDivisor
}

// Low headroom for a while, then room returns: the build starts at the minimum or more, never at 1, and says how long it waited.
func TestHeavyCommandWaitsForTheMinimumJobs(t *testing.T) {
	f := newFake()
	f.availMiB = availFor(MinUsefulJobs - 1) // room for 3 jobs: not enough
	const roomReturnsAt = 3
	f.memFreeAt[roomReturnsAt] = availFor(MinUsefulJobs + 2)
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	r := records(t, f)[0]
	if r.Jobs != MinUsefulJobs+2 || r.WaitedS != roomReturnsAt*MemPollSeconds {
		t.Errorf("record %+v: want %d jobs after %d s", r, MinUsefulJobs+2, roomReturnsAt*MemPollSeconds)
	}
	if f.sleeps != roomReturnsAt {
		t.Errorf("slept %d times, want %d", f.sleeps, roomReturnsAt)
	}
}

// Exactly the minimum starts at once; one job short waits.
func TestHeavyCommandStartsAtTheMinimumAtOnce(t *testing.T) {
	f := newFake()
	f.availMiB = availFor(MinUsefulJobs)
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if r := records(t, f)[0]; f.sleeps != 0 || r.Jobs != MinUsefulJobs || r.WaitedS != 0 {
		t.Errorf("sleeps %d record %+v", f.sleeps, r)
	}
}

// The bound expires: the build starts with the jobs it has, and one Warning names them and why.
func TestHeavyCommandStartsWithWhatItHasAfterTheBound(t *testing.T) {
	f := newFake()
	const jobsAvailable = 2
	f.availMiB = availFor(jobsAvailable)
	var stderr bytes.Buffer
	Run(f, opts(&stderr), []string{"stubcmd"})
	r := records(t, f)[0]
	if r.Jobs != jobsAvailable || r.WaitedS != MemWaitMaxSeconds {
		t.Errorf("record %+v: want %d jobs after %d s", r, jobsAvailable, MemWaitMaxSeconds)
	}
	warn := fmt.Sprintf("WARN memory headroom %d MiB after %ds; starting with %d job(s), under the %d it wants", availFor(jobsAvailable)-FamilyFloorMiB, MemWaitMaxSeconds, jobsAvailable, MinUsefulJobs)
	if strings.Count(stderr.String(), "WARN") != 1 || !strings.Contains(stderr.String(), warn) {
		t.Errorf("want exactly one warning %q, got %q", warn, stderr.String())
	}
	if n := strings.Count(stderr.String(), "waiting for memory"); n != MemWaitMaxSeconds/WaitLogEverySeconds {
		t.Errorf("%d wait lines, want one a minute (%d)", n, MemWaitMaxSeconds/WaitLogEverySeconds)
	}
}

// The machine's cores bound the minimum: a seat with a core share of 2 jobs does not wait for 4.
func TestMinimumIsTheCoreShareWhenSmaller(t *testing.T) {
	f := newFake()
	f.cpus = Slots // core share 2
	f.availMiB = availFor(JobCap(Slots))
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if r := records(t, f)[0]; f.sleeps != 0 || r.Jobs != JobCap(Slots) {
		t.Errorf("sleeps %d record %+v", f.sleeps, r)
	}
	// ...but it does wait for the room for them: one job's room is not enough for a share of two.
	g := newFake()
	g.cpus = Slots
	g.availMiB = availFor(1)
	g.memFreeAt[1] = availFor(JobCap(Slots))
	Run(g, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if r := records(t, g)[0]; g.sleeps != 1 || r.Jobs != JobCap(Slots) {
		t.Errorf("sleeps %d record %+v: want one wait, then the share of %d jobs", g.sleeps, r, JobCap(Slots))
	}
}

// The room is checked again when the slot is taken: a build that waited for a slot while the memory went gives the slot back and
// waits for the room, and its record's waited_s counts that wait and its slot_wait_s only the wait for the slot.
func TestSlotTakenIntoAShortageIsGivenBack(t *testing.T) {
	f := newFake()
	for i := 1; i <= Slots; i++ {
		f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
	}
	f.availMiB = availFor(MinUsefulJobs)
	f.releaseAt[1] = filepath.Join(root, PoolDir, "slot.4")
	f.memFreeAt[1] = availFor(1) // the memory goes while it waits for the slot
	f.memFreeAt[3] = availFor(MinUsefulJobs + 1)
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	r := records(t, f)[0]
	if r.Jobs != MinUsefulJobs+1 || r.Slot != 4 {
		t.Errorf("record %+v: want %d jobs in the freed slot", r, MinUsefulJobs+1)
	}
	if want := 2 * MemPollSeconds; r.WaitedS != want {
		t.Errorf("waited_s %d, want %d (the two sleeps for memory)", r.WaitedS, want)
	}
	if want := int(SlotPoll / time.Second); r.SlotWaitS != want {
		t.Errorf("slot_wait_s %d, want %d (the one poll for the slot)", r.SlotWaitS, want)
	}
	if len(f.held) != Slots-1 || len(f.heldDuring) != Slots {
		t.Errorf("held after %v, during %v: the slot taken and given back must not stay held, and the run holds its own", f.held, f.heldDuring)
	}
}

func TestHeadroomIsTheSmallerOfSliceAndMachine(t *testing.T) {
	const gib = 1 << 30
	if got := Headroom(10000, false, 0, 0, false); got != 10000-FamilyFloorMiB {
		t.Errorf("no slice: %d", got)
	}
	// slice room 2048 MiB is under the machine's 5904
	if got := Headroom(10000, true, 4*gib, 2*gib, true); got != 2048 {
		t.Errorf("slice smaller: %d", got)
	}
	if got := Headroom(5000, true, 16*gib, 0, true); got != 5000-FamilyFloorMiB {
		t.Errorf("machine smaller: %d", got)
	}
	if got := Headroom(5000, true, 0, 0, false); got != 5000-FamilyFloorMiB {
		t.Errorf("unlimited slice: %d", got)
	}
}

func TestJobsForBounds(t *testing.T) {
	cases := []struct {
		head int64
		cap  int
		want int
	}{
		{0, 8, 1},                         // below one job: 1
		{ReserveMiB + MemPerJobMiB, 8, 1}, // exactly one job's room halved is 0: still 1
		{ReserveMiB + 4*MemPerJobMiB, 8, 2},
		{ReserveMiB + 100*MemPerJobMiB, 8, 8}, // the cores' share caps it
	}
	for _, c := range cases {
		if got := JobsFor(c.head, c.cap); got != c.want {
			t.Errorf("JobsFor(%d,%d)=%d want %d", c.head, c.cap, got, c.want)
		}
	}
	if JobCap(testCPUs) != 16 || JobCap(1) != 1 {
		t.Errorf("JobCap(32)=%d JobCap(1)=%d", JobCap(testCPUs), JobCap(1))
	}
}

func TestLightCommandTakesNoSlot(t *testing.T) {
	for _, argv := range [][]string{
		{"build/go-tools/commit-evidence", "-rev", "HEAD"},
		{"/abs/build/go-tools/test-map", "-check"},
		{"just", "test-map"},
		{"just", "--no-deps", "test-map"},
		{"go", "-C", "tools", "run", "./cmd/commit-evidence"},
	} {
		f := newFake()
		for i := 1; i <= Slots; i++ {
			f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
		}
		Run(f, opts(&bytes.Buffer{}), argv)
		recs := records(t, f)
		if len(recs) != 1 || recs[0].Slot != 0 || recs[0].Jobs != LightJobs || recs[0].SlotWaitS != 0 || f.sleeps != 0 {
			t.Errorf("%v: records %+v sleeps %d: a light command takes no slot and no wait", argv, recs, f.sleeps)
		}
		env := strings.Join(f.ranEnv[0], " ")
		if !strings.Contains(env, "GOMAXPROCS=2") || !strings.Contains(env, "GOFLAGS=-p=2") || strings.Contains(env, "CMAKE_BUILD_PARALLEL_LEVEL") {
			t.Errorf("%v: env %q", argv, env)
		}
	}
	// Only the leading words count: a name further along is a heavy command, whatever it compiles.
	for _, argv := range [][]string{{"just", "build"}, {"cmake", "--build", "x"}, {"go", "test", "./..."}, {"just"}, {},
		{"go", "-C", "tools", "test", "-count=1", "./cmd/test-map", "./internal/testmap"},
		{"go", "env", "GOVERSION", "./cmd/test-map"},
		// the package straight after the subcommand: only `run` is light
		{"go", "test", "./cmd/test-map"},
		{"go", "-C", "tools", "test", "./cmd/commit-evidence"},
		{"go", "build", "./cmd/test-map"},
		{"go", "vet", "./cmd/commit-evidence"},
		{"go", "-C", "tools", "run", "./cmd/guard-proof"},
		{"go", "-C", "tools", "run", "./internal/commit-evidence"},
		{"go", "-C"},
		{"cmake", "--build", "build/test-map"},
		{"sh", "-c", "commit-evidence"}} {
		if IsLight(argv) {
			t.Errorf("%v is not a light command", argv)
		}
	}
}

// Nesting, no marker in the environment: inside the slice.
func TestNestedInSliceRunsWithoutASlot(t *testing.T) {
	f := newFake()
	f.sliceOn = true
	f.cgroup = "0::/user.slice/user-1000.slice/user@1000.service/nevr-builds.slice/run-r42.scope\n"
	for i := 1; i <= Slots; i++ {
		f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
	}
	var stderr bytes.Buffer
	o := opts(&stderr)
	o.Debug = true
	if code := Run(f, o, []string{"inner", "x"}); code != 0 {
		t.Fatalf("exit %d", code)
	}
	if f.sleeps != 0 || len(f.lines) != 0 {
		t.Errorf("a nested gate waited (%d sleeps) or wrote a record (%v)", f.sleeps, f.lines)
	}
	if len(f.ran) != 1 || strings.Join(f.ran[0], " ") != "inner x" || f.ranEnv[0] != nil {
		t.Errorf("ran %v with env %v: the command runs as given", f.ran, f.ranEnv)
	}
	if !strings.Contains(stderr.String(), "debug; nested pass-through reason=in_slice") {
		t.Errorf("no debug line: %q", stderr.String())
	}
}

func TestNotNestedWhenOutsideTheSlice(t *testing.T) {
	f := newFake()
	f.sliceOn = true
	f.cgroup = "0::/user.slice/user-1000.slice/user@1000.service/app.slice/tmux.scope\n"
	Run(f, opts(&bytes.Buffer{}), []string{"x"})
	if len(records(t, f)) != 1 {
		t.Errorf("a gate outside the slice must take a slot and write its record")
	}
	// a slice that is not loaded cannot nest by its cgroup either
	g := newFake()
	g.cgroup = "0::/user.slice/nevr-builds.slice/x.scope\n"
	Run(g, opts(&bytes.Buffer{}), []string{"x"})
	if len(records(t, g)) != 1 {
		t.Errorf("no slice loaded: the cgroup text must not count")
	}
}

const lockLine = "%d: FLOCK  ADVISORY  WRITE %d 08:02:%d 0 EOF\n"

func slotInodes(f *fakeHost) {
	for i := 1; i <= Slots; i++ {
		f.inodes[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = uint64(1000 + i)
	}
}

// Nesting, no slice: a process above holds a slot's lock.
func TestNestedWhenAnAncestorHoldsASlotLock(t *testing.T) {
	f := newFake()
	slotInodes(f)
	f.locks = fmt.Sprintf(lockLine, 1, 4242, 1002) + fmt.Sprintf(lockLine, 2, 999, 7)
	f.ancestors = []int{500, 4242, 1}
	var stderr bytes.Buffer
	o := opts(&stderr)
	o.Debug = true
	Run(f, o, []string{"inner"})
	if f.sleeps != 0 || len(f.lines) != 0 || len(f.held) != 0 {
		t.Errorf("a gate under a lock holder took a slot or wrote a record: %v %v", f.lines, f.held)
	}
	if !strings.Contains(stderr.String(), "reason=ancestor_holds_slot") {
		t.Errorf("no debug line: %q", stderr.String())
	}
}

// A sibling that holds a slot is not an ancestor: its lock does not let this gate through. A lock on another file does not either.
func TestSiblingHoldingASlotDoesNotCount(t *testing.T) {
	f := newFake()
	slotInodes(f)
	f.locks = fmt.Sprintf(lockLine, 1, 7777, 1002) // a slot's lock, held by a sibling
	f.ancestors = []int{500, 4242, 1}              // 7777 is not among them
	Run(f, opts(&bytes.Buffer{}), []string{"inner"})
	if len(records(t, f)) != 1 {
		t.Fatalf("a sibling's lock must not pass the gate through: %v", f.lines)
	}
	g := newFake()
	slotInodes(g)
	g.locks = fmt.Sprintf(lockLine, 1, 4242, 55555) // an ancestor, but on some other file
	g.ancestors = []int{4242}
	Run(g, opts(&bytes.Buffer{}), []string{"inner"})
	if len(records(t, g)) != 1 {
		t.Fatalf("an ancestor's lock on another file must not pass the gate through")
	}
}

func TestParsers(t *testing.T) {
	if got := LockHolders("1: POSIX  ADVISORY  WRITE 5 08:02:9 0 EOF\n2: FLOCK  ADVISORY  WRITE 6 fd:01:9 0 EOF\n3: FLOCK  ADVISORY  WRITE x fd:01:9 0 EOF\nshort\n", map[uint64]bool{9: true}); len(got) != 1 || got[0] != 6 {
		t.Errorf("LockHolders %v: only the FLOCK line with a pid counts", got)
	}
	if !InSlice("12:memory:/a/nevr-builds.slice/b\n0::/x\n", SliceName) || InSlice("0::/a/xnevr-builds.slice\n", SliceName) || InSlice("garbage", SliceName) {
		t.Errorf("InSlice")
	}
	if HeldByAncestor(nil, []int{1}) || HeldByAncestor([]int{2}, nil) || !HeldByAncestor([]int{2, 3}, []int{9, 3}) {
		t.Errorf("HeldByAncestor")
	}
}

func TestFailedRecordWriteWarnsAndRuns(t *testing.T) {
	f := newFake()
	f.appendErr = os.ErrPermission
	var stderr bytes.Buffer
	if code := Run(f, opts(&stderr), []string{"x"}); code != 0 || len(f.ran) != 1 {
		t.Fatalf("a failed record write blocked the command: exit %d ran %v", code, f.ran)
	}
	if !strings.Contains(stderr.String(), "WARN cannot write /wr/logs/slot-build.jsonl") {
		t.Errorf("no warning: %q", stderr.String())
	}
}

func TestNoCommandIsUsage(t *testing.T) {
	if code := Run(newFake(), opts(&bytes.Buffer{}), nil); code != ExitUsage {
		t.Errorf("exit %d", code)
	}
}

// gatedChildCgroup is /proc/self/cgroup of a process the gate started through systemd-run (measured on a real gated `sh -c`):
// a cgroup v1 net_cls line, then the v2 line whose path ends in the slice and the scope.
const gatedChildCgroup = "1:net_cls:/\n0::/user.slice/user-1000.slice/user@1000.service/nevr.slice/nevr-builds.slice/run-p2264528-i102853371.scope\n"

// the cgroup of a shell outside the slice, measured on the same machine.
const outsideCgroup = "1:net_cls:/\n0::/user.slice/user-1000.slice/user@1000.service/app.slice/app-tmux.slice/tmux-spawn-7eac4a61.scope\n"

func TestInSliceOfARealGatedChild(t *testing.T) {
	if !InSlice(gatedChildCgroup, SliceName) {
		t.Errorf("a process the gate started is in the slice")
	}
	if InSlice(outsideCgroup, SliceName) {
		t.Errorf("a shell outside the slice is not in it")
	}
}

// A nested gate is decided before the wait for memory and before any systemd-run line: with no memory at all it neither
// sleeps, nor starts a scope, nor takes a slot.
func TestNestedGatePassesThroughBeforeMemoryAndScope(t *testing.T) {
	f := newFake()
	f.sliceOn, f.cgroup = true, gatedChildCgroup
	f.sliceMax, f.sliceCur = 16<<30, 16<<30
	f.availMiB = 1
	var errs bytes.Buffer
	if code := Run(f, Options{WorkRoot: root, Debug: true, Stderr: &errs}, []string{"stubcmd"}); code != 0 {
		t.Fatalf("exit %d", code)
	}
	if f.sleeps != 0 || f.units != 0 || len(f.lines) != 0 || strings.Contains(errs.String(), "waiting for memory") {
		t.Errorf("sleeps %d units %d records %d stderr %q", f.sleeps, f.units, len(f.lines), errs.String())
	}
	if got := strings.Join(f.ran[0], " "); got != "stubcmd" {
		t.Errorf("command line %q: a pass-through runs the command as it is", got)
	}
	if !strings.Contains(errs.String(), "nested pass-through reason=in_slice") {
		t.Errorf("debug line missing: %q", errs.String())
	}
}

// A gate outside the slice, with the slice loaded, still takes a slot and starts its own scope.
func TestSiblingOutsideTheSliceTakesASlot(t *testing.T) {
	f := newFake()
	f.sliceOn, f.cgroup = true, outsideCgroup
	f.sliceMax = 16 << 30
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if len(records(t, f)) != 1 || !strings.HasPrefix(strings.Join(f.ran[0], " "), "systemd-run ") {
		t.Errorf("records %d ran %v", len(records(t, f)), f.ran)
	}
}

// Two gates started from one process ask for two scope names.
func TestEachScopeHasItsOwnUnitName(t *testing.T) {
	f := newFake()
	f.sliceOn = true
	f.sliceMax = 16 << 30
	Run(f, opts(&bytes.Buffer{}), []string{"a"})
	Run(f, opts(&bytes.Buffer{}), []string{"b"})
	u := func(i int) string { return strings.Fields(strings.Join(f.ran[i], " "))[3] }
	if !strings.HasPrefix(u(0), "--unit="+UnitPrefix) || u(0) == u(1) {
		t.Errorf("units %q and %q", u(0), u(1))
	}
}

// A slice at its memory.high has no room: a gate whose machine has memory to spare still waits, and starts only when the slice's use
// has dropped, sized to the room that is left under the high. Its start record says what it read.
func TestGateWaitsWhileTheSliceIsAtItsHighAndRecordsWhatItRead(t *testing.T) {
	const (
		highBytes   = 12 << 30
		usedAfter   = 4 << 30
		dropsAtPoll = 3
	)
	f := newFake() // MemAvailable 20000 MiB: the machine's term alone would give 15904 MiB of headroom
	f.sliceOn, f.sliceMax, f.sliceFrom, f.sliceCur = true, highBytes, "memory.high", highBytes
	f.sliceCurAt[dropsAtPoll] = usedAfter
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	r := records(t, f)[0]
	wantHead := int64(highBytes-usedAfter) / BytesPerMiB
	if f.sleeps != dropsAtPoll || r.WaitedS != dropsAtPoll*MemPollSeconds || r.MemHeadroomMiB != wantHead || r.Jobs != JobsFor(wantHead, JobCap(testCPUs)) {
		t.Errorf("slept %d times, record %+v: want %d polls, headroom %d MiB under the high", f.sleeps, r, dropsAtPoll, wantHead)
	}
	if r.SliceCurrentMiB == nil || *r.SliceCurrentMiB != usedAfter/BytesPerMiB || r.SliceLimitMiB == nil || *r.SliceLimitMiB != highBytes/BytesPerMiB || r.SliceLimitFrom != "memory.high" {
		t.Errorf("record %+v: want slice_current_mib 4096, slice_limit_mib 12288, slice_limit_from memory.high", r)
	}
}

// A slice over its memory.high (its use past the limit, as it was measured while stalled) is no room at all and no job starts.
func TestGateDoesNotStartWhileTheSliceIsOverItsHigh(t *testing.T) {
	const (
		highBytes = 12 << 30
		overBytes = highBytes + 1<<30
	)
	f := newFake()
	f.sliceOn, f.sliceMax, f.sliceFrom, f.sliceCur = true, highBytes, "memory.high", overBytes
	f.sliceCurAt[2] = 2 << 30
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if r := records(t, f)[0]; f.sleeps < 2 || r.MemHeadroomMiB <= 0 {
		t.Errorf("slept %d times, record %+v: a slice over its high must hold the build until its use drops", f.sleeps, r)
	}
}

// A run with no slice reading leaves the slice keys out of its record.
func TestRecordWithoutASliceHasNoSliceKeys(t *testing.T) {
	f := newFake()
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if raw := string(f.lines[filepath.Join(root, LogRel)]); strings.Contains(raw, "slice_") {
		t.Errorf("record %q has slice keys with no slice", raw)
	}
	// a light command's record carries them too
	g := newFake()
	g.sliceOn, g.sliceMax, g.sliceCur = true, 16<<30, 1<<30
	Run(g, opts(&bytes.Buffer{}), []string{"build/go-tools/commit-evidence"})
	if r := records(t, g)[0]; r.SliceCurrentMiB == nil || *r.SliceCurrentMiB != 1024 || r.SliceLimitMiB == nil || *r.SliceLimitMiB != 16384 || r.SliceLimitFrom != "memory.max" {
		t.Errorf("light record %+v", r)
	}
}

// A slice that holds only inactive file cache is idle to the gate: it starts at once with the whole limit as room, and its record
// shows the current, the cache not counted and the use counted.
func TestGateCountsTheSlicesWorkingSetNotItsPageCache(t *testing.T) {
	const (
		highBytes = 12 << 30
		cached    = 9 << 30
	)
	f := newFake()
	f.sliceOn, f.sliceMax, f.sliceFrom, f.sliceCur, f.sliceInactive = true, highBytes, "memory.high", cached, cached
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	r := records(t, f)[0]
	if f.sleeps != 0 || r.MemHeadroomMiB != highBytes/BytesPerMiB || r.SliceCurrentMiB == nil || *r.SliceCurrentMiB != cached/BytesPerMiB ||
		r.SliceInactiveFileMiB == nil || *r.SliceInactiveFileMiB != cached/BytesPerMiB || r.SliceUseMiB == nil || *r.SliceUseMiB != 0 {
		t.Errorf("slept %d times, record %+v: want no wait, headroom 12288 MiB, current and inactive 9216 MiB, use 0", f.sleeps, r)
	}
}

// The cgroup file of a process the gate started through systemd-run, measured on this machine: the v2 line's path ends in the scope.
const scopeUnit = "nevr-build-4000-1700000000000000000-1"
const scopeCgroup = "1:net_cls:/\n0::/user.slice/user-1000.slice/user@1000.service/nevr.slice/nevr-builds.slice/" + scopeUnit + ".scope\n"

func TestScopeDirIsTheScopeOfTheUnit(t *testing.T) {
	dir, ok := ScopeDir(scopeCgroup, scopeUnit)
	if !ok || dir != "/user.slice/user-1000.slice/user@1000.service/nevr.slice/nevr-builds.slice/"+scopeUnit+".scope" {
		t.Errorf("ScopeDir = %q, %v", dir, ok)
	}
	// the process has not entered the scope yet, or is in another one: no scope, so no reading
	for name, text := range map[string]string{
		"outside":    outsideCgroup,
		"other unit": strings.Replace(scopeCgroup, scopeUnit, "nevr-build-1-2-3", 1),
		"v1 only":    "1:net_cls:/" + scopeUnit + ".scope\n",
		"prefix":     strings.Replace(scopeCgroup, scopeUnit+".scope", "x"+scopeUnit+".scope", 1),
		"empty":      "",
	} {
		if dir, ok := ScopeDir(text, scopeUnit); ok {
			t.Errorf("%s: ScopeDir = %q, want none", name, dir)
		}
	}
	if _, ok := ScopeDir(scopeCgroup, ""); ok {
		t.Errorf("no unit: a scope was found")
	}
}

func TestParseMiBRoundsUpAndRefusesText(t *testing.T) {
	for text, want := range map[string]int64{"0\n": 0, "1\n": 1, "1048576\n": 1, "1048577\n": 2, "320745472\n": 306, "  2097152 ": 2} {
		if got, ok := ParseMiB(text); !ok || got != want {
			t.Errorf("ParseMiB(%q) = %d, %v, want %d", text, got, ok, want)
		}
	}
	for _, text := range []string{"", "max\n", "x", "-5", "1.5"} {
		if got, ok := ParseMiB(text); ok {
			t.Errorf("ParseMiB(%q) = %d, want none", text, got)
		}
	}
}

func TestAnonBytesIsTheAnonLineOfMemoryStat(t *testing.T) {
	stat := "anon 104857600\nfile 52428800\nkernel_stack 16384\nanon_thp 0\nfile_mapped 1\n"
	if got, ok := AnonText(stat); !ok || got != "104857600" {
		t.Errorf("AnonText = %q, %v", got, ok)
	}
	for _, text := range []string{"", "file 5\nanon_thp 7\n", "anon\n"} {
		if got, ok := AnonText(text); ok {
			t.Errorf("AnonText(%q) = %q, want none", text, got)
		}
	}
}

// samplePeak finds the scope through the process's cgroup and reads the two files of the scope's directory.
func TestSamplePeakReadsTheScopeOfTheProcess(t *testing.T) {
	const pid = 77
	dir := "/user.slice/user-1000.slice/user@1000.service/nevr.slice/nevr-builds.slice/" + scopeUnit + ".scope"
	files := map[string]string{
		"/proc/77/cgroup":                       scopeCgroup,
		"/sys/fs/cgroup" + dir + "/memory.peak": "3221225472\n",
		"/sys/fs/cgroup" + dir + "/memory.stat": "anon 1073741824\nfile 1\n",
	}
	read := func(p string) ([]byte, error) {
		if v, ok := files[p]; ok {
			return []byte(v), nil
		}
		return nil, os.ErrNotExist
	}
	got := samplePeak(read, "/sys/fs/cgroup", pid, scopeUnit)
	if got.PeakMiB != 3072 || got.AnonMiB != 1024 {
		t.Errorf("sample %+v, want peak 3072 and anon 1024", got)
	}
	// the scope is gone (the files do not read): nothing measured
	delete(files, "/sys/fs/cgroup"+dir+"/memory.peak")
	delete(files, "/sys/fs/cgroup"+dir+"/memory.stat")
	if got := samplePeak(read, "/sys/fs/cgroup", pid, scopeUnit); got.PeakMiB != NotMeasured || got.AnonMiB != NotMeasured {
		t.Errorf("sample %+v, want nothing measured", got)
	}
	// the process is not in its scope yet
	files["/proc/77/cgroup"] = outsideCgroup
	if got := samplePeak(read, "/sys/fs/cgroup", pid, scopeUnit); got.PeakMiB != NotMeasured {
		t.Errorf("sample %+v for a process outside the scope", got)
	}
}

// Every run leaves one record: the exit code, how long the command ran and the peak the machine measured.
// The one record a command leaves carries its exit, its wall time, its peak and the command's own start.
func TestBuildRecordCarriesPeakDurationAndExit(t *testing.T) {
	f := newFake()
	f.sliceOn, f.sliceMax = true, 16<<30
	f.exit, f.runFor, f.peakMiB, f.anonMiB = 3, 125*time.Second, 2345, 1999
	if code := Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"}); code != 3 {
		t.Fatalf("exit %d, want the command's 3", code)
	}
	if lines := logLines(f); len(lines) != 1 {
		t.Fatalf("%d lines %q, want the one build record", len(lines), lines)
	}
	e := endRecords(t, f)[0]
	if e.Event != BuildEvent || e.Exit != 3 || e.DurationS != 125 || e.DurationMs != 125000 {
		t.Errorf("record %+v: want event build, exit 3, duration_s 125, duration_ms 125000", e)
	}
	if e.PeakMiB == nil || *e.PeakMiB != 2345 || e.AnonPeakMiB == nil || *e.AnonPeakMiB != 1999 {
		t.Errorf("record %+v: want peak_mib 2345, anon_peak_mib 1999", e)
	}
	if e.Ts != time.Unix(testStartUnix, 0).Add(125*time.Second).UTC().Format(TimeLayout) || e.StartTs != time.Unix(testStartUnix, 0).UTC().Format(TimeLayout) {
		t.Errorf("record %+v: ts is the time the command ended, start_ts the time it started", e)
	}
	if e.Slot == 0 || e.Cmd != "stubcmd" || e.Who == "" || e.Cwd == "" {
		t.Errorf("record %+v: want its slot, its command, who and cwd", e)
	}
	if f.ranUnit[0] == "" || !strings.Contains(strings.Join(f.ran[0], " "), "--unit="+f.ranUnit[0]+" ") {
		t.Errorf("unit %q is not the scope's unit in %v", f.ranUnit[0], f.ran[0])
	}
}

// A run nobody measured (no slice, so no scope) says so by leaving the peak out, not by writing 0.
// A run nobody measured (no slice, so no scope) says so by leaving the peak out, not by writing 0.
func TestBuildRecordWithoutAMeasurementOmitsThePeak(t *testing.T) {
	f := newFake()
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	lines := logLines(f)
	if len(lines) != 1 || strings.Contains(lines[0], "peak_mib") || strings.Contains(lines[0], "anon_peak_mib") {
		t.Errorf("lines %q: an unmeasured run has one record and no peak keys", lines)
	}
	if f.ranUnit[0] != "" {
		t.Errorf("unit %q with no slice", f.ranUnit[0])
	}
	if e := endRecords(t, f); len(e) != 1 || e[0].PeakMiB != nil || e[0].AnonPeakMiB != nil {
		t.Errorf("record %+v", e)
	}
}

// A light command is measured too, and a pass-through writes nothing.
func TestLightRunHasAnEndRecordAndPassThroughNone(t *testing.T) {
	f := newFake()
	f.sliceOn, f.sliceMax, f.peakMiB, f.anonMiB = true, 16<<30, 77, 70
	Run(f, opts(&bytes.Buffer{}), []string{"build/go-tools/commit-evidence"})
	if e := endRecords(t, f); len(e) != 1 || e[0].Slot != LightSlot || e[0].PeakMiB == nil || *e[0].PeakMiB != 77 {
		t.Errorf("end %+v", e)
	}
	g := newFake()
	g.sliceOn, g.cgroup = true, gatedChildCgroup
	Run(g, opts(&bytes.Buffer{}), []string{"x"})
	if len(g.lines) != 0 {
		t.Errorf("a pass-through wrote %v", g.lines)
	}
}

// A record that cannot be written (the start and the end alike) is a warning each, never a different exit code.
func TestFailedWriteDoesNotChangeTheExit(t *testing.T) {
	f := newFake()
	f.exit = 5
	f.appendErr = os.ErrPermission
	var stderr bytes.Buffer
	if code := Run(f, opts(&stderr), []string{"x"}); code != 5 {
		t.Errorf("exit %d, want 5", code)
	}
	if n := strings.Count(stderr.String(), "WARN cannot write"); n != 1 {
		t.Errorf("%d warnings %q, want one for the build record", n, stderr.String())
	}
}

// A pass-through returns the command's own exit code.
func TestNestedPassThroughReturnsTheCommandsExit(t *testing.T) {
	f := newFake()
	f.sliceOn, f.cgroup, f.exit = true, gatedChildCgroup, 9
	if code := Run(f, opts(&bytes.Buffer{}), []string{"x"}); code != 9 {
		t.Errorf("exit %d, want the command's 9", code)
	}
}

// ticketPath is where the waiter with this pid and arrival time keeps its place in the queue.
func ticketPath(at time.Time, pid int) string {
	return filepath.Join(root, PoolDir, QueueDir, TicketName(at, pid))
}

// seedTicket puts another gate's ticket in the queue: live when its owner still holds the lock, dead (a gate that was killed)
// when it does not.
func seedTicket(f *fakeHost, at time.Time, pid int, live bool) string {
	p := ticketPath(at, pid)
	f.files[p] = true
	f.held[p] = live
	if !live {
		delete(f.held, p)
	}
	return p
}

func holdAllSlots(f *fakeHost) {
	for i := 1; i <= Slots; i++ {
		f.held[filepath.Join(root, PoolDir, "slot."+strconv.Itoa(i))] = true
	}
}

// The acceptance of #2844: three gates are waiting, the newest being this one, and a slot is freed while the two older ones are
// still waiting: the newest does not take it. It takes a slot only once both older waiters are gone.
func TestWaiterTakesFreedSlotsInArrivalOrder(t *testing.T) {
	f := newFake()
	holdAllSlots(f)
	older := seedTicket(f, f.now.Add(-2*time.Second), 101, true)
	oldest := seedTicket(f, f.now.Add(-3*time.Second), 100, true)
	f.releaseAt[1] = filepath.Join(root, PoolDir, "slot.2") // a slot is free from the first poll on
	f.releaseAt[2] = oldest                                 // the oldest waiter takes its slot and leaves
	f.releaseAt[3] = older                                  // then the next one
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	r := records(t, f)[0]
	if f.sleeps != 3 || r.Slot != 2 {
		t.Fatalf("slept %d times, slot %d: want 3 polls (a free slot was left to the two older waiters) and slot 2", f.sleeps, r.Slot)
	}
	if want := int(3 * SlotPoll / time.Second); r.SlotWaitS != want {
		t.Errorf("slot_wait_s %d, want %d", r.SlotWaitS, want)
	}
}

// A waiter whose gate was killed leaves its ticket file behind with no lock on it: it does not hold the line, and is removed.
func TestDeadWaiterLeavesTheQueue(t *testing.T) {
	f := newFake()
	dead := seedTicket(f, f.now.Add(-time.Minute), 100, false)
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if f.sleeps != 0 || records(t, f)[0].Slot != 1 {
		t.Errorf("slept %d times, record %+v: a dead waiter must not hold the line", f.sleeps, records(t, f))
	}
	if f.files[dead] {
		t.Errorf("the dead waiter's ticket %s is still in the queue", dead)
	}
}

// A waiter that came later does not hold up an earlier one.
func TestLaterWaiterDoesNotBlockAnEarlierOne(t *testing.T) {
	f := newFake()
	later := seedTicket(f, f.now.Add(time.Minute), 200, true)
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if f.sleeps != 0 || records(t, f)[0].Slot != 1 {
		t.Errorf("slept %d times: a later waiter must not hold the line", f.sleeps)
	}
	if !f.files[later] {
		t.Errorf("the later waiter's ticket was removed")
	}
}

// The ticket is given up when the slot is taken, and is not held while the command runs (a command that outlives its gate's
// queue place would block nobody, but a held ticket would keep the file).
func TestTicketIsGivenUpWithTheSlot(t *testing.T) {
	f := newFake()
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	mine := ticketPath(time.Unix(testStartUnix, 0), testPid)
	for _, p := range f.heldDuring {
		if p == mine {
			t.Errorf("the ticket %s is held while the command runs", p)
		}
	}
	for p := range f.files {
		if filepath.Dir(p) == filepath.Join(root, PoolDir, QueueDir) {
			t.Errorf("ticket %s left behind", p)
		}
	}
}

// A light command skips the queue: it makes no ticket and does not wait behind one.
func TestLightCommandSkipsTheQueue(t *testing.T) {
	f := newFake()
	holdAllSlots(f)
	seedTicket(f, f.now.Add(-time.Minute), 100, true)
	Run(f, opts(&bytes.Buffer{}), []string{"build/go-tools/commit-evidence", "-rev", "HEAD"})
	if f.sleeps != 0 || len(records(t, f)) != 1 {
		t.Fatalf("slept %d times: a light command waits for nobody", f.sleeps)
	}
	mine := ticketPath(time.Unix(testStartUnix, 0), testPid)
	for _, p := range f.heldDuring {
		if p == mine {
			t.Errorf("a light command held a ticket (%s) while it ran", p)
		}
	}
}

// A nested gate passes through before it queues.
func TestNestedGateMakesNoTicket(t *testing.T) {
	f := newFake()
	f.sliceOn, f.cgroup = true, gatedChildCgroup
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if len(f.files) != 0 {
		t.Errorf("a pass-through made files: %v", f.files)
	}
}

// Tickets sort by arrival whatever the pid, and only tickets count.
func TestAheadOfIsTheEarlierTicketsInOrder(t *testing.T) {
	at := time.Unix(testStartUnix, 0)
	mine := TicketName(at, 50)
	names := []string{TicketName(at.Add(time.Second), 1), TicketName(at.Add(-2*time.Second), 900), "README.md", TicketName(at.Add(-time.Second), 7), mine}
	got := AheadOf(names, mine)
	want := []string{TicketName(at.Add(-2*time.Second), 900), TicketName(at.Add(-time.Second), 7)}
	if strings.Join(got, ",") != strings.Join(want, ",") {
		t.Errorf("AheadOf %v, want %v", got, want)
	}
	// the same instant: exactly one of the two is first, so two gates never both think they are first, and never neither
	a, b := TicketName(at, 9), TicketName(at, 10)
	if first := len(AheadOf([]string{a, b}, a)) + len(AheadOf([]string{a, b}, b)); first != 1 {
		t.Errorf("same instant: %q %q: %d of them wait for the other, want exactly 1", a, b, first)
	}
	// arrival times of different digit counts still sort by time
	if early, late := TicketName(time.Unix(2, 0), 1), TicketName(time.Unix(testStartUnix, 0), 1); early >= late {
		t.Errorf("%q does not sort before %q", early, late)
	}
}

// A waiter whose own ticket was taken away (a racing check that found the file before its lock) puts it back under the same name,
// so it keeps its place.
func TestWaiterRestoresItsOwnTicket(t *testing.T) {
	f := newFake()
	q := joinQueue(f, root, &bytes.Buffer{})
	mine := ticketPath(f.now, testPid)
	if q == nil || !f.files[mine] {
		t.Fatalf("no ticket at %s: %v", mine, f.files)
	}
	delete(f.files, mine)
	delete(f.held, mine)
	if !q.First() || !f.files[mine] || !f.held[mine] {
		t.Errorf("ticket not restored: files %v held %v", f.files, f.held)
	}
	q.Leave()
	if f.files[mine] || f.held[mine] {
		t.Errorf("ticket not given up: files %v held %v", f.files, f.held)
	}
}

// A ticket whose lock cannot be asked for (an error, not a holder) never holds the line: nothing blocks on a broken queue.
func TestUnreadableTicketDoesNotBlock(t *testing.T) {
	f := newFake()
	broken := seedTicket(f, f.now.Add(-time.Minute), 100, true)
	f.lockErr = map[string]error{broken: os.ErrPermission}
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if f.sleeps != 0 || len(records(t, f)) != 1 {
		t.Errorf("slept %d times: a ticket that cannot be checked must not hold the line", f.sleeps)
	}
}

// A queue that cannot be kept does not stop the build: it starts, first in an empty line, and says so.
func TestBrokenQueueDoesNotBlock(t *testing.T) {
	f := newFake()
	f.lockErr = map[string]error{ticketPath(f.now, testPid): os.ErrPermission}
	var stderr bytes.Buffer
	Run(f, opts(&stderr), []string{"stubcmd"})
	if f.sleeps != 0 || len(records(t, f)) != 1 || !strings.Contains(stderr.String(), "WARN cannot keep a place in the queue") {
		t.Errorf("slept %d times, stderr %q", f.sleeps, stderr.String())
	}
}

// A queue that cannot be listed holds nobody back.
func TestUnlistableQueueDoesNotBlock(t *testing.T) {
	f := newFake()
	holdAllSlots(f)
	f.releaseAt[1] = filepath.Join(root, PoolDir, "slot.1")
	f.listErr = os.ErrPermission
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	if f.sleeps != 1 || records(t, f)[0].Slot != 1 {
		t.Errorf("slept %d times, record %+v: the first poll that finds a free slot takes it", f.sleeps, records(t, f))
	}
}

// The build record counts what its command did: the edges ninja ran and the objects it compiled (from its output), and the
// ccache hits and misses (from the stats file the gate gave it, which is removed when the command ends).
func TestBuildRecordCountsTheEdgesObjectsAndCcacheOfItsCommand(t *testing.T) {
	f := newFake()
	f.statsText = []byte("direct_cache_hit\nlocal_storage_hit\npreprocessed_cache_hit\ncache_miss\ndirect_cache_miss\n")
	f.progress = Progress{EdgesRun: 4, ObjectsCompiled: 3}
	Run(f, opts(&bytes.Buffer{}), []string{"cmake", "--build", "--preset", "mingw-release"})
	e := endRecords(t, f)
	if len(e) != 1 {
		t.Fatalf("records %v, want one", e)
	}
	r := e[0]
	if r.EdgesRun != 4 || r.ObjectsCompiled != 3 || r.CcacheHits != 2 || r.CcacheMisses != 1 || r.Preset != "mingw-release" || r.Light {
		t.Errorf("record %+v: want edges 4, objects 3, ccache hits 2 and misses 1, preset mingw-release, not light", r)
	}
	statsDir := filepath.Join(root, StatsDir)
	if len(f.dirs) != 1 || f.dirs[0] != statsDir {
		t.Errorf("made dirs %v, want the stats directory %s", f.dirs, statsDir)
	}
	named := false
	for _, kv := range f.ranEnv[0] {
		if p, ok := strings.CutPrefix(kv, StatsEnv+"="); ok && filepath.Dir(p) == statsDir {
			named = true
		}
	}
	if !named {
		t.Errorf("env %v: the command is not given its own stats file under %s", f.ranEnv[0], statsDir)
	}
	if len(f.contents) != 0 {
		t.Errorf("stats files left behind: %v", f.contents)
	}
}

// A stats directory the gate cannot make costs the record its ccache counts, never the record or the exit.
func TestAStatsDirectoryThatCannotBeMadeWarnsAndRecordsWithoutCcacheCounts(t *testing.T) {
	f := newFake()
	f.mkdirErr = os.ErrPermission
	f.statsText = []byte("cache_miss\n")
	f.exit = 4
	var stderr bytes.Buffer
	if code := Run(f, opts(&stderr), []string{"x"}); code != 4 {
		t.Errorf("exit %d, want 4", code)
	}
	if !strings.Contains(stderr.String(), "this build's ccache counts are not recorded") {
		t.Errorf("stderr %q does not say the counts are missing", stderr.String())
	}
	e := endRecords(t, f)
	if len(e) != 1 || e[0].Exit != 4 || e[0].CcacheMisses != 0 {
		t.Errorf("records %+v: want the one record with exit 4 and no ccache counts", e)
	}
	for _, kv := range f.ranEnv[0] {
		if strings.HasPrefix(kv, StatsEnv+"=") {
			t.Errorf("env %q: the command was given a stats file that cannot exist", kv)
		}
	}
}

func TestProgressCountsEdgesAndCompilesAcrossWrites(t *testing.T) {
	var p Progress
	p.Write([]byte("[1/5] Building CXX object a.cpp.obj\n[2/5] Build"))
	p.Write([]byte("ing C object b.c.obj\n[3/5] Linking CXX executable x.exe\n[4/5] Building CXX object c.cpp.obj"))
	if p.EdgesRun != 3 || p.ObjectsCompiled != 2 {
		t.Errorf("before flush: edges %d objects %d, want 3 and 2 (the last line has no newline yet)", p.EdgesRun, p.ObjectsCompiled)
	}
	p.Flush()
	if p.EdgesRun != 4 || p.ObjectsCompiled != 3 {
		t.Errorf("after flush: edges %d objects %d, want 4 and 3", p.EdgesRun, p.ObjectsCompiled)
	}
	var q Progress
	q.Write([]byte("ninja: Entering directory `build/x'\nRe-running CMake...\n"))
	q.Flush()
	if q.EdgesRun != 0 || q.ObjectsCompiled != 0 {
		t.Errorf("no edge lines: edges %d objects %d, want 0 and 0", q.EdgesRun, q.ObjectsCompiled)
	}
}

func TestCcacheCountsReadHitsAndMisses(t *testing.T) {
	h, m := CcacheCounts([]byte("# /x/a.c\ncache_miss\ndirect_cache_miss\nlocal_storage_write\n# /x/a.c\ndirect_cache_hit\nlocal_storage_hit\n"))
	if h != 1 || m != 1 {
		t.Errorf("hits %d misses %d, want 1 and 1", h, m)
	}
	if h, m := CcacheCounts(nil); h != 0 || m != 0 {
		t.Errorf("no stats: hits %d misses %d, want 0 and 0", h, m)
	}
}

func TestPresetOfReadsTheWordAfterPresetAndTheEqualsForm(t *testing.T) {
	cases := map[string]string{
		"cmake --build --preset mingw-release": "mingw-release",
		"cmake --preset=mingw-plugin-dev":      "mingw-plugin-dev",
		"cmake --build":                        "",
		"--preset":                             "",
	}
	for cmd, want := range cases {
		if got := PresetOf(strings.Fields(cmd)); got != want {
			t.Errorf("PresetOf(%q) = %q, want %q", cmd, got, want)
		}
	}
}

func hasEnv(env []string, kv string) bool {
	for _, e := range env {
		if e == kv {
			return true
		}
	}
	return false
}

// A gated command gets the shared cache directory, unless its caller already named a cache.
func TestTheGateGivesACommandTheSharedCacheUnlessItsCallerNamesOne(t *testing.T) {
	f := newFake()
	Run(f, opts(&bytes.Buffer{}), []string{"stubcmd"})
	want := CacheDirEnv + "=" + filepath.Join(root, CacheSubdir)
	if !hasEnv(f.ranEnv[0], want) {
		t.Errorf("env %v: want %s", f.ranEnv[0], want)
	}
	g := newFake()
	o := opts(&bytes.Buffer{})
	o.Getenv = func(k string) string {
		if k == CacheDirEnv {
			return "/elsewhere"
		}
		return ""
	}
	Run(g, o, []string{"stubcmd"})
	for _, kv := range g.ranEnv[0] {
		if strings.HasPrefix(kv, CacheDirEnv+"=") {
			t.Errorf("env %q: the caller named a cache and the gate added one", kv)
		}
	}
}

// tools/ccache_config.sh writes the cache's config: the template (its max_size, the measured 60G) and base_dir, the parent of
// the main checkout, which the justfile sets in its own environment.
func TestCacheConfigWritesTheBaseDirAndTheMeasuredMaxSize(t *testing.T) {
	if _, err := exec.LookPath("ccache"); err != nil {
		t.Skip("ccache is not installed: the script prints the template path and writes nothing")
	}
	repo := filepath.Join("..", "..", "..")
	dir := t.TempDir()
	out, err := exec.Command("bash", filepath.Join(repo, "tools", "ccache_config.sh"), dir).Output()
	if err != nil {
		t.Fatalf("ccache_config.sh: %v", err)
	}
	if got := strings.TrimSpace(string(out)); got != filepath.Join(dir, "ccache.conf") {
		t.Fatalf("prints %q, want the cache's config", got)
	}
	data, err := os.ReadFile(filepath.Join(dir, "ccache.conf"))
	if err != nil {
		t.Fatal(err)
	}
	common, err := exec.Command("git", "-C", repo, "rev-parse", "--path-format=absolute", "--git-common-dir").Output()
	if err != nil {
		t.Fatal(err)
	}
	base := filepath.Dir(filepath.Dir(strings.TrimSpace(string(common))))
	text := string(data)
	if !strings.Contains(text, "\nmax_size = 60G\n") {
		t.Errorf("config has no max_size = 60G:\n%s", text)
	}
	if !strings.Contains(text, "\nbase_dir = "+base+"\n") {
		t.Errorf("config has no base_dir = %s:\n%s", base, text)
	}
}
