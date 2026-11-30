// This file extends the native-unit verdict tests to the test-native-one recipe: one native GTest binary, with an
// optional GTEST_FILTER. The recipe must fail close when the filter matches no test, because gtest exits 0 on a run of
// zero tests (measured on gtest 1.17; the review of the recipe's first tip, 3c0f597ab, recorded it). Each case takes the
// real recipe body out of the justfile and runs it under bash, with the cmake configure and build lines replaced by
// no-ops and a shell script standing in for the GTest binary.
package nativeunitverdict_test

import (
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

const (
	// The test-native-one recipe starts at this line of the justfile and ends at the line that is exactly this last
	// body line.
	oneRecipeStart = "test-native-one BIN FILTER=\"\": _vcpkg-quest-host go-tools\n    #!/usr/bin/env bash\n"
	oneRecipeEnd   = `echo "test-native-one: OK"`
	// The configure and build lines this test replaces with no-ops: this package proves the verdict, not a cmake build.
	// The build line names the target through the recipe's own BIN placeholder.
	oneConfigureLine = "{{ gate }} cmake --preset linux-native-debug"
	oneBuildLine     = `{{ gate }} cmake --build --preset linux-native-debug --target "{{ BIN }}"`
	// The target name and filter the fake list and binary stand in for. The recipe interpolates both into its shell.
	oneBin    = "test_equip_init_rules"
	oneFilter = "NoSuchSuite.*"
	// The two gtest outputs the cases need: a filter that matched no test (gtest 1.17 prints this, then exits 0) and a
	// passing run.
	oneZeroTestOutput = `[==========] Running 0 tests from 0 test suites.
[==========] 0 tests from 0 test suites ran. (0 ms total)
[  PASSED  ] 0 tests.
WARNING: filter "NoSuchSuite.*" did not match any test; no tests were run`
	onePassOutput = `[==========] Running 3 tests from 1 test suite.
[==========] 3 tests from 1 test suite ran. (1 ms total)
[  PASSED  ] 3 tests.`
)

// oneRecipeText is the test-native-one recipe's body as the justfile holds it today, with the configure and build
// lines turned into no-ops, the ceiling placeholder filled in, and BIN and FILTER written where just would write them.
// A justfile change that moves or renames the recipe fails this extraction loudly, by name, rather than silently
// testing stale text.
func oneRecipeText(t *testing.T, bin, filter string) string {
	t.Helper()
	text, err := os.ReadFile(filepath.Join(repoRoot(t), "justfile"))
	if err != nil {
		t.Fatal(err)
	}
	s := string(text)
	start := strings.Index(s, oneRecipeStart)
	if start < 0 {
		t.Fatalf("justfile has no %q: the test-native-one recipe moved or was renamed; update this test", oneRecipeStart)
	}
	// Everything from here on is the recipe's own body; the name line and shebang are excluded on purpose, since the
	// body is run as a plain bash command, not as a script file.
	rest := s[start+len(oneRecipeStart):]
	endAt := strings.Index(rest, oneRecipeEnd)
	if endAt < 0 {
		t.Fatalf("test-native-one in the justfile has no %q line", oneRecipeEnd)
	}
	block := rest[:endAt+len(oneRecipeEnd)]
	if !strings.Contains(block, oneConfigureLine) || !strings.Contains(block, oneBuildLine) {
		t.Fatalf("test-native-one no longer contains both lines this test replaces:\n%s", block)
	}
	block = strings.Replace(block, oneConfigureLine, ": # configure skipped by nativeunitverdict", 1)
	block = strings.Replace(block, oneBuildLine, ": # build skipped by nativeunitverdict", 1)
	block = strings.ReplaceAll(block, ceilingToken, ceilingSecond)
	block = strings.ReplaceAll(block, "{{ BIN }}", bin)
	block = strings.ReplaceAll(block, "{{ FILTER }}", filter)
	return block
}

// writeFakeGTest writes an executable shell script at path that prints output and exits with rc.
func writeFakeGTest(t *testing.T, path, output string, rc int) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), dirPerm); err != nil {
		t.Fatal(err)
	}
	body := "#!/bin/sh\n" + eachLine(output) + "exit " + strconv.Itoa(rc) + "\n"
	if err := os.WriteFile(path, []byte(body), scriptPerm); err != nil {
		t.Fatal(err)
	}
}

// eachLine renders text as one printf per line, so the fake's output holds the words exactly.
func eachLine(text string) string {
	var b strings.Builder
	for _, line := range strings.Split(text, "\n") {
		b.WriteString("printf '%s\\n' '")
		b.WriteString(strings.ReplaceAll(line, "'", `'\''`))
		b.WriteString("'\n")
	}
	return b.String()
}

func TestNativeOneZeroMatchFailsClosed(t *testing.T) {
	t.Parallel()
	block := oneRecipeText(t, oneBin, oneFilter)
	dir := t.TempDir()
	bin := filepath.Join(dir, "bin", oneBin)
	writeFakeGTest(t, bin, oneZeroTestOutput, 0)
	writeList(t, dir, []string{bin})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code == 0 {
		t.Fatalf("want a non-zero exit when the filter matches no test, got 0\nstdout:\n%s\nstderr:\n%s", stdout, stderr)
	}
	if strings.Contains(stdout, "test-native-one: OK") {
		t.Errorf("a zero-test run must never let the recipe print the OK line; stdout:\n%s", stdout)
	}
	if !strings.Contains(stderr, "executed no test") {
		t.Errorf("want a FAIL line saying no test executed, got stderr:\n%s", stderr)
	}
}

func TestNativeOnePassingRunPrintsOK(t *testing.T) {
	t.Parallel()
	block := oneRecipeText(t, oneBin, oneFilter)
	dir := t.TempDir()
	bin := filepath.Join(dir, "bin", oneBin)
	writeFakeGTest(t, bin, onePassOutput, 0)
	writeList(t, dir, []string{bin})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code != 0 {
		t.Fatalf("want exit 0 for a passing run, got %d\nstdout:\n%s\nstderr:\n%s", code, stdout, stderr)
	}
	if !strings.Contains(stdout, "test-native-one: OK") {
		t.Errorf("want the OK line when a test ran, got stdout:\n%s", stdout)
	}
	if !strings.Contains(stdout, "exit=0") {
		t.Errorf("want the binary's own exit= line, got stdout:\n%s", stdout)
	}
}

func TestNativeOneFailingBinaryFailsClosed(t *testing.T) {
	t.Parallel()
	block := oneRecipeText(t, oneBin, oneFilter)
	dir := t.TempDir()
	bin := filepath.Join(dir, "bin", oneBin)
	writeFakeGTest(t, bin, onePassOutput, 1)
	writeList(t, dir, []string{bin})

	code, stdout, stderr := runRecipe(t, dir, block)
	if code == 0 {
		t.Fatalf("want a non-zero exit when the binary fails, got 0\nstdout:\n%s\nstderr:\n%s", stdout, stderr)
	}
	if strings.Contains(stdout, "test-native-one: OK") {
		t.Errorf("a failed binary must never let the recipe print the OK line; stdout:\n%s", stdout)
	}
	if !strings.Contains(stdout, "exit=1") {
		t.Errorf("want the failing binary's own exit= line, got stdout:\n%s", stdout)
	}
}
