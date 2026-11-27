package gameharness

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"syscall"
)

// Names and numbers of the lifecycle, from ADR 0052 decision 2.
const (
	copyHeadroomFactor = 2 // free space must exceed this many times the install without its prefix
	gameDirName        = "echovr"
	exeRel             = "bin/win10/echovr.exe"
	bugSplat           = "BugSplat64.dll"
	bugSplatOriginal   = "BugSplat64.dll.gameorig"
	winBin             = "bin/win10"
	leavesCopyPrefix   = "leaves-copy:"
	dosdevices         = "dosdevices"
	liveSlice          = "nevr-live.slice"
	xvfbScreen         = "1920x1080x24"
	noAudio            = "-noaudio"
	signInFileName     = ".credentials.json"
	runWorkRootName    = "wr"
	credsDirName       = "creds"
	evidenceName       = "evidence"
	runCopyBase        = "game"
	launcherLogName    = "launcher.log"
	// installLocalDir is the one install path the copy may leave out when this account cannot read it: a folder the owner's
	// account keeps at mode 0700 on the owner's install. Any other path this account cannot read fails the copy.
	installLocalDir = "bin/win10/_local"
	wineDebugOff    = "WINEDEBUG=-all"
	procRoot        = "/proc"
)

// accountName is what an account name may be: the form tools/lib/game_install.sh creds_store_file accepts.
var accountName = regexp.MustCompile(`^[A-Za-z0-9_][A-Za-z0-9_.-]{0,63}$`)

// Config is what one run needs. Every path is absolute.
type Config struct {
	Install        string // the install: the game directory, the one that holds bin/win10/echovr.exe (read only)
	PrefixTemplate string // the known-good Wine prefix to copy (read only); empty makes a fresh prefix with wineboot -i
	WorkRoot       string // the work root the copy sits under
	RunDir         string // this run's directory: <work root>/<seat>/runs/<UTC stamp>
	SavedSignIn    string // the saved client sign-in file; written back after the run
	Account        string // the sign-in's account name for launch-client.sh --creds
	Launcher       string // launch-client.sh
	LauncherArgs   []string
	RunCopy        []string // the command that runs run-copy, without its flags
	Display        string   // for example :101
	RunAs          string   // the account the game runs as when this process is another one (the sudo form); empty when it is that account
	UID            int      // the uid of the account the game runs as, for its user bus
	LaunchLock     string   // the shared game-run lock file
	Runner         Runner
	FreeBytes      func(path string) (uint64, error)
	ReadFile       func(path string) ([]byte, error)       // reads the saved sign-in back for the byte comparison; os.ReadFile when nil
	Log            func(Event) error                       // the run record: it is called before each step and command and after it; an error ends the run red (decision 3)
	Scenario       *Scenario                               // the steps the scenario step runs against the game; nil launches and records only
	ProcRoot       string                                  // where the stop step reads processes; /proc when empty
	Kill           func(pid int, sig syscall.Signal) error // how the stop step kills one of this copy's game processes; syscall.Kill when nil
	Clock          Clock                                   // the waits of the scope and scenario steps; the system clock when Now is nil
	KeepGame       bool                                    // -keep-game: the end step leaves the run's copy of the game in place
}

// CopyRoot is the directory that holds the run's copy of echovr/.
func (c Config) CopyRoot() string { return filepath.Join(c.RunDir, runCopyBase) }

// perRunWork is the run's own work root, where launch-client.sh finds the per-run sign-in store.
func (c Config) perRunWork() string { return filepath.Join(c.RunDir, runWorkRootName) }

// perRunSignIn is the per-run sign-in file.
func (c Config) perRunSignIn() string {
	return filepath.Join(c.perRunWork(), credsDirName, c.Account, signInFileName)
}

func (c Config) readFile() func(string) ([]byte, error) {
	if c.ReadFile != nil {
		return c.ReadFile
	}
	return os.ReadFile
}

// FreeBytesOf is the free space of the file system that holds path.
func FreeBytesOf(path string) (uint64, error) {
	var st syscall.Statfs_t
	if err := syscall.Statfs(path, &st); err != nil {
		return 0, err
	}
	return st.Bavail * uint64(st.Bsize), nil
}

// run is the state of one run.
type run struct {
	cfg      Config
	res      Result
	signedIn bool // the per-run sign-in exists
	// savedMode is the saved sign-in's mode when the run read it; the write-back keeps it.
	savedMode fs.FileMode
	cur       *StepResult
	launcher  Proc // the game's launcher the scope step started, else nil
	display   Proc // the display server this run started, else nil
}

type step struct {
	name   string
	always bool // runs even when an earlier step failed, once the sign-in is in
	do     func(*run) error
}

// emit sends an event to the run record. The first record that cannot be written ends the run red at the step that was running
// (ADR 0052 decision 3, ADR 0044 rule 13): the steps that put things back still run, and the later ones are skipped.
func (r *run) emit(e Event) (failed bool) {
	if r.cfg.Log == nil {
		return false
	}
	err := r.cfg.Log(e)
	if err != nil && r.res.RecordError == "" {
		r.res.RecordError = err.Error()
		if r.res.FailedStep == "" {
			r.res.FailedStep = e.Step
			r.res.Verdict = VerdictRed
		}
	}
	return err != nil
}

// refused is the error of a command whose start could not be recorded: no command starts unrecorded. (The steps that put things
// back run no command.)
func (r *run) refused(command string) error {
	return failf("not started, its record could not be written: %s", command)
}

func (r *run) logStep(name, phase, errText string) {
	r.emit(Event{Step: name, Phase: phase, Err: errText})
}

// command runs one command through the Runner, logging it before and after, and records it on the step.
func (r *run) command(c Cmd) (int, string, error) {
	line := c.String()
	r.cur.Commands = append(r.cur.Commands, line)
	if r.emit(Event{Step: r.cur.Name, Phase: PhaseStart, Command: line}) {
		return 0, "", r.refused(line)
	}
	exit, out, err := r.cfg.Runner.Run(c)
	e := Event{Step: r.cur.Name, Phase: PhaseEnd, Command: line, Detail: fmt.Sprintf("exit %d", exit)}
	if err != nil {
		e.Detail, e.Err = "", err.Error()
	}
	r.emit(e)
	return exit, out, err
}

// Execute runs the steps of ADR 0052 decision 2 in order, with the scenario step (decision 1) after the scope. A step that fails ends the run red with that step named; the
// steps that put things back (record, sign-in out) still run when the sign-in is in. The returned error is only for a Config that
// cannot start a run at all.
func Execute(cfg Config) (Result, error) {
	if cfg.Runner == nil || cfg.Install == "" || cfg.RunDir == "" || cfg.WorkRoot == "" || cfg.SavedSignIn == "" || cfg.Account == "" ||
		cfg.Launcher == "" || cfg.Display == "" || len(cfg.RunCopy) == 0 || cfg.LaunchLock == "" {
		return Result{}, fmt.Errorf("gameharness: Config needs Runner, Install, WorkRoot, RunDir, SavedSignIn, Account, Launcher, Display, RunCopy and LaunchLock")
	}
	if !accountName.MatchString(cfg.Account) {
		return Result{}, fmt.Errorf("gameharness: Account %q is not a plain name (letters, digits, _ . -, not starting with a dot)", cfg.Account)
	}
	if cfg.RunAs == "" && cfg.UID <= 0 {
		return Result{}, fmt.Errorf("gameharness: UID is the uid of the account the game runs as and must be positive")
	}
	if err := os.MkdirAll(filepath.Dir(cfg.RunDir), dirMode); err != nil {
		return Result{}, fmt.Errorf("gameharness: making the directory of RunDir: %w", err)
	}
	// Mkdir, not MkdirAll: it fails when anything is already there, so two runs never share a directory and no write follows a link
	// already in place.
	if err := os.Mkdir(cfg.RunDir, dirMode); err != nil {
		return Result{}, fmt.Errorf("gameharness: RunDir %s: a run starts in a directory of its own: %w", cfg.RunDir, err)
	}
	if cfg.ProcRoot == "" {
		cfg.ProcRoot = procRoot
	}
	if cfg.Kill == nil {
		cfg.Kill = syscall.Kill
	}
	if cfg.Clock.Now == nil {
		cfg.Clock = SystemClock()
	}
	if cfg.FreeBytes == nil {
		cfg.FreeBytes = FreeBytesOf
	}
	r := &run{cfg: cfg}
	r.res.CopyPath = cfg.CopyRoot()
	r.res.Holding = filepath.Join(cfg.RunDir, holdingName)
	steps := []step{
		{name: "source", do: (*run).source},
		{name: "copy", do: (*run).copyInstall},
		{name: "prefix", do: (*run).prefix},
		{name: "sign-in in", do: (*run).signInIn},
		{name: "scope and display", do: (*run).scope},
		{name: scenarioStepName, do: (*run).scenario},
		{name: stopStepName, always: true, do: (*run).stopGame},
		{name: "record", always: true, do: (*run).record},
		{name: "sign-in out", always: true, do: (*run).signInOut},
		{name: "end", always: true, do: (*run).end},
	}
	r.res.Verdict = VerdictGreen
	for _, s := range steps {
		sr := StepResult{Name: s.name}
		if !r.mayRun(s) {
			sr.Skipped = true
			r.res.Steps = append(r.res.Steps, sr)
			continue
		}
		r.logStep(s.name, PhaseStart, "")
		if !r.mayRun(s) { // the run record failed on this very start: the step does not begin
			sr.Skipped, sr.Error = true, "the run record could not be written: "+r.res.RecordError
			r.res.Steps = append(r.res.Steps, sr)
			continue
		}
		r.cur = &sr
		err := r.guarded(s.do)
		sr.OK = err == nil
		if err != nil {
			sr.Error = err.Error()
			if r.res.FailedStep == "" {
				r.res.FailedStep = s.name
				r.res.Verdict = VerdictRed
			}
		}
		r.logStep(s.name, PhaseEnd, sr.Error)
		r.res.Steps = append(r.res.Steps, sr)
	}
	return r.res, nil
}

// mayRun reports whether a step may begin: nothing has failed, or it is a step that puts things back (once the sign-in is in), or
// it is the end.
func (r *run) mayRun(s step) bool {
	return r.res.FailedStep == "" || (s.always && r.signedIn) || s.name == "end"
}

// guarded runs a step and turns a panic (a Runner that panics) into the step's error, so the steps that put things back still run.
func (r *run) guarded(do func(*run) error) (err error) {
	defer func() {
		if p := recover(); p != nil {
			err = failf("the step panicked: %v", p)
		}
	}()
	return do(r)
}
