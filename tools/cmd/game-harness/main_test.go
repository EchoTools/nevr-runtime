package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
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
	// readOnlyDirMode is a directory nothing can be made in.
	readOnlyDirMode = 0o500
	testUser        = "tester"
	ownTimeout      = 5
	// minimumBudget is a match level's measured load, 236,612 ms, and the 11 s to in game after it, rounded up.
	minimumBudget = 6 * time.Minute
	// fifteenMinutes is the -wait-budget default; twentyMinutes is a value a run passes.
	fifteenMinutes = 15 * time.Minute
	twentyMinutes  = 20 * time.Minute
	buildText      = "6.20.0-dev.1+abc 0123456789abcdef0123456789abcdef01234567"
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
	return []string{"-scenario", "invite", "-install", filepath.Join(co.top, "pristine-fixture"),
		"-account", "client", "-saved-sign-in", filepath.Join(co.top, "creds-fixture", "client")}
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
		o.lock != filepath.Join(wr, "launch-client.lock") || o.name != "invite" ||
		o.dll != filepath.Join(co.top, "build/mingw-plugin-dev/bin/BugSplat64.dll") {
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
	wr := filepath.Join(co.top, "wr-fixture")
	args := append(required(co), "-work-root", wr, "-run-copy", "go -C tools run ./cmd/run-copy", "-uid", "7", "-dll", "b/BugSplat64.dll")
	o, err := parseFlags(args, co, noWorkRoot, testUID, io.Discard)
	if err != nil {
		t.Fatal(err)
	}
	if o.workRoot != wr || len(o.runCopy) != len(strings.Fields("go -C tools run ./cmd/run-copy")) || o.uid == testUID ||
		!filepath.IsAbs(o.dll) || !strings.HasSuffix(o.dll, "/b/BugSplat64.dll") {
		t.Fatalf("%+v", o)
	}
}

func TestADisplayOtherThanTheOneTheLauncherSetsIsAUsageError(t *testing.T) {
	co := tempCheckout(t)
	if _, err := parseFlags(append(required(co), "-display", ":7"), co, noWorkRoot, testUID, io.Discard); err == nil || !strings.Contains(err.Error(), "DISPLAY=:101") {
		t.Fatalf("err %v", err)
	}
	if o, err := parseFlags(append(required(co), "-display", ":101", "-work-root", filepath.Join(co.top, "wr-fixture")), co, noWorkRoot, testUID, io.Discard); err != nil || o.display != ":101" {
		t.Fatalf("%+v %v", o, err)
	}
}

func TestAMissingInstallIsRefused(t *testing.T) {
	if err := refuseInstall(filepath.Join(t.TempDir(), "absent"), nil); err == nil {
		t.Fatal("a missing install was accepted")
	}
}

// mkGame makes dir a game directory: it holds bin/win10/echovr.exe.
func mkGame(t *testing.T, dir string) {
	t.Helper()
	mkfile(t, filepath.Join(dir, "bin", "win10", "echovr.exe"))
}

func TestAnInstallInsideACheckoutOrWhereItsEchovrPointsIsRefused(t *testing.T) {
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	owners := filepath.Join(root, "owners-install")
	co := filepath.Join(root, "checkout")
	mkGame(t, owners)
	mkGame(t, filepath.Join(owners, "sub"))
	mkGame(t, filepath.Join(co, "game-in-checkout"))
	mkGame(t, filepath.Join(root, "pristine"))
	if err := os.Symlink(owners, filepath.Join(co, "echovr")); err != nil {
		t.Fatal(err)
	}
	for _, refused := range []string{filepath.Join(co, "echovr", "sub"), owners, filepath.Join(co, "game-in-checkout")} {
		if err := refuseInstall(refused, []string{co}); err == nil || !strings.Contains(err.Error(), "never a deploy target") {
			t.Errorf("%s: err %v", refused, err)
		}
	}
	if err := refuseInstall(filepath.Join(root, "pristine"), []string{co}); err != nil {
		t.Errorf("a game directory outside the checkout was refused: %v", err)
	}
	coLink, gameLink := filepath.Join(root, "checkout-link"), filepath.Join(root, "game-link")
	if err := os.Symlink(co, coLink); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(co, "game-in-checkout"), gameLink); err != nil {
		t.Fatal(err)
	}
	if err := refuseInstall(filepath.Join(co, "game-in-checkout"), []string{coLink}); err == nil {
		t.Error("an install inside a checkout named through a link was accepted")
	}
	if err := refuseInstall(gameLink, []string{co}); err == nil {
		t.Error("an install that is a link into a checkout was accepted")
	}
}

func TestAnInstallThatHoldsTheGameDirectlyIsAcceptedAndOneWithOnlyEchovrUnderItIsRefusedNamingTheLayout(t *testing.T) {
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	game := filepath.Join(root, "ready-at-dawn-echo-arena")
	mkGame(t, game)
	if err := refuseInstall(game, nil); err != nil {
		t.Fatalf("the game directory was refused: %v", err)
	}
	holder := filepath.Join(root, "holder")
	mkGame(t, filepath.Join(holder, "echovr"))
	err = refuseInstall(holder, nil)
	if err == nil || !strings.Contains(err.Error(), "the install is the game directory") || !strings.Contains(err.Error(), filepath.Join(holder, "echovr")) {
		t.Fatalf("err %v", err)
	}
}

func TestTheWaitBudgetIsFifteenMinutesUnlessTheFlagSaysOtherwise(t *testing.T) {
	co := tempCheckout(t)
	wr := func() (string, error) { return filepath.Join(co.top, "wr-fixture"), nil }
	o, err := parseFlags(required(co), co, wr, testUID, io.Discard)
	if err != nil || o.waitBudget != fifteenMinutes {
		t.Fatalf("default %s %v, want %s", o.waitBudget, err, fifteenMinutes)
	}
	o, err = parseFlags(append(required(co), "-wait-budget", "20m"), co, wr, testUID, io.Discard)
	if err != nil || o.waitBudget != twentyMinutes {
		t.Fatalf("-wait-budget 20m gave %s %v", o.waitBudget, err)
	}
	for _, bad := range []string{"0s", "-5m", "500ms", "soon"} {
		if _, err := parseFlags(append(required(co), "-wait-budget", bad), co, wr, testUID, io.Discard); err == nil {
			t.Errorf("-wait-budget %s was accepted", bad)
		}
	}
}

func TestTheFlagsBudgetReachesTheStepsWithoutATimeoutOfTheirOwn(t *testing.T) {
	p := filepath.Join(t.TempDir(), "s.yaml")
	if err := os.WriteFile(p, []byte("name: s\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n  - name: b\n    expect_log: {pattern: y, timeout: 5}\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	sc, err := loadScenario(p, twentyMinutes)
	if err != nil {
		t.Fatal(err)
	}
	if sc.Steps[0].Spec["timeout"] != int64(twentyMinutes/time.Second) || sc.Steps[1].Spec["timeout"] != int64(ownTimeout) {
		t.Fatalf("timeouts %v %v", sc.Steps[0].Spec["timeout"], sc.Steps[1].Spec["timeout"])
	}
}

func TestPrefixIsOptionalAndStaysEmptyWhenNotGiven(t *testing.T) {
	co := tempCheckout(t)
	o, err := parseFlags(required(co), co, func() (string, error) { return filepath.Join(co.top, "wr-fixture"), nil }, testUID, io.Discard)
	if err != nil || o.prefix != "" {
		t.Fatalf("prefix %q err %v", o.prefix, err)
	}
	o, err = parseFlags(append(required(co), "-prefix", "tmpl"), co, func() (string, error) { return filepath.Join(co.top, "wr-fixture"), nil }, testUID, io.Discard)
	if err != nil || !filepath.IsAbs(o.prefix) {
		t.Fatalf("prefix %q err %v", o.prefix, err)
	}
}

func TestTheRunDirectoryIsTheUTCStampAndTheScenarioUnderGameHarnessRuns(t *testing.T) {
	at := time.Date(testYear, time.November, testDay, testHour, testMinute, testSecond, 0, time.FixedZone("x", int(time.Hour/time.Second)))
	dir, err := runDir("/wr", at, "invite")
	if err != nil || dir != "/wr/game-harness/runs/20261127T120405Z-invite" {
		t.Fatalf("dir %q err %v", dir, err)
	}
}

func TestTheVerdictSetsTheLineAndTheExit(t *testing.T) {
	dir := filepath.Join(t.TempDir(), "run")
	green := gameharness.Result{Verdict: gameharness.VerdictGreen}
	red := gameharness.Result{Verdict: gameharness.VerdictRed}
	if verdictLine(red, dir) != "verdict=red run="+dir || exitOf(red) != exitRed || exitOf(green) != exitGreen {
		t.Errorf("%q %d %d", verdictLine(red, dir), exitOf(red), exitOf(green))
	}
}

func TestAJoinDeclaredScenarioLoadsWithTheJoinStepsFirstAndOneWithoutLoadsAsWritten(t *testing.T) {
	dir := t.TempDir()
	own := "steps:\n  - name: own\n    wait_log: {pattern: 'to in game'}\n"
	for name, header := range map[string]string{"plain": "name: s\n", "joined": "name: s\njoin: invite\n"} {
		p := filepath.Join(dir, name+".yaml")
		if err := os.WriteFile(p, []byte(header+own), testFileMode); err != nil {
			t.Fatal(err)
		}
		sc, err := loadScenario(p, defaultWaitBudget)
		if err != nil {
			t.Fatal(err)
		}
		want := 1
		if name == "joined" {
			want += len(gameharness.JoinSteps())
		}
		if len(sc.Steps) != want || sc.Steps[len(sc.Steps)-1].Name != "own" {
			t.Errorf("%s: %d steps, last %q", name, len(sc.Steps), sc.Steps[len(sc.Steps)-1].Name)
		}
		if name == "joined" && sc.Steps[0].Spec["timeout"] != int64(defaultWaitBudget/time.Second) {
			t.Errorf("the join's first wait has no budget: %v", sc.Steps[0].Spec)
		}
	}
}

func TestTheLauncherGetsMpUnlessTheScenarioDeclaresAJoin(t *testing.T) {
	o := options{dll: "/b/BugSplat64.dll"}
	plain := config(o, &gameharness.Scenario{Name: "s"}, "/w/run", nil, &countingRunner{}, "")
	joined := config(o, &gameharness.Scenario{Name: "s", Join: gameharness.JoinInvite}, "/w/run", nil, &countingRunner{}, "")
	if got := strings.Join(plain.LauncherArgs, " "); got != "--dll /b/BugSplat64.dll --game-arg -mp --require-in-game" {
		t.Errorf("without a join: %s", got)
	}
	if got := strings.Join(joined.LauncherArgs, " "); got != "--dll /b/BugSplat64.dll --require-in-game" {
		t.Errorf("with a join: %s", got)
	}
}

func TestTheConfigCarriesTheOptionsTheScenarioAndTheRealRunner(t *testing.T) {
	o := options{install: "/i", prefix: "/p", workRoot: "/w", savedSignIn: "/s", account: "a", launcher: "/l", runCopy: []string{"/rc"},
		display: ":9", runAs: "other", uid: testUID, lock: "/k", dll: "/b/BugSplat64.dll"}
	sc := &gameharness.Scenario{Name: "invite"}
	runner := &countingRunner{}
	c := config(o, sc, "/w/run", nil, runner, "")
	if c.Install != "/i" || c.PrefixTemplate != "/p" || c.WorkRoot != "/w" || c.RunDir != "/w/run" || c.SavedSignIn != "/s" || c.Account != "a" ||
		c.Launcher != "/l" || c.RunCopy[0] != "/rc" || c.Display != ":9" || c.RunAs != "other" || c.UID != testUID || c.LaunchLock != "/k" ||
		c.Scenario != sc || c.Runner != runner || strings.Join(c.LauncherArgs, " ") != "--dll /b/BugSplat64.dll --game-arg -mp --require-in-game" {
		t.Fatalf("%+v", c)
	}
	if !strings.Contains(c.ScopeCommand().String(), "NEVR_LAUNCH_LOCK=/k") {
		t.Errorf("the launcher is not given the lock: %s", c.ScopeCommand().String())
	}
}

// countingRunner is a Runner that starts nothing and counts what it was asked.
type countingRunner struct{ runs, starts int }

func (c *countingRunner) Run(gameharness.Cmd) (int, string, error) { c.runs++; return 0, "", nil }
func (c *countingRunner) Start(gameharness.Cmd) (gameharness.Proc, error) {
	c.starts++
	return nil, errors.New("a test runner starts nothing")
}

// commandFixture is what executeWith needs on disk: an install with the game but no BugSplat64.dll (so the run stops at its copy
// step and starts nothing), a prefix, a scenario file and a runtime build, under one temporary directory.
type commandFixture struct {
	root, workRoot string
	runner         *countingRunner
	args           []string
	d              deps
}

func newCommandFixture(t *testing.T) *commandFixture {
	t.Helper()
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	f := &commandFixture{root: root, workRoot: filepath.Join(root, "wr"), runner: &countingRunner{}}
	mkGame(t, filepath.Join(root, "install"))
	for _, d := range []string{filepath.Join(root, "prefix"), filepath.Join(root, "checkout"), f.workRoot} {
		if err := os.MkdirAll(d, testDirMode); err != nil {
			t.Fatal(err)
		}
	}
	scenario := filepath.Join(root, "probe.yaml")
	if err := os.WriteFile(scenario, []byte("name: probe\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	dll := filepath.Join(root, "bin", "BugSplat64.dll")
	mkfile(t, dll)
	if err := os.WriteFile(filepath.Join(root, "bin", "nevr-runtime.dll"), []byte("MZ NEVR-BUILD "+buildText+"\x00 rest"), testFileMode); err != nil {
		t.Fatal(err)
	}
	f.args = []string{"-scenario", scenario, "-install", filepath.Join(root, "install"), "-prefix", filepath.Join(root, "prefix"),
		"-account", "client", "-saved-sign-in", filepath.Join(root, "creds"), "-work-root", f.workRoot, "-dll", dll,
		"-launcher", filepath.Join(root, "checkout", "launch-client.sh"), "-run-copy", filepath.Join(root, "run-copy")}
	co := checkout{top: filepath.Join(root, "checkout"), main: filepath.Join(root, "checkout")}
	at := time.Date(testYear, time.November, testDay, testHour, testMinute, testSecond, 0, time.UTC)
	f.d = deps{checkout: co, getenv: func(string) string { return "" }, uid: testUID, user: testUser, now: func() time.Time { return at },
		runner: f.runner, writeResult: gameharness.WriteResultIn, execute: gameharness.Execute}
	return f
}

func TestTheResultDocumentCarriesTheScenarioTheBuildTheUserTheTimesAndTheResult(t *testing.T) {
	f := newCommandFixture(t)
	var stdout, stderr bytes.Buffer
	code := executeWith(f.args, f.d, &stdout, &stderr)
	dir := filepath.Join(f.workRoot, "game-harness/runs/20261127T130405Z-probe")
	if code != exitRed || !strings.Contains(stdout.String(), "verdict=red run="+dir) || f.runner.starts != 0 {
		t.Fatalf("exit %d stdout %q stderr %q starts %d", code, stdout.String(), stderr.String(), f.runner.starts)
	}
	data, err := os.ReadFile(filepath.Join(dir, "result.json"))
	if err != nil {
		t.Fatal(err)
	}
	var doc map[string]any
	if err := json.Unmarshal(data, &doc); err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"scenario", "build", "user", "start", "end", "verdict", "failed_step", "steps", "passes"} {
		if _, ok := doc[key]; !ok {
			t.Errorf("result.json has no %q: %s", key, data)
		}
	}
	build, _ := doc["build"].(map[string]any)
	if doc["scenario"] != "probe" || doc["user"] != testUser || doc["start"] != "2026-11-27T13:04:05.000Z" || doc["failed_step"] != "copy" ||
		build["literal"] != "NEVR-BUILD "+buildText || build["sha256"] == "" {
		t.Errorf("result.json: %s", data)
	}
}

func TestARunRecordThatCannotBeOpenedIsRedAndStartsNothing(t *testing.T) {
	if os.Geteuid() == 0 {
		t.Skip("root writes into a directory whatever its mode")
	}
	f := newCommandFixture(t)
	if err := os.Chmod(f.workRoot, readOnlyDirMode); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { os.Chmod(f.workRoot, testDirMode) })
	var stdout, stderr bytes.Buffer
	code := executeWith(f.args, f.d, &stdout, &stderr)
	if code != exitRed || !strings.Contains(stderr.String(), "run record cannot be opened") || f.runner.starts+f.runner.runs != 0 {
		t.Fatalf("exit %d stderr %q runner %+v", code, stderr.String(), f.runner)
	}
}

func TestAResultThatCannotBeWrittenTurnsAGreenRunRed(t *testing.T) {
	f := newCommandFixture(t)
	f.d.execute = func(gameharness.Config) (gameharness.Result, error) {
		return gameharness.Result{Verdict: gameharness.VerdictGreen}, nil
	}
	f.d.writeResult = func(string, gameharness.Document) (string, error) { return "", errors.New("disk full") }
	var stdout, stderr bytes.Buffer
	if code := executeWith(f.args, f.d, &stdout, &stderr); code != exitRed || !strings.Contains(stdout.String(), "verdict=red") {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
	}
}

func TestTheRunIsGivenTheLoadedScenarioTheSharedLockAndTheRunDirectory(t *testing.T) {
	f := newCommandFixture(t)
	var got gameharness.Config
	f.d.execute = func(c gameharness.Config) (gameharness.Result, error) {
		got = c
		return gameharness.Result{Verdict: gameharness.VerdictGreen}, os.MkdirAll(c.RunDir, testDirMode)
	}
	var stdout, stderr bytes.Buffer
	if code := executeWith(f.args, f.d, &stdout, &stderr); code != exitGreen {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
	}
	if got.Scenario == nil || got.Scenario.Name != "probe" || got.Scenario.Steps[0].Spec["timeout"] != int64(defaultWaitBudget/time.Second) ||
		got.LaunchLock != filepath.Join(f.workRoot, "launch-client.lock") || got.RunDir != filepath.Join(f.workRoot, "game-harness/runs/20261127T130405Z-probe") {
		t.Fatalf("%+v", got)
	}
}

func TestTheRunsScenarioCarriesTheWaitBudgetTheFlagGave(t *testing.T) {
	f := newCommandFixture(t)
	var got gameharness.Config
	f.d.execute = func(c gameharness.Config) (gameharness.Result, error) {
		got = c
		return gameharness.Result{Verdict: gameharness.VerdictGreen}, os.MkdirAll(c.RunDir, testDirMode)
	}
	var stdout, stderr bytes.Buffer
	if code := executeWith(append(f.args, "-wait-budget", "20m"), f.d, &stdout, &stderr); code != exitGreen {
		t.Fatalf("exit %d stderr %q", code, stderr.String())
	}
	if got.Scenario == nil || got.Scenario.Steps[0].Spec["timeout"] != int64(twentyMinutes/time.Second) {
		t.Fatalf("%+v", got.Scenario)
	}
}

func TestAResultThatCannotBeWrittenIsRedAndStartsNothing(t *testing.T) {
	f := newCommandFixture(t)
	f.d.writeResult = func(string, gameharness.Document) (string, error) { return "", errors.New("disk full") }
	var stdout, stderr bytes.Buffer
	code := executeWith(f.args, f.d, &stdout, &stderr)
	if code != exitRed || !strings.Contains(stderr.String(), "writing the result: disk full") || !strings.Contains(stdout.String(), "verdict=red") ||
		f.runner.starts != 0 {
		t.Fatalf("exit %d stdout %q stderr %q starts %d", code, stdout.String(), stderr.String(), f.runner.starts)
	}
}

func TestAWaitingStepWithoutATimeoutGetsTheBudgetAndOneWithATimeoutKeepsIt(t *testing.T) {
	p := filepath.Join(t.TempDir(), "s.yaml")
	src := "name: s\nsteps:\n  - name: in game\n    wait_log: {pattern: 'to in game'}\n  - name: own\n    expect_log: {pattern: x, timeout: 5}\n" +
		"  - name: state\n    state_until: {party_joinable: true}\n  - name: no wait\n    fire: {action: a}\n"
	if err := os.WriteFile(p, []byte(src), testFileMode); err != nil {
		t.Fatal(err)
	}
	sc, err := loadScenario(p, defaultWaitBudget)
	if err != nil {
		t.Fatal(err)
	}
	budget := int64(defaultWaitBudget / time.Second)
	if budget < int64(minimumBudget/time.Second) {
		t.Fatalf("the budget %d s is under the %s a match level takes to load and go in game", budget, minimumBudget)
	}
	got := []any{sc.Steps[0].Spec["timeout"], sc.Steps[1].Spec["timeout"], sc.Steps[2].Spec["timeout"], sc.Steps[3].Spec["timeout"]}
	if fmt.Sprint(got) != fmt.Sprint([]any{budget, int64(ownTimeout), budget, nil}) {
		t.Fatalf("timeouts %v", got)
	}
	if _, err := loadScenario(filepath.Join(t.TempDir(), "absent.yaml"), defaultWaitBudget); err == nil {
		t.Error("a scenario file that does not exist loaded")
	}
	bad := filepath.Join(t.TempDir(), "bad.yaml")
	if err := os.WriteFile(bad, []byte("name: bad\nsteps:\n  - name: a\n    no_such_kind: {}\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	if _, err := loadScenario(bad, defaultWaitBudget); err == nil || !strings.Contains(err.Error(), bad) {
		t.Errorf("a scenario that does not parse: %v", err)
	}
}

func TestAScenarioThatDoesNotParseIsAUsageErrorBeforeAnythingRuns(t *testing.T) {
	f := newCommandFixture(t)
	if err := os.WriteFile(f.args[1], []byte("name: probe\nsteps:\n  - name: a\n    no_such_kind: {}\n"), testFileMode); err != nil {
		t.Fatal(err)
	}
	var stdout, stderr bytes.Buffer
	if code := executeWith(f.args, f.d, &stdout, &stderr); code != exitUsage || stdout.Len() != 0 || f.runner.starts+f.runner.runs != 0 {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
	}
}

func TestARuntimeBuildWithoutItsLiteralIsAUsageErrorBeforeAnythingRuns(t *testing.T) {
	f := newCommandFixture(t)
	if err := os.WriteFile(filepath.Join(f.root, "bin", "nevr-runtime.dll"), []byte("MZ no literal"), testFileMode); err != nil {
		t.Fatal(err)
	}
	var stdout, stderr bytes.Buffer
	if code := executeWith(f.args, f.d, &stdout, &stderr); code != exitUsage || stdout.Len() != 0 || !strings.Contains(stderr.String(), "runtime build") {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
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

// TestAWaitBudgetMarksOnlyTheStepsItGivesAndKeepsAStepsOwnTimeout: a step with no timeout key gets the budget and is marked, so
// its timeout is named as the budget's; a step's own timeout is kept and not marked.
func TestAWaitBudgetMarksOnlyTheStepsItGivesAndKeepsAStepsOwnTimeout(t *testing.T) {
	sc := gameharness.Scenario{Steps: []gameharness.Step{
		{Name: "no timeout", Kind: gameharness.KindWaitLog, Spec: map[string]any{"pattern": "x"}},
		{Name: "own timeout", Kind: gameharness.KindStateUntil, Spec: map[string]any{"party_joinable": true, "timeout": int64(60)}},
	}}
	applyWaitBudget(&sc, 900*time.Second)
	if got := sc.Steps[0]; got.Spec["timeout"] != int64(900) || !got.BudgetTimeout {
		t.Fatalf("the budget step: %+v", got)
	}
	if got := sc.Steps[1]; got.Spec["timeout"] != int64(60) || got.BudgetTimeout {
		t.Fatalf("the own-timeout step: %+v", got)
	}
}

// TestTheCreateStepGetsTheWaitBudget: the join's create step is a waiting step, so the run's wait budget reaches it: its timeout is
// the budget and it is marked as the budget's (the create's retry runs for that budget).
func TestTheCreateStepGetsTheWaitBudget(t *testing.T) {
	sc, err := gameharness.ParseScenario("name: t\njoin: invite\nsteps:\n  - name: a\n    wait_log: {pattern: x}\n")
	if err != nil {
		t.Fatal(err)
	}
	sc = gameharness.WithJoin(sc)
	applyWaitBudget(&sc, 900*time.Second)
	found := false
	for _, st := range sc.Steps {
		if st.Kind != gameharness.KindInviteCreate {
			continue
		}
		found = true
		if st.Spec["timeout"] != int64(900) || !st.BudgetTimeout {
			t.Fatalf("the create step: %+v", st)
		}
	}
	if !found {
		t.Fatal("the join has no create step")
	}
}

// The launcher is given --config only when the run was given a configuration (#2875, the -config flag).
func TestTheLauncherGetsTheConfigOnlyWhenGivenOne(t *testing.T) {
	plain := launcherArgs("/d/BugSplat64.dll", false, "")
	for i, a := range plain {
		if a == "--config" {
			t.Fatalf("no configuration given, yet the launcher args name --config at %d: %v", i, plain)
		}
	}
	withConfig := launcherArgs("/d/BugSplat64.dll", true, "/w/configs/run/config.json")
	found := false
	for i := 0; i+1 < len(withConfig); i++ {
		if withConfig[i] == "--config" && withConfig[i+1] == "/w/configs/run/config.json" {
			found = true
		}
	}
	if !found {
		t.Fatalf("the launcher args %v do not carry --config with the staged config.json", withConfig)
	}
}

// A -config file that is missing refuses the run before the game starts (#2875, the -config flag).
func TestAConfigFlagNamingAMissingFileRefusesBeforeTheGameStarts(t *testing.T) {
	f := newCommandFixture(t)
	f.args = append(f.args, "-config", filepath.Join(t.TempDir(), "no-such.yaml"))
	var stdout, stderr bytes.Buffer
	code := executeWith(f.args, f.d, &stdout, &stderr)
	if code != exitRed || !strings.Contains(stderr.String(), "-config file is refused") {
		t.Fatalf("exit %d stderr %q: want a red refusal naming the -config file", code, stderr.String())
	}
	if f.runner.starts != 0 || f.runner.runs != 0 {
		t.Fatalf("a refused -config started the game: starts %d runs %d", f.runner.starts, f.runner.runs)
	}
}

// A -config file that exists is staged beside an empty config.json in the configs directory, its sha256 is in the run's record and
// its document, and the document carries no contents (#2875, the -config flag).
func TestAConfigFlagIsStagedRecordedByItsShaAndNeverItsContents(t *testing.T) {
	f := newCommandFixture(t)
	const text = "version: 1\ncombat:\n  veil: off\n"
	src := filepath.Join(t.TempDir(), "veil-off.yaml")
	if err := os.WriteFile(src, []byte(text), 0o600); err != nil {
		t.Fatal(err)
	}
	f.args = append(f.args, "-config", src)
	var stdout, stderr bytes.Buffer
	_ = executeWith(f.args, f.d, &stdout, &stderr)
	staged := filepath.Join(f.workRoot, "game-harness", "configs", "20261127T130405Z-probe")
	got, err := os.ReadFile(filepath.Join(staged, "config.yaml"))
	if err != nil || string(got) != text {
		t.Fatalf("the staged config.yaml = %q, %v; want the given bytes", got, err)
	}
	if fi, err := os.Stat(filepath.Join(staged, "config.json")); err != nil || fi.Size() != 0 {
		t.Fatalf("the staged config.json: %v, %v; want an empty file", fi, err)
	}
	sum := sha256.Sum256([]byte(text))
	data, err := os.ReadFile(filepath.Join(f.workRoot, "game-harness", "runs", "20261127T130405Z-probe", "result.json"))
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(data), hex.EncodeToString(sum[:])) || !strings.Contains(string(data), `"config"`) {
		t.Fatalf("the result document does not record the config's sha256: %s", data)
	}
	if strings.Contains(string(data), "veil: off") {
		t.Fatalf("the result document carries the config's contents: %s", data)
	}
	record, err := os.ReadFile(filepath.Join(f.workRoot, "game-harness", "state", "nevr-runtime", "game-harness.jsonl"))
	if err != nil || !strings.Contains(string(record), "config") || !strings.Contains(string(record), hex.EncodeToString(sum[:])) {
		t.Fatalf("the run record does not name the config and its sha256: %s %v", record, err)
	}
	if strings.Contains(string(record), "veil: off") {
		t.Fatalf("the run record carries the config's contents: %s", record)
	}
}
