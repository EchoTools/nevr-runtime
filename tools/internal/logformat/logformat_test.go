// Package logformat checks the printf guard of the logging wrappers (docs/standards/logging.md, Rule 18):
// a Log() call whose conversions and arguments disagree FAILS to compile with the PC build's flags, and a
// consistent call compiles. The fixtures include the real headers, so the check tests the declarations the
// runtime uses, not a copy of them.
package logformat

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The PC build's compile flags (CMakeLists.txt, the MINGW branch of the warning options), compile-only.
var pcFlags = []string{
	"-std=c++17",
	"-fsyntax-only",
	"-Wall", "-Wextra", "-Werror", "-Werror=format",
	"-Wno-unknown-pragmas", "-Wno-unused-parameter", "-Wno-cast-function-type", "-Wno-sign-compare",
	"-Wno-maybe-uninitialized", "-Wno-pragma-once-outside-header", "-Wno-conversion-null",
	"-Wno-delete-non-virtual-dtor", "-Wno-reorder",
	"-DWINVER=0x0A00", "-D_WIN32_WINNT=0x0A00", "-D_WINDOWS", "-DNDEBUG",
}

// compile runs the MinGW C++ compiler on one fixture and returns its exit code and output.
func compile(t *testing.T, fixture string) (int, string) {
	t.Helper()
	root, err := filepath.Abs(filepath.Join("..", "..", ".."))
	if err != nil {
		t.Fatalf("repo root: %v", err)
	}
	cxx := os.Getenv("NEVR_MINGW_CXX")
	if cxx == "" {
		cxx = "x86_64-w64-mingw32-g++"
	}
	if _, err := exec.LookPath(cxx); err != nil {
		t.Fatalf("the MinGW compiler %q is not on PATH (set NEVR_MINGW_CXX): the check did not run: %v", cxx, err)
	}
	args := append(append([]string{}, pcFlags...),
		"-I", filepath.Join(root, "src"), "-I", filepath.Join(root, "sdk", "include"),
		filepath.Join("testdata", fixture))
	var out bytes.Buffer
	cmd := exec.Command(cxx, args...)
	cmd.Stdout, cmd.Stderr = &out, &out
	err = cmd.Run()
	if err == nil {
		return 0, out.String()
	}
	if ee, ok := err.(*exec.ExitError); ok {
		return ee.ExitCode(), out.String()
	}
	t.Fatalf("%s: could not run %s: %v", fixture, cxx, err)
	return -1, ""
}

// TestConsistentLogCallCompiles: a Log() call whose conversions match its arguments compiles with the PC flags.
func TestConsistentLogCallCompiles(t *testing.T) {
	if rc, out := compile(t, "good_log.cpp"); rc != 0 {
		t.Fatalf("a consistent Log() call did not compile (exit %d):\n%s", rc, out)
	}
}

// TestMismatchedLogCallFails: a Log() call whose %llu has an int argument must FAIL to compile with the PC flags,
// and the diagnostic must be the format check (-Werror=format), not some other error.
func TestMismatchedLogCallFails(t *testing.T) {
	rc, out := compile(t, "bad_log.cpp")
	if rc == 0 {
		t.Fatalf("a mismatched Log() call compiled with -Werror=format: the printf attribute is missing from Log()'s declaration (src/core/logging.h)")
	}
	if !strings.Contains(out, "-Werror=format") {
		t.Fatalf("the mismatched Log() call failed to compile, but not on the format check:\n%s", out)
	}
}

// TestConsistentWrapperCallsCompile: consistent calls through NEVR_PRINTF_FMT and NEVR_PRINTF_CHANNEL compile.
func TestConsistentWrapperCallsCompile(t *testing.T) {
	if rc, out := compile(t, "good_wrappers.cpp"); rc != 0 {
		t.Fatalf("consistent wrapper calls did not compile (exit %d):\n%s", rc, out)
	}
}

// TestMismatchedWrapperCallsFail: a mismatched call through each of the other two macros fails on the format check, so an
// emptied NEVR_PRINTF_FMT or NEVR_PRINTF_CHANNEL is caught.
func TestMismatchedWrapperCallsFail(t *testing.T) {
	for _, fixture := range []string{"bad_fmt.cpp", "bad_channel.cpp"} {
		rc, out := compile(t, fixture)
		if rc == 0 {
			t.Fatalf("%s compiled with -Werror=format: its printf attribute macro is empty (sdk/include/nevr/printf_format.h)", fixture)
		}
		if !strings.Contains(out, "-Werror=format") {
			t.Fatalf("%s failed to compile, but not on the format check:\n%s", fixture, out)
		}
	}
}
