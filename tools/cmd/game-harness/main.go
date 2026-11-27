// Command game-harness runs one scenario against the PC client in a run's own copy of the install (ADR 0052, #2875).
//
//	game-harness -scenario <name or path> -install <dir> -prefix <dir> -account <name> -saved-sign-in <file>
//	             [-work-root <dir>] [-display :101] [-launcher <path>] [-run-copy <command>] [-lock <file>] [-uid <n>] [-run-as <account>]
//
// -scenario is a name, resolved to tools/scenario/scenarios/<name>.yaml in this checkout, or a path to a scenario file. -install is
// the pristine install root (the directory that holds echovr/); it is read only, and the command refuses before it touches anything
// when it is missing, or when it or its echovr/ lies inside a checkout's echovr/ (the install is never a deploy target). The run's
// directory is <work root>/game-harness/runs/<UTC stamp>-<scenario>/; the Result is written there as result.json, and the run's
// record is <work root>/game-harness/state/nevr-runtime/game-harness.jsonl.
//
// It prints the work root it uses, then one line "verdict=<green|red> run=<run directory>".
//
// Exit codes: 0 green; 1 red, or a run record that cannot be opened (nothing touched); 2 a usage error or a refused install.
package main

import (
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/exec"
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
	lockRel        = "game-harness/launch.lock"
	gameDirName    = "echovr"
	resultName     = "result.json"
	runDirMode     = 0o755
	resultFileMode = 0o644
)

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
	name        string // the scenario's name, for the run directory
	install     string
	prefix      string
	workRoot    string
	display     string
	account     string
	savedSignIn string
	launcher    string
	runCopy     []string
	lock        string
	uid         int
	runAs       string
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
	fl.StringVar(&o.install, "install", "", "the pristine install root, the directory that holds echovr/ (required)")
	fl.StringVar(&o.prefix, "prefix", "", "the known-good Wine prefix template (required)")
	fl.StringVar(&o.workRoot, "work-root", "", "the work root (default $NEVR_RUNTIME_WORK_ROOT, else nevr-runtime-work beside the main checkout)")
	fl.StringVar(&o.display, "display", defaultDisplay, "the X display the game runs on")
	fl.StringVar(&o.account, "account", "", "the sign-in's account name (required)")
	fl.StringVar(&o.savedSignIn, "saved-sign-in", "", "the saved client sign-in file (required)")
	fl.StringVar(&o.launcher, "launcher", filepath.Join(co.top, launcherName), "the launcher")
	runCopy := fl.String("run-copy", filepath.Join(co.top, runCopyRel), "the run-copy command")
	fl.StringVar(&o.lock, "lock", "", "the shared game-run lock (default <work root>/game-harness/launch.lock)")
	fl.IntVar(&o.uid, "uid", uid, "the uid of the account the game runs as")
	fl.StringVar(&o.runAs, "run-as", "", "the account the game runs as when it is not this one")
	if err := fl.Parse(args); err != nil {
		return options{}, err
	}
	if fl.NArg() != 0 {
		return options{}, fmt.Errorf("unexpected arguments: %v", fl.Args())
	}
	for flagName, v := range map[string]string{"scenario": *scenario, "install": o.install, "prefix": o.prefix, "account": o.account, "saved-sign-in": o.savedSignIn} {
		if v == "" {
			return options{}, fmt.Errorf("-%s is required", flagName)
		}
	}
	var err error
	if o.scenario, o.name, err = resolveScenario(co.top, *scenario); err != nil {
		return options{}, err
	}
	if o.runCopy = strings.Fields(*runCopy); len(o.runCopy) == 0 {
		return options{}, errors.New("-run-copy is empty")
	}
	if o.workRoot == "" {
		if o.workRoot, err = workRoot(); err != nil {
			return options{}, err
		}
	}
	for _, p := range []*string{&o.install, &o.prefix, &o.workRoot, &o.savedSignIn, &o.launcher, &o.scenario} {
		if *p, err = filepath.Abs(*p); err != nil {
			return options{}, err
		}
	}
	if o.lock == "" {
		o.lock = filepath.Join(o.workRoot, lockRel)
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

// refuseInstall refuses an install that does not exist, or one that is (or whose echovr/ is) inside the echovr/ of a checkout,
// compared both as written and with links resolved: a checkout's echovr/ may be a link to the owner's install, which no run uses.
func refuseInstall(install string, checkouts []string) error {
	info, err := os.Stat(install)
	if err != nil || !info.IsDir() {
		return fmt.Errorf("-install %s is not a directory: %v", install, err)
	}
	var forbidden []string
	for _, c := range checkouts {
		e := filepath.Join(c, gameDirName)
		forbidden = append(forbidden, e)
		if r, err := filepath.EvalSymlinks(e); err == nil {
			forbidden = append(forbidden, r)
		}
	}
	var candidates []string
	for _, p := range []string{install, filepath.Join(install, gameDirName)} {
		candidates = append(candidates, p)
		if r, err := filepath.EvalSymlinks(p); err == nil {
			candidates = append(candidates, r)
		}
	}
	for _, c := range candidates {
		for _, f := range forbidden {
			if within(c, f) {
				return fmt.Errorf("-install %s lies inside %s, a checkout's echovr/: the install is never a deploy target; use a pristine copy under the work root", install, f)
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

// config is the run's gameharness.Config, with the real Runner.
func config(o options, sc *gameharness.Scenario, dir string, log func(gameharness.Event) error) gameharness.Config {
	return gameharness.Config{
		Install: o.install, PrefixTemplate: o.prefix, WorkRoot: o.workRoot, RunDir: dir, SavedSignIn: o.savedSignIn,
		Account: o.account, Launcher: o.launcher, RunCopy: o.runCopy, Display: o.display, RunAs: o.runAs, UID: o.uid,
		LaunchLock: o.lock, Runner: gameharness.ExecRunner{}, Log: log, Scenario: sc,
	}
}

// writeResult writes the Result as result.json in the run's directory, never over another file.
func writeResult(dir string, res gameharness.Result) (string, error) {
	if err := os.MkdirAll(dir, runDirMode); err != nil {
		return "", err
	}
	data, err := json.MarshalIndent(res, "", "  ")
	if err != nil {
		return "", err
	}
	path := filepath.Join(dir, resultName)
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, resultFileMode)
	if err != nil {
		return "", err
	}
	if _, err := f.Write(append(data, '\n')); err != nil {
		f.Close()
		return "", err
	}
	return path, f.Close()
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

// execute parses, refuses what must not run, runs, and writes the result. It reads its environment only through getenv.
func execute(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	co, err := currentCheckout()
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	o, err := parseFlags(args, co, func() (string, error) { return runroot.WorkRoot(getenv) }, os.Getuid(), stderr)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	if err := refuseInstall(o.install, []string{co.main, co.top}); err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	src, err := os.ReadFile(o.scenario)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	sc, err := gameharness.ParseScenario(string(src))
	if err != nil {
		fmt.Fprintf(stderr, "%s: %s: %v\n", toolName, o.scenario, err)
		return exitUsage
	}
	dir, err := runDir(o.workRoot, time.Now(), o.name)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	fmt.Fprintf(stdout, "work-root=%s\n", o.workRoot)
	record, err := gameharness.OpenRecord(o.workRoot)
	if err != nil {
		fmt.Fprintf(stderr, "%s: the run record cannot be opened, so no run starts: %v\n", toolName, err)
		return exitRed
	}
	defer record.Close()
	res, err := gameharness.Execute(config(o, &sc, dir, gameharness.EventLogger(record)))
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", toolName, err)
		return exitUsage
	}
	if _, err := writeResult(dir, res); err != nil {
		fmt.Fprintf(stderr, "%s: writing the result: %v\n", toolName, err)
		res.Verdict = gameharness.VerdictRed
	}
	fmt.Fprintln(stdout, verdictLine(res, dir))
	return exitOf(res)
}
