package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/afkdefaulton"
)

const (
	shipped    = "../../quest-afk-default-on.txt"
	baseList   = "# qa-1104-aj4-w2z22\nparticle_rendererwarm.on\necplayo.on\n"
	otherEntry = "lib/arm64-v8a/libr15.so"
	// The test binary runs main() itself when this is set (TestMain), so a test can start the real program as a process.
	runMainEnv   = "QUEST_DEFAULT_ON_TEST_RUN_MAIN"
	baseSwitches = 2
)

func TestMain(m *testing.M) {
	if os.Getenv(runMainEnv) == "1" {
		main()
		return
	}
	os.Exit(m.Run())
}

func hexSHA(b []byte) string {
	sum := sha256.Sum256(b)
	return hex.EncodeToString(sum[:])
}

// apkWith writes a zip with the given entries and returns its path.
func apkWith(t *testing.T, dir, name string, entries map[string]string) string {
	t.Helper()
	var buf bytes.Buffer
	zw := zip.NewWriter(&buf)
	for n, body := range entries {
		w, err := zw.Create(n)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := w.Write([]byte(body)); err != nil {
			t.Fatal(err)
		}
	}
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	p := filepath.Join(dir, name)
	if err := os.WriteFile(p, buf.Bytes(), filePerm); err != nil {
		t.Fatal(err)
	}
	return p
}

func runTool(args ...string) (int, string) {
	var out, errb bytes.Buffer
	code := execute(args, &out, &errb)
	return code, out.String() + errb.String()
}

// The reference build's APK holds the entry: the repository's list is staged, and the base's bytes are not.
func TestStageWritesTheRepositorysListNotTheBases(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList, otherEntry: "x"})
	stage := filepath.Join(dir, "stage")
	code, out := runTool("stage", "-apk", ref, "-list", shipped, "-stage", stage)
	if code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	got, err := os.ReadFile(filepath.Join(stage, "assets", "afk_default_on.txt"))
	if err != nil {
		t.Fatal(err)
	}
	want, _ := os.ReadFile(shipped)
	names, err := afkdefaulton.Parse(string(got))
	if err != nil || !bytes.Equal(got, want) {
		t.Fatalf("staged %q (%v)", got, err)
	}
	for _, n := range names {
		if n == "particle_rendererwarm.on" {
			t.Fatal("the base's particle_rendererwarm.on was staged")
		}
	}
}

// The store APK has no entry; nothing is staged, and the arena build stays free of it.
func TestStageStagesNothingForAnApkWithoutTheEntry(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	store := apkWith(t, dir, "store.apk", map[string]string{otherEntry: "x"})
	stage := filepath.Join(dir, "stage")
	if code, out := runTool("stage", "-apk", store, "-list", shipped, "-stage", stage); code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	if _, err := os.Stat(filepath.Join(stage, "assets")); !os.IsNotExist(err) {
		t.Fatalf("something was staged: %v", err)
	}
}

// A list with a TEST-only switch is refused by both subcommands, naming the source line.
func TestAListWithATestOnlySwitchIsRefused(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	bad := filepath.Join(dir, "bad.txt")
	if err := os.WriteFile(bad, []byte(baseList), filePerm); err != nil {
		t.Fatal(err)
	}
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	code, out := runTool("stage", "-apk", ref, "-list", bad, "-stage", filepath.Join(dir, "stage"))
	if code != exitRefused || !strings.Contains(out, "particle_rendererwarm.on is TEST only (runtime/native/afkxr/afk_particle_renderer.cpp:31929") {
		t.Fatalf("exit %d: %s", code, out)
	}
	if _, err := os.Stat(filepath.Join(dir, "stage")); !os.IsNotExist(err) {
		t.Fatal("a refused list staged something")
	}
	code, out = runTool("check", "-apk", ref, "-source", ref, "-list", bad)
	if code != exitRefused {
		t.Fatalf("check exit %d: %s", code, out)
	}
}

func TestCheckAcceptsTheListAndRefusesTheBases(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	want, _ := os.ReadFile(shipped)
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	good := apkWith(t, dir, "good.apk", map[string]string{"assets/afk_default_on.txt": string(want)})
	if code, out := runTool("check", "-apk", good, "-source", ref, "-list", shipped); code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	code, out := runTool("check", "-apk", ref, "-source", ref, "-list", shipped)
	if code != exitRefused || !strings.Contains(out, "is not the repository's list") {
		t.Fatalf("the base's list passed: exit %d: %s", code, out)
	}
	none := apkWith(t, dir, "none.apk", map[string]string{otherEntry: "x"})
	if code, _ := runTool("check", "-apk", none, "-source", ref, "-list", shipped); code != exitRefused {
		t.Fatalf("an APK that lost the entry passed: exit %d", code)
	}
	store := apkWith(t, dir, "store.apk", map[string]string{otherEntry: "x"})
	if code, out := runTool("check", "-apk", none, "-source", store, "-list", shipped); code != 0 {
		t.Fatalf("a source without the entry and a result without it: exit %d: %s", code, out)
	}
}

// The runtime ignores a list over its cap whole, so a list over it is refused here.
func TestAListOverTheRuntimesCapIsRefused(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	big := filepath.Join(dir, "big.txt")
	body := strings.Repeat("fxdecal.on\n", afkdefaulton.MaxBytes)
	if err := os.WriteFile(big, []byte(body), filePerm); err != nil {
		t.Fatal(err)
	}
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	code, out := runTool("stage", "-apk", ref, "-list", big, "-stage", filepath.Join(dir, "stage"))
	if code != exitRefused || !strings.Contains(out, "the runtime ignores a list over") {
		t.Fatalf("exit %d: %s", code, out)
	}
}

func TestUsageErrors(t *testing.T) {
	t.Parallel()
	for _, args := range [][]string{{}, {"nope"}, {"stage"}, {"check", "-apk", "a", "-list", "b"}} {
		if code, _ := runTool(args...); code != exitUsage {
			t.Errorf("%v: exit %d, want %d", args, code, exitUsage)
		}
	}
}

// -keep-source stages nothing for the reference build: the APK keeps its own list, TEST switches included, and the tool
// prints the list's switch count and sha256.
func TestKeepSourceStagesNothingAndNamesTheSourcesList(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList, otherEntry: "x"})
	stage := filepath.Join(dir, "stage")
	code, out := runTool("stage", "-apk", ref, "-keep-source", "-stage", stage)
	if code != 0 || !strings.Contains(out, "kept ref.apk's own assets/afk_default_on.txt (2 switches") ||
		!strings.Contains(out, hexSHA([]byte(baseList))) {
		t.Fatalf("exit %d: %s", code, out)
	}
	if _, err := os.Stat(filepath.Join(stage, "assets")); !os.IsNotExist(err) {
		t.Fatalf("-keep-source staged something: %v", err)
	}
}

// check -keep-source accepts the signed APK only with the source's own list, and writes an identity a JSON reader parses.
func TestCheckKeepSourceAcceptsTheSourcesListAndWritesTheIdentity(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	signed := apkWith(t, dir, "signed.apk", map[string]string{"assets/afk_default_on.txt": baseList, otherEntry: "y"})
	idPath := filepath.Join(dir, "signed.identity.json")
	code, out := runTool("check", "-apk", signed, "-source", ref, "-keep-source", "-identity", idPath, "-variant", "combat", "-commit", "abc123")
	if code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	raw, err := os.ReadFile(idPath)
	if err != nil {
		t.Fatal(err)
	}
	var id identity
	if err := json.Unmarshal(raw, &id); err != nil {
		t.Fatalf("the identity is not JSON: %v: %s", err, raw)
	}
	signedBytes, _ := os.ReadFile(signed)
	refBytes, _ := os.ReadFile(ref)
	if id.Schema != identitySchema || id.SwitchList != listSource || id.SwitchListSHA256 != hexSHA([]byte(baseList)) ||
		id.Switches != baseSwitches || id.TestOnlySwitches != baseSwitches || id.Variant != "combat" || id.Commit != "abc123" ||
		id.APKSHA256 != hexSHA(signedBytes) || id.SourceSHA256 != hexSHA(refBytes) || id.APK != "signed.apk" {
		t.Errorf("identity = %+v", id)
	}
	want, _ := os.ReadFile(shipped)
	ours := apkWith(t, dir, "ours.apk", map[string]string{"assets/afk_default_on.txt": string(want)})
	code, out = runTool("check", "-apk", ours, "-source", ref, "-keep-source")
	if code != exitRefused || !strings.Contains(out, "is not the source APK's list") {
		t.Fatalf("a signed APK with another list passed -keep-source: exit %d: %s", code, out)
	}
}

// The repository's list, checked with an identity, says so in the identity.
func TestCheckWithTheRepositorysListNamesItInTheIdentity(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	want, _ := os.ReadFile(shipped)
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	good := apkWith(t, dir, "good.apk", map[string]string{"assets/afk_default_on.txt": string(want)})
	idPath := filepath.Join(dir, "id.json")
	if code, out := runTool("check", "-apk", good, "-source", ref, "-list", shipped, "-identity", idPath, "-commit", "c"); code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	var id identity
	raw, _ := os.ReadFile(idPath)
	if err := json.Unmarshal(raw, &id); err != nil || id.SwitchList != listRepository || id.SwitchListSHA256 != hexSHA(want) || id.TestOnlySwitches != 0 {
		t.Errorf("identity = %+v (%v)", id, err)
	}
	store := apkWith(t, dir, "store.apk", map[string]string{otherEntry: "x"})
	none := apkWith(t, dir, "none.apk", map[string]string{otherEntry: "x"})
	if code, out := runTool("check", "-apk", none, "-source", store, "-keep-source", "-identity", idPath, "-commit", "c"); code != 0 {
		t.Fatalf("exit %d: %s", code, out)
	}
	raw, _ = os.ReadFile(idPath)
	if err := json.Unmarshal(raw, &id); err != nil || id.SwitchList != listNone || id.SwitchListSHA256 != "" || id.Switches != 0 {
		t.Errorf("identity of a store build = %+v (%v)", id, err)
	}
}

func TestKeepSourceUsageErrors(t *testing.T) {
	t.Parallel()
	for _, args := range [][]string{
		{"stage", "-apk", "a", "-keep-source", "-list", "b"},
		{"check", "-apk", "a", "-source", "b", "-keep-source", "-identity", "x"},
		{"stage", "-apk", "a", "-list", "b", "-stage", "s", "-identity", "x", "-commit", "c"},
		{"check", "-keep-source", "-apk", "a"},
	} {
		if code, _ := runTool(args...); code != exitUsage {
			t.Errorf("%v: exit %d, want %d", args, code, exitUsage)
		}
	}
}

// The real program, started as a process, writes one "checked" record with the list's sha256 to its durable log.
func TestTheProgramRecordsTheCheckInItsLog(t *testing.T) {
	t.Parallel()
	dir := t.TempDir()
	ref := apkWith(t, dir, "ref.apk", map[string]string{"assets/afk_default_on.txt": baseList})
	state := filepath.Join(dir, "state")
	cmd := exec.Command(os.Args[0], "check", "-apk", ref, "-source", ref, "-keep-source", "-commit", "c")
	cmd.Env = append(os.Environ(), runMainEnv+"=1", "XDG_STATE_HOME="+state)
	if out, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("%v: %s", err, out)
	}
	raw, err := os.ReadFile(filepath.Join(state, "nevr-runtime", "quest-default-on.jsonl"))
	if err != nil {
		t.Fatal(err)
	}
	found := false
	for _, line := range strings.Split(strings.TrimSpace(string(raw)), "\n") {
		var rec map[string]any
		if err := json.Unmarshal([]byte(line), &rec); err != nil {
			t.Fatalf("not a JSON line: %q", line)
		}
		if rec["event"] == "checked" && rec["switch_list_sha256"] == hexSHA([]byte(baseList)) && rec["list"] == listSource {
			found = true
		}
	}
	if !found {
		t.Errorf("no checked record with the list's sha256 in %s", raw)
	}
}
