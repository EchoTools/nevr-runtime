package gameharness

import (
	"fmt"
	"os"
	"strings"
	"time"
)

// Cmd is one process a run starts.
type Cmd struct {
	Name string
	Args []string
	Dir  string
	Env  []string // extra NAME=value entries, added to the Runner's own environment
	// Output is a file a started process's standard output and error go to, made new (it must not exist); empty leaves them as the
	// Runner has them.
	Output string
}

// String is the command as one line, for the run's record.
func (c Cmd) String() string {
	parts := append([]string{}, c.Env...)
	parts = append(parts, c.Name)
	parts = append(parts, c.Args...)
	if c.Output != "" {
		parts = append(parts, ">"+c.Output, "2>&1")
	}
	return strings.Join(parts, " ")
}

// Runner starts processes. Run waits for the process and returns its exit code and combined output; a non-zero exit is not an
// error, a process that could not be started is. Start leaves the process running (a display server, the game's launcher) and
// returns its handle.
type Runner interface {
	Run(c Cmd) (exit int, output string, err error)
	Start(c Cmd) (Proc, error)
}

// Proc is a process Start left running, in a process group of its own.
type Proc interface {
	// Wait waits at most d for the process to exit; exited is false when d passed first. A zero d only asks.
	Wait(d time.Duration) (exit int, exited bool, err error)
	// Signal sends sig to the process's group, so what the process started is signalled with it.
	Signal(sig os.Signal) error
	Pid() int
}

// Event is one line of a run's own log: a step or a command about to run (Phase start) or finished (Phase end).
type Event struct {
	Step    string
	Phase   string // "start" or "end"
	Command string // the command line when the event is about a command, else empty
	Detail  string // what happened that is not a failure: "exit 0"
	Err     string // why it failed, else empty
}

// Phases of an Event.
const (
	PhaseStart = "start"
	PhaseEnd   = "end"
	PhaseSkip  = "skip" // a path the copy left out, which this account cannot read
)

// StepResult is the record of one step.
type StepResult struct {
	Name     string   `json:"name"`
	OK       bool     `json:"ok"`
	Skipped  bool     `json:"skipped,omitempty"`
	Error    string   `json:"error,omitempty"`
	Commands []string `json:"commands,omitempty"`
}

// Move is one file the make-safe step moved out of the copy.
type Move struct {
	From string `json:"from"`
	To   string `json:"to"`
}

// Result is what a run leaves: its verdict and the facts the steps established.
type Result struct {
	Verdict    string `json:"verdict"`
	FailedStep string `json:"failed_step,omitempty"`
	CopyPath   string `json:"copy_path"`
	// Holding is the directory the make-safe moves went into; it holds the sign-in copies those moves took out of the copy. The end
	// step does not remove it; the seat removes it by its exact path.
	Holding    string       `json:"holding"`
	Steps      []StepResult `json:"steps"`
	LeavesCopy []string     `json:"leaves_copy,omitempty"`
	Moved      []Move       `json:"moved,omitempty"`
	// SignInKept names the per-run sign-in file kept for a person when the write-back failed.
	SignInKept string `json:"sign_in_kept,omitempty"`
	// RecordError is the first error the run record returned; the run is red at the step that was running.
	RecordError string `json:"record_error,omitempty"`
	// Skipped are the install's paths the copy left out because this account cannot read them; only installLocalDir may be.
	Skipped []string `json:"skipped,omitempty"`
	// ConsoleLog is the game's console log, the path the launcher printed.
	ConsoleLog string `json:"console_log,omitempty"`
	// LauncherLog is the file the launcher's standard output and error went to, when it started.
	LauncherLog string `json:"launcher_log,omitempty"`
	// Outcomes are the scenario's steps, each with its result, when the run had a scenario.
	Outcomes []StepOutcome `json:"outcomes,omitempty"`
	// Removed is the run's copy of the game that the end step removed, with the bytes it held; nil when the copy stayed.
	Removed *Removal `json:"removed_game,omitempty"`
	// GameKept says why the run's copy of the game stayed, when it stayed: -keep-game, or a record or stop step that failed.
	GameKept string `json:"game_kept,omitempty"`
}

// Removal is the run's copy of the game that the end step removed.
type Removal struct {
	Path  string `json:"path"`
	Bytes int64  `json:"bytes"`
}

// Verdicts of a run.
const (
	VerdictGreen = "green"
	VerdictRed   = "red"
)

// stepError says which step failed and why.
type stepError struct{ msg string }

func (e *stepError) Error() string { return e.msg }

func failf(format string, a ...any) error { return &stepError{fmt.Sprintf(format, a...)} }
