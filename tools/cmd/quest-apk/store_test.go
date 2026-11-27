package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/questkind/store"
)

const (
	storeTestMode   = 0o600
	shaHexLen       = 64
	storeInputCount = 4
	storeOBBBytes   = "obb for the store command test"
	signedContent   = "signed output"
	workRel         = "work"
	workDirMode     = 0o755
	workFlag        = "--workdir"
	obbFlag         = "--obb"
	flagPairWidth   = 2
	storeManifest   = "manifest.json"
)

// storeFixture writes the four inputs and a stock pin, the pin naming pinSha (empty: the OBB's own sha), and returns the
// argument list for runStore; its workdir is the relative one a build uses, and its manifest is in the temporary directory.
func storeFixture(t *testing.T, pinSha string) []string {
	t.Helper()
	dir := t.TempDir()
	var buf bytes.Buffer
	w := zip.NewWriter(&buf)
	f, err := w.Create("AndroidManifest.xml")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := f.Write([]byte("manifest")); err != nil {
		t.Fatal(err)
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}
	write := func(name string, data []byte) string {
		path := filepath.Join(dir, name)
		if err := os.WriteFile(path, data, storeTestMode); err != nil {
			t.Fatal(err)
		}
		return path
	}
	if pinSha == "" {
		sum := sha256.Sum256([]byte(storeOBBBytes))
		pinSha = hex.EncodeToString(sum[:])
	}
	return []string{
		"--apk", write("store.apk", buf.Bytes()),
		obbFlag, write("main.obb", []byte(storeOBBBytes)),
		"--keystore", write("quest.keystore", []byte("keystore")),
		"--shim", write("libovrplatformloader.so", []byte("shim")),
		"--stock-pin", write("quest_stock_data.pin", []byte("obb_sha256 "+pinSha+"\n")),
		workFlag, workRel,
		"--manifest", filepath.Join(dir, storeManifest),
	}
}

func flagValue(args []string, flag string) string {
	for i := 0; i < len(args)-1; i++ {
		if args[i] == flag {
			return args[i+1]
		}
	}
	return ""
}

func setFlag(args []string, flag, value string) []string {
	out := append([]string(nil), args...)
	for i := 0; i < len(out)-1; i++ {
		if out[i] == flag {
			out[i+1] = value
		}
	}
	return out
}

// fakeRecipe stands fn in for the recipe runner for the rest of the test.
func fakeRecipe(t *testing.T, fn func(args []string, env []string, stdout, stderr io.Writer) error) {
	t.Helper()
	saved := runRecipe
	runRecipe = func(args []string, env []string, stdout, stderr io.Writer) error {
		return fn(args, env, stdout, stderr)
	}
	t.Cleanup(func() { runRecipe = saved })
}

func readManifest(t *testing.T, args []string) store.Manifest {
	t.Helper()
	data, err := os.ReadFile(flagValue(args, "--manifest"))
	if err != nil {
		t.Fatalf("no manifest written: %v", err)
	}
	var m store.Manifest
	if err := json.Unmarshal(data, &m); err != nil {
		t.Fatalf("manifest is not JSON: %v", err)
	}
	return m
}

func TestStoreRefusesAWrongOBBAndWritesNoManifest(t *testing.T) {
	args := storeFixture(t, strings.Repeat("0", shaHexLen))
	var stdout, stderr bytes.Buffer
	if code := runStore(args, &stdout, &stderr); code != exitFailure {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitFailure, stderr.String())
	}
	if !strings.Contains(stderr.String(), "obb") {
		t.Errorf("stderr %q does not name the OBB", stderr.String())
	}
	if _, err := os.Stat(flagValue(args, "--manifest")); err == nil {
		t.Errorf("a refused store check wrote a manifest")
	}
}

func TestStoreChecksMatchingInputsAndWritesTheManifest(t *testing.T) {
	args := storeFixture(t, "")
	var stdout, stderr bytes.Buffer
	if code := runStore(args, &stdout, &stderr); code != exitOK {
		t.Fatalf("exit %d, stderr %q", code, stderr.String())
	}
	m := readManifest(t, args)
	if m.Kind != "store" || m.Schema != 1 || len(m.Inputs) != storeInputCount || m.Output != nil {
		t.Errorf("manifest = %+v, want the store kind, schema 1, %d inputs and no output yet", m, storeInputCount)
	}
	if !strings.Contains(stdout.String(), `"event":"store"`) || !strings.Contains(stdout.String(), `"built":false`) {
		t.Errorf("stdout %q does not carry the store event", stdout.String())
	}
}

func TestStoreRefusesAnAbsoluteWorkdirBeforeAnyCheck(t *testing.T) {
	args := storeFixture(t, "")
	var stdout, stderr bytes.Buffer
	if code := runStore(args, &stdout, &stderr); code != exitOK {
		t.Fatalf("the fixture must pass with a relative workdir first; exit %d", code)
	}
	args = setFlag(args, workFlag, filepath.Join(t.TempDir(), workRel))
	if err := os.Remove(flagValue(args, "--manifest")); err != nil {
		t.Fatal(err)
	}
	stderr.Reset()
	if code := runStore(args, &stdout, &stderr); code != exitFailure || !strings.Contains(stderr.String(), "absolute") {
		t.Fatalf("exit %d, stderr %q: an absolute workdir must be refused", code, stderr.String())
	}
	if _, err := os.Stat(flagValue(args, "--manifest")); err == nil {
		t.Errorf("a refused workdir wrote a manifest")
	}
}

func TestStoreBuildRunsTheRecipeWithTheKeystoreAndRecordsTheOutput(t *testing.T) {
	t.Chdir(t.TempDir())
	if err := os.WriteFile(justfileName, []byte("# stand-in\n"), storeTestMode); err != nil {
		t.Fatal(err)
	}
	args := setFlag(storeFixture(t, ""), workFlag, workRel)
	var gotArgs, gotEnv []string
	fakeRecipe(t, func(a, env []string, stdout, stderr io.Writer) error {
		gotArgs, gotEnv = a, env
		if err := os.MkdirAll(workRel, workDirMode); err != nil {
			return err
		}
		return os.WriteFile(store.SignedOutput(workRel), []byte(signedContent), storeTestMode)
	})
	var stdout, stderr bytes.Buffer
	if code := runStore(append(args, "--build"), &stdout, &stderr); code != exitOK {
		t.Fatalf("exit %d, stderr %q", code, stderr.String())
	}
	want := store.RecipeArgs(flagValue(args, "--apk"), flagValue(args, "--shim"), workRel)
	if strings.Join(gotArgs, "\x00") != strings.Join(want, "\x00") {
		t.Errorf("recipe args = %q, want %q", gotArgs, want)
	}
	if !containsEnv(gotEnv, keystoreEnvName+"="+flagValue(args, "--keystore")) {
		t.Errorf("the recipe's environment does not carry %s from --keystore", keystoreEnvName)
	}
	m := readManifest(t, args)
	sum := sha256.Sum256([]byte(signedContent))
	if m.Output == nil || m.Output.Sha256 != hex.EncodeToString(sum[:]) || m.Recipe != store.RecipeName {
		t.Errorf("manifest output %+v recipe %q: want the signed output's sha and the recipe", m.Output, m.Recipe)
	}
}

func TestStoreBuildRecordsNoOutputWhenTheRecipeFails(t *testing.T) {
	t.Chdir(t.TempDir())
	if err := os.WriteFile(justfileName, []byte("# stand-in\n"), storeTestMode); err != nil {
		t.Fatal(err)
	}
	args := setFlag(storeFixture(t, ""), workFlag, workRel)
	fakeRecipe(t, func(a, env []string, stdout, stderr io.Writer) error {
		// A signed APK from an earlier run is still in the work directory: a failed recipe must not record it.
		if err := os.MkdirAll(workRel, workDirMode); err != nil {
			return err
		}
		if err := os.WriteFile(store.SignedOutput(workRel), []byte(signedContent), storeTestMode); err != nil {
			return err
		}
		return os.ErrInvalid
	})
	var stdout, stderr bytes.Buffer
	if code := runStore(append(args, "--build"), &stdout, &stderr); code != exitFailure {
		t.Fatalf("exit %d, want %d", code, exitFailure)
	}
	if m := readManifest(t, args); m.Output != nil {
		t.Errorf("a failed recipe recorded an output: %+v", m.Output)
	}
}

func TestStoreBuildRefusesOutsideTheRepositoryRoot(t *testing.T) {
	t.Chdir(t.TempDir())
	args := setFlag(storeFixture(t, ""), workFlag, workRel)
	called := false
	fakeRecipe(t, func(a, env []string, stdout, stderr io.Writer) error {
		called = true
		return nil
	})
	var stdout, stderr bytes.Buffer
	if code := runStore(append(args, "--build"), &stdout, &stderr); code != exitFailure || !strings.Contains(stderr.String(), justfileName) {
		t.Fatalf("exit %d, stderr %q: --build outside the repository root must be refused", code, stderr.String())
	}
	if called {
		t.Errorf("the recipe ran outside the repository root")
	}
}

func TestStoreRefusesAMissingRequiredFlag(t *testing.T) {
	args := storeFixture(t, "")
	for i := 0; i < len(args)-1; i++ {
		if args[i] == obbFlag {
			args = append(args[:i:i], args[i+flagPairWidth:]...)
			break
		}
	}
	var stdout, stderr bytes.Buffer
	if code := runStore(args, &stdout, &stderr); code != exitUsage {
		t.Fatalf("exit %d without --obb, want %d; stderr %q", code, exitUsage, stderr.String())
	}
}

func containsEnv(env []string, want string) bool {
	for _, kv := range env {
		if kv == want {
			return true
		}
	}
	return false
}
