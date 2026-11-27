package gameharness

import (
	"fmt"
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
)

// accountName is what an account name may be: the form tools/lib/game_install.sh creds_store_file accepts.
var accountName = regexp.MustCompile(`^[A-Za-z0-9_][A-Za-z0-9_.-]{0,63}$`)

// Config is what one run needs. Every path is absolute.
type Config struct {
	Install        string // the install root, the directory that holds echovr/ (read only)
	PrefixTemplate string // the known-good Wine prefix to copy (read only)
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
	ReadFile       func(path string) ([]byte, error) // reads the saved sign-in back for the byte comparison; os.ReadFile when nil
	Log            func(Event)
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
	cur      *StepResult
}

type step struct {
	name   string
	always bool // runs even when an earlier step failed, once the sign-in is in
	do     func(*run) error
}

func (r *run) logStep(name, phase, detail string) {
	if r.cfg.Log != nil {
		r.cfg.Log(Event{Step: name, Phase: phase, Detail: detail})
	}
}

// command runs one command through the Runner, logging it before and after, and records it on the step.
func (r *run) command(c Cmd) (int, string, error) {
	line := c.String()
	r.cur.Commands = append(r.cur.Commands, line)
	if r.cfg.Log != nil {
		r.cfg.Log(Event{Step: r.cur.Name, Phase: PhaseStart, Command: line})
	}
	exit, out, err := r.cfg.Runner.Run(c)
	if r.cfg.Log != nil {
		d := fmt.Sprintf("exit %d", exit)
		if err != nil {
			d = err.Error()
		}
		r.cfg.Log(Event{Step: r.cur.Name, Phase: PhaseEnd, Command: line, Detail: d})
	}
	return exit, out, err
}

// Execute runs the eight steps of ADR 0052 decision 2 in order. A step that fails ends the run red with that step named; the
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
	if _, err := os.Lstat(cfg.RunDir); err == nil {
		return Result{}, fmt.Errorf("gameharness: RunDir %s exists: a run starts in a directory of its own, and writes follow any link already there", cfg.RunDir)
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
		{name: "record", always: true, do: (*run).record},
		{name: "sign-in out", always: true, do: (*run).signInOut},
		{name: "end", always: true, do: (*run).end},
	}
	r.res.Verdict = VerdictGreen
	for _, s := range steps {
		sr := StepResult{Name: s.name}
		runnable := r.res.FailedStep == "" || (s.always && r.signedIn) || (s.name == "end")
		if !runnable {
			sr.Skipped = true
			r.res.Steps = append(r.res.Steps, sr)
			continue
		}
		r.logStep(s.name, PhaseStart, "")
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

// guarded runs a step and turns a panic (a Runner that panics) into the step's error, so the steps that put things back still run.
func (r *run) guarded(do func(*run) error) (err error) {
	defer func() {
		if p := recover(); p != nil {
			err = failf("the step panicked: %v", p)
		}
	}()
	return do(r)
}
