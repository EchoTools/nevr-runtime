//go:build linux

package buildgate

import (
	"fmt"
	"os"
	"os/exec"
	"os/signal"
	"os/user"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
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

// SystemHost is the machine the process runs on.
type SystemHost struct{}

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

func (SystemHost) Run(argv []string, extraEnv []string) int {
	cmd := exec.Command(argv[0], argv[1:]...)
	cmd.Stdin, cmd.Stdout, cmd.Stderr = os.Stdin, os.Stdout, os.Stderr
	cmd.Env = append(os.Environ(), extraEnv...)
	if err := cmd.Start(); err != nil {
		fmt.Fprintf(os.Stderr, "%s: cannot start %s: %v\n", Tool, argv[0], err)
		return ExitNotStarted
	}
	sigs := make(chan os.Signal, 1)
	signal.Notify(sigs, syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP)
	done := make(chan struct{})
	go func() {
		for {
			select {
			case s := <-sigs:
				_ = cmd.Process.Signal(s)
			case <-done:
				return
			}
		}
	}()
	err := cmd.Wait()
	close(done)
	signal.Stop(sigs)
	if err == nil {
		return 0
	}
	if ee, ok := err.(*exec.ExitError); ok {
		if ws, ok := ee.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
			return ExitSignalBase + int(ws.Signal())
		}
		return ee.ExitCode()
	}
	return ExitNotStarted
}

// readmes are the texts of the README.md every directory the gate makes directly under the work root carries (AGENTS.md "Working
// practices": everything in the work root has a named end), by the directory's name.
var readmes = map[string]string{
	PoolDir: "# compile-pool\n\nThe slot files of the memory gate (tools/cmd/build-gate): one file for each of the build slots, each held with flock by a\nrunning gated command. They hold no data. queue/ holds one ticket file for each gated command that is waiting for a slot,\nheld with flock while it waits: the oldest live ticket takes the next free slot. A ticket nobody holds is a killed gate's and is removed.\n\nOwner: build-gate\nRemoved: never, while any build runs on this machine; the files are re-made when missing.\n",
	"logs":  "# logs\n\nslot-build.jsonl: one line for each command the memory gate ran (who, where, which slot, how many jobs, how long it waited).\n\nOwner: build-gate\nRemoved: the file may be removed or rotated at any time; the gate appends to a new one.\n",
}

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
