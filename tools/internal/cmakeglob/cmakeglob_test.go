package cmakeglob

import (
	"strings"
	"testing"
)

const dirCMake = `file(GLOB NEVR_RUNTIME_PATCH_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_PATCH_SOURCES})
`

const topCMake = "add_subdirectory(patch)\n"

// files is a fake repository: the texts by path, and a missing path is absent.
func files(m map[string]string) func(string) (string, bool) {
	return func(rel string) (string, bool) {
		s, ok := m[rel]
		return s, ok
	}
}

func repo(dirText, top string) func(string) (string, bool) {
	return files(map[string]string{
		"src/runtime/patch/CMakeLists.txt": dirText,
		"src/runtime/patch/hook.cpp":       "",
		TopCMake:                           top,
	})
}

func TestARegisteredFileHasNoProblem(t *testing.T) {
	if got := Problems(repo(dirCMake, topCMake), "src/runtime/patch/CMakeLists.txt", "hook.cpp"); len(got) != 0 {
		t.Fatalf("a registered file has problems: %q", got)
	}
}

// Each case removes or breaks one of the four facts the rule checks, and names the problem it must report.
func TestEachBrokenFactIsReported(t *testing.T) {
	cases := []struct {
		name string
		read func(string) (string, bool)
		want string
	}{
		{
			name: "no glob",
			read: repo(strings.Replace(dirCMake, "file(GLOB", "# file(GLOB", 1), topCMake),
			want: "does not glob *.cpp",
		},
		{
			name: "a glob in a comment is not a glob",
			read: repo("# "+dirCMake, topCMake),
			want: "does not glob *.cpp",
		},
		{
			name: "excluded by REMOVE_ITEM",
			read: repo(dirCMake+`list(REMOVE_ITEM NEVR_RUNTIME_PATCH_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/hook.cpp")`+"\n", topCMake),
			want: "excludes hook.cpp",
		},
		{
			name: "the glob is not fed to nevr_runtime",
			read: repo(strings.Replace(dirCMake, "target_sources(nevr_runtime", "target_sources(some_other_target", 1), topCMake),
			want: "does not feed NEVR_RUNTIME_PATCH_SOURCES to nevr_runtime",
		},
		{
			name: "the file is missing",
			read: files(map[string]string{
				"src/runtime/patch/CMakeLists.txt": dirCMake,
				TopCMake:                           topCMake,
			}),
			want: "src/runtime/patch/hook.cpp does not exist",
		},
		{
			name: "the top file does not add the directory",
			read: repo(dirCMake, "# add_subdirectory(patch)\n"),
			want: "does not add_subdirectory(patch)",
		},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			got := Problems(c.read, "src/runtime/patch/CMakeLists.txt", "hook.cpp")
			if !containsLine(got, c.want) {
				t.Fatalf("want a problem containing %q, got %q", c.want, got)
			}
		})
	}
}

func containsLine(lines []string, want string) bool {
	for _, l := range lines {
		if strings.Contains(l, want) {
			return true
		}
	}
	return false
}
