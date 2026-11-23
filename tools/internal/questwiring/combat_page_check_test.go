package questwiring

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// #2665: `just test-quest-combat` runs src/quest/combat/check/drone_explosion_page.sh after the host tests. That script reads the
// built drone library build/quest-combat-libs/lib221a0a3a2e56d247.so, which only `just build-quest-combat-libs` makes, from the
// reference build's source (NEVR_COMBAT_LIBSRC). With no library and no source the check cannot run, and it says so with the
// word NOT RUN and exits 0; with the source named, a missing library is still a failure; with a library present, a wrong page is a
// failure. The script finds the repository through its own path, so each case copies it into a temporary tree of its own and
// controls exactly which files exist there. No build runs; the NDK tools are fakes that print nothing.

const (
	combatPageScript    = "src/quest/combat/check/drone_explosion_page.sh"
	combatPageHeader    = "src/quest/combat/ec_core.h"
	combatPageLibRel    = "build/quest-combat-libs/lib221a0a3a2e56d247.so"
	combatPageNotRun    = "drone_explosion_page: NOT RUN:"
	combatPageLibsrcEnv = "NEVR_COMBAT_LIBSRC"
	combatPageNDKTools  = "toolchains/llvm/prebuilt/linux-x86_64/bin"
	combatPageFakeTool  = "#!/bin/sh\nexit 0\n"
	combatPageExecMode  = 0o755
	combatPageFileMode  = 0o644
)

// combatPageTree makes a repository-shaped temporary tree holding the script and its header, and returns its root.
func combatPageTree(t *testing.T) string {
	t.Helper()
	tree := t.TempDir()
	for _, rel := range []string{combatPageScript, combatPageHeader} {
		body, err := os.ReadFile(filepath.Join(root(t), rel))
		if err != nil {
			t.Fatal(err)
		}
		dst := filepath.Join(tree, rel)
		if err := os.MkdirAll(filepath.Dir(dst), combatPageExecMode); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(dst, body, combatPageFileMode); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.Chmod(filepath.Join(tree, combatPageScript), combatPageExecMode); err != nil {
		t.Fatal(err)
	}
	return tree
}

// combatPageFakeNDK makes an NDK whose llvm-objdump and llvm-nm run and print nothing, so the page cannot match.
func combatPageFakeNDK(t *testing.T) string {
	t.Helper()
	ndk := t.TempDir()
	bin := filepath.Join(ndk, combatPageNDKTools)
	if err := os.MkdirAll(bin, combatPageExecMode); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"llvm-objdump", "llvm-nm"} {
		if err := os.WriteFile(filepath.Join(bin, name), []byte(combatPageFakeTool), combatPageExecMode); err != nil {
			t.Fatal(err)
		}
	}
	return ndk
}

// runCombatPage runs the copied script with an environment of its own: PATH, a scratch directory, and only the named extras.
func runCombatPage(t *testing.T, tree string, extra ...string) (out string, code int) {
	t.Helper()
	scratch := t.TempDir()
	cmd := exec.CommandContext(t.Context(), "bash", filepath.Join(tree, combatPageScript))
	cmd.Env = append([]string{"PATH=" + os.Getenv("PATH"), "NEVR_TEST_TMP=" + scratch}, extra...)
	var buf bytes.Buffer
	cmd.Stdout = &buf
	cmd.Stderr = &buf
	err := cmd.Run()
	if err != nil {
		if exitErr, ok := err.(*exec.ExitError); ok {
			return buf.String(), exitErr.ExitCode()
		}
		t.Fatal(err)
	}
	return buf.String(), 0
}

// Without the library and without the source it is built from, the check is NOT RUN: it exits 0 and says so, naming the missing
// input and the recipe that makes it. It does not need the NDK to say so.
func TestDronePageCheckSaysNotRunWithoutLibraryAndSource(t *testing.T) {
	t.Parallel()
	tree := combatPageTree(t)
	out, code := runCombatPage(t, tree)
	if code != 0 {
		t.Fatalf("exit %d, want 0 (NOT RUN is not a failure of the page):\n%s", code, out)
	}
	for _, want := range []string{combatPageNotRun, combatPageLibRel, combatPageLibsrcEnv, "just build-quest-combat-libs"} {
		if !strings.Contains(out, want) {
			t.Errorf("output lacks %q:\n%s", want, out)
		}
	}
	if _, err := os.Stat(filepath.Join(tree, combatPageLibRel)); err == nil {
		t.Fatal("the case built a library; it must not exist here")
	}
}

// With the source named and the library absent, the library is a missing build, not an absent input: the check fails.
func TestDronePageCheckFailsWhenSourceIsNamedButLibraryIsMissing(t *testing.T) {
	t.Parallel()
	tree := combatPageTree(t)
	out, code := runCombatPage(t, tree, combatPageLibsrcEnv+"="+t.TempDir(), "ANDROID_NDK_HOME="+combatPageFakeNDK(t))
	if code == 0 {
		t.Fatalf("exit 0, want a failure (the source is named, the library was not built):\n%s", out)
	}
	if strings.Contains(out, combatPageNotRun) {
		t.Errorf("printed NOT RUN although the source is named:\n%s", out)
	}
	if !strings.Contains(out, "is not built") {
		t.Errorf("output lacks the not-built message:\n%s", out)
	}
}

// With the library present and the NDK tools printing nothing, the page is wrong and the check fails, with or without the source.
func TestDronePageCheckFailsWhenLibraryIsPresentAndPageIsWrong(t *testing.T) {
	t.Parallel()
	for _, extra := range [][]string{nil, {combatPageLibsrcEnv + "=" + t.TempDir()}} {
		tree := combatPageTree(t)
		lib := filepath.Join(tree, combatPageLibRel)
		if err := os.MkdirAll(filepath.Dir(lib), combatPageExecMode); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(lib, nil, combatPageFileMode); err != nil {
			t.Fatal(err)
		}
		extra = append(extra, "ANDROID_NDK_HOME="+combatPageFakeNDK(t))
		out, code := runCombatPage(t, tree, extra...)
		if code == 0 {
			t.Fatalf("env %v: exit 0, want a failure (the library is there and the page is wrong):\n%s", extra, out)
		}
		if strings.Contains(out, combatPageNotRun) {
			t.Errorf("env %v: printed NOT RUN with the library present:\n%s", extra, out)
		}
		if !strings.Contains(out, "FAIL:") {
			t.Errorf("env %v: output lacks FAIL:\n%s", extra, out)
		}
	}
}

// questCombatLoop is the check loop of test-quest-combat: from its `ran=0` line through the summary line that names the host tests.
func questCombatLoop(t *testing.T) string {
	t.Helper()
	lines := strings.Split(justfileRecipe(t, "test-quest-combat"), "\n")
	start, end := -1, -1
	for i, line := range lines {
		if strings.TrimSpace(line) == "ran=0" && start < 0 {
			start = i
		}
		if strings.Contains(line, "the combat host tests pass") {
			end = i
		}
	}
	if start < 0 || end < start {
		t.Fatalf("test-quest-combat has no check loop between ran=0 and its summary (start %d, end %d)", start, end)
	}
	return strings.Join(lines[start:end+1], "\n")
}

// runQuestCombatLoop runs the loop of the recipe in a shell of its own, from the directory tree, with the module named (or none).
func runQuestCombatLoop(t *testing.T, tree, module string) (string, int) {
	t.Helper()
	script := "set -euo pipefail\nrunroot=" + shellQuote(t.TempDir()) + "\nmodule=" + shellQuote(module) +
		"\ncd " + shellQuote(tree) + "\n" + questCombatLoop(t) + "\n"
	cmd := exec.CommandContext(t.Context(), "bash", "-c", script)
	cmd.Env = []string{"PATH=" + os.Getenv("PATH")}
	var buf bytes.Buffer
	cmd.Stdout = &buf
	cmd.Stderr = &buf
	if err := cmd.Run(); err != nil {
		if exitErr, ok := err.(*exec.ExitError); ok {
			return buf.String(), exitErr.ExitCode()
		}
		t.Fatal(err)
	}
	return buf.String(), 0
}

// shellQuote quotes one word for bash, with single quotes.
func shellQuote(s string) string {
	return "'" + strings.ReplaceAll(s, "'", `'\''`) + "'"
}

// checkTree makes a tree with a check directory holding the named scripts, each a shell script with the given body.
func checkTree(t *testing.T, checks map[string]string) string {
	t.Helper()
	tree := t.TempDir()
	dir := filepath.Join(tree, "src", "quest", "combat", "check")
	if err := os.MkdirAll(dir, combatPageExecMode); err != nil {
		t.Fatal(err)
	}
	for name, body := range checks {
		if err := os.WriteFile(filepath.Join(dir, name+".sh"), []byte("#!/bin/sh\n"+body+"\n"), combatPageExecMode); err != nil {
			t.Fatal(err)
		}
	}
	return tree
}

const (
	loopPassBody   = "echo passing check ran"
	loopNotRunBody = "echo \"notrun: NOT RUN: its input is missing\"\nexit 0"
	loopFailBody   = "echo failing check\nexit 1"
)

// A check that prints NOT RUN is counted in the recipe's summary, and the recipe still exits 0 when the other checks pass.
func TestTestQuestCombatLoopNamesANotRunCheckAndKeepsItsExit(t *testing.T) {
	t.Parallel()
	tree := checkTree(t, map[string]string{"pass": loopPassBody, "notrun": loopNotRunBody})
	out, code := runQuestCombatLoop(t, tree, "")
	if code != 0 {
		t.Fatalf("exit %d, want 0:\n%s", code, out)
	}
	for _, want := range []string{"notrun: NOT RUN: its input is missing", "NOT RUN: 1 arm64 check(s) did not run: notrun", "2 arm64 check script(s) ran, 1 NOT RUN"} {
		if !strings.Contains(out, want) {
			t.Errorf("output lacks %q:\n%s", want, out)
		}
	}
}

// With no check that prints NOT RUN, the summary counts none.
func TestTestQuestCombatLoopCountsNoNotRunWhenEveryCheckRuns(t *testing.T) {
	t.Parallel()
	tree := checkTree(t, map[string]string{"pass": loopPassBody})
	out, code := runQuestCombatLoop(t, tree, "")
	if code != 0 {
		t.Fatalf("exit %d, want 0:\n%s", code, out)
	}
	if !strings.Contains(out, "1 arm64 check script(s) ran, 0 NOT RUN") || strings.Contains(out, "did not run") {
		t.Errorf("summary is wrong:\n%s", out)
	}
}

// A check that fails stops the recipe before its summary: the host tests' result and a failed check both stay failures.
func TestTestQuestCombatLoopFailsWhenACheckFails(t *testing.T) {
	t.Parallel()
	tree := checkTree(t, map[string]string{"fail": loopFailBody, "pass": loopPassBody})
	out, code := runQuestCombatLoop(t, tree, "")
	if code == 0 {
		t.Fatalf("exit 0, want a failure from the failing check:\n%s", out)
	}
	if strings.Contains(out, "the combat host tests pass") {
		t.Errorf("printed the summary after a failed check:\n%s", out)
	}
}

// The real page check, in a tree with no library and no named source, is NOT RUN through the recipe: the recipe exits 0 and counts it.
func TestTestQuestCombatLoopCountsTheDronePageCheckAsNotRun(t *testing.T) {
	t.Parallel()
	tree := combatPageTree(t)
	out, code := runQuestCombatLoop(t, tree, "")
	if code != 0 {
		t.Fatalf("exit %d, want 0 (the page check did not run; the host tests passed):\n%s", code, out)
	}
	for _, want := range []string{combatPageNotRun, "1 arm64 check script(s) ran, 1 NOT RUN"} {
		if !strings.Contains(out, want) {
			t.Errorf("output lacks %q:\n%s", want, out)
		}
	}
}

// Named as the module, a check runs alone: the other checks are not in the loop, so they are not counted.
func TestTestQuestCombatLoopRunsOnlyTheNamedModule(t *testing.T) {
	t.Parallel()
	tree := checkTree(t, map[string]string{"fail": loopFailBody, "notrun": loopNotRunBody, "pass": loopPassBody})
	out, code := runQuestCombatLoop(t, tree, "pass")
	if code != 0 {
		t.Fatalf("exit %d, want 0 (only pass runs):\n%s", code, out)
	}
	if !strings.Contains(out, "1 arm64 check script(s) ran, 0 NOT RUN") {
		t.Errorf("summary is wrong:\n%s", out)
	}
}

// justfileRecipe returns the text of one recipe: its header line and the indented body that follows, up to the next line that
// starts at column 0 with a name or a comment.
func justfileRecipe(t *testing.T, name string) string {
	t.Helper()
	lines := strings.Split(read(t, "justfile"), "\n")
	start := -1
	for i, line := range lines {
		if strings.HasPrefix(line, name+" ") || line == name+":" {
			start = i
			break
		}
	}
	if start < 0 {
		t.Fatalf("justfile has no recipe %s", name)
	}
	end := start + 1
	for end < len(lines) && (strings.HasPrefix(lines[end], " ") || strings.HasPrefix(lines[end], "\t") || lines[end] == "") {
		end++
	}
	return strings.Join(lines[start:end], "\n")
}
