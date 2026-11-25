//go:build linux

package buildgate

import (
	"bufio"
	"bytes"
	"context"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"testing"
	"time"
)

const (
	helperEnv         = "BUILDGATE_TEST_HELPER_ROOT"
	exitSignalKill    = 9
	exitThree         = 3
	signalledExitCode = ExitSignalBase + exitSignalKill
)

// noSlice is the real machine with no slice: the slice case of nesting is the fakes' to test, and a test run inside
// nevr-builds.slice would otherwise pass every gate it starts straight through.
type noSlice struct{ SystemHost }

func (noSlice) SliceLoaded() bool  { return false }
func (noSlice) CgroupText() string { return "" }

// plentyMiB is the memory the helper's machine reports: the test is about the slots, not about how much memory the machine
// running it happens to have (a heavy command waits for the room for four jobs).
const plentyMiB = 1 << 20

func (noSlice) MemAvailableMiB() (int64, error) { return plentyMiB, nil }

// A process is its own helper: with helperEnv set it runs the gate of the real machine and exits with the gate's code.
func TestMain(m *testing.M) {
	if mode := os.Getenv(signalHelperEnv); mode != "" {
		os.Exit(signalHelper(mode, os.Getenv(readyFileEnv)))
	}
	if root := os.Getenv(helperEnv); root != "" {
		code := Run(noSlice{}, Options{WorkRoot: root, Debug: true, Stderr: os.Stderr}, os.Args[1:])
		os.Exit(code)
	}
	os.Exit(m.Run())
}

// helperDeadline bounds a helper process: a gate that wrongly waits for a slot (every slot is held by the test) fails the case
// at once instead of waiting for Go's ten-minute test timeout.
const helperDeadline = 10 * time.Second

// helper is this test binary started as a gate over `sh -c "exit 0"` in the work root, killed at helperDeadline.
func helper(root string) (*exec.Cmd, context.CancelFunc) {
	ctx, cancel := context.WithTimeout(context.Background(), helperDeadline)
	cmd := exec.CommandContext(ctx, os.Args[0], "sh", "-c", "exit 0")
	cmd.Env = append(os.Environ(), helperEnv+"="+root)
	return cmd, cancel
}

func TestTryLockExcludesAndReleases(t *testing.T) {
	path := filepath.Join(t.TempDir(), "pool", "slot.1")
	first, err := SystemHost{}.TryLock(path)
	if err != nil || first == nil {
		t.Fatalf("first lock: %v %v", first, err)
	}
	second, err := SystemHost{}.TryLock(path)
	if err != nil || second != nil {
		t.Fatalf("a held slot must answer nil, nil: %v %v", second, err)
	}
	first.Release()
	third, err := SystemHost{}.TryLock(path)
	if err != nil || third == nil {
		t.Fatalf("a released slot must lock again: %v %v", third, err)
	}
	third.Release()
}

// The lock table of this machine, read for a slot this process holds, names this process: the format LockHolders parses is the
// kernel's own.
func TestLockHoldersReadsTheRealLockTable(t *testing.T) {
	path := filepath.Join(t.TempDir(), "slot.1")
	lock, err := SystemHost{}.TryLock(path)
	if err != nil || lock == nil {
		t.Fatalf("lock: %v %v", lock, err)
	}
	defer lock.Release()
	ino, err := SystemHost{}.FileInode(path)
	if err != nil {
		t.Fatal(err)
	}
	holders := LockHolders(SystemHost{}.LocksText(), map[uint64]bool{ino: true})
	if !HeldByAncestor(holders, []int{os.Getpid()}) {
		t.Fatalf("holders %v of inode %d do not include this process %d", holders, ino, os.Getpid())
	}
}

func TestAncestorsStartAtTheParent(t *testing.T) {
	a := SystemHost{}.Ancestors()
	if len(a) == 0 || a[0] != os.Getppid() {
		t.Fatalf("ancestors %v, want the parent %d first", a, os.Getppid())
	}
}

const (
	listedCores = 4 // the cores of the list "0-3"
	listMode    = 0o644
)

func TestOnlineCPUsFallsBackToTheRuntimeWhenTheListIsUnreadable(t *testing.T) {
	if got := onlineCPUsFrom(filepath.Join(t.TempDir(), "absent")); got != runtime.NumCPU() {
		t.Errorf("unreadable list: %d cores, want the runtime's %d", got, runtime.NumCPU())
	}
	list := filepath.Join(t.TempDir(), "online")
	if err := os.WriteFile(list, []byte("0-3\n"), listMode); err != nil {
		t.Fatal(err)
	}
	if got := onlineCPUsFrom(list); got != listedCores {
		t.Errorf("list 0-3: %d cores, want %d", got, listedCores)
	}
}

func TestCountCPUs(t *testing.T) {
	for list, want := range map[string]int{"0-31": 32, "0": 1, "0-3,8,10-11": 7, "": 0, "x": 0} {
		if got := countCPUs(list); got != want {
			t.Errorf("countCPUs(%q)=%d want %d", list, got, want)
		}
	}
}

func TestRunReturnsTheExitCodeAndTheSignal(t *testing.T) {
	if got := (SystemHost{}).Run([]string{"sh", "-c", "exit " + strconv.Itoa(exitThree)}, nil, "").Code; got != exitThree {
		t.Errorf("exit %d want %d", got, exitThree)
	}
	if got := (SystemHost{}).Run([]string{"sh", "-c", "kill -" + strconv.Itoa(exitSignalKill) + " $$"}, nil, "").Code; got != signalledExitCode {
		t.Errorf("signalled exit %d want %d", got, signalledExitCode)
	}
	if got := (SystemHost{}).Run([]string{"/no/such/program"}, nil, "").Code; got != ExitNotStarted {
		t.Errorf("not started: %d want %d", got, ExitNotStarted)
	}
	// The extra variables reach the command.
	if got := (SystemHost{}).Run([]string{"sh", "-c", "exit $BUILDGATE_TEST_CODE"}, []string{"BUILDGATE_TEST_CODE=" + strconv.Itoa(exitThree)}, "").Code; got != exitThree {
		t.Errorf("a variable the gate sets did not reach the command: exit %d want %d", got, exitThree)
	}
}

func TestMemAvailableIsReadFromTheMachine(t *testing.T) {
	mib, err := (SystemHost{}).MemAvailableMiB()
	if err != nil || mib <= 0 {
		t.Fatalf("MemAvailable %d MiB, %v", mib, err)
	}
	// MemAvailable is in kB in /proc/meminfo: the MiB figure is a 1024th of it, to within what changes between the two reads.
	raw, _ := os.ReadFile("/proc/meminfo")
	for _, line := range strings.Split(string(raw), "\n") {
		if f := strings.Fields(line); len(f) > 1 && f[0] == "MemAvailable:" {
			kb, _ := strconv.ParseInt(f[1], 10, 64)
			const toleranceMiB = 1024
			if diff := mib - kb/KiBPerMiB; diff > toleranceMiB || diff < -toleranceMiB {
				t.Errorf("%d MiB for %d kB", mib, kb)
			}
		}
	}
}

// End to end on the real machine with no marker in the environment but the helper's own: a gate started under a process that
// holds a slot passes through (no record, no waiting even with every slot held), and one started by a process that holds
// nothing takes a slot and writes its record.
func TestRealGateNestedUnderAHolderPassesThrough(t *testing.T) {
	root := t.TempDir()
	var held []Lock
	for i := 1; i <= Slots; i++ {
		l, err := SystemHost{}.TryLock(slotPath(root, i))
		if err != nil || l == nil {
			t.Fatalf("slot %d: %v %v", i, l, err)
		}
		held = append(held, l)
	}
	defer func() {
		for _, l := range held {
			l.Release()
		}
	}()
	// The helper's parent is this process, which holds all four slots: the gate passes through.
	cmd, cancel := helper(root)
	defer cancel()
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	if err := cmd.Run(); err != nil {
		t.Fatalf("nested gate (a helper that does not pass through waits for a slot until the deadline): %v: %s", err, stderr.String())
	}
	if !strings.Contains(stderr.String(), "reason=ancestor_holds_slot") {
		t.Errorf("not passed through by the lock of its ancestor: %q", stderr.String())
	}
	if _, err := os.Stat(filepath.Join(root, LogRel)); err == nil {
		t.Errorf("a nested gate wrote a record")
	}
}

func TestRealGateWithAFreeSlotWritesItsRecord(t *testing.T) {
	root := t.TempDir()
	cmd, cancel := helper(root)
	defer cancel()
	var stderr bytes.Buffer
	cmd.Stderr = &stderr
	if err := cmd.Run(); err != nil {
		t.Fatalf("gate: %v: %s", err, stderr.String())
	}
	for _, dir := range []string{PoolDir, "logs"} {
		if raw, err := os.ReadFile(filepath.Join(root, dir, "README.md")); err != nil || !strings.Contains(string(raw), "Owner: build-gate") {
			t.Errorf("%s/README.md: %q (%v): a directory the gate makes under the work root says what it is for and who owns it", dir, raw, err)
		}
	}
	raw, err := os.ReadFile(filepath.Join(root, LogRel))
	if err != nil || !strings.Contains(string(raw), `"slot":1`) || !strings.Contains(string(raw), `"cmd":"sh -c exit 0"`) {
		t.Fatalf("record %q (%v), stderr %q", raw, err, stderr.String())
	}
}

// The real host never repeats a unit name, from one process or in one nanosecond, and a name holds the pid.
func TestSystemHostUnitNamesAreUnique(t *testing.T) {
	seen := map[string]bool{}
	for i := 0; i < 1000; i++ {
		n := SystemHost{}.UnitName()
		if seen[n] || !strings.HasPrefix(n, UnitPrefix+strconv.Itoa(os.Getpid())+"-") {
			t.Fatalf("name %q repeated or lacks the pid", n)
		}
		seen[n] = true
	}
}

// Each part of the name alone tells two names apart: another process, a later clock, or a later call in the same nanosecond.
func TestUnitNameDiffersByEachPart(t *testing.T) {
	frozen := func() int64 { return 20 }
	later := func() int64 { return 21 }
	a := &unitNamer{pid: 10, now: frozen}
	first, second := a.Name(), a.Name()
	if first != "nevr-build-10-20-1" || first == second {
		t.Errorf("same clock, same pid: %q then %q", first, second)
	}
	if other := (&unitNamer{pid: 11, now: frozen}).Name(); other == first {
		t.Errorf("another pid: %q", other)
	}
	if other := (&unitNamer{pid: 10, now: later}).Name(); other == first {
		t.Errorf("another clock: %q", other)
	}
}

const (
	// holdMiB is what the slice's probe command holds.
	holdMiB = 300
	// probeReady is the line the probe prints once it holds the memory.
	probeReady = "ready"
	// probeDeadline bounds the wait for the probe.
	probeDeadline = 20 * time.Second
)

// On this machine, a command running in a scope of the slice shows in the slice's use: what the slice reports while it runs is at
// least what the command holds. The old code read a directory that does not exist and reported nothing in use whatever ran.
func TestRealSliceReadingCountsARunningScope(t *testing.T) {
	if !(SystemHost{}).SliceLoaded() {
		t.Skip("systemd has no " + SliceName + " loaded here: no slice to read")
	}
	script := "import sys, time; b = bytearray(" + strconv.Itoa(holdMiB) + "*1024*1024); b[::4096] = b'x' * len(b[::4096]); print('" + probeReady + "', flush=True); time.sleep(30)"
	unit := (SystemHost{}).UnitName()
	cmd := exec.Command("systemd-run", "--user", "--scope", "--unit="+unit, "--slice="+SliceName, "-q", "python3", "-c", script)
	out, err := cmd.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	defer func() { _ = cmd.Process.Kill(); _ = cmd.Wait() }()
	told := make(chan string, 1)
	go func() {
		line, _ := bufio.NewReader(out).ReadString('\n')
		told <- strings.TrimSpace(line)
	}()
	select {
	case line := <-told:
		if line != probeReady {
			t.Fatalf("the probe said %q", line)
		}
	case <-time.After(probeDeadline):
		t.Fatalf("the probe never held its memory")
	}
	got := (SystemHost{}).SliceMemory()
	if !got.Limited || got.CurrentBytes < holdMiB*BytesPerMiB {
		t.Errorf("reading %+v while a command in the slice held %d MiB: want it in the slice's use", got, holdMiB)
	}
	if got.LimitFrom != "memory.high" && got.LimitFrom != "memory.max" {
		t.Errorf("limit from %q", got.LimitFrom)
	}
	if got.LimitBytes <= 0 || got.CurrentBytes <= 0 {
		t.Errorf("reading %+v", got)
	}
}

// The real machine's queue: a ticket whose owner holds its lock is live, one nobody holds is dead, and ListDir and Remove see
// the directory as it is.
func TestRealTicketsAreLiveWhileTheirOwnerHoldsThem(t *testing.T) {
	dir := filepath.Join(t.TempDir(), PoolDir, QueueDir)
	if names, err := (SystemHost{}).ListDir(dir); err != nil || len(names) != 0 {
		t.Fatalf("a missing queue directory lists %v, %v: want nothing and no error", names, err)
	}
	gone := filepath.Join(dir, TicketName(time.Unix(testStartUnix, 0), 1))
	alive := filepath.Join(dir, TicketName(time.Unix(testStartUnix+1, 0), 2))
	held, err := SystemHost{}.TryLock(alive)
	if err != nil || held == nil {
		t.Fatalf("ticket: %v %v", held, err)
	}
	defer held.Release()
	if l, err := (SystemHost{}).TryLock(gone); err != nil || l == nil {
		t.Fatalf("ticket: %v %v", l, err)
	} else {
		l.Release() // its owner died: the file stays, the lock goes
	}
	names, err := SystemHost{}.ListDir(dir)
	if err != nil || len(names) != 2 {
		t.Fatalf("ListDir %v, %v", names, err)
	}
	h := SystemHost{}
	q := &queue{h: h, dir: dir, name: TicketName(time.Unix(testStartUnix+2, 0), 3)}
	defer q.Leave()
	if q.First() {
		t.Errorf("a live older ticket was passed")
	}
	if _, err := os.Stat(gone); err == nil {
		t.Errorf("the dead ticket %s was not removed", gone)
	}
	if err := h.Remove(alive); err != nil {
		t.Fatal(err)
	}
	if err := h.Remove(alive); err != nil {
		t.Errorf("removing a missing file must not fail: %v", err)
	}
}

const (
	// signalHelperEnv makes this test binary a command that reports signals: "handle" exits with a code that names the signal it
	// was sent, "die" leaves the signal's default action alone.
	signalHelperEnv = "BUILDGATE_TEST_SIGNAL_MODE"
	readyFileEnv    = "BUILDGATE_TEST_READY_FILE"
	// signalExitBase is added to the signal's number for the exit code of the "handle" helper: a code no shell gives a signal.
	signalExitBase = 40
	// helperIdle is how long the helper waits for its signal before it gives up: the test fails long before.
	helperIdle    = 20 * time.Second
	readyDeadline = 10 * time.Second
	readyMode     = 0o600
)

func signalHelper(mode, ready string) int {
	sigs := make(chan os.Signal, 1)
	if mode == "handle" {
		signal.Notify(sigs, syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP)
	}
	// the readiness is a byte down the test's fifo, written once the helper's own handling is in place
	f, err := os.OpenFile(ready, os.O_WRONLY, 0)
	if err != nil {
		return ExitNotStarted
	}
	_, err = f.WriteString("ready")
	if cerr := f.Close(); err != nil || cerr != nil {
		return ExitNotStarted
	}
	select {
	case s := <-sigs:
		return signalExitBase + int(s.(syscall.Signal))
	case <-time.After(helperIdle):
		return 1
	}
}

// signalledRun runs the helper through SystemHost.Run in this process, which is the gate, sends it sig once the helper says it is
// ready and returns the gate's answer.
func signalledRun(t *testing.T, mode string, sig syscall.Signal) int {
	t.Helper()
	ready := filepath.Join(t.TempDir(), "ready")
	if err := syscall.Mkfifo(ready, readyMode); err != nil {
		t.Fatal(err)
	}
	// this process must survive the signal whichever instant it arrives
	guard := make(chan os.Signal, 4)
	signal.Notify(guard, sig)
	defer signal.Stop(guard)
	result := make(chan int, 1)
	go func() {
		result <- (SystemHost{}).Run([]string{os.Args[0]}, []string{signalHelperEnv + "=" + mode, readyFileEnv + "=" + ready}, "").Code
	}()
	told := make(chan error, 1)
	go func() {
		_, err := os.ReadFile(ready) // blocks until the helper has written and closed
		told <- err
	}()
	select {
	case err := <-told:
		if err != nil {
			t.Fatalf("reading the helper's readiness: %v", err)
		}
	case <-time.After(readyDeadline):
		t.Fatalf("the helper never became ready")
	}
	if err := syscall.Kill(os.Getpid(), sig); err != nil {
		t.Fatal(err)
	}
	select {
	case code := <-result:
		return code
	case <-time.After(readyDeadline):
		t.Fatalf("the gate did not end after %v: the signal did not reach the command", sig)
	}
	return -1
}

// Each of the three signals sent to the gate reaches the command, and the gate answers with the command's own exit code.
func TestRunPassesEachSignalToTheCommand(t *testing.T) {
	for _, sig := range []syscall.Signal{syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP} {
		if got, want := signalledRun(t, "handle", sig), signalExitBase+int(sig); got != want {
			t.Errorf("%v: exit %d, want %d (the command named the signal it got)", sig, got, want)
		}
	}
}

// A command the passed signal kills gives the gate's exit code 128 plus the signal, as a shell reports it.
func TestRunAnswers128PlusTheSignalThatKilledTheCommand(t *testing.T) {
	for _, sig := range []syscall.Signal{syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP} {
		if got, want := signalledRun(t, "die", sig), ExitSignalBase+int(sig); got != want {
			t.Errorf("%v: exit %d, want %d", sig, got, want)
		}
	}
}

// A run with no scope has nothing to measure.
func TestRunWithoutAScopeMeasuresNothing(t *testing.T) {
	res := (SystemHost{}).Run([]string{"sh", "-c", "exit 0"}, nil, "")
	if res.PeakMiB != NotMeasured || res.AnonPeakMiB != NotMeasured {
		t.Errorf("result %+v, want nothing measured", res)
	}
}

// On this machine, a command in a scope of the slice that holds memory is measured by its scope's memory.peak. The test is the
// real thing or it is skipped: a machine with no slice has no scope to read.
func TestRunMeasuresTheScopesPeak(t *testing.T) {
	if !(SystemHost{}).SliceLoaded() {
		t.Skip("systemd has no " + SliceName + " loaded here: no scope to measure")
	}
	const holdMiB = 300
	script := "import time; b = bytearray(" + strconv.Itoa(holdMiB) + "*1024*1024); b[::4096] = b'x' * len(b[::4096]); time.sleep(1)"
	unit := (SystemHost{}).UnitName()
	argv := []string{"systemd-run", "--user", "--scope", "--unit=" + unit, "--slice=" + SliceName, "-q", "python3", "-c", script}
	res := (SystemHost{}).Run(argv, nil, unit)
	if res.Code != 0 {
		t.Fatalf("exit %d", res.Code)
	}
	if res.PeakMiB < holdMiB || res.PeakMiB > 4*holdMiB || res.AnonPeakMiB < holdMiB || res.AnonPeakMiB > res.PeakMiB {
		t.Errorf("result %+v: want a peak and an anon peak of at least %d MiB (the command held it), anon not above the peak", res, holdMiB)
	}
}

// The result is the highest reading, not the last: the scope is gone for the readings at the end of a run, and a build's peak is
// not at its end.
func TestRunKeepsTheHighestReading(t *testing.T) {
	// the highs come late (the tenth reading on), so a poll slower than the 20 ms asked for misses them in the run
	const lateReadings = 9
	readings := make([]Sample, lateReadings, lateReadings+5)
	for i := range readings {
		readings[i] = Sample{PeakMiB: int64(100 + i), AnonMiB: int64(50 + i)}
	}
	readings = append(readings, Sample{3000, 2000}, Sample{100, 50}, Sample{NotMeasured, NotMeasured}, Sample{2500, 2600}, Sample{NotMeasured, NotMeasured})
	var mu sync.Mutex
	var asked []int
	h := SystemHost{poll: 20 * time.Millisecond, sample: func(pid int, unit string) Sample {
		mu.Lock()
		defer mu.Unlock()
		asked = append(asked, pid)
		if unit != "u" {
			t.Errorf("unit %q read", unit)
		}
		if len(asked) <= len(readings) {
			return readings[len(asked)-1]
		}
		return Sample{PeakMiB: NotMeasured, AnonMiB: NotMeasured}
	}}
	res := h.Run([]string{"sleep", "0.6"}, nil, "u")
	if res.PeakMiB != 3000 || res.AnonPeakMiB != 2600 {
		t.Errorf("result %+v, want the highest of each figure: peak 3000, anon 2600", res)
	}
	if len(asked) < len(readings) || asked[0] == os.Getpid() || asked[0] <= 0 {
		t.Errorf("read %d times, pids %v: want every reading of the command's pid", len(asked), asked)
	}
}

func TestSampleMaxKeepsTheHigherFigureOfEach(t *testing.T) {
	unread := Sample{PeakMiB: NotMeasured, AnonMiB: NotMeasured}
	for _, c := range []struct{ a, b, want Sample }{
		{Sample{5, 1}, Sample{3, 9}, Sample{5, 9}},
		{Sample{3, 9}, Sample{5, 1}, Sample{5, 9}},
		{unread, Sample{4, 0}, Sample{4, 0}},
		{Sample{4, 0}, unread, Sample{4, 0}},
		{unread, unread, unread},
	} {
		if got := c.a.Max(c.b); got != c.want {
			t.Errorf("%+v.Max(%+v) = %+v, want %+v", c.a, c.b, got, c.want)
		}
	}
}

// A reading that is under way when the command ends is waited for and counted: the result is read after the sampler has stopped,
// so it is neither a torn read nor missing the last reading.
func TestRunWaitsForTheReadingUnderWay(t *testing.T) {
	const (
		slowReadingMS = 400
		lastPeakMiB   = 9000
	)
	var mu sync.Mutex
	calls := 0
	h := SystemHost{poll: 20 * time.Millisecond, sample: func(int, string) Sample {
		mu.Lock()
		calls++
		n := calls
		mu.Unlock()
		if n == 2 { // under way when the 100 ms command ends, and slower than it
			<-time.After(slowReadingMS * time.Millisecond)
			return Sample{PeakMiB: lastPeakMiB, AnonMiB: lastPeakMiB}
		}
		return Sample{PeakMiB: NotMeasured, AnonMiB: NotMeasured}
	}}
	res := h.Run([]string{"sleep", "0.1"}, nil, "u")
	if res.PeakMiB != lastPeakMiB || res.AnonPeakMiB != lastPeakMiB {
		t.Errorf("result %+v: the reading under way when the command ended was not waited for", res)
	}
}
