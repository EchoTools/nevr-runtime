package main

import (
	"bytes"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/gameharness"
)

// Values of the command's tests.
const (
	testDirMode  = 0o755
	testFileMode = 0o644
	testUID      = 4242
	testYear     = 2026
	testDay      = 27
	testHour     = 13
	testMinute   = 4
	testSecond   = 5
)

func mkfile(t *testing.T, p string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(p), testDirMode); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(p, []byte("name: invite\nsteps: []\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
}

// tempCheckout is a checkout top holding the invite scenario file.
func tempCheckout(t *testing.T) checkout {
	t.Helper()
	top, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	mkfile(t, filepath.Join(top, "tools/scenario/scenarios/invite.yaml"))
	return checkout{top: top, main: top}
}

// required is every required flag with a value.
func required(co checkout) []string {
	return []string{"-scenario", "invite", "-install", "/srv/pristine", "-prefix", "/srv/prefix", "-account", "client", "-saved-sign-in", "/srv/creds/client"}
}

func noWorkRoot() (string, error) { return "", errors.New("the default work root was asked for") }

func TestAScenarioNameResolvesToItsFileUnderTheCheckoutsScenarios(t *testing.T) {
	co := tempCheckout(t)
	path, name, err := resolveScenario(co.top, "invite")
	if err != nil || path != filepath.Join(co.top, "tools/scenario/scenarios/invite.yaml") || name != "invite" {
		t.Fatalf("path %q name %q err %v", path, name, err)
	}
}

func TestAScenarioNameWithNoFileIsAnErrorNamingThePathTried(t *testing.T) {
	co := tempCheckout(t)
	_, _, err := resolveScenario(co.top, "no_such_scenario")
	if want := filepath.Join(co.top, "tools/scenario/scenarios/no_such_scenario.yaml"); err == nil || !strings.Contains(err.Error(), want) {
		t.Fatalf("err %v, want one naming %s", err, want)
	}
}

func TestAScenarioPathIsUsedAsItIsAndNamedByItsFile(t *testing.T) {
	co := tempCheckout(t)
	p := filepath.Join(co.top, "elsewhere", "party_data.yaml")
	mkfile(t, p)
	path, name, err := resolveScenario(co.top, p)
	if err != nil || path != p || name != "party_data" {
		t.Fatalf("path %q name %q err %v", path, name, err)
	}
	if _, _, err := resolveScenario(co.top, filepath.Join(co.top, "elsewhere")); err == nil {
		t.Fatal("a directory was taken as a scenario file")
	}
}

func TestEachRequiredFlagIsRequired(t *testing.T) {
	co := tempCheckout(t)
	all := required(co)
	for i := 0; i < len(all); i += 2 {
		args := append(append([]string{}, all[:i]...), all[i+2:]...)
		_, err := parseFlags(args, co, noWorkRoot, testUID, io.Discard)
		if want := all[i] + " is required"; err == nil || !strings.Contains(err.Error(), want) {
			t.Errorf("without %s: err %v, want %q", all[i], err, want)
		}
	}
}

func TestTheFlagsDefaultsComeFromTheCheckoutAndTheWorkRoot(t *testing.T) {
	co := tempCheckout(t)
	wr := filepath.Join(co.top, "wr")
	o, err := parseFlags(required(co), co, func() (string, error) { return wr, nil }, testUID, io.Discard)
	if err != nil {
		t.Fatal(err)
	}
	if o.display != ":101" || o.launcher != filepath.Join(co.top, "launch-client.sh") || o.uid != testUID || o.runAs != "" ||
		strings.Join(o.runCopy, " ") != filepath.Join(co.top, "build/go-tools/run-copy") || o.workRoot != wr ||
		o.lock != filepath.Join(wr, "game-harness/launch.lock") || o.name != "invite" {
		t.Fatalf("%+v", o)
	}
}

func TestAnArgumentAfterTheFlagsIsAUsageError(t *testing.T) {
	co := tempCheckout(t)
	if _, err := parseFlags(append(required(co), "stray"), co, noWorkRoot, testUID, io.Discard); err == nil || !strings.Contains(err.Error(), "stray") {
		t.Fatalf("err %v", err)
	}
}

func TestAGivenWorkRootIsUsedAndTheDefaultIsNotAskedFor(t *testing.T) {
	co := tempCheckout(t)
	args := append(required(co), "-work-root", "/srv/wr", "-run-copy", "go -C tools run ./cmd/run-copy", "-uid", "7", "-display", ":7")
	o, err := parseFlags(args, co, noWorkRoot, testUID, io.Discard)
	if err != nil {
		t.Fatal(err)
	}
	if o.workRoot != "/srv/wr" || len(o.runCopy) != len(strings.Fields("go -C tools run ./cmd/run-copy")) || o.uid == testUID || o.display != ":7" {
		t.Fatalf("%+v", o)
	}
}

func TestAMissingInstallIsRefused(t *testing.T) {
	if err := refuseInstall(filepath.Join(t.TempDir(), "absent"), nil); err == nil {
		t.Fatal("a missing install was accepted")
	}
}

func TestAnInstallInsideACheckoutsEchovrIsRefusedAsWrittenAndThroughItsLink(t *testing.T) {
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	owners := filepath.Join(root, "owners-install")
	co := filepath.Join(root, "checkout")
	for _, d := range []string{filepath.Join(owners, "sub"), co, filepath.Join(root, "pristine/echovr"), filepath.Join(root, "holder")} {
		if err := os.MkdirAll(d, testDirMode); err != nil {
			t.Fatal(err)
		}
	}
	if err := os.Symlink(owners, filepath.Join(co, "echovr")); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(owners, filepath.Join(root, "holder", "echovr")); err != nil {
		t.Fatal(err)
	}
	for _, refused := range []string{filepath.Join(co, "echovr", "sub"), owners, filepath.Join(root, "holder")} {
		if err := refuseInstall(refused, []string{co}); err == nil || !strings.Contains(err.Error(), "never a deploy target") {
			t.Errorf("%s: err %v", refused, err)
		}
	}
	for _, kept := range []string{filepath.Join(root, "pristine"), root} { // a pristine copy, and a directory above the linked install
		if err := refuseInstall(kept, []string{co}); err != nil {
			t.Errorf("%s, not inside the checkout's echovr/, was refused: %v", kept, err)
		}
	}
}

func TestTheRunDirectoryIsTheUTCStampAndTheScenarioUnderGameHarnessRuns(t *testing.T) {
	at := time.Date(testYear, time.November, testDay, testHour, testMinute, testSecond, 0, time.FixedZone("x", int(time.Hour/time.Second)))
	dir, err := runDir("/wr", at, "invite")
	if err != nil || dir != "/wr/game-harness/runs/20261127T120405Z-invite" {
		t.Fatalf("dir %q err %v", dir, err)
	}
}

func TestTheResultIsWrittenOnceAndTheVerdictSetsTheLineAndTheExit(t *testing.T) {
	dir := filepath.Join(t.TempDir(), "run")
	green := gameharness.Result{Verdict: gameharness.VerdictGreen}
	path, err := writeResult(dir, green)
	if err != nil || path != filepath.Join(dir, "result.json") {
		t.Fatalf("path %q err %v", path, err)
	}
	if b, _ := os.ReadFile(path); !strings.Contains(string(b), `"verdict": "green"`) {
		t.Errorf("result.json: %s", b)
	}
	if _, err := writeResult(dir, green); err == nil {
		t.Error("a second result was written over the first")
	}
	red := gameharness.Result{Verdict: gameharness.VerdictRed}
	if verdictLine(red, dir) != "verdict=red run="+dir || exitOf(red) != exitRed || exitOf(green) != exitGreen {
		t.Errorf("%q %d %d", verdictLine(red, dir), exitOf(red), exitOf(green))
	}
}

func TestTheConfigCarriesTheOptionsTheScenarioAndTheRealRunner(t *testing.T) {
	o := options{install: "/i", prefix: "/p", workRoot: "/w", savedSignIn: "/s", account: "a", launcher: "/l", runCopy: []string{"/rc"},
		display: ":9", runAs: "other", uid: testUID, lock: "/k"}
	sc := &gameharness.Scenario{Name: "invite"}
	c := config(o, sc, "/w/run", nil)
	if c.Install != "/i" || c.PrefixTemplate != "/p" || c.WorkRoot != "/w" || c.RunDir != "/w/run" || c.SavedSignIn != "/s" || c.Account != "a" ||
		c.Launcher != "/l" || c.RunCopy[0] != "/rc" || c.Display != ":9" || c.RunAs != "other" || c.UID != testUID || c.LaunchLock != "/k" ||
		c.Scenario != sc {
		t.Fatalf("%+v", c)
	}
	if _, ok := c.Runner.(gameharness.ExecRunner); !ok {
		t.Fatalf("the Runner is %T, not the ExecRunner", c.Runner)
	}
}

func TestTheCommandRefusesAMissingInstallBeforeItWritesAnything(t *testing.T) {
	wr := filepath.Join(t.TempDir(), "wr")
	getenv := func(k string) string {
		if k == "NEVR_RUNTIME_WORK_ROOT" {
			return wr
		}
		return ""
	}
	var stdout, stderr bytes.Buffer
	code := execute([]string{"-scenario", "invite", "-install", filepath.Join(wr, "absent"), "-prefix", "/p", "-account", "a", "-saved-sign-in", "/s"},
		getenv, &stdout, &stderr)
	if code != exitUsage || stdout.Len() != 0 || !strings.Contains(stderr.String(), "-install") {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
	}
	if _, err := os.Lstat(wr); !os.IsNotExist(err) {
		t.Fatalf("the work root was written: %v", err)
	}
}
