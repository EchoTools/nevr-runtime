package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/devauth"
)

// authCmd is `quest-run auth --code ABCD [--cdp 127.0.0.1:9222]`: it authorises the 4-character code a headset shows,
// through the owner's signed-in browser (internal/devauth). It opens a tab of its own at echovrce.com/device, touches only that
// tab, closes it, never lists the browser's tabs, and reads,
// prints, logs and stores no token. One structured log line per call: who, the code, the tab (address, id, closed), the outcome and the
// latency. Exit codes: 0 the page showed the success text, 1 the page said it failed, showed neither (unknown: the success text is
// not yet recorded from a real run, so the page's lines are printed) or the call
// failed, 2 usage.
func authCmd(ctx context.Context, args []string, getenv func(string) string, stdout, stderr io.Writer, log *slog.Logger) int {
	return authWith(ctx, args, getenv, stdout, stderr, log, devauth.Authorize)
}

// authorizer is the browser step of auth (devauth.Authorize): a test passes one that needs no browser.
type authorizer func(ctx context.Context, cdpAddr, code string, opt devauth.Options) (devauth.Result, error)

// authWith is authCmd with the browser step given.
func authWith(ctx context.Context, args []string, getenv func(string) string, stdout, stderr io.Writer, log *slog.Logger, authorize authorizer) int {
	code, cdp, ok := parseAuthArgs(args, stderr)
	if !ok {
		return exitUsage
	}
	start := time.Now()
	res, err := authorize(ctx, cdp, code, devauth.DefaultOptions())
	latency := time.Since(start)
	who := getenv("USER")
	if err != nil {
		log.Error("device_auth", slog.String("who", who), slog.String("code", code), slog.String("target", res.Target), slog.String("target_id", res.TargetID), slog.Bool("tab_closed", res.Closed),
			slog.String("outcome", "error"), slog.String("error", err.Error()), slog.Int64("latency_ms", latency.Milliseconds()))
		fmt.Fprintf(stderr, "%s: auth: %v\n", tool, err)
		return exitFailed
	}
	log.Info("device_auth", slog.String("who", who), slog.String("code", code), slog.String("target", res.Target), slog.String("target_id", res.TargetID), slog.Bool("tab_closed", res.Closed),
		slog.String("outcome", res.Outcome), slog.Any("page_lines", res.Lines), slog.Int64("latency_ms", latency.Milliseconds()))
	fmt.Fprintf(stdout, "%s: auth %s: %s\n", tool, code, res.Outcome)
	for _, l := range res.Lines {
		fmt.Fprintf(stdout, "  page: %s\n", l)
	}
	return authExit(res.Outcome)
}

// authExit is the exit code for the page's outcome: 0 only for the success text; a failure text and an unknown outcome are 1.
func authExit(outcome string) int {
	if outcome == devauth.OutcomeSuccess {
		return exitDone
	}
	return exitFailed
}

// parseAuthArgs reads `auth --code ABCD [--cdp host:port]`; ok is false after a usage error was printed.
func parseAuthArgs(args []string, stderr io.Writer) (code, cdp string, ok bool) {
	fs := flag.NewFlagSet("auth", flag.ContinueOnError)
	fs.SetOutput(stderr)
	codeFlag := fs.String("code", "", "the 4-character code the headset shows")
	cdpFlag := fs.String("cdp", devauth.DefaultCDP, "the browser's devtools address (host:port)")
	if err := fs.Parse(args); err != nil {
		return "", "", false
	}
	if !devauth.ValidCode(*codeFlag) {
		fmt.Fprintf(stderr, "%s: auth: --code must be %d letters or digits\n", tool, devauth.CodeLen)
		return "", "", false
	}
	return *codeFlag, *cdpFlag, true
}
