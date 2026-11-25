package main

// Brief 18 (combat set CDN publish, dry run only): the refusal paths of combat-publish. Nothing here reaches the network:
// the dry run is a fake runner that records its arguments and environment.

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"github.com/klauspost/compress/zstd"
)

const (
	testDirPerm     = 0o755
	testFilePerm    = 0o644
	testBlobName    = "0000000000000000000000000000000000000000000000000000000000000000"
	testWrongPin    = "1111111111111111111111111111111111111111111111111111111111111111"
	testEntryCount  = 1
	testEmptyCount  = 1
	testScriptCount = 1
	testDryRunLine  = "{\"dry_run\":true,\"objects\":3}\n"
	testCredKey     = "NEVR_CARGO_S3_SECRET_ACCESS_KEY"
	testCredValue   = "not-a-real-secret"
	testPrefixEnv   = "NEVR_CARGO_PREFIX=other/"
	testPathEnv     = "PATH=/usr/bin"
)

// combatManifest is one label, combat_content, with one entry, one record of 0 bytes and one scripts entry.
const combatManifest = `{"schema":"nevr-cargo","schema_version":1,` +
	`"labels":{"combat_content":{` +
	`"entries":[{"type":"0x991421b41de58370","name":"0x4b65d1b0088d2682","platform":"windows-x86_64","format":"zstd","sha256":"` + testBlobName + `","size":1,"bytes":1,"align":16}],` +
	`"empty":[{"platform":"windows-x86_64","type":"0x991421b41de58370","name":"0x94ba7ca39fc97e1a","align":16}],` +
	`"scripts":[{"name":"0x4b65d1b0088d2682","platform":"windows-x86_64","stock_source":"0x4b65d1b0088d2682","stock_sha256":"` + testBlobName + `"}]}},` +
	`"empty":[]}`

// lobbyManifest is the other label: a set that carries it is the wrong set.
const lobbyManifest = `{"schema":"nevr-cargo","schema_version":1,` +
	`"labels":{"lobby_posters":{"entries":[],"empty":[],"scripts":[]}},"empty":[]}`

// makeSet writes a set under a fresh directory: manifest.json.zst holding manifest text, and blobs/. It returns the set's
// directory and the sha256 of its manifest frame, the pin a publish names.
func makeSet(t *testing.T, manifest string) (string, string) {
	t.Helper()
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, blobsName), testDirPerm); err != nil {
		t.Fatal(err)
	}
	enc, err := zstd.NewWriter(nil)
	if err != nil {
		t.Fatal(err)
	}
	frame := enc.EncodeAll([]byte(manifest), nil)
	if err := enc.Close(); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(dir, manifestName), frame, testFilePerm); err != nil {
		t.Fatal(err)
	}
	sum := sha256.Sum256(frame)
	return dir, hex.EncodeToString(sum[:])
}

// wantRefusal asserts err is a refusal of the given kind whose message contains the given words.
func wantRefusal(t *testing.T, err error, kind, words string) {
	t.Helper()
	if err == nil {
		t.Fatalf("checkSet accepted the set; want a %q refusal", kind)
	}
	r, ok := err.(refusal)
	if !ok {
		t.Fatalf("error is %T, want a refusal: %v", err, err)
	}
	if r.kind != kind {
		t.Errorf("refusal kind = %q, want %q (message %q)", r.kind, kind, r.msg)
	}
	if !strings.Contains(r.msg, words) {
		t.Errorf("refusal message %q does not contain %q", r.msg, words)
	}
}

func TestNoSetRefused(t *testing.T) {
	absent := filepath.Join(t.TempDir(), "absent")
	_, err := checkSet(absent, testWrongPin)
	wantRefusal(t, err, refusedNoSet, "is not a directory")
}

func TestSetWithoutManifestRefused(t *testing.T) {
	dir := t.TempDir()
	if err := os.Mkdir(filepath.Join(dir, blobsName), testDirPerm); err != nil {
		t.Fatal(err)
	}
	_, err := checkSet(dir, testWrongPin)
	wantRefusal(t, err, refusedNoSet, manifestName)
}

func TestSetWithoutBlobsRefused(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	if err := os.Remove(filepath.Join(dir, blobsName)); err != nil {
		t.Fatal(err)
	}
	_, err := checkSet(dir, pin)
	wantRefusal(t, err, refusedNoSet, blobsName)
}

func TestEmptyPinRefused(t *testing.T) {
	dir, _ := makeSet(t, combatManifest)
	_, err := checkSet(dir, "")
	wantRefusal(t, err, refusedUnpinned, "lower-case hex")
}

func TestWrongPinRefused(t *testing.T) {
	dir, _ := makeSet(t, combatManifest)
	_, err := checkSet(dir, testWrongPin)
	wantRefusal(t, err, refusedUnpinned, "not the pin")
}

func TestExtraRootFileRefused(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	if err := os.WriteFile(filepath.Join(dir, plainManifestName), []byte("{}"), testFilePerm); err != nil {
		t.Fatal(err)
	}
	_, err := checkSet(dir, pin)
	wantRefusal(t, err, refusedUnpinned, plainManifestName)
}

func TestWrongLabelRefused(t *testing.T) {
	dir, pin := makeSet(t, lobbyManifest)
	_, err := checkSet(dir, pin)
	wantRefusal(t, err, refusedLabel, "lobby_posters")
}

// bothManifest holds combat_content and lobby_posters: a set must hold the one label and no other.
const bothManifest = `{"schema":"nevr-cargo","schema_version":1,` +
	`"labels":{"combat_content":{"entries":[],"empty":[],"scripts":[]},` +
	`"lobby_posters":{"entries":[],"empty":[],"scripts":[]}},"empty":[]}`

func TestExtraLabelRefused(t *testing.T) {
	dir, pin := makeSet(t, bothManifest)
	_, err := checkSet(dir, pin)
	wantRefusal(t, err, refusedLabel, "lobby_posters")
}

func TestCorrectSetPasses(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	c, err := checkSet(dir, pin)
	if err != nil {
		t.Fatalf("checkSet refused a correct set: %v", err)
	}
	if c.Label != combatLabel || c.ManifestSHA256 != pin {
		t.Errorf("checked label=%q sha=%q, want %q and %q", c.Label, c.ManifestSHA256, combatLabel, pin)
	}
	if c.Entries != testEntryCount || c.EmptyRecords != testEmptyCount || c.Scripts != testScriptCount {
		t.Errorf("counts entries=%d empty=%d scripts=%d, want %d %d %d",
			c.Entries, c.EmptyRecords, c.Scripts, testEntryCount, testEmptyCount, testScriptCount)
	}
}

// fakeDryRun records each call: the program, its arguments and its environment. It answers dryRunLine, or err.
type fakeDryRun struct {
	calls int
	name  string
	args  []string
	env   []string
	err   error
}

func (f *fakeDryRun) run(name string, args []string, env []string) ([]byte, error) {
	f.calls++
	f.name = name
	f.args = args
	f.env = env
	if f.err != nil {
		return nil, f.err
	}
	return []byte(testDryRunLine), nil
}

func TestRunPassesAndRunsOnlyTheDryRun(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := run(&stdout, &stderr, fake.run, []string{testPathEnv}, dir, pin, out)
	if code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitOK, stderr.String())
	}
	if fake.calls != 1 {
		t.Fatalf("dry run called %d times, want 1", fake.calls)
	}
	if !slices.Contains(fake.args, "-dry-run") {
		t.Errorf("cargo-publish arguments %v lack -dry-run", fake.args)
	}
	if slices.Contains(fake.args, "-replace-live") {
		t.Errorf("cargo-publish arguments %v name -replace-live", fake.args)
	}
	report, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.HasSuffix(string(report), testDryRunLine) {
		t.Errorf("report %q does not hold the dry-run output", string(report))
	}
	sum := sha256.Sum256(report)
	if !strings.Contains(stdout.String(), hex.EncodeToString(sum[:])) {
		t.Errorf("stdout %q does not name the report's sha256", stdout.String())
	}
}

func TestRefusedSetRunsNoDryRun(t *testing.T) {
	dir, _ := makeSet(t, combatManifest)
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := run(&stdout, &stderr, fake.run, nil, dir, testWrongPin, out)
	if code != exitRefused {
		t.Fatalf("exit %d, want %d", code, exitRefused)
	}
	if fake.calls != 0 {
		t.Errorf("a refused set still ran cargo-publish %d times", fake.calls)
	}
	if _, err := os.Stat(out); err == nil {
		t.Errorf("a refused set wrote a report")
	}
}

func TestDryRunFailureRefused(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{err: os.ErrInvalid}
	code := run(&stdout, &stderr, fake.run, nil, dir, pin, out)
	if code != exitRefused {
		t.Fatalf("exit %d, want %d", code, exitRefused)
	}
	if _, err := os.Stat(out); err == nil {
		t.Errorf("a failed dry run wrote a report")
	}
}

func TestExistingReportRefused(t *testing.T) {
	dir, pin := makeSet(t, combatManifest)
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	const kept = "earlier report\n"
	if err := os.WriteFile(out, []byte(kept), testFilePerm); err != nil {
		t.Fatal(err)
	}
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := run(&stdout, &stderr, fake.run, nil, dir, pin, out)
	if code != exitRefused {
		t.Fatalf("exit %d, want %d", code, exitRefused)
	}
	got, err := os.ReadFile(out)
	if err != nil {
		t.Fatal(err)
	}
	if string(got) != kept {
		t.Errorf("an existing report was replaced: %q", string(got))
	}
}

func TestRelativePathsUsage(t *testing.T) {
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := run(&stdout, &stderr, fake.run, nil, "relative/set", testWrongPin, "/abs/report.txt")
	if code != exitUsage {
		t.Fatalf("exit %d, want %d for a relative -set", code, exitUsage)
	}
	if fake.calls != 0 {
		t.Errorf("a relative path still ran cargo-publish")
	}
}

func TestDryRunEnvDropsCredentials(t *testing.T) {
	environ := []string{testPathEnv, testCredKey + "=" + testCredValue, testPrefixEnv}
	env := dryRunEnv(environ, schemaPrefix)
	if slices.ContainsFunc(env, func(kv string) bool { return strings.HasPrefix(kv, cargoEnvPrefix) && kv != "NEVR_CARGO_PREFIX="+schemaPrefix }) {
		t.Errorf("the dry run's environment carries a cargo variable other than the prefix: %v", env)
	}
	if !slices.Contains(env, "NEVR_CARGO_PREFIX="+schemaPrefix) {
		t.Errorf("the dry run's environment lacks NEVR_CARGO_PREFIX=%s: %v", schemaPrefix, env)
	}
	if !slices.Contains(env, testPathEnv) {
		t.Errorf("the dry run lost PATH: %v", env)
	}
	for _, kv := range env {
		if strings.Contains(kv, testCredValue) {
			t.Errorf("the dry run's environment carries the credential: %v", env)
		}
	}
}
