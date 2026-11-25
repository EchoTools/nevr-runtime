package buildgate

import (
	"os"
	"strconv"
	"strings"
	"testing"
)

const (
	// The slice as it is on this machine, measured: its control group is under nevr.slice (not directly under the user manager),
	// its memory.high is 12 GiB and its memory.max 16 GiB. The kernel throttles every task of a cgroup that holds more than
	// memory.high, so that is the limit builds must stay under.
	sliceControlGroup = "/user.slice/user-1000.slice/user@1000.service/nevr.slice/nevr-builds.slice"
	sliceHighBytes    = 12884901888
	sliceMaxBytes     = 17179869184
	sliceCurrentBytes = 10653835264
	sliceDirectory    = CgroupRoot + sliceControlGroup
)

// treeOf is a cgroup file system of the test's own: the files it names and no other.
func treeOf(files map[string]string) func(string) ([]byte, error) {
	return func(p string) ([]byte, error) {
		if v, ok := files[p]; ok {
			return []byte(v), nil
		}
		return nil, os.ErrNotExist
	}
}

// sliceProps is what `systemctl --user show` answers for the slice.
func sliceProps(high, max, group string) string {
	return "MemoryHigh=" + high + "\nMemoryMax=" + max + "\nControlGroup=" + group + "\n"
}

// The slice's use is read from the directory systemd names under nevr.slice, and its limit is its memory.high when that is set:
// the headroom is what is left under it, not under the 16 GiB the kernel would only kill at.
func TestSliceReadingTakesCurrentAndTheLowerLimitFromTheSlicesOwnDirectory(t *testing.T) {
	tree := treeOf(map[string]string{
		sliceDirectory + "/memory.current": "10653835264\n",
		sliceDirectory + "/memory.high":    "12884901888\n",
		sliceDirectory + "/memory.max":     "17179869184\n",
	})
	got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree)
	want := SliceReading{Limited: true, LimitBytes: sliceHighBytes, CurrentBytes: sliceCurrentBytes, LimitFrom: "memory.high"}
	if got != want {
		t.Fatalf("reading %+v, want %+v", got, want)
	}
	const availMiB = 100000 // the machine has plenty: the slice is the limit
	if room, wantRoom := Headroom(availMiB, true, got.LimitBytes, got.CurrentBytes, got.Limited), int64(sliceHighBytes-sliceCurrentBytes)/BytesPerMiB; room != wantRoom {
		t.Errorf("headroom %d MiB, want %d MiB (memory.high less what the running builds hold)", room, wantRoom)
	}
}

// A slice over its memory.high has no room: the headroom is negative, not the 16 GiB of memory.max less nothing.
func TestSliceOverItsHighHasNoHeadroom(t *testing.T) {
	const over = 14020000000 // 13.06 GiB, as measured while the slice was stalled
	tree := treeOf(map[string]string{
		sliceDirectory + "/memory.current": "14020000000\n",
		sliceDirectory + "/memory.high":    "12884901888\n",
		sliceDirectory + "/memory.max":     "17179869184\n",
	})
	got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree)
	if room := Headroom(100000, true, got.LimitBytes, got.CurrentBytes, got.Limited); room >= 0 || got.CurrentBytes != over {
		t.Errorf("reading %+v headroom %d MiB, want a negative headroom", got, room)
	}
}

// memory.high "max" is not set: the limit falls back to memory.max.
func TestSliceLimitFallsBackToMaxWhenHighIsNotSet(t *testing.T) {
	tree := treeOf(map[string]string{
		sliceDirectory + "/memory.current": "10653835264\n",
		sliceDirectory + "/memory.high":    "max\n",
		sliceDirectory + "/memory.max":     "17179869184\n",
	})
	got := sliceReadingFrom(sliceProps("infinity", "17179869184", sliceControlGroup), tree)
	if got.LimitBytes != sliceMaxBytes || got.LimitFrom != "memory.max" || !got.Limited {
		t.Errorf("reading %+v, want the limit memory.max", got)
	}
	// a slice with a memory.high and no memory.max is limited by the high
	tree = treeOf(map[string]string{
		sliceDirectory + "/memory.current": "1\n", sliceDirectory + "/memory.high": "12884901888\n", sliceDirectory + "/memory.max": "max\n",
	})
	if got := sliceReadingFrom(sliceProps("12884901888", "infinity", sliceControlGroup), tree); got.LimitBytes != sliceHighBytes || got.LimitFrom != "memory.high" {
		t.Errorf("reading %+v, want the limit memory.high", got)
	}
	// neither set: no limit to read the headroom against
	tree = treeOf(map[string]string{
		sliceDirectory + "/memory.current": "1\n", sliceDirectory + "/memory.high": "max\n", sliceDirectory + "/memory.max": "max\n",
	})
	if got := sliceReadingFrom(sliceProps("infinity", "infinity", sliceControlGroup), tree); got.Limited {
		t.Errorf("reading %+v, want no limit", got)
	}
}

// When both are set the lower one is the limit, whichever knob it is.
func TestSliceLimitIsTheLowerOfHighAndMax(t *testing.T) {
	tree := treeOf(map[string]string{
		sliceDirectory + "/memory.current": "1\n",
		sliceDirectory + "/memory.high":    "17179869184\n", // above the max: unusual, but the lower one still wins
		sliceDirectory + "/memory.max":     "12884901888\n",
	})
	got := sliceReadingFrom(sliceProps("17179869184", "12884901888", sliceControlGroup), tree)
	if got.LimitBytes != sliceHighBytes || got.LimitFrom != "memory.max" {
		t.Errorf("reading %+v, want 12 GiB from memory.max", got)
	}
	// equal limits: the throttle knob is named
	tree = treeOf(map[string]string{
		sliceDirectory + "/memory.current": "1\n", sliceDirectory + "/memory.high": "12884901888\n", sliceDirectory + "/memory.max": "12884901888\n",
	})
	if got := sliceReadingFrom(sliceProps("12884901888", "12884901888", sliceControlGroup), tree); got.LimitFrom != "memory.high" {
		t.Errorf("equal limits: %+v, want memory.high named", got)
	}
}

// A slice no build holds has no cgroup yet (an empty ControlGroup): it holds nothing, and its limits are systemd's properties.
func TestIdleSliceHoldsNothingAndKeepsItsLimits(t *testing.T) {
	got := sliceReadingFrom(sliceProps("12884901888", "17179869184", ""), treeOf(nil))
	want := SliceReading{Limited: true, LimitBytes: sliceHighBytes, CurrentBytes: 0, LimitFrom: "memory.high"}
	if got != want {
		t.Errorf("reading %+v, want %+v", got, want)
	}
}

// A limit file that cannot be read leaves systemd's property for that limit; a file that says "max" overrides a property.
func TestLimitFilesOverrideTheProperties(t *testing.T) {
	// no limit files at all: the properties decide
	tree := treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n"})
	if got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree); got.LimitBytes != sliceHighBytes || got.LimitFrom != "memory.high" {
		t.Errorf("properties only: %+v", got)
	}
	// the kernel says memory.high is unset where the property still names a value: the kernel's word stands
	tree = treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n", sliceDirectory + "/memory.high": "max\n"})
	if got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree); got.LimitBytes != sliceMaxBytes || got.LimitFrom != "memory.max" {
		t.Errorf("file says max: %+v", got)
	}
	// the same for memory.max: the kernel's number stands over the property, and its "max" over a number
	tree = treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n", sliceDirectory + "/memory.high": "max\n", sliceDirectory + "/memory.max": "8589934592\n"})
	if got := sliceReadingFrom(sliceProps("infinity", "17179869184", sliceControlGroup), tree); got.LimitBytes != 8589934592 || got.LimitFrom != "memory.max" {
		t.Errorf("max file differs: %+v", got)
	}
	tree = treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n", sliceDirectory + "/memory.high": "12884901888\n", sliceDirectory + "/memory.max": "max\n"})
	if got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree); got.LimitBytes != sliceHighBytes || got.LimitFrom != "memory.high" {
		t.Errorf("max file says max: %+v", got)
	}
	// the kernel's number differs from the property: the kernel's stands
	tree = treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n", sliceDirectory + "/memory.high": "8589934592\n"})
	if got := sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), tree); got.LimitBytes != 8589934592 {
		t.Errorf("file differs: %+v", got)
	}
}

// A slice that systemd says is running but whose use cannot be read, or reads as text or a negative number, is not taken as empty:
// it says nothing, and the machine's memory decides.
func TestSliceThatCannotBeReadIsNotTakenAsEmpty(t *testing.T) {
	props := sliceProps("12884901888", "17179869184", sliceControlGroup)
	for name, tree := range map[string]func(string) ([]byte, error){
		"absent":   treeOf(nil),
		"garbled":  treeOf(map[string]string{sliceDirectory + "/memory.current": "lots\n"}),
		"negative": treeOf(map[string]string{sliceDirectory + "/memory.current": "-5\n"}),
	} {
		if got := sliceReadingFrom(props, tree); got.Limited {
			t.Errorf("%s memory.current: reading %+v, want none", name, got)
		}
	}
}

// Properties that say nothing usable leave the slice unlimited, whatever order they come in.
func TestSlicePropertiesWithNoLimitLeaveTheSliceUnlimited(t *testing.T) {
	tree := treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n"})
	for _, text := range []string{"", "MemoryHigh=infinity\nMemoryMax=infinity\nControlGroup=" + sliceControlGroup + "\n", "MemoryHigh=x\nMemoryMax=0\nControlGroup=" + sliceControlGroup + "\n", "MemoryMax=-1\nMemoryHigh=-1\n"} {
		if got := sliceReadingFrom(text, tree); got.Limited {
			t.Errorf("%q: reading %+v, want no limit", text, got)
		}
	}
	// the order of the properties does not matter
	rev := "ControlGroup=" + sliceControlGroup + "\nMemoryMax=17179869184\nMemoryHigh=12884901888\n"
	if got := sliceReadingFrom(rev, treeOf(map[string]string{sliceDirectory + "/memory.current": "5\n"})); got.LimitBytes != sliceHighBytes {
		t.Errorf("reversed: %+v", got)
	}
}

// The directory is the control group under the cgroup root; a control group that is not a plain absolute path is refused and read from nowhere.
func TestSliceDirIsUnderTheCgroupRoot(t *testing.T) {
	if dir, ok := sliceDir(sliceControlGroup); !ok || dir != sliceDirectory {
		t.Errorf("sliceDir = %q, %v", dir, ok)
	}
	for _, bad := range []string{"", "nevr-builds.slice", "/a/../../etc", "/a/./b"} {
		if dir, ok := sliceDir(bad); ok {
			t.Errorf("sliceDir(%q) = %q, want none", bad, dir)
		}
	}
	for _, group := range []string{"/a/../etc", "relative/slice"} {
		reads := 0
		count := func(string) ([]byte, error) { reads++; return []byte("1\n"), nil }
		if got := sliceReadingFrom(sliceProps("12884901888", "17179869184", group), count); got.Limited || reads != 0 {
			t.Errorf("control group %q: reading %+v after %d reads, want none and no read", group, got, reads)
		}
	}
}

func TestParseLimit(t *testing.T) {
	for text, want := range map[string]int64{"12884901888\n": sliceHighBytes, " 1 ": 1} {
		if got, ok := parseLimit(text); !ok || got != want {
			t.Errorf("parseLimit(%q) = %d, %v, want %d", text, got, ok, want)
		}
	}
	for _, text := range []string{"max\n", "infinity", "", "0", "-1", "x", "1.5"} {
		if got, ok := parseLimit(text); ok {
			t.Errorf("parseLimit(%q) = %d, want unset", text, got)
		}
	}
}

// The one systemctl call asks for all three properties: an idle slice has no cgroup directory, so its limits come from the properties.
func TestSliceShowAsksForTheLimitsAndTheGroup(t *testing.T) {
	args := strings.Join(sliceShowArgs(), " ")
	for _, want := range []string{"--user show " + SliceName, "-p MemoryHigh", "-p MemoryMax", "-p ControlGroup"} {
		if !strings.Contains(args, want) {
			t.Errorf("systemctl arguments %q lack %q", args, want)
		}
	}
}

const (
	// The slice as measured idle: all of memory.current is page cache.
	idleCurrentBytes  = 8740000000
	idleInactiveBytes = 4360000000
	anonBytes         = 502145024
	statFileKey       = "/memory.stat"
)

func statText(inactive int64) string {
	return "anon 0\nfile 1\ntotal_inactive_file 7\ninactive_file " + strconv.FormatInt(inactive, 10) + "\nactive_file 5\n"
}

func idleTree(current, stat string) func(string) ([]byte, error) {
	files := map[string]string{
		sliceDirectory + "/memory.current": current,
		sliceDirectory + "/memory.high":    "12884901888\n",
		sliceDirectory + "/memory.max":     "17179869184\n",
	}
	if stat != "" {
		files[sliceDirectory+statFileKey] = stat
	}
	return treeOf(files)
}

func readIdle(current, stat string) SliceReading {
	return sliceReadingFrom(sliceProps("12884901888", "17179869184", sliceControlGroup), idleTree(current, stat))
}

// A slice whose memory is all inactive file cache holds nothing the kernel cannot give back: its use is 0 and the headroom is the limit.
func TestSliceOfOnlyInactiveFileCacheHasFullHeadroom(t *testing.T) {
	got := readIdle("8740000000\n", statText(idleCurrentBytes))
	if got.Use() != 0 || got.CurrentBytes != idleCurrentBytes || !got.InactiveKnown {
		t.Fatalf("reading %+v use %d, want use 0 and current kept", got, got.Use())
	}
	if room, want := Headroom(100000, true, got.LimitBytes, got.Use(), got.Limited), int64(sliceHighBytes/BytesPerMiB); room != want {
		t.Errorf("headroom %d MiB, want %d", room, want)
	}
}

// Anonymous memory and active file cache count; inactive file cache does not.
func TestSliceUseIsCurrentLessInactiveFile(t *testing.T) {
	got := readIdle("2502145024\n", statText(2000000000))
	if got.Use() != anonBytes || got.InactiveFileBytes != 2000000000 {
		t.Fatalf("reading %+v use %d, want use %d", got, got.Use(), anonBytes)
	}
	if room, want := Headroom(100000, true, got.LimitBytes, got.Use(), got.Limited), int64((sliceHighBytes-anonBytes)/BytesPerMiB); room != want {
		t.Errorf("headroom %d MiB, want %d", room, want)
	}
}

// A memory.stat that cannot be read, or has no inactive_file, leaves the use at memory.current.
func TestSliceUseFallsBackToCurrentWithoutInactiveFile(t *testing.T) {
	for name, stat := range map[string]string{"absent": "", "no key": "anon 0\nfile 1\ntotal_inactive_file 7\n", "garbled": "inactive_file lots\n", "negative": "inactive_file -4\n"} {
		got := readIdle("8740000000\n", stat)
		if got.Use() != idleCurrentBytes || got.InactiveKnown || !got.Limited {
			t.Errorf("%s: reading %+v use %d, want use %d and unknown", name, got, got.Use(), idleCurrentBytes)
		}
	}
}

// inactive_file above memory.current (the two are read at different moments) never makes the use negative.
func TestSliceUseNeverBelowZero(t *testing.T) {
	got := readIdle("1000\n", statText(5000))
	if got.Use() != 0 {
		t.Errorf("use %d, want 0", got.Use())
	}
}

// The start record keeps memory.current and adds the cache not counted and the use counted.
func TestRecordCarriesInactiveFileAndUse(t *testing.T) {
	var r Record
	r.withSlice(readIdle("2502145024\n", statText(2000000000)))
	if r.SliceCurrentMiB == nil || *r.SliceCurrentMiB != 2502145024/BytesPerMiB || r.SliceInactiveFileMiB == nil || *r.SliceInactiveFileMiB != 2000000000/BytesPerMiB || r.SliceUseMiB == nil || *r.SliceUseMiB != anonBytes/BytesPerMiB {
		t.Errorf("record %+v, want current kept, inactive and use set", r)
	}
	r.withSlice(readIdle("2502145024\n", ""))
	if r.SliceInactiveFileMiB != nil || r.SliceUseMiB == nil || *r.SliceUseMiB != 2502145024/BytesPerMiB {
		t.Errorf("record without memory.stat %+v, want no inactive field and use = current", r)
	}
}

// The working set is read whichever knob is the limit: with memory.high unset the limit is memory.max and the use is still the working set.
func TestSliceUseIsTheWorkingSetUnderMemoryMax(t *testing.T) {
	tree := treeOf(map[string]string{
		sliceDirectory + "/memory.current": "2502145024\n",
		sliceDirectory + "/memory.high":    "max\n",
		sliceDirectory + "/memory.max":     "17179869184\n",
		sliceDirectory + statFileKey:       statText(2000000000),
	})
	got := sliceReadingFrom(sliceProps("infinity", "17179869184", sliceControlGroup), tree)
	if got.LimitFrom != "memory.max" || got.Use() != anonBytes {
		t.Errorf("reading %+v use %d, want memory.max and use %d", got, got.Use(), anonBytes)
	}
}
