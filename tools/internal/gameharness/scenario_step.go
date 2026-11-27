package gameharness

import (
	"errors"
	"io"
	"os"
	"path/filepath"
	"strings"
)

// The scenario step (ADR 0052 decision 1 inside decision 2): the loaded scenario's steps run against the game the scope step
// started, through the step engine, with the console read from the copy's own main log.

// What the scenario step reads and asks.
const (
	// runLogGlob is the main log of a run (docs/standards/logging.md Rule 17: <nevr root>\logs\nevr-<UTC time>.jsonl).
	runLogGlob = "nevr-*.jsonl"
	// gameProcess is the process pgrep looks for to tell that the game still runs.
	gameProcess = "echovr.exe"
	// stopTag and stopEvent mark a stop the host made: the NEVR.STOP line, and the game_stop record the host writes into the main
	// log with the same facts (docs/standards/logging.md, "The NEVR.STOP line"; src/runtime/host/runtime_load.cpp EmitStopDiagnostic).
	stopTag   = `"tag":"NEVR.STOP"`
	stopEvent = `"event":"game_stop"`
	// hostStopped is the sentence a step's failure gives for a stop the host made.
	hostStopped = "the host stopped the game (a NEVR.STOP line or a game_stop record is in the run's main log)"
	// scenarioStepName names the step in the run.
	scenarioStepName = "scenario"
)

// LatestLogConsole is a Console that reads, on each call, the newest nevr-*.jsonl file in Dir. Dir may be a glob pattern (the Wine
// user's folder is the name of the account the game runs as, which the harness does not choose), and the newest file across every
// directory it matches is read. Text is "" while there is no such file.
type LatestLogConsole struct {
	Dir string
}

// Text reads the newest main log.
func (c LatestLogConsole) Text() string {
	files, _ := filepath.Glob(filepath.Join(c.Dir, runLogGlob)) // a bad pattern matches nothing: the empty text, as before the game writes
	newest, newestTime := "", int64(0)
	for _, f := range files {
		info, err := os.Stat(f)
		if err != nil || !info.Mode().IsRegular() {
			continue
		}
		if t := info.ModTime().UnixNano(); newest == "" || t > newestTime || (t == newestTime && f > newest) {
			newest, newestTime = f, t
		}
	}
	return FileConsole{Path: newest}.Text() // no file: FileConsole reads an empty path as the empty text
}

// RunLogDir is where the game in the run's copy writes its main log: the nevr root's logs folder of each Wine user in the copy's
// prefix, as a glob (launch-client.sh: drive_c/users/$(id -un)/AppData/Local/nevr/echovr; the record step copies the same files).
func (c Config) RunLogDir() string {
	return filepath.Join(c.CopyRoot(), gameDirName, prefixName, "drive_c", "users", "*", "AppData", "Local", "nevr", "echovr", "logs")
}

// hostHalted is the step engine's Halted for a console: the sentence when the host stopped the game, else "".
func hostHalted(console Console) func() string {
	return func() string {
		text := console.Text()
		if strings.Contains(text, stopTag) || strings.Contains(text, stopEvent) {
			return hostStopped
		}
		return ""
	}
}

// gameAlive asks the Runner, through the run's record, whether an echovr.exe process exists: pgrep's exit 0 means it does. A pgrep
// that cannot start, or whose record cannot be written, is not taken as a running game, so the wait ends.
func (r *run) gameAlive() bool {
	exit, _, err := r.command(Cmd{Name: "pgrep", Args: []string{"-f", gameProcess}})
	return err == nil && exit == 0
}

// scenario runs the Config's scenario, when there is one, and keeps each step's outcome in the result.
func (r *run) scenario() error {
	if r.cfg.Scenario == nil {
		return nil
	}
	console := LatestLogConsole{Dir: r.cfg.RunLogDir()}
	var dialed []Endpoint
	env := StepEnv{
		Console: console,
		Dial: func(port int) (Endpoint, error) {
			ep, err := DialEndpoint(port)
			if err == nil {
				dialed = append(dialed, ep)
			}
			return ep, err
		},
		Alive:  r.gameAlive,
		Halted: hostHalted(console),
		Clock:  SystemClock(),
	}
	env.Log = func(e Event) error { // through emit, which records nothing when the Config has no Log
		e.Step = scenarioStepName // the endpoint's commands are this step's, so a record that fails names it
		if r.emit(e) {
			return errors.New(r.res.RecordError)
		}
		return nil
	}
	outcomes, ok := RunSteps(*r.cfg.Scenario, env)
	for _, ep := range dialed { // the engine never closes what Dial returned; the run does
		if c, isCloser := ep.(io.Closer); isCloser {
			c.Close()
		}
	}
	r.res.Outcomes = outcomes
	if ok {
		return nil
	}
	for _, o := range outcomes {
		if o.Result == StepFail {
			return failf("the scenario step %q failed: %s", o.Name, o.Detail)
		}
	}
	return failf("the scenario failed with no step named as failed")
}
