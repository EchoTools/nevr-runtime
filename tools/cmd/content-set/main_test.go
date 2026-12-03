package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/klauspost/compress/zstd"
)

const (
	shaHexLen   = sha256.Size * 2 // a sha256 as lowercase hex
	wantRows    = 2               // the two entries the map test builds
	winPlatform = "windows-x86_64"
	bodyType    = "0x06eace9f64204fd0" // a script's body record
	stubType    = "0x991421b41de58370" // a script's stub record (CScriptResource)
)

func sum(b []byte) string {
	s := sha256.Sum256(b)
	return hex.EncodeToString(s[:])
}

// TestThePackIsCheckedAgainstItsContentJSON: a listed file that matches passes; a changed one is refused with the file's
// name, and a file content.json lists but the folder lacks is refused.
func TestThePackIsCheckedAgainstItsContentJSON(t *testing.T) {
	dir := t.TempDir()
	body := []byte("the drone's bullet table")
	if err := os.WriteFile(filepath.Join(dir, "a"), body, filePerm); err != nil {
		t.Fatal(err)
	}
	c := map[string]any{"format": 1, "id": "echocombat", "version": "2.0.0", "files": map[string]string{"a": sum(body)}}
	write(t, filepath.Join(dir, "content.json"), mustJSON(t, c))
	if err := verifyPack(dir); err != nil {
		t.Fatalf("a matching pack: %v", err)
	}
	if err := os.WriteFile(filepath.Join(dir, "a"), []byte("changed"), filePerm); err != nil {
		t.Fatal(err)
	}
	if err := verifyPack(dir); err == nil || !strings.Contains(err.Error(), "a: sha256") {
		t.Errorf("a changed file: %v, want a refusal naming a", err)
	}
	if err := os.Remove(filepath.Join(dir, "a")); err != nil {
		t.Fatal(err)
	}
	if err := verifyPack(dir); err == nil || !strings.Contains(err.Error(), "content.json lists a") {
		t.Errorf("a missing file: %v, want a refusal naming it", err)
	}
}

// frameBytes encodes raw JSON bytes as one zstd frame, the form every manifest is stored in.
func frameBytes(t *testing.T, b []byte) []byte {
	t.Helper()
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithSingleSegment(true))
	if err != nil {
		t.Fatal(err)
	}
	defer enc.Close()
	return enc.EncodeAll(b, nil)
}

// frame encodes a JSON value as one zstd frame.
func frame(t *testing.T, v any) []byte {
	t.Helper()
	return frameBytes(t, mustJSON(t, v))
}

// rec is a record of a label with an object: its platform, type, name and the sha256 of its bytes.
func rec(platform, typ, name, sha string) map[string]any {
	return map[string]any{"platform": platform, "type": typ, "name": name, "sha256": sha}
}

// empty is a record of 0 bytes: it has no sha256.
func empty(platform, typ, name string) map[string]any {
	return map[string]any{"platform": platform, "type": typ, "name": name}
}

// script is one entry of a combat label's scripts list.
func script(name string) map[string]any {
	return map[string]any{"name": name, "platform": winPlatform, "stock_source": "0x10"}
}

// combatSet is a set's cargo manifest, as a frame: its combat_content label with the given entries, empties and scripts.
func combatSet(t *testing.T, entries, empties, scripts []any) []byte {
	t.Helper()
	return frame(t, map[string]any{"schema": "nevr-cargo-manifest", "schema_version": 1,
		"labels": map[string]any{combatLabel: map[string]any{"entries": entries, "empty": empties, "scripts": scripts}}})
}

// writeBase writes the live base to a file, with the labels and top-level empties given.
func writeBase(t *testing.T, labels map[string]any, top []any) string {
	t.Helper()
	p := filepath.Join(t.TempDir(), "base.zst")
	write(t, p, frame(t, map[string]any{"schema": "nevr-cargo-manifest", "schema_version": 1, "labels": labels, "empty": top}))
	return p
}

// decoded is a derived base read back: its combat_content label and its top-level empties.
type decoded struct {
	Labels map[string]struct {
		Entries []entry           `json:"entries"`
		Empty   []entry           `json:"empty"`
		Scripts []json.RawMessage `json:"scripts"`
	} `json:"labels"`
	Empty []json.RawMessage `json:"empty"`
}

func decodeDerived(t *testing.T, out []byte) decoded {
	t.Helper()
	plain, err := zstdDecompressBytes(out)
	if err != nil {
		t.Fatal(err)
	}
	var d decoded
	if err := json.Unmarshal(plain, &d); err != nil {
		t.Fatal(err)
	}
	return d
}

// namesOf and shasOf list the names and sha256s of the records, in order, joined with commas.
func namesOf(es []entry) string {
	var out []string
	for _, e := range es {
		out = append(out, e.Name)
	}
	return strings.Join(out, ",")
}

func shasOf(es []entry) string {
	var out []string
	for _, e := range es {
		out = append(out, e.Sha256)
	}
	return strings.Join(out, ",")
}

// TestDeriveBaseDropsTheRecordsTheSetRebuilds: the base keeps every record the set does not build, and drops each entry and
// empty whose (platform, type, name) the set builds. The base's other labels stay whole.
func TestDeriveBaseDropsTheRecordsTheSetRebuilds(t *testing.T) {
	base := writeBase(t, map[string]any{
		"lobby_posters": map[string]any{"entries": []any{rec("android-arm64", "0x09", "0x0a", "c0")}},
		combatLabel: map[string]any{
			"entries": []any{rec(winPlatform, "0x01", "0x0a", "a0"), rec(winPlatform, "0x02", "0x0b", "b0"), rec(winPlatform, "0x03", "0x0c", "d0")},
			"empty":   []any{empty(winPlatform, "0x04", "0x0d"), empty(winPlatform, "0x05", "0x0e")},
			"scripts": []any{script("0x0f")},
		},
	}, nil)
	set := combatSet(t, []any{rec(winPlatform, "0x01", "0x0a", "a1")}, []any{empty(winPlatform, "0x04", "0x0d")}, []any{script("0x0f")})
	out, err := deriveBase(base, set)
	if err != nil {
		t.Fatal(err)
	}
	d := decodeDerived(t, out)
	c := d.Labels[combatLabel]
	if got := namesOf(c.Entries); got != "0x0b,0x0c" {
		t.Errorf("combat entries named %q, want the two the set does not build: 0x0b,0x0c (the set builds 0x0a)", got)
	}
	if got := namesOf(c.Empty); got != "0x0e" {
		t.Errorf("combat empties named %q, want 0x0e (the set builds 0x0d)", got)
	}
	if len(c.Scripts) != 0 {
		t.Errorf("the derived base lists %d scripts; the set supplies the label's scripts, so the base lists none", len(c.Scripts))
	}
	if got := len(d.Labels["lobby_posters"].Entries); got != 1 {
		t.Errorf("lobby_posters has %d entries, want its 1", got)
	}
}

// TestDeriveBaseDropsAScriptTheSetDoesNotListWithItsRecords: a base script the set does not list leaves with every record its
// name names (MEDIGUN's body and stub), and a record of a script the set lists stays when the set does not build it.
func TestDeriveBaseDropsAScriptTheSetDoesNotListWithItsRecords(t *testing.T) {
	const medigun = "0xb874a615800a8d42"
	base := writeBase(t, map[string]any{
		combatLabel: map[string]any{
			"entries": []any{
				rec(winPlatform, bodyType, "0x0c", "x1"),
				rec(winPlatform, bodyType, medigun, "x2"),
				rec(winPlatform, stubType, medigun, "x3"),
				rec(winPlatform, stubType, "0x0c", "x4"),
				rec(winPlatform, "0x20", "0x21", "x5"),
			},
			"scripts": []any{script("0x0c"), script(medigun)},
		},
	}, nil)
	set := combatSet(t, []any{rec(winPlatform, bodyType, "0x0c", "x1b")}, nil, []any{script("0x0c")})
	out, err := deriveBase(base, set)
	if err != nil {
		t.Fatal(err)
	}
	c := decodeDerived(t, out).Labels[combatLabel]
	if got := shasOf(c.Entries); got != "x4,x5" {
		t.Errorf("kept shas %q, want x4,x5: the set's body (x1) and MEDIGUN's two records (x2, x3) leave", got)
	}
	for _, e := range c.Entries {
		if e.Name == medigun {
			t.Errorf("a record named for MEDIGUN's script survived: %s %s %s", e.Platform, e.Type, e.Sha256)
		}
	}
}

// TestDeriveBaseRefusesASetThatListsNoScripts: the set's combat label must list its scripts; the merge takes them from it.
func TestDeriveBaseRefusesASetThatListsNoScripts(t *testing.T) {
	base := writeBase(t, map[string]any{combatLabel: map[string]any{"entries": []any{rec(winPlatform, "0x01", "0x02", "a0")}, "scripts": []any{script("0x0f")}}}, nil)
	set := combatSet(t, []any{rec(winPlatform, "0x03", "0x04", "a1")}, nil, nil)
	if _, err := deriveBase(base, set); err == nil {
		t.Errorf("a set that lists no scripts was accepted")
	}
}

// TestDeriveBaseKeepsTheLabelOrder: the merge keeps the base's label order, so a map-based read (sorted keys) would move
// combat_content before lobby_posters and change the merged document's bytes; the derived base must keep the input's order.
func TestDeriveBaseKeepsTheLabelOrder(t *testing.T) {
	raw := []byte(`{"schema":"nevr-cargo-manifest","schema_version":1,"labels":{"lobby_posters":{"entries":[{"type":"0x01","name":"0x02"}]},"combat_content":{"entries":[{"type":"0x03","name":"0x04"}],"scripts":[{"name":"0x0f","platform":"windows-x86_64"}]}}}`)
	p := filepath.Join(t.TempDir(), "base.zst")
	write(t, p, frameBytes(t, raw))
	set := combatSet(t, nil, nil, []any{script("0x0f")})
	out, err := deriveBase(p, set)
	if err != nil {
		t.Fatal(err)
	}
	plain, err := zstdDecompressBytes(out)
	if err != nil {
		t.Fatal(err)
	}
	var got manifestIn
	if err := json.Unmarshal(plain, &got); err != nil {
		t.Fatal(err)
	}
	want := []string{"lobby_posters", "combat_content"}
	if len(got.Labels.Keys) != len(want) {
		t.Fatalf("labels %v, want %v", got.Labels.Keys, want)
	}
	for i := range want {
		if got.Labels.Keys[i] != want[i] {
			t.Fatalf("labels %v, want %v (a map-based read would sort them)", got.Labels.Keys, want)
		}
	}
}

// TestDeriveBaseKeepsTheOtherLabelsAndDropsTheTopLevelEmpties: cargo-merge refuses a base with top-level empties, so the
// derived base has none; the other label stays whole.
func TestDeriveBaseKeepsTheOtherLabelsAndDropsTheTopLevelEmpties(t *testing.T) {
	base := writeBase(t, map[string]any{
		"lobby_posters": map[string]any{"entries": []any{rec("android-arm64", "0x01", "0x02", "a0")}},
		combatLabel:     map[string]any{"entries": []any{rec(winPlatform, "0x03", "0x04", "b0")}, "scripts": []any{script("0x0f")}},
	}, []any{empty(winPlatform, "0x07", "0x08")})
	set := combatSet(t, nil, nil, []any{script("0x0f")})
	out, err := deriveBase(base, set)
	if err != nil {
		t.Fatal(err)
	}
	d := decodeDerived(t, out)
	if got := len(d.Labels["lobby_posters"].Entries); got != 1 {
		t.Errorf("lobby_posters lost its entry: %d", got)
	}
	if got := len(d.Empty); got != 0 {
		t.Errorf("the top-level empties survived: %d", got)
	}
}

// TestTheMapNamesThePackBlobAndGapsAnEntryWithNeither: with no stock set, an entry whose sha256 is a pack blob maps to the
// pack blob and one with no blob in either folder is a gap.
func TestTheMapNamesThePackBlobAndGapsAnEntryWithNeither(t *testing.T) {
	set, data, baseBlobs := t.TempDir(), t.TempDir(), t.TempDir()
	if err := os.MkdirAll(filepath.Join(set, "blobs", "sha256"), dirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(data, "manifests"), dirPerm); err != nil {
		t.Fatal(err)
	}
	blob := "11" + strings.Repeat("00", shaHexLen-1)
	write(t, filepath.Join(set, "blobs", "sha256", blob), []byte("blob"))
	merged := map[string]any{
		"schema": "nevr-cargo-manifest", "schema_version": 1,
		"labels": map[string]any{
			"combat_content": map[string]any{"entries": []any{
				map[string]any{"platform": "windows-x86_64", "type": "0x01", "name": "0x02", "sha256": blob},
				map[string]any{"platform": "windows-x86_64", "type": "0x03", "name": "0x04", "sha256": strings.Repeat("22", sha256.Size)},
			}},
		},
	}
	rows, gaps, err := mapEntries(frame(t, merged), data, set, baseBlobs)
	if err != nil {
		t.Fatal(err)
	}
	if gaps != 1 || len(rows) != wantRows {
		t.Fatalf("%d rows, %d gaps; want %d, 1", len(rows), gaps, wantRows)
	}
	if !strings.Contains(rows[0], "pack blob "+blob) || !strings.Contains(rows[1], "GAP") {
		t.Errorf("rows %q", rows)
	}
}

// TestTheMapNamesABaseBlob: an entry whose object is in the live base's folder, and not in the pack's, maps to the base blob.
func TestTheMapNamesABaseBlob(t *testing.T) {
	set, data, baseBlobs := t.TempDir(), t.TempDir(), t.TempDir()
	for _, d := range []string{filepath.Join(set, "blobs", "sha256"), filepath.Join(baseBlobs, "blobs", "sha256"), filepath.Join(data, "manifests")} {
		if err := os.MkdirAll(d, dirPerm); err != nil {
			t.Fatal(err)
		}
	}
	blob := sum([]byte("a live object"))
	write(t, filepath.Join(baseBlobs, "blobs", "sha256", blob), []byte("a live object"))
	merged := map[string]any{"labels": map[string]any{combatLabel: map[string]any{"entries": []any{
		map[string]any{"platform": winPlatform, "type": "0x01", "name": "0x02", "sha256": blob},
	}}}}
	rows, gaps, err := mapEntries(frame(t, merged), data, set, baseBlobs)
	if err != nil {
		t.Fatal(err)
	}
	if gaps != 0 || len(rows) != 1 || !strings.Contains(rows[0], "base blob "+blob) {
		t.Errorf("rows %q, %d gaps; want one row naming base blob %s and no gap", rows, gaps, blob)
	}
}

// TestTheMergedObjectsComeFromTheirDirectoryAndAMissingOneIsRefused: an object the set holds is taken from the set, one only
// the live base holds from the base, and an object in neither folder is an error that names it.
func TestTheMergedObjectsComeFromTheirDirectoryAndAMissingOneIsRefused(t *testing.T) {
	set, baseBlobs := t.TempDir(), t.TempDir()
	setDir, baseDir := filepath.Join(set, "blobs", "sha256"), filepath.Join(baseBlobs, "blobs", "sha256")
	for _, d := range []string{setDir, baseDir} {
		if err := os.MkdirAll(d, dirPerm); err != nil {
			t.Fatal(err)
		}
	}
	both, onlyBase, missing := sum([]byte("in both")), sum([]byte("only the base")), sum([]byte("neither"))
	write(t, filepath.Join(setDir, both), []byte("in both"))
	write(t, filepath.Join(baseDir, both), []byte("in both"))
	write(t, filepath.Join(baseDir, onlyBase), []byte("only the base"))
	mergedOf := func(shas ...string) []byte {
		var es []any
		for _, s := range shas {
			es = append(es, rec(winPlatform, "0x01", "0x02", s))
		}
		return frame(t, map[string]any{"labels": map[string]any{combatLabel: map[string]any{"entries": es}}})
	}
	objects, err := mergedObjects(mergedOf(both, onlyBase), set, baseBlobs)
	if err != nil {
		t.Fatal(err)
	}
	if objects[both] != filepath.Join(setDir, both) {
		t.Errorf("an object in both folders came from %q, want the set's", objects[both])
	}
	if objects[onlyBase] != filepath.Join(baseDir, onlyBase) {
		t.Errorf("an object only the base holds came from %q, want the base's", objects[onlyBase])
	}
	_, err = mergedObjects(mergedOf(both, missing), set, baseBlobs)
	if err == nil || !strings.Contains(err.Error(), missing) {
		t.Errorf("an object in neither folder: %v, want a refusal naming %s", err, missing)
	}
}

// TestTheTarHoldsTheNamedObjectsAndNoOther: the output tar carries the merged manifest and the objects it names, and no other
// file.
func TestTheTarHoldsTheNamedObjectsAndNoOther(t *testing.T) {
	dir := t.TempDir()
	manifest := filepath.Join(dir, "manifest.json.zst")
	write(t, manifest, []byte("the merged manifest"))
	obj := filepath.Join(dir, "object")
	write(t, obj, []byte("the object"))
	sha := sum([]byte("the object"))
	out := t.TempDir()
	tarSha, n, err := writeTar(manifest, map[string]string{sha: obj}, out)
	if err != nil {
		t.Fatal(err)
	}
	if n == 0 || tarSha == "" {
		t.Fatalf("writeTar wrote %d bytes, sha %q", n, tarSha)
	}
	plain, err := exec.Command("zstd", "-dcq", filepath.Join(out, "echocombat-set.tar.zst")).Output()
	if err != nil {
		t.Fatal(err)
	}
	list := exec.Command("tar", "-tf", "-")
	list.Stdin = bytes.NewReader(plain)
	raw, err := list.Output()
	if err != nil {
		t.Fatal(err)
	}
	var files []string
	for _, line := range strings.Split(strings.TrimSpace(string(raw)), "\n") {
		if !strings.HasSuffix(line, "/") {
			files = append(files, line)
		}
	}
	want := "blobs/sha256/" + sha + ",manifest.json.zst"
	if got := strings.Join(files, ","); got != want {
		t.Errorf("tar files %q, want %q", got, want)
	}
}

// TestDeriveBaseKeepsARecordOnAnotherPlatform: a record is the set's only when its platform matches too; the same type and name
// on another platform is not built by the set and stays.
func TestDeriveBaseKeepsARecordOnAnotherPlatform(t *testing.T) {
	base := writeBase(t, map[string]any{combatLabel: map[string]any{
		"entries": []any{rec("android-arm64", "0x01", "0x0a", "q1"), rec(winPlatform, "0x01", "0x0a", "q0")},
		"scripts": []any{script("0x0f")},
	}}, nil)
	set := combatSet(t, []any{rec(winPlatform, "0x01", "0x0a", "q2")}, nil, []any{script("0x0f")})
	out, err := deriveBase(base, set)
	if err != nil {
		t.Fatal(err)
	}
	if got := shasOf(decodeDerived(t, out).Labels[combatLabel].Entries); got != "q1" {
		t.Errorf("kept shas %q, want q1: the set builds the windows record, not the android one", got)
	}
}

// TestDeriveBaseRefusesANameThatIsNotHex: a set record whose name is not hex is refused, not keyed as zero.
func TestDeriveBaseRefusesANameThatIsNotHex(t *testing.T) {
	base := writeBase(t, map[string]any{combatLabel: map[string]any{
		"entries": []any{rec(winPlatform, "0x01", "0x0a", "q1")},
		"scripts": []any{script("0x0f")},
	}}, nil)
	set := combatSet(t, []any{rec(winPlatform, "0x01", "zz", "q2")}, nil, []any{script("0x0f")})
	if _, err := deriveBase(base, set); err == nil {
		t.Errorf("a set record with the name zz (not hex) was accepted")
	}
}

// TestTheBaseObjectsSitBesideItsManifest: the live base's objects are read from the folder its manifest is in.
func TestTheBaseObjectsSitBesideItsManifest(t *testing.T) {
	const base = "/x/live/live-v2.json.zst"
	if got := baseFolder(base); got != "/x/live" {
		t.Errorf("baseFolder(%q) = %q, want /x/live (its blobs/sha256 sits beside the manifest)", base, got)
	}
}

func write(t *testing.T, p string, b []byte) {
	t.Helper()
	if err := os.WriteFile(p, b, filePerm); err != nil {
		t.Fatal(err)
	}
}

func mustJSON(t *testing.T, v any) []byte {
	t.Helper()
	b, err := json.Marshal(v)
	if err != nil {
		t.Fatal(err)
	}
	return b
}
