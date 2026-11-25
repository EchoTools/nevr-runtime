// Package nativeunitverdict tests the verdict of the test-native-unit recipe (justfile): the loop that runs each binary
// build/linux-native-debug/native_unit_tests.list names and decides OK or FAIL. Each case takes the real recipe body out of the
// justfile and runs it under bash, with the cmake configure and build lines replaced by no-ops (this package builds nothing)
// and a list naming small shell scripts that stand in for the GTest binaries. A binary that exits non-zero makes the recipe
// exit non-zero, name the count on its FAIL line and never print "test-native-unit: OK"; a recipe that dropped its failure
// count would print the binary's own exit= line, then OK, and exit 0.
package nativeunitverdict_test

import (
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"strings"
	"testing"
)

const (
	// The recipe starts at this line of the justfile and ends at the line that is exactly this last body line.
	recipeStart = "test-native-unit: _vcpkg-quest-host go-tools\n    #!/usr/bin/env bash\n"
	recipeEnd   = `echo "test-native-unit: OK"`
	// The two configure/build lines this test replaces with no-ops: this package proves the loop and the verdict, not
	// a cmake build.
	configureLine = "{{ gate }} cmake --preset linux-native-debug"
	buildLine     = "{{ gate }} cmake --build --preset linux-native-debug"
	// The recipe's own ceiling placeholder, filled in with a small value so a runaway fake binary cannot stall the test.
	ceilingToken  = "{{ test_ceiling_s }}"
	ceilingSecond = "5"
	// Permissions for the fake binaries and the list file this test writes.
	scriptPerm = 0o755
	filePerm   = 0o644
	dirPerm    = 0o755
)

// recipeText is the test-native-unit recipe's body as the justfile holds it today, with the configure and build
// lines turned into no-ops and the ceiling placeholder filled in. A justfile change that moves or renames the recipe
// fails this extraction loudly, by name, rather than silently testing stale text.
func recipeText(t *testing.T) string {
	t.Helper()
	text, err := os.ReadFile(filepath.Join(repoRoot(t), "justfile"))
	if err != nil {
		t.Fatal(err)
	}
	s := string(text)
	start := strings.Index(s, recipeStart)
	if start < 0 {
		t.Fatalf("justfile has no %q: the test-native-unit recipe moved or was renamed; update this test", recipeStart)
	}
	// Everything from here on is the recipe's own body; recipeStart (the recipe's name line plus its shebang line) is
	// excluded on purpose, since running it as a plain bash command, not a script file, would try to execute the
	// recipe's own name as a command.
	rest := s[start+len(recipeStart):]
	endAt := strings.Index(rest, recipeEnd)
	if endAt < 0 {
		t.Fatalf("test-native-unit in the justfile has no %q line", recipeEnd)
	}
	block := rest[:endAt+len(recipeEnd)]
	if !strings.Contains(block, configureLine) || !strings.Contains(block, buildLine) {
		t.Fatalf("test-native-unit no longer contains both configure lines this test replaces:\n%s", block)
	}
	block = strings.Replace(block, configureLine, ": # configure skipped by nativeunitverdict", 1)
	block = strings.Replace(block, buildLine, ": # build skipped by nativeunitverdict", 1)
	block = strings.ReplaceAll(block, ceilingToken, ceilingSecond)
	return block
}

func repoRoot(t *testing.T) string {
	t.Helper()
	_, file, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("runtime.Caller failed")
	}
	// tools/internal/nativeunitverdict/ is three levels below the repository root.
	return filepath.Join(filepath.Dir(file), "..", "..", "..")
}

// fakeBinary is a tiny shell script standing in for a GTest binary: it exits with the code its name encodes.
const fakeBinaryTemplate = "#!/bin/sh\necho ran\nexit %d\n"

// writeFakeBinary writes an executable script at path that exits with rc.
func writeFakeBinary(t *testing.T, path string, rc int) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), dirPerm); err != nil {
		t.Fatal(err)
	}
	body := strings.Replace(fakeBinaryTemplate, "%d", strconv.Itoa(rc), 1)
	if err := os.WriteFile(path, []byte(body), scriptPerm); err != nil {
		t.Fatal(err)
	}
}

// runRecipe runs the extracted recipe body in dir (which must already hold build/linux-native-debug/native_unit_tests.list)
// and returns its exit code, stdout and stderr.
func runRecipe(t *testing.T, dir, block string) (exitCode int, stdout, stderr string) {
	t.Helper()
	cmd := exec.Command("bash", "-c", block)
	cmd.Dir = dir
	var so, se strings.Builder
	cmd.Stdout, cmd.Stderr = &so, &se
	err := cmd.Run()
	stdout, stderr = so.String(), se.String()
	if err == nil {
		return 0, stdout, stderr
	}
	exitErr, ok := err.(*exec.ExitError)
	if !ok {
		t.Fatalf("recipe did not run: %v\nstdout:\n%s\nstderr:\n%s", err, stdout, stderr)
	}
	return exitErr.ExitCode(), stdout, stderr
}

// listPath is the fixed relative path the recipe itself reads the list from.
const listPath = "build/linux-native-debug/native_unit_tests.list"

func writeList(t *testing.T, dir string, binPaths []string) {
	t.Helper()
	full := filepath.Join(dir, listPath)
	if err := os.MkdirAll(filepath.Dir(full), dirPerm); err != nil {
		t.Fatal(err)
	}
	content := strings.Join(binPaths, "\n")
	if len(binPaths) > 0 {
		content += "\n"
	}
	if err := os.WriteFile(full, []byte(content), filePerm); err != nil {
		t.Fatal(err)
	}
}

func TestAllBinariesPassingPrintsOK(t *testing.T) {
	t.Parallel()
	block := recipeText(t)
	dir := t.TempDir()
	a := filepath.Join(dir, "bin", "test_a")
	b := filepath.Join(dir, "bin", "test_b")
	writeFakeBinary(t, a, 0)
	writeFakeBinary(t, b, 0)
	writeList(t, dir, []string{a, b})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code != 0 {
		t.Fatalf("want exit 0, got %d\nstdout:\n%s\nstderr:\n%s", code, stdout, stderr)
	}
	if !strings.Contains(stdout, "test-native-unit: OK") {
		t.Errorf("want the OK line when every binary passed, got stdout:\n%s", stdout)
	}
	if !strings.Contains(stdout, "test_a exit=0") || !strings.Contains(stdout, "test_b exit=0") {
		t.Errorf("want both binaries' own exit= lines, got stdout:\n%s", stdout)
	}
}

func TestOneFailingBinaryFailsClosedAndNeverPrintsOK(t *testing.T) {
	t.Parallel()
	block := recipeText(t)
	dir := t.TempDir()
	a := filepath.Join(dir, "bin", "test_a")
	b := filepath.Join(dir, "bin", "test_medigun_rules")
	writeFakeBinary(t, a, 0)
	writeFakeBinary(t, b, 1)
	writeList(t, dir, []string{a, b})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code == 0 {
		t.Fatalf("want a non-zero exit when one binary failed, got 0\nstdout:\n%s\nstderr:\n%s", stdout, stderr)
	}
	if strings.Contains(stdout, "test-native-unit: OK") {
		t.Errorf("a failed binary must never let the recipe print the OK line; stdout:\n%s", stdout)
	}
	if !strings.Contains(stdout, "test_medigun_rules exit=1") {
		t.Errorf("want the failing binary's own exit= line, got stdout:\n%s", stdout)
	}
	if !strings.Contains(stderr, "test-native-unit: FAIL") || !strings.Contains(stderr, "1 binaries failed") {
		t.Errorf("want a FAIL line naming exactly 1 failed binary on stderr, got:\n%s", stderr)
	}
}

func TestTwoFailingBinariesAreBothCounted(t *testing.T) {
	t.Parallel()
	block := recipeText(t)
	dir := t.TempDir()
	a := filepath.Join(dir, "bin", "test_a")
	b := filepath.Join(dir, "bin", "test_b")
	writeFakeBinary(t, a, 1)
	writeFakeBinary(t, b, 1)
	writeList(t, dir, []string{a, b})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code == 0 {
		t.Fatalf("want a non-zero exit when both binaries failed, got 0\nstdout:\n%s\nstderr:\n%s", stdout, stderr)
	}
	if !strings.Contains(stderr, "2 binaries failed") {
		t.Errorf("want a FAIL line naming exactly 2 failed binaries, got:\n%s", stderr)
	}
	if strings.Contains(stdout, "test-native-unit: OK") {
		t.Errorf("two failed binaries must never let the recipe print the OK line, stdout:\n%s", stdout)
	}
}

func TestMissingListFailsClosed(t *testing.T) {
	t.Parallel()
	block := recipeText(t)
	dir := t.TempDir()
	// No build/linux-native-debug/native_unit_tests.list is written at all.

	code, stdout, stderr := runRecipe(t, dir, block)
	if code == 0 {
		t.Fatalf("want a non-zero exit with no list file, got 0\nstdout:\n%s\nstderr:\n%s", stdout, stderr)
	}
	if !strings.Contains(stderr, "missing or empty") {
		t.Errorf("want the missing-or-empty FAIL line, got stderr:\n%s", stderr)
	}
	if strings.Contains(stdout, "test-native-unit: OK") {
		t.Errorf("a missing list must never let the recipe print the OK line, stdout:\n%s", stdout)
	}
}
