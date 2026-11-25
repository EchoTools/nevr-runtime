// Command build-gate runs one command inside the memory gate (AGENTS.md "Builds"):
//
//	build-gate [-debug] [-work-root <dir>] [--] <command> [args...]
//
// The command holds one of 4 slots under <work root>/compile-pool while it runs (a freed slot goes to the command that began
// waiting first), runs niced (in nevr-builds.slice when systemd
// has that slice loaded), gets a job count sized from the memory there is (CMAKE_BUILD_PARALLEL_LEVEL, VCPKG_MAX_CONCURRENCY,
// GOMAXPROCS, GOFLAGS=-p=<n>) and leaves one line in <work root>/logs/slot-build.jsonl when it ends (event build: exit, wall
// time, the edges ninja ran, the objects it compiled, ccache hits and misses, peak_mib, anon_peak_mib; record.go). SIGINT, SIGTERM and SIGHUP go to the command. A light command (commit-evidence,
// test-map) takes no slot. The work root is -work-root, else $NEVR_RUNTIME_WORK_ROOT, else nevr-runtime-work beside the main
// checkout of the directory the gate runs in, else beside the main checkout of the checkout this binary was built in (it sits at
// <checkout>/build/go-tools/build-gate, so a wrapper started from any directory still finds the pool), else it fails naming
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
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"

	"github.com/EchoTools/nevr-runtime/tools/internal/buildgate"
	"github.com/EchoTools/nevr-runtime/tools/internal/runroot"
)

func main() {
	cwd, _ := os.Getwd()
	exe, _ := os.Executable()
	os.Exit(run(os.Args[1:], os.Getenv, os.Stderr, gate, where{cwd: cwd, exe: exe}))
}

// where is what the work root is looked for from: the directory the gate runs in and the path of its own binary, which
// `just go-tools` puts at <checkout>/build/go-tools/build-gate.
type where struct{ cwd, exe string }

// binaryCheckoutDepth is how many directories up from the binary the checkout is: build/go-tools/build-gate.
const binaryCheckoutDepth = 3

// workRoot is the -work-root flag; else $NEVR_RUNTIME_WORK_ROOT; else beside the main checkout of the directory the gate runs in;
// else beside the main checkout of the checkout this binary was built in (so a wrapper started from any directory finds the
// pool); else an error that names NEVR_RUNTIME_WORK_ROOT.
func workRoot(flagValue string, getenv func(string) string, at where) (string, error) {
	if flagValue != "" {
		return flagValue, nil
	}
	root, err := runroot.WorkRootIn(at.cwd, getenv)
	if err == nil || !errors.Is(err, runroot.ErrNotCheckout) || at.exe == "" {
		return root, err
	}
	checkout := at.exe
	for i := 0; i < binaryCheckoutDepth; i++ {
		checkout = filepath.Dir(checkout)
	}
	if fromBinary, ferr := runroot.WorkRootIn(checkout, getenv); ferr == nil {
		return fromBinary, nil
	}
	return "", err
}

// run parses the command line and hands the command to gated, which is the real gate in a build and a stub in a test.
func run(args []string, getenv func(string) string, stderr io.Writer, gated func(buildgate.Options, []string) int, at where) int {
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
	root, err := workRoot(*rootFlag, getenv, at)
	if err != nil {
		fmt.Fprintf(stderr, "%s: FAIL no work root for the slots and the record: %v\n", buildgate.Tool, err)
		return buildgate.ExitNoWorkRoot
	}
	return gated(buildgate.Options{WorkRoot: root, Debug: *debug, Stderr: stderr}, command)
}
