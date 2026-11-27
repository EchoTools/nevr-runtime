package gameharness

import (
	"encoding/json"
	"fmt"
	"math"
	"os"
	"regexp"
	"strconv"
	"strings"
	"time"
)

// The step engine (ADR 0052 decision 1): runs a loaded Scenario's steps against a game's console log and its control endpoint.
// A port of Run.do, ConsoleLog and the fatal patterns of tools/scenario/run_scenario.py, so the social scenarios run unchanged.
// The engine starts no process: the console, the endpoint, the clock and the game's liveness come in through StepEnv, so a test
// drives every step with fakes and no game.

// Limits and intervals of the steps, from run_scenario.py.
const (
	// fatalPollInterval is how often a wait reads the console again.
	fatalPollInterval = 500 * time.Millisecond
	// statePollInterval is how often a state_until step asks the game for its state again.
	statePollInterval = time.Second
	// defaultExpectTimeout is an expect_log step's timeout when it names none.
	defaultExpectTimeout = 10 * time.Second
	// defaultStateTimeout is a state_until step's timeout when it names none.
	defaultStateTimeout = 15 * time.Second
	// detailLimit is how much of a match or a reply a step's detail keeps.
	detailLimit = 160
	// foundLimit is how much of a diagnose line a failure keeps.
	foundLimit = 200
	// foundLines is how many diagnose lines a failure names.
	foundLines = 4
	// fatalLineLimit is how much of a fatal line a failure quotes.
	fatalLineLimit = 220
	// notableLines is how many of the last warnings and errors a summary names.
	notableLines = 3
	// notableLimit is how much of each of them the summary keeps.
	notableLimit = 160
	// secondsScale rounds a step's seconds to one decimal, half to even on the tenths (Python's round() rounds the float's exact value, so a few
	// results differ in the last digit, for example 1.15 s is 1.1 there and 1.2 here; only the seconds shown change).
	secondsScale = 10.0
)

// stateWaitName is what a state_until step's fatal, stop and exit failures say they happened before. The Python runner's check() is a
// wait for a pattern that matches nothing, and its failures name it; the text is kept so that a failure reads the same on both runners.
const stateWaitName = "/(?!)/"

// Results of a step.
const (
	StepPass = "PASS"
	StepFail = "FAIL"
	StepSkip = "SKIP"
)

// fatalPatterns are lines in the game's own log that mean the run is over: a wait stops on the first one and reports it instead of
// sitting out its timeout (run_scenario.py FATAL_PATTERNS, with the reason each was added).
var fatalPatterns = []string{
	`no driver could be loaded`,
	`DirectX error: E_OUTOFMEMORY`,
	`Unknown error while loading the game`,
	`\[NEVR\.CRASH\] HandleCrashDump ENTERED`,
	`\[NEVR\.FATAL\]`,
	`NetGame switching state \(from [^)]*, to (login failed|service unavailable|logged out)\)`,
	`Lost connection to the login service`,
	`NetClientLobby switching state \(from [^)]*, to timed out\)`,
	`Disconnected from server due to timeout`,
}

var (
	fatalRegexp  = regexp.MustCompile(strings.Join(fatalPatterns, "|"))
	stateRegexp  = regexp.MustCompile(`NetGame switching state \(from [^)]*, to [^)]*\)`)
	notableRegex = regexp.MustCompile(`\b(warn|error)\b.*`)
	controlPort  = regexp.MustCompile(`\[NEVR\.SCENARIO\] control listening on 127\.0\.0\.1:(\d+)`)
)

// Console is the game's console output as one text; each call reads it afresh, ANSI colours removed. Positions in it are byte
// offsets.
type Console interface {
	Text() string
}

// Clock is the engine's time: Now for deadlines and Sleep between polls.
type Clock struct {
	Now   func() time.Time
	Sleep func(time.Duration)
}

// SystemClock is the real clock.
func SystemClock() Clock { return Clock{Now: time.Now, Sleep: time.Sleep} }

// StepEnv is everything a run of steps touches.
type StepEnv struct {
	Console Console
	// Dial connects to the control endpoint on a port the game logged; the engine calls it once, at the first step that needs it. The
	// engine never closes what Dial returns: the caller owns the connection and closes it when the run ends (a TCPEndpoint has Close).
	Dial func(port int) (Endpoint, error)
	// Alive reports that the game is still running; nil means it is.
	Alive func() bool
	// Halted returns the sentence for a stop the host wrote for this run, or "" (a host that stops the game leaves it on a dialog
	// nobody dismisses, so nothing else would end the wait). Nil means none.
	Halted func() string
	Clock  Clock
	// Log records the endpoint's commands and replies (RecordedEndpoint); nil records nothing.
	Log func(Event) error
	// Progress is called with the index and the step just before each step runs (not for a step skipped after a failure); nil is
	// not called. A command prints its progress here, and a test feeds the console the lines the game would write before the step.
	Progress func(index int, step Step)
}

// StepOutcome is the result of one step.
type StepOutcome struct {
	Name    string  `json:"name"`
	Result  string  `json:"result"`
	Seconds float64 `json:"seconds"`
	Detail  string  `json:"detail,omitempty"`
	// Classification, for a step that failed because its timeout passed: a service refusal named during the wait, or which timeout
	// ended the wait and the last NetGame state change (classifyTimeout: after a change in the last minute, or stalled). It is apart
	// from Detail, which is the Python runner's text, byte for byte.
	Classification string `json:"classification,omitempty"`
}

// stepFailure is why a step failed.
type stepFailure struct{ msg string }

func (e *stepFailure) Error() string { return e.msg }

func stepFail(format string, a ...any) error { return &stepFailure{fmt.Sprintf(format, a...)} }

// engine is one run of steps.
type engine struct {
	env      StepEnv
	endpoint Endpoint
	mark     int
	saved    map[string]any
	timedOut bool // the step that just ran failed because its timeout passed
}

// RunSteps runs the scenario's steps in order and returns each one's outcome and whether all passed. The first failing step
// stops the run and is named; the later steps are SKIP. The scenario's vars are already in its steps (ParseScenario); a step's
// `save` and a state_until's `save` add to the variables the later steps read.
func RunSteps(sc Scenario, env StepEnv) ([]StepOutcome, bool) {
	e := &engine{env: env, saved: map[string]any{}}
	out := make([]StepOutcome, 0, len(sc.Steps))
	failed := false
	for i, s := range sc.Steps {
		if failed {
			out = append(out, StepOutcome{Name: s.Name, Result: StepSkip})
			continue
		}
		if env.Progress != nil {
			env.Progress(i, s)
		}
		start := env.Clock.Now()
		detail, err := e.do(s)
		o := StepOutcome{Name: s.Name, Result: StepPass, Detail: detail,
			Seconds: roundSeconds(env.Clock.Now().Sub(start))}
		if err != nil {
			o.Result, o.Detail, failed = StepFail, err.Error(), true
			if e.timedOut {
				o.Classification = classifyTimeout(env.Console.Text(), start, s, e.saved)
			}
		}
		out = append(out, o)
	}
	return out, !failed
}

func roundSeconds(d time.Duration) float64 {
	return math.RoundToEven(d.Seconds()*secondsScale) / secondsScale
}

// cut keeps at most n characters of s.
func cut(s string, n int) string {
	if r := []rune(s); len(r) > n {
		return string(r[:n])
	}
	return s
}

func (e *engine) alive() bool { return e.env.Alive == nil || e.env.Alive() }

// stallWindow is how long after the last NetGame state change the console may go on before a timeout reads as a stall: a state
// change in the last minute of the console is labelled as a change in that window when the timeout ran out; an older one is a stall.
const stallWindow = 60 * time.Second

// consoleTime is the game's own timestamp at the start of a console line (2026-11-27T12:42:06.544Z).
var consoleTime = regexp.MustCompile(`^(\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?Z)`)

// stateTo is the state a NetGame switching state line goes to.
var stateTo = regexp.MustCompile(`NetGame switching state \(from [^)]*, to ([^)]*)\)`)

// lineTime is the timestamp at the start of a console line, if it has one.
func lineTime(line string) (time.Time, bool) {
	m := consoleTime.FindStringSubmatch(line)
	if m == nil {
		return time.Time{}, false
	}
	t, err := time.Parse(time.RFC3339Nano, m[1])
	return t, err == nil
}

// lobbyRefusal is the bridge's record of a lobby session failure (docs/standards/logging.md Rule 16).
var lobbyRefusal = regexp.MustCompile(`\[NEVR\.WS\] lobby session failure .*\bcode=(\d+) reason=(\S+)`)

// lobbySuccess is the bridge's record of a lobby session success (docs/standards/logging.md Rule 16).
var lobbySuccess = regexp.MustCompile(`\[NEVR\.WS\] lobby session success`)

// refusalSince is the last lobby session failure stamped at or after since (the failed wait's start) that no lobby session
// success follows: the service refused what the client asked for during the wait, and nothing it asked for later was granted. A
// failure line whose timestamp does not parse is not one.
func refusalSince(lines []string, since time.Time) (code, reason string, ok bool) {
	for i := len(lines) - 1; i >= 0; i-- {
		if lobbySuccess.MatchString(lines[i]) {
			return "", "", false // a success after every failure still to be scanned
		}
		m := lobbyRefusal.FindStringSubmatch(lines[i])
		if m == nil {
			continue
		}
		if at, _ := lineTime(lines[i]); !at.Before(since) { // a timestamp that does not parse is the zero time, before any change
			return m[1], m[2], true
		}
	}
	return "", "", false
}

// classifyTimeout says, for a waiting step s that ran out of time, whether the service refused the client during the wait
// (refusalSince, stepStart the wait's start), else which timeout ended it (timeoutWho) and either the last NetGame state change
// was in the last minute of the console (saved: the run's variables, which the step's timeout may name) or the game had stopped
// (stalled): the last state change against the last console line, by the game's own timestamps. "still loading" is said only for
// a state whose name says loading.
func classifyTimeout(text string, stepStart time.Time, s Step, saved map[string]any) string {
	lines := strings.Split(strings.TrimRight(text, "\n"), "\n")
	if code, reason, ok := refusalSince(lines, stepStart); ok {
		return fmt.Sprintf("refused by the service: code=%s reason=%s", code, reason)
	}
	var last time.Time
	haveLast := false
	for i := len(lines) - 1; i >= 0 && !haveLast; i-- {
		last, haveLast = lineTime(lines[i])
	}
	who := timeoutWho(s, saved)
	for i := len(lines) - 1; i >= 0; i-- {
		m := stateTo.FindStringSubmatch(lines[i])
		if m == nil {
			continue
		}
		changed, ok := lineTime(lines[i])
		if !ok { // a state line with a timestamp is itself a timestamped line, so the last one is known
			return fmt.Sprintf("last state %s; the console carries no timestamps to tell a stall from a slow load", m[1])
		}
		if last.Sub(changed) <= stallWindow {
			if strings.Contains(m[1], "loading") {
				return fmt.Sprintf("%s while still loading (state %s)", who, m[1])
			}
			return fmt.Sprintf("%s after a state change in the last minute (state %s)", who, m[1])
		}
		return fmt.Sprintf("stalled since %s in state %s", changed.UTC().Format(time.RFC3339Nano), m[1])
	}
	return "no state change logged"
}

// timeoutWho names the timeout that ended a waiting step: the run's wait budget when applyWaitBudget gave the step it, else the
// step's own timeout (the default one when the step names none), with its length in seconds. The length is the timeout the engine
// waited on: the step's spec with the saved variables substituted, as do substitutes it.
func timeoutWho(s Step, saved map[string]any) string {
	seconds := "default"
	if v, ok := s.Spec["timeout"]; ok {
		seconds = pyStr(Substitute(v, saved)) + " s"
	}
	if s.BudgetTimeout {
		return fmt.Sprintf("the wait budget (%s) ran out", seconds)
	}
	return fmt.Sprintf("the step's own timeout (%s) ran out", seconds)
}

// summary is the game's last NetGame state and its last warnings and errors after start, for a failure report.
func (e *engine) summary(start int) string {
	text := e.env.Console.Text()
	state := "none logged"
	if all := stateRegexp.FindAllString(text, -1); len(all) > 0 {
		state = all[len(all)-1]
	}
	var notable []string
	for _, m := range notableRegex.FindAllString(textFrom(text, start), -1) {
		notable = append(notable, cut(strings.TrimSpace(m), notableLimit))
	}
	if len(notable) > notableLines {
		notable = notable[len(notable)-notableLines:]
	}
	list := "none"
	if len(notable) > 0 {
		quoted := make([]string, len(notable))
		for i, n := range notable {
			quoted[i] = pyRepr(n)
		}
		list = "[" + strings.Join(quoted, ", ") + "]"
	}
	return fmt.Sprintf("last state: %s; last warnings/errors: %s", state, list)
}

func textFrom(text string, start int) string {
	if start > len(text) {
		return ""
	}
	return text[start:]
}

// check fails the step if the game logged a fatal line after start, the host stopped it, or it is gone.
func (e *engine) check(start int, before string) error {
	text := e.env.Console.Text()
	if loc := fatalRegexp.FindStringIndex(textFrom(text, start)); loc != nil {
		return stepFail("the game logged a fatal line before %s: %s", before, cut(fatalLine(text, start+loc[0], start+loc[1]), fatalLineLimit))
	}
	if e.env.Halted != nil {
		if stopped := e.env.Halted(); stopped != "" {
			return stepFail("%s; before %s", stopped, before)
		}
	}
	if !e.alive() {
		return stepFail("the game exited before %s; %s", before, e.summary(start))
	}
	return nil
}

// fatalLine is the line of text that holds the match [from, to).
func fatalLine(text string, from, to int) string {
	begin := strings.LastIndex(text[:from], "\n") + 1
	end := len(text)
	if i := strings.Index(text[to:], "\n"); i >= 0 {
		end = to + i
	}
	return strings.TrimSpace(text[begin:end])
}

// wait returns the first match of pattern after start. It fails, quoting the log, as soon as the game logs a fatal line after
// start, the host stops it, or it is gone; it returns nil when the timeout passes first. A nil timeout waits as long as the game
// runs: how long a game takes to load is not a failure.
func (e *engine) wait(re *regexp.Regexp, pattern string, timeout *time.Duration, start int) ([]int, string, error) {
	var deadline time.Time
	if timeout != nil {
		deadline = e.env.Clock.Now().Add(*timeout)
	}
	before := "/" + pattern + "/"
	for {
		text := e.env.Console.Text()
		if loc := re.FindStringIndex(textFrom(text, start)); loc != nil {
			return []int{start + loc[0], start + loc[1]}, text, nil
		}
		if err := e.check(start, before); err != nil {
			return nil, text, err
		}
		if timeout != nil && !e.env.Clock.Now().Before(deadline) {
			return nil, text, nil
		}
		e.env.Clock.Sleep(fatalPollInterval)
	}
}

func compile(pattern string) (*regexp.Regexp, error) {
	re, err := regexp.Compile(pattern)
	if err != nil {
		return nil, stepFail("the pattern /%s/ is not a valid regular expression: %v", pattern, err)
	}
	return re, nil
}

// specText reads a spec's text field.
func specText(spec map[string]any, key string) (string, error) {
	v, ok := spec[key]
	if !ok {
		return "", stepFail("the step has no %s", key)
	}
	s, ok := v.(string)
	if !ok {
		return "", stepFail("%s must be text, not %s", key, pyRepr(v))
	}
	return s, nil
}

// specSeconds reads a spec's timeout in seconds: absent gives def; ok is false when the key is absent with no default (def 0).
func specSeconds(spec map[string]any, key string, def time.Duration) (time.Duration, error) {
	v, ok := spec[key]
	if !ok {
		return def, nil
	}
	f, err := pyFloat(v)
	if err != nil {
		return 0, stepFail("%s: %v", key, err)
	}
	return time.Duration(f * float64(time.Second)), nil
}

// do runs one step and returns its detail.
func (e *engine) do(s Step) (string, error) {
	spec := Substitute(s.Spec, e.saved).(map[string]any)
	switch s.Kind {
	case KindWaitLog:
		return e.waitLog(spec)
	case KindExpectLog:
		diagnose := Substitute(anyList(s.Diagnose), e.saved).([]any)
		return e.expectLog(spec, diagnose)
	case KindStateUntil:
		return e.stateUntil(spec)
	case KindInviteCreate:
		return e.inviteCreate(spec)
	case KindInject, KindFire:
		save, _ := Substitute(s.Save, e.saved).(map[string]any)
		return e.command(s.Kind, spec, save)
	case KindOp:
		save, _ := Substitute(s.Save, e.saved).(map[string]any)
		return e.operation(spec, save)
	}
	return "", stepFail("the step kind %q is not one of %s", s.Kind, strings.Join(StepKinds, ", "))
}

func anyList(l []string) []any {
	out := make([]any, len(l))
	for i, s := range l {
		out[i] = s
	}
	return out
}

func (e *engine) waitLog(spec map[string]any) (string, error) {
	pattern, err := specText(spec, "pattern")
	if err != nil {
		return "", err
	}
	re, err := compile(pattern)
	if err != nil {
		return "", err
	}
	var timeout *time.Duration
	if _, ok := spec["timeout"]; ok && spec["timeout"] != nil {
		d, err := specSeconds(spec, "timeout", 0)
		if err != nil {
			return "", err
		}
		timeout = &d
	}
	loc, text, err := e.wait(re, pattern, timeout, 0)
	if err != nil {
		return "", err
	}
	if loc == nil {
		e.timedOut = true
		return "", stepFail("no line matching /%s/ within %s s; %s", pattern, pyStr(spec["timeout"]), e.summary(0))
	}
	return cut(text[loc[0]:loc[1]], detailLimit), nil
}

func (e *engine) expectLog(spec map[string]any, diagnose []any) (string, error) {
	pattern, err := specText(spec, "pattern")
	if err != nil {
		return "", err
	}
	re, err := compile(pattern)
	if err != nil {
		return "", err
	}
	timeout, err := specSeconds(spec, "timeout", defaultExpectTimeout)
	if err != nil {
		return "", err
	}
	loc, text, err := e.wait(re, pattern, &timeout, e.mark)
	if err != nil {
		return "", err
	}
	if loc != nil {
		return cut(text[loc[0]:loc[1]], detailLimit), nil
	}
	var found []string
	for _, d := range diagnose {
		dre, err := compile(pyStr(d))
		if err != nil {
			return "", err
		}
		for _, line := range strings.Split(textFrom(text, e.mark), "\n") {
			if dre.MatchString(line) {
				found = append(found, cut(strings.TrimSpace(line), foundLimit))
			}
		}
	}
	timeoutText := "10"
	if v, ok := spec["timeout"]; ok {
		timeoutText = pyStr(v)
	}
	why := fmt.Sprintf("no line matching /%s/ within %s s after the last action", pattern, timeoutText)
	if len(found) > 0 {
		if len(found) > foundLines {
			found = found[:foundLines]
		}
		why += "; instead: " + strings.Join(found, " | ")
	}
	e.timedOut = true
	return "", stepFail("%s; %s", why, e.summary(e.mark))
}

// controlEndpoint connects to the control endpoint once, on the port the game logged, and records what is sent through it.
func (e *engine) controlEndpoint() (Endpoint, error) {
	if e.endpoint != nil {
		return e.endpoint, nil
	}
	m := controlPort.FindStringSubmatch(e.env.Console.Text())
	if m == nil {
		return nil, stepFail("the control endpoint never logged its port (is this the mingw-scenario DLL?)")
	}
	port, err := strconv.Atoi(m[1])
	if err != nil {
		return nil, stepFail("the control endpoint logged a port that is not a number: %s", m[1])
	}
	if e.env.Dial == nil {
		return nil, stepFail("no way to reach the control endpoint on port %d", port)
	}
	inner, err := e.env.Dial(port)
	if err != nil {
		return nil, stepFail("cannot connect to the control endpoint on port %d: %v", port, err)
	}
	e.endpoint = inner
	if e.env.Log != nil {
		e.endpoint = RecordedEndpoint{Inner: inner, Log: e.env.Log}
	}
	return e.endpoint, nil
}

func (e *engine) stateUntil(spec map[string]any) (string, error) {
	ep, err := e.controlEndpoint()
	if err != nil {
		return "", err
	}
	timeout, err := specSeconds(spec, "timeout", defaultStateTimeout)
	if err != nil {
		return "", err
	}
	deadline := e.env.Clock.Now().Add(timeout)
	detail := ""
	for e.env.Clock.Now().Before(deadline) {
		if err := e.check(e.mark, stateWaitName); err != nil {
			return "", err
		}
		state, err := ep.Send(map[string]any{"op": "state"})
		if err != nil {
			return "", stepFail("%v", err)
		}
		if ok, _ := state["ok"].(bool); !ok {
			return "", stepFail("state failed: %s", pyStr(state["error"]))
		}
		good, d, err := stateMatches(state, spec)
		if err != nil {
			return "", stepFail("%v", err)
		}
		detail = d
		if good {
			if save, ok := spec["save"].(map[string]any); ok {
				for name, path := range save {
					e.saved[name] = StateValue(state, path)
				}
			}
			return detail, nil
		}
		e.env.Clock.Sleep(statePollInterval)
	}
	e.timedOut = true
	return "", stepFail("condition not met: %s; %s", detail, e.summary(e.mark))
}

// command sends a fire or inject step: the spec's keys are the command's fields, and the step's kind is its op.
func (e *engine) command(kind string, spec, save map[string]any) (string, error) {
	return e.send(kind, spec, save)
}

// operation sends an op step: the spec's name is the control op to send, and its other keys are that op's fields. A refused op
// is red, naming the op (#2875, the B1 harness's select_tac_mod).
func (e *engine) operation(spec, save map[string]any) (string, error) {
	name, _ := spec["name"].(string)
	if name == "" {
		return "", stepFail("an op step needs a name: the control op to send")
	}
	fields := map[string]any{}
	for k, v := range spec {
		if k != "name" {
			fields[k] = v
		}
	}
	return e.send(name, fields, save)
}

// send runs one control command: its op and its fields, the reply's ok, and the save of the reply's fields.
func (e *engine) send(op string, fields, save map[string]any) (string, error) {
	ep, err := e.controlEndpoint()
	if err != nil {
		return "", err
	}
	command := map[string]any{}
	for k, v := range fields {
		command[k] = v
	}
	command["op"] = op
	e.mark = len(e.env.Console.Text())
	reply, err := ep.Send(command)
	if err != nil {
		return "", stepFail("%v", err)
	}
	if ok, _ := reply["ok"].(bool); !ok {
		return "", stepFail("%s failed: %s", op, pyStr(reply["error"]))
	}
	for name, field := range save {
		f := pyStr(field)
		v, present := reply[f]
		if !present {
			return "", stepFail("%s reply has no %s to save as %s: %s", op, pyRepr(f), name, cut(replyJSON(reply), detailLimit))
		}
		e.saved[name] = v
	}
	return cut(replyJSON(reply), detailLimit), nil
}

func replyJSON(reply map[string]any) string {
	body, err := json.Marshal(reply)
	if err != nil {
		return err.Error()
	}
	return string(body)
}

// FileConsole is a Console that reads a log file afresh on each call and removes the ANSI colour sequences; a missing file is the
// empty text, because the game has not written it yet.
type FileConsole struct {
	Path string
}

var ansiColour = regexp.MustCompile(`\x1b\[[0-9;]*m`)

// Text reads the file.
func (f FileConsole) Text() string {
	data, _ := os.ReadFile(f.Path) // a file that cannot be read is the empty text: the game has not written it yet
	return ansiColour.ReplaceAllString(strings.ToValidUTF8(string(data), "�"), "")
}
