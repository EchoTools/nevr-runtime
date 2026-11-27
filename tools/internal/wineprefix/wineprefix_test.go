// Tests of tools/lib/wine_prefix.sh, the one place that decides which Wine prefix a recipe's `wine` runs in. Each case
// runs the real shell function with a fake `wineboot` first on PATH, so no Wine starts and no prefix of the machine is read.
package wineprefix_test

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"strings"
	"testing"
)

// File and directory modes of what a test writes.
const (
	filePerm = 0o644
	dirPerm  = 0o755
	exePerm  = 0o755
)

// repoRoot is the checkout this test file is in (tools/internal/wineprefix/ is three levels below it).
func repoRoot(t *testing.T) string {
	t.Helper()
	_, file, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("runtime.Caller failed")
	}
	return filepath.Join(filepath.Dir(file), "..", "..", "..")
}

// fakeWineboot is the stand-in for `wineboot -i`: it counts its calls in $FAKE_COUNT and, unless $FAKE_NO_Z is set, makes
// the prefix the way wineboot does (drive_c, dosdevices/c: and dosdevices/z: -> /).
const fakeWineboot = `#!/bin/sh
fd9=closed; if [ -e /proc/self/fd/9 ]; then fd9=open; fi
echo "run display=${DISPLAY-unset} wayland=${WAYLAND_DISPLAY-unset} fd9=$fd9" >> "$FAKE_COUNT"
mkdir -p "$WINEPREFIX/drive_c" "$WINEPREFIX/dosdevices"
ln -sfn ../drive_c "$WINEPREFIX/dosdevices/c:"
if [ -z "$FAKE_NO_Z" ]; then ln -sfn / "$WINEPREFIX/dosdevices/z:"; fi
`

type run struct {
	out   string
	err   string
	code  int
	count int
	calls string
	home  string
}

// ensure runs wine_prefix_ensure in a clean environment. env entries are KEY=VALUE additions.
func ensure(t *testing.T, env ...string) run {
	t.Helper()
	dir := t.TempDir()
	bin := filepath.Join(dir, "bin")
	home := filepath.Join(dir, "home")
	for _, d := range []string{bin, home} {
		if err := os.MkdirAll(d, dirPerm); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.WriteFile(filepath.Join(bin, "wineboot"), []byte(fakeWineboot), exePerm); err != nil {
		t.Fatal(err)
	}
	count := filepath.Join(dir, "count")
	root := repoRoot(t)
	script := "source " + filepath.Join(root, "tools/lib/work_root.sh") + "; source " + filepath.Join(root, "tools/lib/wine_prefix.sh") +
		`; wine_prefix_ensure; rc=$?; echo "WP=$(env | sed -n 's/^WINEPREFIX=//p')"; exit $rc`
	cmd := exec.Command("bash", "-c", script)
	cmd.Dir = dir // not a git checkout (the work root does not depend on one: it is the override, else the per-user cache root)
	cmd.Env = append([]string{"PATH=" + bin + ":" + os.Getenv("PATH"), "HOME=" + home, "FAKE_COUNT=" + count,
		"GIT_CEILING_DIRECTORIES=" + dir}, env...)
	var so, se strings.Builder
	cmd.Stdout, cmd.Stderr = &so, &se
	err := cmd.Run()
	r := run{out: so.String(), err: se.String(), home: home}
	if err != nil {
		ee, ok := err.(*exec.ExitError)
		if !ok {
			t.Fatal(err)
		}
		r.code = ee.ExitCode()
	}
	if b, rerr := os.ReadFile(count); rerr == nil {
		r.calls = string(b)
		r.count = strings.Count(r.calls, "run")
	}
	return r
}

func TestCallerPrefixWinsAndIsNotRewritten(t *testing.T) {
	p := t.TempDir()
	if err := os.MkdirAll(filepath.Join(p, "dosdevices"), dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("/", filepath.Join(p, "dosdevices", "z:")); err != nil {
		t.Fatal(err)
	}
	r := ensure(t, "WINEPREFIX="+p, "NEVR_RUNTIME_WORK_ROOT="+t.TempDir())
	if r.code != 0 || !strings.Contains(r.out, "WP="+p+"\n") || r.count != 0 {
		t.Fatalf("code=%d count=%d out=%q err=%q", r.code, r.count, r.out, r.err)
	}
	if !strings.Contains(r.err, "wine-prefix: using "+p+" (set by the caller") {
		t.Fatalf("the prefix used was not logged: %q", r.err)
	}
}

func TestCallerPrefixWithoutZIsRefused(t *testing.T) {
	p := t.TempDir()
	r := ensure(t, "WINEPREFIX="+p, "NEVR_RUNTIME_WORK_ROOT="+t.TempDir())
	if r.code == 0 || !strings.Contains(r.err, p+" (WINEPREFIX) has no dosdevices/z: link") {
		t.Fatalf("code=%d err=%q", r.code, r.err)
	}
}

func TestOwnPrefixIsMadeOnceUnderTheWorkRoot(t *testing.T) {
	root := t.TempDir()
	want := filepath.Join(root, "wine-prefix", "gtest")
	r := ensure(t, "NEVR_RUNTIME_WORK_ROOT="+root, "DISPLAY=:9", "WAYLAND_DISPLAY=wayland-9")
	if r.code != 0 || !strings.Contains(r.out, "WP="+want+"\n") || r.count != 1 {
		t.Fatalf("code=%d count=%d out=%q err=%q", r.code, r.count, r.out, r.err)
	}
	if !strings.Contains(r.calls, "display=unset wayland=unset") {
		t.Fatalf("wineboot ran with a display: %q", r.calls)
	}
	if !strings.Contains(r.calls, "fd9=closed") {
		t.Fatalf("wineboot inherited the creation lock: %q", r.calls)
	}
	if !strings.Contains(r.err, "wine-prefix: using "+want+" (made by the recipe") {
		t.Fatalf("the prefix used was not logged: %q", r.err)
	}
	if target, err := os.Readlink(filepath.Join(want, "dosdevices", "z:")); err != nil || target != "/" {
		t.Fatalf("z: is not a link to /: %q %v", target, err)
	}
	if _, err := os.Stat(filepath.Join(want, ".nevr-prefix-ready")); err != nil {
		t.Fatal("the ready marker was not written")
	}
	if _, err := os.Stat(filepath.Join(r.home, ".wine")); err == nil {
		t.Fatal("the machine's default prefix was made")
	}
}

func TestMadeOnceIsReusedNotMadeAgain(t *testing.T) {
	root := t.TempDir()
	p := filepath.Join(root, "wine-prefix", "gtest")
	if err := os.MkdirAll(filepath.Join(p, "dosdevices"), dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink("/", filepath.Join(p, "dosdevices", "z:")); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(p, ".nevr-prefix-ready"), nil, filePerm); err != nil {
		t.Fatal(err)
	}
	r := ensure(t, "NEVR_RUNTIME_WORK_ROOT="+root)
	if r.code != 0 || r.count != 0 || !strings.Contains(r.out, "WP="+p+"\n") {
		t.Fatalf("code=%d count=%d out=%q err=%q", r.code, r.count, r.out, r.err)
	}
}

func TestPrefixMadeWithoutZIsRefusedAndNotMarked(t *testing.T) {
	root := t.TempDir()
	p := filepath.Join(root, "wine-prefix", "gtest")
	r := ensure(t, "NEVR_RUNTIME_WORK_ROOT="+root, "FAKE_NO_Z=1")
	if r.code == 0 || !strings.Contains(r.err, p+" was made without a dosdevices/z: link") {
		t.Fatalf("code=%d err=%q", r.code, r.err)
	}
	if _, err := os.Stat(filepath.Join(p, ".nevr-prefix-ready")); err == nil {
		t.Fatal("a prefix without z: was marked ready")
	}
}

func TestMarkedPrefixThatLostZIsBroken(t *testing.T) {
	root := t.TempDir()
	p := filepath.Join(root, "wine-prefix", "gtest")
	if err := os.MkdirAll(p, dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(p, ".nevr-prefix-ready"), nil, filePerm); err != nil {
		t.Fatal(err)
	}
	r := ensure(t, "NEVR_RUNTIME_WORK_ROOT="+root)
	if r.code == 0 || !strings.Contains(r.err, p+" is broken") || r.count != 0 {
		t.Fatalf("code=%d count=%d err=%q", r.code, r.count, r.err)
	}
}

func TestNoWorkRootNamesTheVariable(t *testing.T) {
	// An empty HOME and no XDG_CACHE_HOME leave work_root.sh no per-user cache root to default to (the last HOME wins).
	r := ensure(t, "HOME=")
	if r.code == 0 || !strings.Contains(r.err, "no wine prefix: WINEPREFIX is not set and NEVR_RUNTIME_WORK_ROOT is empty") || r.count != 0 {
		t.Fatalf("code=%d count=%d err=%q", r.code, r.count, r.err)
	}
}

func TestCallerPrefixWhoseZPointsElsewhereIsRefused(t *testing.T) {
	p := t.TempDir()
	if err := os.MkdirAll(filepath.Join(p, "dosdevices"), dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(p, filepath.Join(p, "dosdevices", "z:")); err != nil {
		t.Fatal(err)
	}
	r := ensure(t, "WINEPREFIX="+p, "NEVR_RUNTIME_WORK_ROOT="+t.TempDir())
	if r.code == 0 || !strings.Contains(r.err, "has no dosdevices/z: link") {
		t.Fatalf("code=%d err=%q", r.code, r.err)
	}
}

// minWineRuns is the number of `wine "<binary>"` runs in the justfile when the check was written (two in test-auth-unit, three in
// test-scripting), so a pattern that stops matching fails the test instead of passing it empty.
const minWineRuns = 5

// Every recipe of the justfile that runs `wine` decides its prefix first, through wine_prefix_ensure: a recipe that runs wine
// with no WINEPREFIX of its own falls back to the machine's default prefix, which can lack the z: drive.
func TestEveryRecipeThatRunsWineEnsuresThePrefixFirst(t *testing.T) {
	data, err := os.ReadFile(filepath.Join(repoRoot(t), "justfile"))
	if err != nil {
		t.Fatal(err)
	}
	wineRun := regexp.MustCompile(`[ \t]wine[ \t]+"`)
	recipe, ensured, ran := "", false, 0
	for _, line := range strings.Split(string(data), "\n") {
		if line != "" && line[0] != ' ' && line[0] != '\t' && line[0] != '#' && strings.Contains(line, ":") {
			recipe, ensured = line, false
			continue
		}
		if strings.HasPrefix(strings.TrimSpace(line), "#") {
			continue
		}
		if strings.Contains(line, "wine_prefix_ensure") {
			ensured = true
		}
		if wineRun.MatchString(line) {
			ran++
			if !ensured {
				t.Errorf("recipe %q runs wine before wine_prefix_ensure: %s", recipe, strings.TrimSpace(line))
			}
		}
	}
	if ran < minWineRuns {
		t.Fatalf("found %d wine runs in the justfile, want at least %d: the pattern no longer matches", ran, minWineRuns)
	}
}
