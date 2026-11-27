// Command quest-apk builds the inputs of the Quest APK. Its first subcommand composes the reference construction:
//
//	quest-apk compose --base <wave-2 base.apk> --delta <release delta.zip> --out <reference.apk>
//
// It prints one JSON line on standard output with the entry counts and the sha256 of the file it wrote, and exits 1 when
// the composition is refused (nothing is written then). Its inputs are paths the caller gives; nothing is fetched.
package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"os"

	"github.com/EchoTools/nevr-runtime/tools/internal/questcompose"
	"github.com/EchoTools/nevr-runtime/tools/internal/questpins"
)

const (
	exitOK      = 0
	exitFailure = 1
	exitUsage   = 2
	composeName = "compose"
	// The pins of the reference construction: the base, the release delta and the composed output (cmake/pins.cmake).
	pinWave2Base    = "WAVE2_BASE"
	pinReleaseDelta = "RELEASE_DELTA_C32EC08C5D"
	pinConstruction = "REFERENCE_CONSTRUCTION"
)

func main() {
	os.Exit(run(os.Args[1:], os.Stdout, os.Stderr))
}

func run(args []string, stdout, stderr io.Writer) int {
	if len(args) > 0 && args[0] == storeName {
		return runStore(args[1:], stdout, stderr)
	}
	if len(args) == 0 || args[0] != composeName {
		fmt.Fprintf(stderr, "usage: quest-apk %s --base <base.apk> --delta <delta.zip> --out <reference.apk> --pins <pins.cmake>\n       quest-apk %s --apk <store.apk> --obb <main.obb> --keystore <keystore> --shim <shim.so> --stock-pin <pin> --workdir <relative dir> --manifest <file> [--build]\n", composeName, storeName)
		return exitUsage
	}
	flags := flag.NewFlagSet(composeName, flag.ContinueOnError)
	flags.SetOutput(stderr)
	base := flags.String("base", "", "the wave-2 base APK")
	delta := flags.String("delta", "", "the release APK delta zip")
	out := flags.String("out", "", "the reference APK to write (must not exist)")
	pinsPath := flags.String("pins", "", "cmake/pins.cmake, the pins the inputs and the output must match")
	if err := flags.Parse(args[1:]); err != nil {
		return exitUsage
	}
	if *base == "" || *delta == "" || *out == "" || *pinsPath == "" {
		fmt.Fprintln(stderr, "quest-apk compose: --base, --delta, --out and --pins are all required")
		return exitUsage
	}
	pins, err := questpins.Load(*pinsPath)
	if err != nil {
		fmt.Fprintf(stderr, "quest-apk compose: refused: %v\n", err)
		return exitFailure
	}
	inputs := []questpins.Input{{Pin: pinWave2Base, Path: *base}, {Pin: pinReleaseDelta, Path: *delta}}
	if err := questpins.CheckInputs(pins, inputs); err != nil {
		fmt.Fprintf(stderr, "quest-apk compose: refused before writing: %v\n", err)
		return exitFailure
	}
	res, err := questcompose.Compose(*base, *delta, *out)
	if err != nil {
		fmt.Fprintf(stderr, "quest-apk compose: refused: %v\n", err)
		return exitFailure
	}
	if err := questpins.Verify(pins, pinConstruction, *out); err != nil {
		_ = os.Remove(*out)
		fmt.Fprintf(stderr, "quest-apk compose: refused, the output is removed: %v\n", err)
		return exitFailure
	}
	line := map[string]any{
		"event":    "compose",
		"out":      *out,
		"entries":  res.Entries,
		"replaced": res.Replaced,
		"added":    res.Added,
		"dropped":  res.Dropped,
		"sha256":   res.SHA256,
	}
	if err := json.NewEncoder(stdout).Encode(line); err != nil {
		fmt.Fprintf(stderr, "quest-apk compose: %v\n", err)
		return exitFailure
	}
	return exitOK
}
