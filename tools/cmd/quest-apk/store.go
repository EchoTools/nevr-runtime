package main

import (
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"os"
	"os/exec"

	"github.com/EchoTools/nevr-runtime/tools/internal/questkind/store"
)

const (
	storeName       = "store"
	justCommand     = "just"
	justfileName    = "justfile"
	manifestMode    = 0o644
	keystoreEnvName = "NEVR_QUEST_KEYSTORE"
	storeEventName  = "store"
)

// runRecipe runs the repo recipe with the given arguments and environment, its output to the two writers. It is a variable
// so the tests can stand a fake in for `just`.
var runRecipe = func(args []string, env []string, stdout, stderr io.Writer) error {
	cmd := exec.Command(justCommand, args...)
	cmd.Env = env
	cmd.Stdout = stdout
	cmd.Stderr = stderr
	return cmd.Run()
}

// runStore is the store kind: it checks the store build's inputs against their pins, writes the manifest, and with --build
// runs the repo's android-repack-apk recipe from the repository root. The recipe reads the keystore path from
// NEVR_QUEST_KEYSTORE, which this command sets from --keystore for the recipe's process only; the passphrase stays in the
// caller's environment, as the recipe reads it today.
func runStore(args []string, stdout, stderr io.Writer) int {
	flags := flag.NewFlagSet(storeName, flag.ContinueOnError)
	flags.SetOutput(stderr)
	apk := flags.String("apk", "", "the store APK")
	obb := flags.String("obb", "", "the store OBB (the stock data)")
	keystore := flags.String("keystore", "", "the Quest signing keystore")
	shim := flags.String("shim", "", "the sentinel shim the repack reads")
	stockPin := flags.String("stock-pin", "", "the stock-data pin file (tools/quest_stock_data.pin)")
	workdir := flags.String("workdir", "", "the repack's work directory, relative to the repository root")
	manifestPath := flags.String("manifest", "", "the manifest to write")
	build := flags.Bool("build", false, "run the android-repack-apk recipe after the inputs check")
	if err := flags.Parse(args); err != nil {
		return exitUsage
	}
	for name, value := range map[string]string{"--apk": *apk, "--obb": *obb, "--keystore": *keystore, "--shim": *shim,
		"--stock-pin": *stockPin, "--workdir": *workdir, "--manifest": *manifestPath} {
		if value == "" {
			fmt.Fprintf(stderr, "quest-apk store: %s is required\n", name)
			return exitUsage
		}
	}
	if err := store.ValidWorkdir(*workdir); err != nil {
		fmt.Fprintf(stderr, "quest-apk store: refused: %v\n", err)
		return exitFailure
	}
	if *build {
		if _, err := os.Stat(justfileName); err != nil {
			fmt.Fprintf(stderr, "quest-apk store: --build runs from the repository root (where its %s is): the recipe resolves its paths there\n", justfileName)
			return exitFailure
		}
	}
	m, err := store.CheckInputs(store.Inputs{APK: *apk, OBB: *obb, Keystore: *keystore, Shim: *shim, StockPin: *stockPin})
	if err != nil {
		fmt.Fprintf(stderr, "quest-apk store: refused: %v\n", err)
		return exitFailure
	}
	if err := writeManifest(*manifestPath, m); err != nil {
		fmt.Fprintf(stderr, "quest-apk store: %v\n", err)
		return exitFailure
	}
	if *build {
		env := append(os.Environ(), keystoreEnvName+"="+*keystore)
		if err := runRecipe(store.RecipeArgs(*apk, *shim, *workdir), env, stderr, stderr); err != nil {
			fmt.Fprintf(stderr, "quest-apk store: the %s recipe failed: %v\n", store.RecipeName, err)
			return exitFailure
		}
		out, err := store.RecordFile(store.SignedOutput(*workdir))
		if err != nil {
			fmt.Fprintf(stderr, "quest-apk store: the repack wrote no signed output: %v\n", err)
			return exitFailure
		}
		m.Recipe = store.RecipeName
		m.Output = &out
		if err := writeManifest(*manifestPath, m); err != nil {
			fmt.Fprintf(stderr, "quest-apk store: %v\n", err)
			return exitFailure
		}
	}
	line := map[string]any{"event": storeEventName, "manifest": *manifestPath, "built": *build}
	if m.Output != nil {
		line["output"] = m.Output.Path
		line["output_sha256"] = m.Output.Sha256
	}
	if err := json.NewEncoder(stdout).Encode(line); err != nil {
		fmt.Fprintf(stderr, "quest-apk store: %v\n", err)
		return exitFailure
	}
	return exitOK
}

func writeManifest(path string, m store.Manifest) error {
	data, err := json.MarshalIndent(m, "", "  ")
	if err != nil {
		return fmt.Errorf("manifest: %w", err)
	}
	if err := os.WriteFile(path, append(data, '\n'), manifestMode); err != nil {
		return fmt.Errorf("manifest %s: %w", path, err)
	}
	return nil
}
