package main

// Brief 18 (combat set CDN publish, dry run only): the refusal paths of combat-publish. Nothing here reaches the network:
// the dry run is a fake runner that records its arguments and environment.

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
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

// Widening (-base, -base-sha256): a set may carry, besides combat_content, the labels of the live base, each byte-equal in
// value to the base's label of the same name. The fixtures below build the labels from their parts.

// digest is a 64-character sha256 written from one character, so a fixture names its records by letter.
func digest(c byte) string { return strings.Repeat(string(c), sha256HexLen) }

// entryJSON is one entries record of a label, with the sha256 the fixture gives it.
func entryJSON(name, sha string) string {
	return `{"platform":"` + testPlatform + `","type":"` + testType + `","name":"` + name + `","format":"zstd-frame","sha256":"` + sha + `","size":1,"bytes":1,"align":16}`
}

// emptyJSON is one record of 0 bytes, which carries no sha256.
func emptyJSON(name string) string {
	return `{"platform":"` + testPlatform + `","type":"` + testType + `","name":"` + name + `","align":16}`
}

// scriptJSON is one scripts entry of a label; its name is also its stock source.
func scriptJSON(name string) string {
	return `{"name":"` + name + `","platform":"` + testPlatform + `","stock_source":"` + name + `","stock_sha256":"` + testBlobName + `"}`
}

// labelOf is one label's body: its entries, its empty records and its scripts, each already JSON.
func labelOf(entries, empty, scripts []string) string {
	return `{"entries":[` + strings.Join(entries, ",") + `],"empty":[` + strings.Join(empty, ",") + `],"scripts":[` + strings.Join(scripts, ",") + `]}`
}

// manifestOf is a manifest whose labels are the given members, each `"name":{...}`.
func manifestOf(labels ...string) string {
	return `{"schema":"nevr-cargo","schema_version":1,"labels":{` + strings.Join(labels, ",") + `},"empty":[]}`
}

// lobbyEmpty is the lobby_posters label of the base the merged set rides on, with no records.
const lobbyEmpty = `"lobby_posters":{"entries":[],"empty":[],"scripts":[]}`

const (
	testType     = "0x1111111111111111"
	testPlatform = "windows-x86_64"
	testNameA    = "0xa0"
	testNameB    = "0xb0"
	testNameC    = "0xc0"
	testNameD    = "0xd0"
	testNameE    = "0xe0"
	testScriptA  = "0x4b65d1b0088d2682"
	testScriptB  = "0x5555555555555555"
)

// baseFor writes manifest as the base's manifest.json.zst and returns the -base spec that names it.
func baseFor(t *testing.T, manifest string) baseSpec {
	t.Helper()
	dir, pin := makeSet(t, manifest)
	return baseSpec{path: filepath.Join(dir, manifestName), pin: pin}
}

func TestBaseAcceptsIdenticalLabel(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	c, err := checkSetWithBase(set, pin, base)
	if err != nil {
		t.Fatalf("a set whose lobby_posters is identical to the base's was refused: %v", err)
	}
	if c.Diff == nil {
		t.Fatal("a set checked against a base carries no diff")
	}
	if c.Diff.BaseSHA256 != base.pin {
		t.Errorf("diff base_sha256 = %q, want %q", c.Diff.BaseSHA256, base.pin)
	}
}

func TestBaseComparesLabelValuesNotBytes(t *testing.T) {
	spaced := `"lobby_posters" : { "scripts" : [ ], "empty":[], "entries" : [ ] }`
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(spaced))
	if _, err := checkSetWithBase(set, pin, base); err != nil {
		t.Fatalf("a label equal in value to the base's, but not in bytes, was refused: %v", err)
	}
}

func TestBaseRefusesChangedLabel(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(`"lobby_posters":`+labelOf([]string{entryJSON(testNameA, digest('a'))}, nil, nil)))
	_, err := checkSetWithBase(set, pin, base)
	wantRefusal(t, err, refusedBase, "lobby_posters differs")
}

func TestBaseRefusesLabelMissingFromBase(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(`"other_label":`+labelOf(nil, nil, nil)))
	_, err := checkSetWithBase(set, pin, base)
	wantRefusal(t, err, refusedBase, "lobby_posters is not in the base")
}

func TestBaseRequiresCombatLabel(t *testing.T) {
	set, pin := makeSet(t, manifestOf(lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	_, err := checkSetWithBase(set, pin, base)
	wantRefusal(t, err, refusedLabel, combatLabel)
}

// TestDiffKeysAreSorted: the removed and changed keys come out in key order, whatever order Go's map walks them in. Each run
// walks the maps afresh, so a sort that is missing is caught with near certainty.
func TestDiffKeysAreSorted(t *testing.T) {
	removedNames := []string{"0xd1", "0xa1", "0xf1", "0xb1", "0xe1", "0xc1"}
	changedNames := []string{"0xd2", "0xa2", "0xf2", "0xb2", "0xe2", "0xc2"}
	var baseEntries, setEntries, wantRemoved, wantChanged []string
	for _, n := range removedNames {
		baseEntries = append(baseEntries, entryJSON(n, digest('a')))
		wantRemoved = append(wantRemoved, testPlatform+"|"+testType+"|"+n)
	}
	for _, n := range changedNames {
		baseEntries = append(baseEntries, entryJSON(n, digest('b')))
		setEntries = append(setEntries, entryJSON(n, digest('c')))
		wantChanged = append(wantChanged, testPlatform+"|"+testType+"|"+n)
	}
	slices.Sort(wantRemoved)
	slices.Sort(wantChanged)
	base, err := decodeLabel(json.RawMessage(labelOf(baseEntries, nil, nil)))
	if err != nil {
		t.Fatal(err)
	}
	set, err := decodeLabel(json.RawMessage(labelOf(setEntries, nil, nil)))
	if err != nil {
		t.Fatal(err)
	}
	for pass := range 5 {
		d := diffCombat(set, base)
		if !slices.Equal(d.RemovedKeys, wantRemoved) {
			t.Fatalf("pass %d: removed_keys %v, want %v", pass, d.RemovedKeys, wantRemoved)
		}
		if !slices.Equal(d.ChangedKeys, wantChanged) {
			t.Fatalf("pass %d: changed_keys %v, want %v", pass, d.ChangedKeys, wantChanged)
		}
	}
}

// TestRecordSumsEntryWins: a key that is both an entry and an empty record keeps the entry's sha256.
func TestRecordSumsEntryWins(t *testing.T) {
	l := labelDoc{
		Entries: []record{{Platform: testPlatform, Type: testType, Name: testNameA, SHA256: digest('a')}},
		Empty:   []record{{Platform: testPlatform, Type: testType, Name: testNameA}},
	}
	if got := recordSums(l)[testPlatform+"|"+testType+"|"+testNameA]; got != digest('a') {
		t.Errorf("recordSums kept %q for a key that is an entry, want the entry's sha256", got)
	}
}

func TestBaseMissingFileRefused(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	absent := baseSpec{path: filepath.Join(t.TempDir(), "absent.zst"), pin: testWrongPin}
	_, err := checkSetWithBase(set, pin, absent)
	wantRefusal(t, err, refusedBase, "is not a manifest file")
}

func TestBaseRelativePathUsage(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := runWithBase(&stdout, &stderr, fake.run, nil, set, pin, out, baseSpec{path: "relative/base.zst", pin: base.pin})
	if code != exitUsage {
		t.Fatalf("exit %d, want %d for a relative -base", code, exitUsage)
	}
	if fake.calls != 0 {
		t.Errorf("a relative -base still ran cargo-publish")
	}
}

func TestBaseWrongPinRefused(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	base.pin = testWrongPin
	_, err := checkSetWithBase(set, pin, base)
	wantRefusal(t, err, refusedUnpinned, "not the pin")
}

// TestDiffCountsOnFixture: the set's combat_content against the base's, one record of each kind. A is unchanged, E (an
// empty record) is unchanged, B has a new sha256 (changed), C is only in the base (removed) and D is only in the set (added).
func TestDiffCountsOnFixture(t *testing.T) {
	base := baseFor(t, manifestOf(`"combat_content":`+labelOf(
		[]string{entryJSON(testNameA, digest('a')), entryJSON(testNameB, digest('b')), entryJSON(testNameC, digest('c'))},
		[]string{emptyJSON(testNameE)},
		[]string{scriptJSON(testScriptA)})))
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(
		[]string{entryJSON(testNameA, digest('a')), entryJSON(testNameB, digest('x')), entryJSON(testNameD, digest('d'))},
		[]string{emptyJSON(testNameE)},
		[]string{scriptJSON(testScriptA), scriptJSON(testScriptB)})))
	c, err := checkSetWithBase(set, pin, base)
	if err != nil {
		t.Fatalf("checkSetWithBase refused the fixture set: %v", err)
	}
	d := c.Diff
	if d == nil {
		t.Fatal("no diff for a set checked against a base")
	}
	if d.Added != 1 || d.Removed != 1 || d.Changed != 1 || d.Unchanged != 2 {
		t.Errorf("diff added=%d removed=%d changed=%d unchanged=%d, want 1 1 1 2", d.Added, d.Removed, d.Changed, d.Unchanged)
	}
	key := func(name string) string { return testPlatform + "|" + testType + "|" + name }
	if !slices.Equal(d.RemovedKeys, []string{key(testNameC)}) {
		t.Errorf("removed_keys = %v, want [%s]", d.RemovedKeys, key(testNameC))
	}
	if !slices.Equal(d.ChangedKeys, []string{key(testNameB)}) {
		t.Errorf("changed_keys = %v, want [%s]", d.ChangedKeys, key(testNameB))
	}
	if !slices.Equal(d.Scripts, []string{testScriptA, testScriptB}) {
		t.Errorf("scripts = %v, want [%s %s]", d.Scripts, testScriptA, testScriptB)
	}
}

func TestRunWithBasePrintsOneJSONObject(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := runWithBase(&stdout, &stderr, fake.run, nil, set, pin, out, base)
	if code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitOK, stderr.String())
	}
	var got struct {
		Report string      `json:"report"`
		SHA256 string      `json:"sha256"`
		Diff   *combatDiff `json:"diff"`
	}
	if err := json.Unmarshal(stdout.Bytes(), &got); err != nil {
		t.Fatalf("stdout is not one JSON object: %v; stdout %q", err, stdout.String())
	}
	if got.Diff == nil {
		t.Errorf("stdout %q carries no diff", stdout.String())
	}
	for _, empty := range []string{`"removed_keys":[]`, `"changed_keys":[]`, `"scripts":[]`} {
		if !strings.Contains(stdout.String(), empty) {
			t.Errorf("stdout %q does not carry %s (an empty list, not null)", stdout.String(), empty)
		}
	}
}

func TestRunWithoutBaseKeepsOutputWithoutDiff(t *testing.T) {
	set, pin := makeSet(t, combatManifest)
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	if code := run(&stdout, &stderr, fake.run, nil, set, pin, out); code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", code, exitOK, stderr.String())
	}
	var got map[string]json.RawMessage
	if err := json.Unmarshal(stdout.Bytes(), &got); err != nil {
		t.Fatalf("stdout is not one JSON object: %v", err)
	}
	if _, ok := got["diff"]; ok {
		t.Errorf("a run without -base prints a diff: %q", stdout.String())
	}
}

func TestBaseRefusedRunsNoDryRun(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(`"lobby_posters":`+labelOf([]string{entryJSON(testNameA, digest('a'))}, nil, nil)))
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := runWithBase(&stdout, &stderr, fake.run, nil, set, pin, out, base)
	if code != exitRefused {
		t.Fatalf("exit %d, want %d", code, exitRefused)
	}
	if !strings.Contains(stderr.String(), refusedBase) || !strings.Contains(stderr.String(), "lobby_posters") {
		t.Errorf("stderr %q does not name the base mismatch of lobby_posters", stderr.String())
	}
	if fake.calls != 0 {
		t.Errorf("a refused widened set still ran cargo-publish %d times", fake.calls)
	}
	if _, err := os.Stat(out); err == nil {
		t.Errorf("a refused widened set wrote a report")
	}
}

func TestBaseNeedsPathAndPinUsage(t *testing.T) {
	set, pin := makeSet(t, manifestOf(`"combat_content":`+labelOf(nil, nil, nil), lobbyEmpty))
	base := baseFor(t, manifestOf(lobbyEmpty))
	out := filepath.Join(t.TempDir(), "dry-run.txt")
	var stdout, stderr bytes.Buffer
	fake := &fakeDryRun{}
	code := runWithBase(&stdout, &stderr, fake.run, nil, set, pin, out, baseSpec{path: base.path})
	if code != exitUsage {
		t.Fatalf("exit %d, want %d for -base without -base-sha256", code, exitUsage)
	}
	if fake.calls != 0 {
		t.Errorf("a usage error still ran cargo-publish")
	}
}

func TestDryRunEnvDropsCredentials(t *testing.T) {
	environ := []string{testPathEnv, testCredKey + "=" + testCredValue, testPrefixEnv}
	env := dryRunEnv(environ, schemaPrefix)
	if slices.ContainsFunc(env, func(kv string) bool {
		return strings.HasPrefix(kv, cargoEnvPrefix) && kv != "NEVR_CARGO_PREFIX="+schemaPrefix
	}) {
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
