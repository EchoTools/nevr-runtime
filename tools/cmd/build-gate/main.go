// Command build-gate runs one command inside the memory gate (AGENTS.md "Builds"):
//
//	build-gate [-debug] [-work-root <dir>] [--] <command> [args...]
//
// The command holds one of 4 slots under <work root>/compile-pool while it runs (a freed slot goes to the command that began
// waiting first), runs niced (in nevr-builds.slice when systemd
// has that slice loaded), gets a job count sized from the memory there is (CMAKE_BUILD_PARALLEL_LEVEL, VCPKG_MAX_CONCURRENCY,
// GOMAXPROCS, GOFLAGS=-p=<n>) and leaves one line in <work root>/logs/slot-build.jsonl when it ends (event build: exit, wall
// time, the edges ninja ran, the objects it compiled, ccache hits and misses, peak_mib, anon_peak_mib; record.go). SIGINT, SIGTERM and SIGHUP go to the command. A light command (commit-evidence,
// test-map) takes no slot. The work root is -work-root, else runroot.WorkRoot's ($NEVR_RUNTIME_WORK_ROOT, else the per-user
// cache root $XDG_CACHE_HOME/nevr-runtime-work, else $HOME/.cache/nevr-runtime-work), which does not depend on the directory the
// gate runs in, so a wrapper started from any directory finds the same pool; with none of them it fails naming
// NEVR_RUNTIME_WORK_ROOT.
//
// A gate started by a gated command passes straight through: it is inside nevr-builds.slice, or a process above it holds a
// slot's lock. So a recipe that runs another recipe, or a seat that still runs a wrapper around `just build`, never waits for
// a fifth slot. The justfile's compiling and testing lines all run through it (tools/internal/buildgate/justfile_test.go guards that).
//
// -debug writes the one line a pass-through writes. Exit code: the command's (128 plus the signal that ended it); 64 bad flags;
// 78 no work root; 127 the command could not be started.
package main

import (
	"flag"
	"fmt"
	"io"
	"os"

	"github.com/EchoTools/nevr-runtime/tools/internal/buildgate"
	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
)

func main() {
	os.Exit(run(os.Args[1:], os.Getenv, os.Stderr, gate))
}

// workRoot is the -work-root flag, else runroot.WorkRoot (the override, else the per-user cache root, else an error that
// names NEVR_RUNTIME_WORK_ROOT).
func workRoot(flagValue string, getenv func(string) string) (string, error) {
	if flagValue != "" {
		return flagValue, nil
	}
	return runroot.WorkRoot(getenv)
}

// run parses the command line and hands the command to gated, which is the real gate in a build and a stub in a test.
func run(args []string, getenv func(string) string, stderr io.Writer, gated func(buildgate.Options, []string) int) int {
	flags := flag.NewFlagSet(buildgate.Tool, flag.ContinueOnError)
	flags.SetOutput(stderr)
	debug := flags.Bool("debug", false, "write the line of a nested pass-through")
	rootFlag := flags.String("work-root", "", "the work root, for a command that runs where git names another repository (a vcpkg checkout); empty: the default")
	if err := flags.Parse(args); err != nil {
		return buildgate.ExitUsage
	}
	command := flags.Args()
	if len(command) == 0 {
		fmt.Fprintf(stderr, "%s: usage: %s [-debug] [-work-root <dir>] [--] <command> [args...]\n", buildgate.Tool, buildgate.Tool)
		return buildgate.ExitUsage
	}
	root, err := workRoot(*rootFlag, getenv)
	if err != nil {
		fmt.Fprintf(stderr, "%s: FAIL no work root for the slots and the record: %v\n", buildgate.Tool, err)
		return buildgate.ExitNoWorkRoot
	}
	return gated(buildgate.Options{WorkRoot: root, Debug: *debug, Stderr: stderr}, command)
}
