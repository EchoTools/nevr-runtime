package policy

import (
	"fmt"
	"os"
	"path"
	"path/filepath"
	"sort"
	"strings"
	"testing"
)

// memoryReaderFile is the one reader of the memory a device can still give (docs/adr/0045-cdn-texture-delivery.md decision 8:
// every memory-based bound goes through src/core/device_memory.h).
const memoryReaderFile = "src/core/device_memory.cpp"

// memoryReadKeys are the call shapes that read a device's available memory: Win32 GlobalMemoryStatus(Ex) and its
// ullAvailPhys field, the /proc/meminfo file, sysconf's available-pages name, and Android's ActivityManager availMem field.
var memoryReadKeys = []string{"GlobalMemoryStatus", "ullAvailPhys", `"/proc/meminfo"`, "_SC_AVPHYS_PAGES", `"availMem"`}

// memoryReadNotABound names each file outside the reader that reads available memory for something that is not a bound,
// with what it does with the figure. A file here that no longer holds a key fails, so the list cannot outlive its reason.
var memoryReadNotABound = map[string]string{
	"src/core/system_info.cpp":             "the login profile's memory_total and memory_used report fields (Host::Measure); no limit is taken from them",
	"src/quest/diag/hwdump_os.cpp":         "the hardware dump records /proc/meminfo and sysconf as they are; no limit is taken from them",
	"src/quest/diag/hwdump_android.cpp":    "the hardware dump records ActivityManager's MemoryInfo as it is; no limit is taken from it",
	"src/quest/tests/hwdump_core_test.cpp": "writes a fake /proc/meminfo under a temporary root for the hardware dump's test",
}

// memoryReadSourceExts are the C-family source files the check reads.
var memoryReadSourceExts = map[string]bool{".c": true, ".cc": true, ".cpp": true, ".h": true, ".hpp": true, ".inc": true, ".inl": true}

// memoryReadCode is a line with its comment removed: the text before `//`, and nothing for a line inside or opening a block
// comment (`/*` or a leading `*`). A comment may name a call; only code reads memory.
func memoryReadCode(line string) string {
	trimmed := strings.TrimSpace(line)
	if strings.HasPrefix(trimmed, "/*") || strings.HasPrefix(trimmed, "*") {
		return ""
	}
	if i := strings.Index(line, "//"); i >= 0 {
		return line[:i]
	}
	return line
}

// memoryReadSites returns, for one file's text, "<line>: <key>" for each line of code that holds a memory-read key.
func memoryReadSites(text string) []string {
	var sites []string
	for i, line := range strings.Split(text, "\n") {
		code := memoryReadCode(line)
		for _, key := range memoryReadKeys {
			if strings.Contains(code, key) {
				sites = append(sites, fmt.Sprintf("%d: %s", i+1, key))
			}
		}
	}
	return sites
}

// memoryReadProblems holds ADR 0045 decision 8 on a set of sources (repository path to text): a line of code that reads
// available memory is in the reader, or in a file memoryReadNotABound names with its reason. The reader and every named file
// still hold a read, so neither the rule nor an exemption is checked against nothing.
func memoryReadProblems(files map[string]string) []string {
	read := map[string]bool{}
	var problems []string
	for rel, text := range files {
		sites := memoryReadSites(text)
		if len(sites) == 0 {
			continue
		}
		read[rel] = true
		if _, exempt := memoryReadNotABound[rel]; rel == memoryReaderFile || exempt {
			continue
		}
		for _, s := range sites {
			problems = append(problems, rel+":"+s+": available memory is read outside the one reader; call "+
				"nevr_device::MemoryAvailable (src/core/device_memory.h, ADR 0045 decision 8), or name the file in "+
				"memoryReadNotABound with why it is no bound")
		}
	}
	if !read[memoryReaderFile] {
		problems = append(problems, memoryReaderFile+" holds no memory read, so this check no longer finds the reader")
	}
	for rel := range memoryReadNotABound {
		if !read[rel] {
			problems = append(problems, "memoryReadNotABound names "+rel+", which no longer reads available memory: remove the entry")
		}
	}
	sort.Strings(problems)
	return problems
}

// TestAvailableMemoryIsReadOnlyByTheReader runs memoryReadProblems on every tracked C-family source under src/ and sdk/.
func TestAvailableMemoryIsReadOnlyByTheReader(t *testing.T) {
	t.Parallel()
	root := repoRoot(t)
	out, err := git(t, root, "ls-files", "-z", "--", "src", "sdk")
	if err != nil {
		t.Fatal(err)
	}
	files := map[string]string{}
	for _, rel := range strings.Split(out, "\x00") {
		if rel == "" || !memoryReadSourceExts[path.Ext(rel)] {
			continue
		}
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(rel)))
		if err != nil {
			t.Fatal(err)
		}
		files[rel] = string(data)
	}
	for _, p := range memoryReadProblems(files) {
		t.Error(p)
	}
}

// memoryReadFixture is a tree that keeps the rule: the reader and each exempt file hold one read.
func memoryReadFixture() map[string]string {
	files := map[string]string{memoryReaderFile: "  if (!GlobalMemoryStatusEx(&status)) return false;\n"}
	for rel := range memoryReadNotABound {
		files[rel] = `  ReadTextFile(root, "/proc/meminfo");` + "\n"
	}
	return files
}

// TestAMissingReaderAndAStaleExemptionAreFlagged: the fixture passes; a reader that no longer reads, and an exempt file that
// no longer reads, each fail it.
func TestAMissingReaderAndAStaleExemptionAreFlagged(t *testing.T) {
	t.Parallel()
	if got := memoryReadProblems(memoryReadFixture()); len(got) != 0 {
		t.Fatalf("the fixture keeps the rule: want no problem, got %v", got)
	}
	noReader := memoryReadFixture()
	noReader[memoryReaderFile] = "bool MemoryAvailable(std::uint64_t* bytes) noexcept;\n"
	if got := memoryReadProblems(noReader); len(got) != 1 || !strings.Contains(got[0], "no longer finds the reader") {
		t.Errorf("a reader with no read: want one problem naming it, got %v", got)
	}
	stale := memoryReadFixture()
	stale["src/core/system_info.cpp"] = "  h.memory_total_mb = 0;\n"
	if got := memoryReadProblems(stale); len(got) != 1 || !strings.Contains(got[0], "names src/core/system_info.cpp") {
		t.Errorf("an exempt file with no read: want one problem naming it, got %v", got)
	}
}

// TestTheWindowsEnvsOwnReadIsFlagged: the lines of WindowsEnv::QueryDevice that read the memory themselves
// (src/cdn/env_windows.cpp at 313f6d965) are found, and a comment that names the call is not.
func TestTheWindowsEnvsOwnReadIsFlagged(t *testing.T) {
	t.Parallel()
	const direct = `  MEMORYSTATUSEX memory{};
  memory.dwLength = static_cast<DWORD>(sizeof(memory));
  if (GlobalMemoryStatusEx(&memory) != FALSE) {
    out->have_memory = true;
    out->memory_available = memory.ullAvailPhys;
  }
`
	if got := memoryReadSites(direct); strings.Join(got, ",") != "3: GlobalMemoryStatus,5: ullAvailPhys" {
		t.Errorf("the direct read: want the two lines that read, got %v", got)
	}
	tree := memoryReadFixture()
	tree["src/cdn/env_windows.cpp"] = direct
	if got := memoryReadProblems(tree); len(got) != 2 {
		t.Errorf("the pre-fix Env in a tree that otherwise keeps the rule: want its two lines flagged, got %v", got)
	}
	const comments = `// GlobalMemoryStatusEx's available physical memory
/* ullAvailPhys */
 * "/proc/meminfo"
  std::uint64_t mem = 0;  // read by GlobalMemoryStatusEx inside the reader
`
	if got := memoryReadSites(comments); len(got) != 0 {
		t.Errorf("comments only: want no site, got %v", got)
	}
}
