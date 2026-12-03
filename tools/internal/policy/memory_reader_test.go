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

// TestAvailableMemoryIsReadOnlyByTheReader holds ADR 0045 decision 8 on every tracked C-family source under src/ and sdk/:
// a line of code that reads available memory is in the reader, or in a file memoryReadNotABound names with its reason. The
// reader and every named file still hold a read, so neither the rule nor an exemption is checked against nothing.
func TestAvailableMemoryIsReadOnlyByTheReader(t *testing.T) {
	t.Parallel()
	root := repoRoot(t)
	out, err := git(t, root, "ls-files", "-z", "--", "src", "sdk")
	if err != nil {
		t.Fatal(err)
	}
	read := map[string]bool{}
	var breaches []string
	for _, rel := range strings.Split(out, "\x00") {
		if rel == "" || !memoryReadSourceExts[path.Ext(rel)] {
			continue
		}
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(rel)))
		if err != nil {
			t.Fatal(err)
		}
		sites := memoryReadSites(string(data))
		if len(sites) == 0 {
			continue
		}
		read[rel] = true
		if rel == memoryReaderFile {
			continue
		}
		if _, ok := memoryReadNotABound[rel]; ok {
			continue
		}
		for _, s := range sites {
			breaches = append(breaches, rel+":"+s)
		}
	}
	sort.Strings(breaches)
	for _, b := range breaches {
		t.Errorf("%s: available memory is read outside the one reader; call nevr_device::MemoryAvailable "+
			"(src/core/device_memory.h, ADR 0045 decision 8), or name the file in memoryReadNotABound with why it is no bound", b)
	}
	if !read[memoryReaderFile] {
		t.Errorf("%s holds no memory read, so this check no longer finds the reader", memoryReaderFile)
	}
	for rel := range memoryReadNotABound {
		if !read[rel] {
			t.Errorf("memoryReadNotABound names %s, which no longer reads available memory: remove the entry", rel)
		}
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
	const comments = `// GlobalMemoryStatusEx's available physical memory
/* ullAvailPhys */
 * "/proc/meminfo"
  std::uint64_t mem = 0;  // read by GlobalMemoryStatusEx inside the reader
`
	if got := memoryReadSites(comments); len(got) != 0 {
		t.Errorf("comments only: want no site, got %v", got)
	}
}
