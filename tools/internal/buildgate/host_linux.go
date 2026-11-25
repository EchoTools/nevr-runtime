//go:build linux

package buildgate

import (
	"fmt"
	"io"
	"os"
	"os/exec"
	"os/signal"
	"os/user"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
)

const (
	dirMode  = 0o755
	fileMode = 0o644
	// statPPidField is the parent's pid among the fields of /proc/<pid>/stat that follow the program's name.
	statPPidField = 1
	// meminfoValueField is the value among the fields of a /proc/meminfo line.
	meminfoValueField = 1
)

// SystemHost is the machine the process runs on. The zero value is the real machine; the fields exist for a test that must control
// what a run's scope reads and how often.
type SystemHost struct {
	// sample reads the memory of the scope of the command with this pid; nil reads the real cgroup files.
	sample func(pid int, unit string) Sample
	// poll is how often it is read; 0 is PeakPoll.
	poll time.Duration
}

type flock struct{ f *os.File }

func (l flock) Release() { l.f.Close() } // closing the descriptor releases the flock

func (SystemHost) OnlineCPUs() int { return onlineCPUsFrom(onlineCPUsFile) }

// onlineCPUsFile is the list sysconf(_SC_NPROCESSORS_ONLN) reads, which the cpuset of a seat does not lower.
const onlineCPUsFile = "/sys/devices/system/cpu/online"

// onlineCPUsFrom counts the cores in the list at path; when it cannot be read, the cores the Go runtime sees (the fallback the
// wrapper had, nproc).
func onlineCPUsFrom(path string) int {
	data, err := os.ReadFile(path)
	if err != nil {
		return runtime.NumCPU()
	}
	return countCPUs(strings.TrimSpace(string(data)))
}

// countCPUs counts a cpu list such as "0-31" or "0-3,8,10-11".
func countCPUs(list string) int {
	n := 0
	for _, part := range strings.Split(list, ",") {
		lo, hi, isRange := strings.Cut(part, "-")
		a, errA := strconv.Atoi(lo)
		if errA != nil {
			continue
		}
		if !isRange {
			n++
			continue
		}
		if b, errB := strconv.Atoi(hi); errB == nil && b >= a {
			n += b - a + 1
		}
	}
	return n
}

func (SystemHost) MemAvailableMiB() (int64, error) {
	data, err := os.ReadFile("/proc/meminfo")
	if err != nil {
		return 0, err
	}
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > meminfoValueField && f[0] == "MemAvailable:" {
			kb, err := strconv.ParseInt(f[meminfoValueField], decimal, wordBits)
			return kb / KiBPerMiB, err
		}
	}
	return 0, fmt.Errorf("/proc/meminfo has no MemAvailable")
}

func (SystemHost) SliceLoaded() bool {
	out, err := exec.Command("systemctl", "--user", "show", SliceName, "-p", "LoadState", "--value").Output()
	return err == nil && strings.TrimSpace(string(out)) == "loaded"
}

// SliceMemory is the slice's limit and what it holds now (memory.current of the cgroup directory systemd names for it).
func (SystemHost) SliceMemory() SliceReading {
	out, err := exec.Command("systemctl", sliceShowArgs()...).Output()
	if err != nil {
		return SliceReading{}
	}
	return sliceReadingFrom(string(out), os.ReadFile)
}

func (SystemHost) CgroupText() string { d, _ := os.ReadFile("/proc/self/cgroup"); return string(d) }
func (SystemHost) LocksText() string  { d, _ := os.ReadFile("/proc/locks"); return string(d) }

func (SystemHost) FileInode(path string) (uint64, error) {
	var st syscall.Stat_t
	if err := syscall.Stat(path, &st); err != nil {
		return 0, err
	}
	return st.Ino, nil
}

func (SystemHost) Ancestors() []int {
	var chain []int
	pid := os.Getppid()
	for i := 0; i < MaxAncestors && pid > 1; i++ {
		chain = append(chain, pid)
		stat, err := os.ReadFile("/proc/" + strconv.Itoa(pid) + "/stat")
		if err != nil {
			break
		}
		// The program's name is in parentheses and may hold spaces; the fields after the last ')' are fixed.
		end := strings.LastIndexByte(string(stat), ')')
		if end < 0 {
			break
		}
		fields := strings.Fields(string(stat)[end+1:])
		if len(fields) <= statPPidField {
			break
		}
		next, err := strconv.Atoi(fields[statPPidField])
		if err != nil {
			break
		}
		pid = next
	}
	return chain
}

func (SystemHost) TryLock(path string) (Lock, error) {
	if err := makeDir(filepath.Dir(path)); err != nil {
		return nil, err
	}
	f, err := os.OpenFile(path, os.O_CREATE|os.O_RDWR, fileMode)
	if err != nil {
		return nil, err
	}
	if err := syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
		f.Close()
		if err == syscall.EWOULDBLOCK {
			return nil, nil
		}
		return nil, err
	}
	return flock{f}, nil
}

func (SystemHost) Pid() int { return os.Getpid() }

func (SystemHost) ListDir(path string) ([]string, error) {
	entries, err := os.ReadDir(path)
	if os.IsNotExist(err) {
		return nil, nil
	}
	names := make([]string, 0, len(entries))
	for _, e := range entries {
		names = append(names, e.Name())
	}
	return names, err
}

func (SystemHost) Remove(path string) error {
	if err := os.Remove(path); err != nil && !os.IsNotExist(err) {
		return err
	}
	return nil
}

func (SystemHost) Sleep(d time.Duration) { time.Sleep(d) }
func (SystemHost) Now() time.Time        { return time.Now() }

// unitNamer makes scope names: UnitPrefix, the pid, the clock in nanoseconds and a count of its own calls. Another process has
// another pid, a later process with a reused pid has a later clock, and one process never repeats the count.
type unitNamer struct {
	pid int
	now func() int64
	seq atomic.Uint64
}

func (u *unitNamer) Name() string {
	return fmt.Sprintf("%s%d-%d-%d", UnitPrefix, u.pid, u.now(), u.seq.Add(1))
}

var systemUnits = &unitNamer{pid: os.Getpid(), now: func() int64 { return time.Now().UnixNano() }}

// UnitName is the next scope name of this process.
func (SystemHost) UnitName() string { return systemUnits.Name() }

func (SystemHost) Who() string {
	if u, err := user.Current(); err == nil {
		return u.Username
	}
	return ""
}

func (SystemHost) Cwd() string { d, _ := os.Getwd(); return d }

func (SystemHost) AppendLine(path string, line []byte) error {
	if err := makeDir(filepath.Dir(path)); err != nil {
		return err
	}
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, fileMode)
	if err != nil {
		return err
	}
	_, err = f.Write(line) // one write: a line is whole
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

// PeakPoll is how often the host reads the scope's memory while the command runs. memory.peak is a high-water mark, so a reading
// is only low by what the command held at its peak between the last reading and its end; a scope that systemd has removed cannot
// be read at all, which is why the host reads while the command runs.
const PeakPoll = 100 * time.Millisecond

func (h SystemHost) Run(argv []string, extraEnv []string, unit string) RunResult {
	unmeasured := RunResult{PeakMiB: NotMeasured, AnonPeakMiB: NotMeasured}
	cmd := exec.Command(argv[0], argv[1:]...)
	cmd.Stdin, cmd.Stderr = os.Stdin, os.Stderr
	// The output reaches the terminal as it is, and is counted on the way (Progress: the edges ninja ran, the objects it compiled).
	progress := &Progress{}
	cmd.Stdout = io.MultiWriter(os.Stdout, progress)
	cmd.Env = append(os.Environ(), extraEnv...)
	// The signals are taken before the command starts, so none that arrives while it starts is the gate's own death.
	sigs := make(chan os.Signal, 1)
	signal.Notify(sigs, syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP)
	defer signal.Stop(sigs)
	if err := cmd.Start(); err != nil {
		fmt.Fprintf(os.Stderr, "%s: cannot start %s: %v\n", Tool, argv[0], err)
		unmeasured.Code = ExitNotStarted
		return unmeasured
	}
	done := make(chan struct{})
	var wg sync.WaitGroup
	best := Sample{PeakMiB: NotMeasured, AnonMiB: NotMeasured}
	read, poll := h.sample, h.poll
	if read == nil {
		read = func(pid int, unit string) Sample { return samplePeak(os.ReadFile, CgroupRoot, pid, unit) }
	}
	if poll == 0 {
		poll = PeakPoll
	}
	wg.Add(1)
	go func() {
		defer wg.Done()
		tick := time.NewTicker(poll)
		defer tick.Stop()
		for {
			if unit != "" {
				best = best.Max(read(cmd.Process.Pid, unit))
			}
			select {
			case s := <-sigs:
				_ = cmd.Process.Signal(s)
			case <-tick.C:
			case <-done:
				return
			}
		}
	}()
	err := cmd.Wait()
	close(done)
	wg.Wait()
	progress.Flush()
	res := RunResult{PeakMiB: best.PeakMiB, AnonPeakMiB: best.AnonMiB, Progress: *progress}
	switch ee := err.(type) {
	case nil:
	case *exec.ExitError:
		res.Code = ee.ExitCode()
		if ws, ok := ee.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
			res.Code = ExitSignalBase + int(ws.Signal())
		}
	default:
		res.Code = ExitNotStarted
	}
	return res
}

// readmes are the texts of the README.md every directory the gate makes directly under the work root carries (AGENTS.md "Working
// practices": everything in the work root has a named end), by the directory's name.
var readmes = map[string]string{
	PoolDir: "# compile-pool\n\nThe slot files of the memory gate (tools/cmd/build-gate): one file for each of the build slots, each held with flock by a\nrunning gated command. They hold no data. queue/ holds one ticket file for each gated command that is waiting for a slot,\nheld with flock while it waits: the oldest live ticket takes the next free slot. A ticket nobody holds is a killed gate's and is removed.\n\nOwner: build-gate\nRemoved: never, while any build runs on this machine; the files are re-made when missing.\n",
	"logs":  "# logs\n\nslot-build.jsonl: one line for each command the memory gate ran, written when the command ended: who, where, which slot, how many\njobs, how long it waited, its exit, its wall time, the edges ninja ran, the objects it compiled, its ccache hits and misses, and\nthe peak memory of its scope.\n\nccache-stats/: one ccache stats file for each command while it runs; the gate reads it and removes it when the command ends.\n\nOwner: build-gate\nRemoved: the file may be removed or rotated at any time; the gate appends to a new one.\n",
}

// ReadFile is the contents of the file at path.
func (SystemHost) ReadFile(path string) ([]byte, error) { return os.ReadFile(path) }

// MakeDir makes the directory at path and its parents.
func (SystemHost) MakeDir(path string) error { return makeDir(path) }

// makeDir makes dir and, for a directory the gate keeps under the work root, its README.md when it has none.
func makeDir(dir string) error {
	if err := os.MkdirAll(dir, dirMode); err != nil {
		return err
	}
	text, ok := readmes[filepath.Base(dir)]
	if !ok {
		return nil
	}
	f, err := os.OpenFile(filepath.Join(dir, "README.md"), os.O_CREATE|os.O_EXCL|os.O_WRONLY, fileMode)
	if err != nil {
		if os.IsExist(err) {
			return nil
		}
		return err
	}
	_, err = f.WriteString(text)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}
