package main

import (
	"bytes"
	"context"
	"errors"
	"log/slog"
	"net"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/devauth"
)

const authCode = "ABCD"

func TestParseAuthArgs(t *testing.T) {
	t.Parallel()
	const otherCDP = "127.0.0.1:1"
	code, cdp, ok := parseAuthArgs([]string{"--code", authCode}, &bytes.Buffer{})
	if !ok || code != authCode || cdp != devauth.DefaultCDP {
		t.Errorf("defaults: %q %q %v, want %q and the default devtools address %q", code, cdp, ok, authCode, devauth.DefaultCDP)
	}
	if _, cdp, ok := parseAuthArgs([]string{"--code", authCode, "--cdp", otherCDP}, &bytes.Buffer{}); !ok || cdp != otherCDP {
		t.Errorf("--cdp was not taken: %q %v", cdp, ok)
	}
	for _, bad := range [][]string{{}, {"--code", "ABC"}, {"--nope"}} {
		if _, _, ok := parseAuthArgs(bad, &bytes.Buffer{}); ok {
			t.Errorf("%v was accepted", bad)
		}
	}
}

// authRun runs auth with a fake browser step that records what it was given and answers res and err.
func authRun(t *testing.T, args []string, res devauth.Result, err error) (code int, stdout, stderr, logs string, got struct {
	cdp, code string
	opt       devauth.Options
}) {
	t.Helper()
	var so, se, lb bytes.Buffer
	fake := func(_ context.Context, cdp, code string, opt devauth.Options) (devauth.Result, error) {
		got.cdp, got.code, got.opt = cdp, code, opt
		return res, err
	}
	log := slog.New(slog.NewJSONHandler(&lb, nil))
	env := map[string]string{"USER": "who-ran-it"}
	code = authWith(context.Background(), args, func(k string) string { return env[k] }, &so, &se, log, fake)
	return code, so.String(), se.String(), lb.String(), got
}

func TestAuthRunsTheBrowserStepWithTheCodeTheAddressAndTheProductionDelays(t *testing.T) {
	t.Parallel()
	res := devauth.Result{Target: "https://echovrce.com/device", TargetID: "TAB-9", Closed: true, Lines: []string{"Device authorized"}, Outcome: devauth.OutcomeSuccess}
	code, stdout, _, logs, got := authRun(t, []string{"--code", authCode}, res, nil)
	if code != exitDone {
		t.Errorf("exit %d, want %d", code, exitDone)
	}
	if got.code != authCode || got.cdp != devauth.DefaultCDP || got.opt != devauth.DefaultOptions() {
		t.Errorf("the browser step got %+v, want code %q, address %q, delays %+v", got, authCode, devauth.DefaultCDP, devauth.DefaultOptions())
	}
	if !strings.Contains(stdout, "page: Device authorized") {
		t.Errorf("the page's lines are not printed: %q", stdout)
	}
	for _, want := range []string{`"msg":"device_auth"`, `"who":"who-ran-it"`, `"code":"ABCD"`, `"target":"https://echovrce.com/device"`, `"outcome":"success"`, `"target_id":"TAB-9"`, `"tab_closed":true`, `"latency_ms"`} {
		if !strings.Contains(logs, want) {
			t.Errorf("the log line lacks %s:\n%s", want, logs)
		}
	}
}

func TestAuthExitsOneOnAFailureTheUnknownOutcomeAndAnError(t *testing.T) {
	t.Parallel()
	for name, c := range map[string]struct {
		res devauth.Result
		err error
	}{
		"failed":  {devauth.Result{Outcome: devauth.OutcomeFailed}, nil},
		"unknown": {devauth.Result{Outcome: devauth.OutcomeUnknown}, nil},
		"error":   {devauth.Result{}, errors.New("no devtools")},
	} {
		code, _, stderr, logs, _ := authRun(t, []string{"--code", authCode}, c.res, c.err)
		if code != exitFailed {
			t.Errorf("%s: exit %d, want %d", name, code, exitFailed)
		}
		if name == "error" && (!strings.Contains(stderr, "no devtools") || !strings.Contains(logs, `"outcome":"error"`) || !strings.Contains(logs, `"level":"ERROR"`)) {
			t.Errorf("the error is not reported on stderr and in the log: %q %q", stderr, logs)
		}
	}
}

func TestAuthExitCodes(t *testing.T) {
	t.Parallel()
	for outcome, want := range map[string]int{devauth.OutcomeSuccess: exitDone, devauth.OutcomeFailed: exitFailed, devauth.OutcomeUnknown: exitFailed} {
		if got := authExit(outcome); got != want {
			t.Errorf("authExit(%q) = %d, want %d", outcome, got, want)
		}
	}
}

func runAuth(t *testing.T, args ...string) (int, string, string, string) {
	t.Helper()
	state := t.TempDir()
	env := map[string]string{"USER": "test", "NEVR_RUNTIME_WORK_ROOT": t.TempDir(), "XDG_STATE_HOME": state, "HOME": t.TempDir()}
	var so, se bytes.Buffer
	code := run(append([]string{"auth"}, args...), func(k string) string { return env[k] }, &so, &se)
	// The run log of the tool: $XDG_STATE_HOME/nevr-runtime/<tool>.jsonl (internal/runlog.Path).
	logs, _ := os.ReadFile(filepath.Join(state, "nevr-runtime", tool+".jsonl"))
	return code, so.String(), se.String(), string(logs)
}

func TestAuthRefusesABadCode(t *testing.T) {
	t.Parallel()
	for _, c := range []string{"", "ABC", "ABCDE"} {
		if code, _, se, _ := runAuth(t, "--code", c); code != exitUsage || !strings.Contains(se, "--code") {
			t.Errorf("code %q: exit %d stderr %q", c, code, se)
		}
	}
}

func TestAuthWithNoBrowserFailsAndLogsTheCall(t *testing.T) {
	t.Parallel()
	l, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	addr := l.Addr().String()
	l.Close() // nothing listens there now
	code, _, se, logs := runAuth(t, "--code", authCode, "--cdp", addr)
	if code != exitFailed || !strings.Contains(se, "remote-debugging-port") {
		t.Errorf("exit %d stderr %q", code, se)
	}
	for _, want := range []string{`"event":"device_auth"`, `"who":"test"`, `"code":"ABCD"`, `"outcome":"error"`, `"latency_ms"`} {
		if !strings.Contains(logs, want) {
			t.Errorf("the log line lacks %s:\n%s", want, logs)
		}
	}
	if strings.Contains(strings.ToLower(logs), "bearer") || strings.Contains(strings.ToLower(logs), "token") {
		t.Errorf("the log mentions a token:\n%s", logs)
	}
}

func TestAuthLogsTheTabItOpenedEvenWhenTheCallFails(t *testing.T) {
	t.Parallel()
	// A failed call still names the tab it opened and says whether it was closed, so the owner's browser can be audited.
	res := devauth.Result{Target: "https://echovrce.com/device", TargetID: "TAB-7", Closed: false}
	_, _, _, logs, _ := authRun(t, []string{"--code", authCode}, res, errors.New("the page has 3 boxes"))
	for _, want := range []string{`"target_id":"TAB-7"`, `"tab_closed":false`, `"outcome":"error"`} {
		if !strings.Contains(logs, want) {
			t.Errorf("the log line lacks %s:\n%s", want, logs)
		}
	}
}
