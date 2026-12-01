package main

import (
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/klauspost/compress/zstd"
)

const (
	shaHexLen = sha256.Size * 2 // a sha256 as lowercase hex
	wantRows  = 2               // the two entries the map test builds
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

// TestDeriveBaseEmptiesCombatContentAndKeepsItsScripts: the derived base keeps the other labels whole and the combat
// label's four scripts, with its entries and label empties gone, and the top-level empties gone.
func TestDeriveBaseEmptiesCombatContentAndKeepsItsScripts(t *testing.T) {
	base := map[string]any{
		"schema": "nevr-cargo-manifest", "schema_version": 1,
		"labels": map[string]any{
			"lobby_posters": map[string]any{"entries": []any{map[string]any{"type": "0x01", "name": "0x02"}}},
			"combat_content": map[string]any{
				"entries": []any{map[string]any{"type": "0x03", "name": "0x04"}},
				"empty":   []any{map[string]any{"type": "0x05", "name": "0x06"}},
				"scripts": []any{map[string]any{"name": "one", "platform": "windows-x86_64"}},
			},
		},
		"empty": []any{map[string]any{"type": "0x07", "name": "0x08"}},
	}
	p := filepath.Join(t.TempDir(), "base.zst")
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithSingleSegment(true))
	if err != nil {
		t.Fatal(err)
	}
	frame := enc.EncodeAll(mustJSON(t, base), nil)
	enc.Close()
	write(t, p, frame)
	out, err := deriveBase(p)
	if err != nil {
		t.Fatal(err)
	}
	dec, err := zstd.NewReader(nil)
	if err != nil {
		t.Fatal(err)
	}
	plain, err := dec.DecodeAll(out, nil)
	if err != nil {
		t.Fatal(err)
	}
	var got struct {
		Labels map[string]struct {
			Entries []json.RawMessage `json:"entries"`
			Empty   []json.RawMessage `json:"empty"`
			Scripts []json.RawMessage `json:"scripts"`
		} `json:"labels"`
		Empty []json.RawMessage `json:"empty"`
	}
	if err := json.Unmarshal(plain, &got); err != nil {
		t.Fatal(err)
	}
	cc := got.Labels["combat_content"]
	if len(cc.Entries) != 0 || len(cc.Empty) != 0 || len(cc.Scripts) != 1 {
		t.Errorf("combat_content: %d entries, %d empty, %d scripts; want 0, 0, 1", len(cc.Entries), len(cc.Empty), len(cc.Scripts))
	}
	if len(got.Labels["lobby_posters"].Entries) != 1 {
		t.Errorf("lobby_posters lost its entry")
	}
	if len(got.Empty) != 0 {
		t.Errorf("the top-level empties survived")
	}
}

// TestTheMapNamesThePackBlobAndGapsAnEntryWithNeither: with no stock set, an entry whose sha256 is a blob maps to the
// pack blob and one with no blob is a gap.
func TestTheMapNamesThePackBlobAndGapsAnEntryWithNeither(t *testing.T) {
	set, data := t.TempDir(), t.TempDir()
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
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithSingleSegment(true))
	if err != nil {
		t.Fatal(err)
	}
	frame := enc.EncodeAll(mustJSON(t, merged), nil)
	enc.Close()
	rows, gaps, err := mapEntries(frame, data, set)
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

// TestDeriveBaseKeepsTheLabelOrder: the merge keeps the base's label order, so a map-based read (sorted keys) would move
// combat_content before lobby_posters and change the merged document's bytes; the derived base must keep the input's order.
func TestDeriveBaseKeepsTheLabelOrder(t *testing.T) {
	base := []byte(`{"schema":"nevr-cargo-manifest","schema_version":1,"labels":{"lobby_posters":{"entries":[{"type":"0x01","name":"0x02"}]},"combat_content":{"entries":[{"type":"0x03","name":"0x04"}],"scripts":[{"name":"one","platform":"windows-x86_64"}]}}}`)
	p := filepath.Join(t.TempDir(), "base.zst")
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithSingleSegment(true))
	if err != nil {
		t.Fatal(err)
	}
	write(t, p, enc.EncodeAll(base, nil))
	enc.Close()
	out, err := deriveBase(p)
	if err != nil {
		t.Fatal(err)
	}
	dec, err := zstd.NewReader(nil)
	if err != nil {
		t.Fatal(err)
	}
	plain, err := dec.DecodeAll(out, nil)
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
