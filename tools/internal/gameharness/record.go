package gameharness

import (
	"encoding/json"
	"fmt"
	"log/slog"
	"path/filepath"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

// RecordPath is the harness's run record: <work root>/game-harness/state/nevr-runtime/game-harness.jsonl, so it lands in the work
// root and not under the account's home (ADR 0052 decision 3).
func RecordPath(workRoot string) string {
	return filepath.Join(workRoot, harnessDirName, stateDirName, "nevr-runtime", recordTool+".jsonl")
}

// OpenRecord opens the run record for appending. A record that cannot be opened fails the run before it starts.
func OpenRecord(workRoot string) (*runlog.Log, error) { return runlog.OpenAt(RecordPath(workRoot)) }

// EventLogger returns the Config.Log that writes each Event to the run record: one JSON record whose event is "step" or
// "command" and whose fields are the step, the phase, the command, what happened, and why it failed (a failure is written at
// warn). It returns the record's first write error as soon as there is one, so a record that cannot be written fails the run.
func EventLogger(l *runlog.Log) func(Event) error {
	return func(e Event) error {
		kind, level := "step", slog.LevelInfo
		if e.Command != "" {
			kind = "command"
		}
		if e.Err != "" {
			level = slog.LevelWarn
		}
		attrs := []any{"step", e.Step, "phase", e.Phase}
		if e.Command != "" {
			attrs = append(attrs, "command", e.Command)
		}
		if e.Detail != "" {
			attrs = append(attrs, "detail", e.Detail)
		}
		if e.Err != "" {
			attrs = append(attrs, "error", e.Err)
		}
		l.Logger.Log(nil, level, kind, attrs...) //nolint:staticcheck // a nil context is what slog's own convenience methods pass
		return l.Err()
	}
}

// Endpoint is the scenario control endpoint of a running game: one JSON command in, one JSON reply out.
type Endpoint interface {
	Send(command map[string]any) (map[string]any, error)
}

// RecordedEndpoint sends commands to Inner and records each before it is sent and its reply after (ADR 0052 decision 3, M1.4): a
// command whose record cannot be written is not sent, so no command reaches the game unrecorded.
type RecordedEndpoint struct {
	Inner Endpoint
	Log   func(Event) error
	Step  string
}

// endpointStep names the endpoint's events in the record.
const endpointStep = "endpoint"

// Send records the command, sends it, and records the reply.
func (r RecordedEndpoint) Send(command map[string]any) (map[string]any, error) {
	text, err := json.Marshal(command)
	if err != nil {
		return nil, fmt.Errorf("the command cannot be written as JSON: %w", err)
	}
	step := r.Step
	if step == "" {
		step = endpointStep
	}
	if err := r.Log(Event{Step: step, Phase: PhaseStart, Command: string(text)}); err != nil {
		return nil, fmt.Errorf("not sent, the record cannot be written: %w", err)
	}
	reply, err := r.Inner.Send(command)
	end := Event{Step: step, Phase: PhaseEnd, Command: string(text)}
	if err != nil {
		end.Err = err.Error()
	} else if body, merr := json.Marshal(reply); merr == nil {
		end.Detail = string(body)
	} else {
		end.Err = merr.Error()
		err = fmt.Errorf("the reply cannot be written as JSON: %w", merr)
	}
	if lerr := r.Log(end); lerr != nil && err == nil {
		err = fmt.Errorf("the reply came but the record cannot be written: %w", lerr)
	}
	return reply, err
}
