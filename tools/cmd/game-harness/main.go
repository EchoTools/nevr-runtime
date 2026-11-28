// Command game-harness runs one scenario against the PC client in a run's own copy of the install (ADR 0052, #2875).
//
//	game-harness -scenario <name or path> -install <dir> -account <name> -saved-sign-in <file>
//	             [-prefix <dir>] [-work-root <dir>] [-display :101] [-dll <BugSplat64.dll>] [-launcher <path>] [-run-copy <command>] [-lock <file>] [-keep-game]
//	             [-uid <n>] [-run-as <account>]
//
// -scenario is a name, resolved to tools/scenario/scenarios/<name>.yaml in this checkout, or a path to a scenario file. -install is
// the game directory (AGENTS.md "Your game install": SRC, the directory that holds bin/win10/echovr.exe); it is read only, and the
// command refuses before it touches anything when it is missing, when it does not hold bin/win10/echovr.exe directly, or when it
// lies inside a checkout or inside where a checkout's echovr/ link points (the install is never a deploy target). -prefix is a
// known-good Wine prefix template to copy; without it the run makes a fresh prefix with wineboot -i. The run's
// directory is <work root>/game-harness/runs/<UTC stamp>-<scenario>/; the result document (ADR 0052 decision 3: the scenario, the
// runtime build's NEVR-BUILD literal and sha256, the user, the start and end in UTC, and the run's result) is written there as
// result.json, and the run's record is <work root>/game-harness/state/nevr-runtime/game-harness.jsonl. -dll names the build
// the launcher deploys (launch-client.sh --dll): its nevr-runtime.dll goes to the nEVR root, and the run copy keeps the
// install's own BugSplat64.dll (ruling 7bl). The runtime build (its NEVR-BUILD literal and sha256) is read from that nevr-runtime.dll before anything runs. The
// game-run lock is the one every launcher shares, <work root>/launch-client.lock (tools/lib/game_install.sh
// acquire_game_run_lock), passed to the launcher as NEVR_LAUNCH_LOCK. -display is :101 only: launch-client.sh sets DISPLAY=:101
// itself.
//
// It prints the work root it uses, then one line "verdict=<green|red> run=<run directory>".
//
// Exit codes: 0 green; 1 red, or a run record that cannot be opened (nothing touched); 2 a usage error or a refused install.
package main

import (
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/exec"
	"os/user"
	"path/filepath"
	"strings"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/gameharness"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
)

// Exit codes, names and modes of the command.
const (
	exitGreen      = 0
	exitRed        = 1
	exitUsage      = 2
	toolName       = "game-harness"
	defaultDisplay = ":101"
	scenariosDir   = "tools/scenario/scenarios"
	scenarioExt    = ".yaml"
	launcherName   = "launch-client.sh"
	runCopyRel     = "build/go-tools/run-copy"
	lockName       = "launch-client.lock"
	gameDirName    = "echovr"
	dllRel         = "build/mingw-plugin-dev/bin/BugSplat64.dll"
	runtimeDLLName = "nevr-runtime.dll"
	// defaultWaitBudget is -wait-budget's default: the timeout of a waiting step (wait_log, expect_log, state_until) whose scenario
	// gives it none. A match level takes about 236 s to load on the harness's machine and "to in game" follows about 11 s after the
	// load, and a run whose client stayed loading the level for a whole 6-minute budget was still loading, so the engine's own
	// defaults (10 s for expect_log, 15 s for state_until) would fail a step that waits for in-game, and a wait_log with no timeout
	// would wait as long as the game runs.
	defaultWaitBudget = 15 * time.Minute
	// minWaitBudget is the smallest -wait-budget: a step's timeout is whole seconds.
	minWaitBudget = time.Second
)

// waitingKinds are the step kinds that read a timeout.
var waitingKinds = map[string]bool{gameharness.KindWaitLog: true, gameharness.KindExpectLog: true, gameharness.KindStateUntil: true,
	gameharness.KindInviteCreate: true}

// applyWaitBudget gives every waiting step that has no timeout key of its own the budget, in whole seconds; a step's own timeout,
// a null one included, is kept.
func applyWaitBudget(sc *gameharness.Scenario, budget time.Duration) {
	for i := range sc.Steps {
		st := &sc.Steps[i]
		if !waitingKinds[st.Kind] {
			continue
		}
		if _, own := st.Spec["timeout"]; !own {
			st.Spec["timeout"] = int64(budget / time.Second)
			st.BudgetTimeout = true
		}
	}
}

// loadScenario reads and parses a scenario file and applies the wait budget to it.
func loadScenario(path string, budget time.Duration) (gameharness.Scenario, error) {
	return loadScenarioVariant(path, budget, "")
}

// loadScenarioVariant is loadScenario with the step named without dropped first (-without-step); an empty name drops nothing.
func loadScenarioVariant(path string, budget time.Duration, without string) (gameharness.Scenario, error) {
	src, err := os.ReadFile(path)
	if err != nil {
		return gameharness.Scenario{}, err
	}
	sc, err := gameharness.ParseScenario(string(src))
	if err != nil {
		return gameharness.Scenario{}, fmt.Errorf("%s: %w", path, err)
	}
	if without != "" {
		if sc, err = gameharness.WithoutStep(sc, without); err != nil {
			return gameharness.Scenario{}, err
		}
	}
	sc = gameharness.WithJoin(sc) // a declared join's steps come first and get the budget like the scenario's own
	applyWaitBudget(&sc, budget)
	return sc, nil
}

func main() {
	os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr))
}

// run is execute with the tool's run log (internal/runlog).
func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation(toolName, args, getenv, stderr, func(*slog.Logger) int { return execute(args, getenv, stdout, stderr) })
}

// options are the parsed flags, every default filled in.
type options struct {
	scenario    string // the scenario file
	configFile  string // the game configuration yaml the run reads (the -config flag), empty for the default
	withoutStep string // the one step the run drops before it starts (-without-step), empty for none
	name        string // the scenario's name, for the run directory
	install     string
	prefix      string
	workRoot    string
	display     string
	account     string
	savedSignIn string
	launcher    string
	runCopy     []string
	dll         string
	waitBudget  time.Duration // the timeout of a scenario step that names none
	lock        string
	uid         int
	runAs       string
	keepGame    bool // -keep-game: the run keeps its copy of the game when it ends (the default removes it)
}

// checkout is where the command runs: the checkout's top and the main checkout (they differ in a linked worktree).
type checkout struct {
	top  string
	main string
}

// parseFlags reads the flags; workRoot is called only when -work-root is not given.
func parseFlags(args []string, co checkout, workRoot func() (string, error), uid int, stderr io.Writer) (options, error) {
	fl := flag.NewFlagSet(toolName, flag.ContinueOnError)
	fl.SetOutput(stderr)
	o := options{}
	scenario := fl.String("scenario", "", "a scenario name (tools/scenario/scenarios/<name>.yaml) or a scenario file")
	fl.StringVar(&o.install, "install", "", "the game directory, the one that holds bin/win10/echovr.exe (required)")
	fl.StringVar(&o.prefix, "prefix", "", "a known-good Wine prefix template to copy; empty makes a fresh prefix with wineboot -i")
	fl.StringVar(&o.workRoot, "work-root", "", "the work root (default $NEVR_RUNTIME_WORK_ROOT, else $XDG_CACHE_HOME/nevr-runtime-work, else $HOME/.cache/nevr-runtime-work)")
	fl.StringVar(&o.display, "display", defaultDisplay, "the X display the game runs on: :101, the one launch-client.sh sets")
	fl.StringVar(&o.dll, "dll", filepath.Join(co.top, dllRel), "the build the launcher deploys: its nevr-runtime.dll goes to the nEVR root; its BugSplat64.dll is not copied (the run copy keeps the install's host, ruling 7bl)")
	fl.StringVar(&o.account, "account", "", "the sign-in's account name (required)")
	fl.StringVar(&o.savedSignIn, "saved-sign-in", "", "the saved client sign-in file (required)")
	fl.StringVar(&o.launcher, "launcher", filepath.Join(co.top, launcherName), "the launcher")
	runCopy := fl.String("run-copy", filepath.Join(co.top, runCopyRel), "the run-copy command")
	fl.StringVar(&o.configFile, "config", "", "a game configuration yaml the run reads (the launcher's config.yaml beside a config.json); staged in a directory beside the runs, its path and sha256 recorded, never its contents")
	fl.StringVar(&o.lock, "lock", "", "the shared game-run lock (default <work root>/launch-client.lock)")
	fl.IntVar(&o.uid, "uid", uid, "the uid of the account the game runs as")
	fl.StringVar(&o.runAs, "run-as", "", "the account the game runs as when it is not this one")
	fl.DurationVar(&o.waitBudget, "wait-budget", defaultWaitBudget, "the timeout of a scenario step that names none (at least 1s)")
	fl.BoolVar(&o.keepGame, "keep-game", false, "keep the run's copy of the game when the run ends (the default removes it; the evidence stays either way)")
	fl.StringVar(&o.withoutStep, "without-step", "", "drop the scenario's step with this exact name before the run (the stock variant: the B1 scenario without the EquipInit binding wait); the name must match exactly one step, and the run is recorded under <scenario>-without-step")
	if err := fl.Parse(args); err != nil {
		return options{}, err
	}
	if fl.NArg() != 0 {
		return options{}, fmt.Errorf("unexpected arguments: %v", fl.Args())
	}
	for flagName, v := range map[string]string{"scenario": *scenario, "install": o.install, "account": o.account, "saved-sign-in": o.savedSignIn} {
		if v == "" {
			return options{}, fmt.Errorf("-%s is required", flagName)
		}
	}
	if o.waitBudget < minWaitBudget {
		return options{}, fmt.Errorf("-wait-budget %s: a step's timeout is whole seconds, so the budget is at least %s", o.waitBudget, minWaitBudget)
	}
	if o.display != defaultDisplay {
		return options{}, fmt.Errorf("-display %s: launch-client.sh sets DISPLAY=%s itself, so a run is on %s only", o.display, defaultDisplay, defaultDisplay)
	}
	var err error
	if o.scenario, o.name, err = resolveScenario(co.top, *scenario); err != nil {
		return options{}, err
	}
	if o.withoutStep != "" {
		o.name += "-without-step"
	}
	if o.runCopy = strings.Fields(*runCopy); len(o.runCopy) == 0 {
		return options{}, errors.New("-run-copy is empty")
	}
	if o.workRoot == "" {
		if o.workRoot, err = workRoot(); err != nil {
			return options{}, err
		}
	}
	for _, p := range []*string{&o.install, &o.prefix, &o.workRoot, &o.savedSignIn, &o.launcher, &o.scenario, &o.dll} {
		if *p == "" {
			continue // an optional path that is not given (-prefix) stays empty
		}
		if *p, err = filepath.Abs(*p); err != nil {
			return options{}, err
		}
	}
	if o.lock == "" {
		o.lock = filepath.Join(o.workRoot, lockName)
	}
	return o, nil
}

// resolveScenario turns -scenario into a file and the scenario's name: a value with a path separator or the .yaml suffix is a
// path, any other value a name under tools/scenario/scenarios. A file that does not exist is an error naming the path tried.
func resolveScenario(top, value string) (path, name string, err error) {
	path = value
	if !strings.ContainsRune(value, filepath.Separator) && !strings.HasSuffix(value, scenarioExt) {
		path = filepath.Join(top, filepath.FromSlash(scenariosDir), value+scenarioExt)
	}
	info, err := os.Stat(path)
	if err != nil || !info.Mode().IsRegular() {
		return "", "", fmt.Errorf("no scenario file at %s (tried for -scenario %q)", path, value)
	}
	return path, strings.TrimSuffix(filepath.Base(path), scenarioExt), nil
}

// refuseInstall refuses an install that does not exist, one that is not the game directory (gameharness.InstallLayout), and one
// that lies inside a checkout or inside where a checkout's echovr/ link points, compared as written and with links resolved: the
// install is never a deploy target, and a checkout's echovr/ may be a link to it.
func refuseInstall(install string, checkouts []string) error {
	info, err := os.Stat(install)
	if err != nil || !info.IsDir() {
		return fmt.Errorf("-install %s is not a directory: %v", install, err)
	}
	if err := gameharness.InstallLayout(install); err != nil {
		return fmt.Errorf("-install: %v", err)
	}
	var forbidden []string
	for _, c := range checkouts { // resolved, so a checkout reached through a link is the same checkout
		if r, err := filepath.EvalSymlinks(c); err == nil {
			forbidden = append(forbidden, r)
		}
		if r, err := filepath.EvalSymlinks(filepath.Join(c, gameDirName)); err == nil {
			forbidden = append(forbidden, r)
		}
	}
	candidates := []string{install}
	if r, err := filepath.EvalSymlinks(install); err == nil {
		candidates = append(candidates, r)
	}
	for _, c := range candidates {
		for _, f := range forbidden {
			if within(c, f) {
				return fmt.Errorf("-install %s lies inside %s, a checkout or where its echovr/ points: the install is never a deploy target", install, f)
			}
		}
	}
	return nil
}

// within reports whether p is dir or lies under it.
func within(p, dir string) bool {
	rel, err := filepath.Rel(dir, p)
	return err == nil && rel != ".." && !strings.HasPrefix(rel, ".."+string(filepath.Separator))
}

// runDir is <work root>/game-harness/runs/<UTC stamp>-<scenario>.
func runDir(workRoot string, start time.Time, scenario string) (string, error) {
	name, err := gameharness.RunDirName(start, scenario)
	if err != nil {
		return "", err
	}
	return filepath.Join(gameharness.RunsDir(workRoot), name), nil
}

// launcherArgs are the launcher's arguments: the host to deploy, -mp (with -windowed alone a client waits on the menu for a hand
// on Play, so no scenario that waits for in game can pass, #674) unless the scenario declares a join, which puts the client in
// its party itself, and --require-in-game (the launcher then fails when the client never entered multiplayer). launch-client.sh
// adds -windowed itself (game_args=(-windowed)).
func launcherArgs(dll string, join bool, configJSON string) []string {
	args := []string{"--dll", dll}
	if !join {
		args = append(args, "--game-arg", "-mp")
	}
	if configJSON != "" {
		args = append(args, "--config", configJSON)
	}
	return append(args, "--require-in-game")
}

// config is the run's gameharness.Config.
func config(o options, sc *gameharness.Scenario, dir string, log func(gameharness.Event) error, runner gameharness.Runner, configJSON string) gameharness.Config {
	return gameharness.Config{
		Install: o.install, PrefixTemplate: o.prefix, WorkRoot: o.workRoot, RunDir: dir, SavedSignIn: o.savedSignIn,
		Account: o.account, Launcher: o.launcher, LauncherArgs: launcherArgs(o.dll, sc != nil && sc.Join != "", configJSON), RunCopy: o.runCopy, Display: o.display,
		RunAs: o.runAs, UID: o.uid, LaunchLock: o.lock, Runner: runner, Log: log, Scenario: sc, KeepGame: o.keepGame,
	}
}

// verdictLine is the line the command prints for a run.
func verdictLine(res gameharness.Result, dir string) string {
	return fmt.Sprintf("verdict=%s run=%s", res.Verdict, dir)
}

// exitOf is the exit code of a verdict.
func exitOf(res gameharness.Result) int {
	if res.Verdict == gameharness.VerdictGreen {
		return exitGreen
	}
	return exitRed
}

// gitPath runs git rev-parse with one flag in the current directory.
func gitPath(flagName string) (string, error) {
	out, err := exec.Command("git", "rev-parse", "--path-format=absolute", flagName).Output()
	if err != nil {
		return "", fmt.Errorf("git rev-parse %s: this command runs inside a checkout of the repository: %w", flagName, err)
	}
	return strings.TrimSpace(string(out)), nil
}

// currentCheckout is the checkout of the current directory and its main checkout.
func currentCheckout() (checkout, error) {
	top, err := gitPath("--show-toplevel")
	if err != nil {
		return checkout{}, err
	}
	common, err := gitPath("--git-common-dir")
	if err != nil {
		return checkout{}, err
	}
	return checkout{top: top, main: filepath.Dir(common)}, nil
}

// deps are what execute takes from the machine, so a test runs the command with no process and no git.
type deps struct {
	checkout    checkout
	getenv      func(string) string
	uid         int
	user        string
	now         func() time.Time
	runner      gameharness.Runner
	writeResult func(dir string, doc gameharness.Document) (string, error)
	execute     func(gameharness.Config) (gameharness.Result, error)
}

// execute runs the command on this machine: the current checkout, the real Runner and clock. It reads its environment only
// through getenv.
func execute(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	co, err := currentCheckout()
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	name := getenv("USER")
	if u, err := user.Current(); err == nil {
		name = u.Username
	}
	return executeWith(args, deps{checkout: co, getenv: getenv, uid: os.Getuid(), user: name, now: time.Now,
		runner: gameharness.ExecRunner{}, writeResult: gameharness.WriteResultIn, execute: gameharness.Execute}, stdout, stderr)
}

// executeWith parses, refuses what must not run, runs, and writes the result document.
func executeWith(args []string, d deps, stdout, stderr io.Writer) int {
	fail := func(code int, format string, a ...any) int {
		fmt.Fprintf(stderr, toolName+": "+format+"\n", a...)
		return code
	}
	co := d.checkout
	o, err := parseFlags(args, co, func() (string, error) { return runroot.WorkRoot(d.getenv) }, d.uid, stderr)
	if err != nil {
		return fail(exitUsage, "%v", err)
	}
	if err := refuseInstall(o.install, []string{co.main, co.top}); err != nil {
		return fail(exitUsage, "%v", err)
	}
	sc, err := loadScenarioVariant(o.scenario, o.waitBudget, o.withoutStep)
	if err != nil {
		return fail(exitUsage, "%v", err)
	}
	build, err := gameharness.ReadBuild(filepath.Join(filepath.Dir(o.dll), runtimeDLLName))
	if err != nil {
		return fail(exitUsage, "the runtime build the launcher deploys: %v", err)
	}
	start := d.now()
	dir, err := runDir(o.workRoot, start, o.name)
	if err != nil {
		return fail(exitUsage, "%v", err)
	}
	fmt.Fprintf(stdout, "work-root=%s\n", o.workRoot)
	record, err := gameharness.OpenRecord(o.workRoot)
	if err != nil {
		return fail(exitRed, "the run record cannot be opened, so no run starts: %v", err)
	}
	defer record.Close()
	var cfgRecord *gameharness.ConfigRecord
	configJSON := ""
	if o.configFile != "" {
		staged := filepath.Join(gameharness.ConfigsDir(o.workRoot), filepath.Base(dir))
		jsonPath, rec, err := gameharness.StageConfig(o.configFile, staged)
		if err != nil {
			return fail(exitRed, "the -config file is refused, so no run starts: %v", err)
		}
		configJSON, cfgRecord = jsonPath, &rec
		if err := gameharness.EventLogger(record)(gameharness.Event{Step: "config", Phase: gameharness.PhaseEnd, Detail: "config " + rec.Path + " sha256=" + rec.SHA256}); err != nil {
			return fail(exitRed, "the run record cannot be written, so no run starts: %v", err)
		}
	}
	res, err := d.execute(config(o, &sc, dir, gameharness.EventLogger(record), d.runner, configJSON))
	if err != nil {
		return fail(exitUsage, "%v", err)
	}
	doc, err := gameharness.NewDocument(gameharness.Meta{Scenario: o.name, Build: build, User: d.user, Start: start, End: d.now(), Config: cfgRecord}, res,
		[]gameharness.PassRecord{})
	if err == nil {
		_, err = d.writeResult(dir, doc)
	}
	if err != nil {
		fmt.Fprintf(stderr, "%s: writing the result: %v\n", toolName, err)
		res.Verdict = gameharness.VerdictRed
	}
	fmt.Fprintln(stdout, verdictLine(res, dir))
	return exitOf(res)
}
