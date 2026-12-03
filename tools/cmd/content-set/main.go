// Command content-set reproduces the combat set from the commit: it verifies the external content pack, derives the base
// from the live v2 manifest (the records the set builds, and the records of a script the set does not list, taken out of
// the base), rebuilds the merged manifest with cargo-merge, maps every merged combat_content entry to a stock set, a pack
// blob or a base blob, and writes the set's tar.zst with the objects those entries name.
//
//	content-set -pack <dir> -set <dir> -base <v2-manifest.json.zst> -game-data <dir> -stock-data <dir> -out <dir> -cargo-merge <file>
//
// The base's objects are read from the base manifest's own folder (baseFolder): the live base is stored as a set is, a
// manifest beside its blobs/sha256.
//
// The pack, the set's manifest and the game data are external inputs (a per-machine input is an input, AGENTS.md); nothing
// here writes a live prefix, and dist/ keeps the output out of git.
package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"flag"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strconv"
	"strings"

	"github.com/EchoTools/nevr-runtime/tools/internal/radpack"
	"github.com/klauspost/compress/zstd"
)

// The label the combat set carries; lobby_posters and any other label come from the base.
const (
	combatLabel = "combat_content"
	dirPerm     = 0o755
	filePerm    = 0o644
	exitUsage   = 2
	hexBase     = 16
	hexBits     = 64
	minEntries  = 1
)

type labelIn struct {
	Entries []json.RawMessage `json:"entries,omitempty"`
	Scripts []json.RawMessage `json:"scripts,omitempty"`
	Empty   []json.RawMessage `json:"empty,omitempty"`
}

type manifestIn struct {
	Schema        string            `json:"schema"`
	SchemaVersion int               `json:"schema_version"`
	Labels        orderedLabels     `json:"labels"`
	Empty         []json.RawMessage `json:"empty,omitempty"`
}

// orderedLabels keeps a manifest's label order: the merge keeps the base's label order, so a map (sorted keys) would
// reorder the merged document and change its bytes and sha256.
type orderedLabels struct {
	Keys []string
	Vals map[string]json.RawMessage
}

func (o *orderedLabels) UnmarshalJSON(b []byte) error {
	dec := json.NewDecoder(bytes.NewReader(b))
	if _, err := dec.Token(); err != nil {
		return err
	}
	o.Vals = map[string]json.RawMessage{}
	for dec.More() {
		k, err := dec.Token()
		if err != nil {
			return err
		}
		var raw json.RawMessage
		if err := dec.Decode(&raw); err != nil {
			return err
		}
		name, ok := k.(string)
		if !ok {
			return fmt.Errorf("a label name is not a string")
		}
		o.Keys = append(o.Keys, name)
		o.Vals[name] = raw
	}
	_, err := dec.Token()
	return err
}

func (o orderedLabels) MarshalJSON() ([]byte, error) {
	var buf bytes.Buffer
	buf.WriteByte('{')
	for i, k := range o.Keys {
		if i > 0 {
			buf.WriteByte(',')
		}
		kb, err := json.Marshal(k)
		if err != nil {
			return nil, err
		}
		buf.Write(kb)
		buf.WriteByte(':')
		buf.Write(o.Vals[k])
	}
	buf.WriteByte('}')
	return buf.Bytes(), nil
}

type packJSON struct {
	Format    int               `json:"format"`
	ID        string            `json:"id"`
	Version   string            `json:"version"`
	Files     map[string]string `json:"files"`
	Manifests []struct {
		Package string `json:"package"`
	} `json:"manifests"`
}

type entry struct {
	Platform string `json:"platform"`
	Type     string `json:"type"`
	Name     string `json:"name"`
	Sha256   string `json:"sha256"`
}

func main() {
	pack := flag.String("pack", "", "the content pack folder (content.json and its files)")
	set := flag.String("set", "", "the prepared set folder (manifest.json.zst and blobs/sha256)")
	base := flag.String("base", "", "the live v2 manifest.json.zst")
	data := flag.String("game-data", "", "a stock PC data folder for the map (manifests/)")
	stock := flag.String("stock-data", "", "the stock data the merge gate reads (manifests/)")
	out := flag.String("out", "", "the output folder")
	merge := flag.String("cargo-merge", "", "the cargo-merge binary")
	flag.Parse()
	for name, v := range map[string]string{"pack": *pack, "set": *set, "base": *base, "game-data": *data, "stock-data": *stock, "out": *out, "cargo-merge": *merge} {
		if v == "" {
			fmt.Fprintf(os.Stderr, "content-set: -%s names nothing\n", name)
			os.Exit(exitUsage)
		}
	}
	if err := run(*pack, *set, *base, baseFolder(*base), *data, *stock, *out, *merge); err != nil {
		fmt.Fprintf(os.Stderr, "content-set: %v\n", err)
		os.Exit(1)
	}
}

func run(pack, set, base, baseBlobs, data, stock, out, merge string) error {
	if err := verifyPack(pack); err != nil {
		return err
	}
	stockSets, err := packStockSets(pack)
	if err != nil {
		return err
	}
	setFrame, err := os.ReadFile(filepath.Join(set, "manifest.json.zst"))
	if err != nil {
		return err
	}
	derived, err := deriveBase(base, setFrame)
	if err != nil {
		return fmt.Errorf("derive the base: %w", err)
	}
	if err := os.MkdirAll(out, dirPerm); err != nil {
		return err
	}
	derivedPath := filepath.Join(out, "base-derived.json.zst")
	if err := os.WriteFile(derivedPath, derived, filePerm); err != nil {
		return err
	}
	mergedPath := filepath.Join(out, "manifest.json.zst")
	if err := os.Remove(mergedPath); err != nil && !os.IsNotExist(err) {
		return err
	}
	merged, err := runMerge(merge, derivedPath, sha256Hex(derived), filepath.Join(set, "manifest.json.zst"), sha256Hex(setFrame), stock, stockSets, set, out)
	if err != nil {
		return err
	}
	frame, err := os.ReadFile(mergedPath)
	if err != nil {
		return fmt.Errorf("cargo-merge wrote no %s: %w", mergedPath, err)
	}
	if got := sha256Hex(frame); got != merged {
		return fmt.Errorf("the merged frame's sha256 is %s, cargo-merge said %s", got, merged)
	}
	rows, gaps, err := mapEntries(frame, data, set, baseBlobs)
	if err != nil {
		return err
	}
	if err := os.WriteFile(filepath.Join(out, "provenance.tsv"), []byte(strings.Join(rows, "")), filePerm); err != nil {
		return err
	}
	if gaps != 0 {
		return fmt.Errorf("%d of %d entries resolve to neither a stock set, a pack blob nor a base blob (provenance.tsv)", gaps, len(rows))
	}
	objects, err := mergedObjects(frame, set, baseBlobs)
	if err != nil {
		return err
	}
	tarSha, tarLen, err := writeTar(mergedPath, objects, out)
	if err != nil {
		return err
	}
	summary := struct {
		ManifestSha256 string `json:"manifest_sha256"`
		TarSha256      string `json:"tar_sha256"`
		TarBytes       int    `json:"tar_bytes"`
		Entries        int    `json:"entries"`
		Unresolved     int    `json:"unresolved"`
	}{merged, tarSha, tarLen, len(rows), gaps}
	b, err := json.Marshal(summary)
	if err != nil {
		return err
	}
	fmt.Println(string(b))
	return nil
}

// verifyPack checks content.json and every file it lists: each file's sha256.
func verifyPack(pack string) error {
	raw, err := os.ReadFile(filepath.Join(pack, "content.json"))
	if err != nil {
		return err
	}
	var c packJSON
	if err := json.Unmarshal(raw, &c); err != nil {
		return fmt.Errorf("content.json: %w", err)
	}
	if c.Format != 1 || c.ID == "" {
		return fmt.Errorf("content.json: format %d, id %q", c.Format, c.ID)
	}
	if len(c.Files) == 0 {
		return fmt.Errorf("content.json names no files")
	}
	for rel, want := range c.Files {
		b, err := os.ReadFile(filepath.Join(pack, filepath.FromSlash(rel)))
		if err != nil {
			return fmt.Errorf("content.json lists %s: %w", rel, err)
		}
		if got := sha256Hex(b); got != want {
			return fmt.Errorf("%s: sha256 %s, content.json says %s", rel, got, want)
		}
	}
	return nil
}

// deriveBase is the live v2 manifest without what the set brings: every combat_content entry and label empty whose
// (platform, type, name) the set builds, and every record named by a base script the set does not list. The base's
// combat_content scripts are emptied, because the set lists the label's scripts and cargo-merge refuses a script both
// inputs list. The other labels stay whole, and the top-level empties go (cargo-merge refuses a base that has them).
func deriveBase(path string, setFrame []byte) ([]byte, error) {
	plain, err := zstdDecompress(path)
	if err != nil {
		return nil, err
	}
	// manifestIn keeps schema, schema_version, labels and empty, and each label keeps entries, scripts and empty. Those are
	// the live v2 manifest's only keys, so the unmarshal drops nothing on the input this tool is given; a manifest with
	// another key is not that input and would carry a label the merge does not know.
	var m manifestIn
	if err := json.Unmarshal(plain, &m); err != nil {
		return nil, err
	}
	raw, ok := m.Labels.Vals[combatLabel]
	if !ok {
		return nil, fmt.Errorf("the base has no %s label", combatLabel)
	}
	var l labelIn
	if err := json.Unmarshal(raw, &l); err != nil {
		return nil, err
	}
	if len(l.Scripts) == 0 {
		return nil, fmt.Errorf("the base's %s label lists no scripts", combatLabel)
	}
	plan, err := readSetPlan(setFrame)
	if err != nil {
		return nil, fmt.Errorf("the set: %w", err)
	}
	gone := map[string]bool{}
	for _, raw := range l.Scripts {
		var s scriptRef
		if err := json.Unmarshal(raw, &s); err != nil {
			return nil, err
		}
		k, err := scriptKey(s.Platform, s.Name)
		if err != nil {
			return nil, err
		}
		if !plan.scripts[k] {
			gone[k] = true
		}
	}
	keep := func(raws []json.RawMessage) ([]json.RawMessage, error) {
		var out []json.RawMessage
		for _, raw := range raws {
			var e entry
			if err := json.Unmarshal(raw, &e); err != nil {
				return nil, err
			}
			rk, err := recordKey(e.Platform, e.Type, e.Name)
			if err != nil {
				return nil, err
			}
			sk, err := scriptKey(e.Platform, e.Name)
			if err != nil {
				return nil, err
			}
			if plan.keys[rk] || gone[sk] {
				continue
			}
			out = append(out, raw)
		}
		return out, nil
	}
	if l.Entries, err = keep(l.Entries); err != nil {
		return nil, err
	}
	if l.Empty, err = keep(l.Empty); err != nil {
		return nil, err
	}
	// The set lists the label's scripts and the merge takes them from it: a base script left here would be listed twice.
	l.Scripts = nil
	b, err := json.Marshal(l)
	if err != nil {
		return nil, err
	}
	m.Labels.Vals[combatLabel] = b
	m.Empty = nil
	enc, err := json.Marshal(m)
	if err != nil {
		return nil, err
	}
	return zstdCompress(enc)
}

// scriptRef is one entry of a label's scripts list.
type scriptRef struct {
	Name     string `json:"name"`
	Platform string `json:"platform"`
}

// setPlan is what the set brings to the merge: the (platform, type, name) of each entry and empty it builds, and the
// script of each script it lists.
type setPlan struct {
	keys    map[string]bool
	scripts map[string]bool
}

// readSetPlan reads the set's combat_content label. A set that lists no scripts is refused: the merge takes the label's
// scripts from it.
func readSetPlan(setFrame []byte) (setPlan, error) {
	plain, err := zstdDecompressBytes(setFrame)
	if err != nil {
		return setPlan{}, err
	}
	var m manifestIn
	if err := json.Unmarshal(plain, &m); err != nil {
		return setPlan{}, err
	}
	raw, ok := m.Labels.Vals[combatLabel]
	if !ok {
		return setPlan{}, fmt.Errorf("the set has no %s label", combatLabel)
	}
	var l struct {
		Entries []entry     `json:"entries"`
		Empty   []entry     `json:"empty"`
		Scripts []scriptRef `json:"scripts"`
	}
	if err := json.Unmarshal(raw, &l); err != nil {
		return setPlan{}, err
	}
	if len(l.Scripts) == 0 {
		return setPlan{}, fmt.Errorf("the set's %s label lists no scripts", combatLabel)
	}
	p := setPlan{keys: map[string]bool{}, scripts: map[string]bool{}}
	for _, e := range append(l.Entries, l.Empty...) {
		k, err := recordKey(e.Platform, e.Type, e.Name)
		if err != nil {
			return setPlan{}, err
		}
		p.keys[k] = true
	}
	for _, s := range l.Scripts {
		k, err := scriptKey(s.Platform, s.Name)
		if err != nil {
			return setPlan{}, err
		}
		p.scripts[k] = true
	}
	return p, nil
}

// recordKey is a record's (platform, type, name) in one spelling, so the base's and the set's hex forms compare equal.
func recordKey(platform, typ, name string) (string, error) {
	t, ok1 := parseHex(typ)
	n, ok2 := parseHex(name)
	if !ok1 || !ok2 {
		return "", fmt.Errorf("record %s %s %s: its type or name is not hex", platform, typ, name)
	}
	return fmt.Sprintf("%s/%016x/%016x", platform, uint64(t), uint64(n)), nil
}

// scriptKey is a script's (platform, name); the records a script names share it.
func scriptKey(platform, name string) (string, error) {
	n, ok := parseHex(name)
	if !ok {
		return "", fmt.Errorf("script %s %s: its name is not hex", platform, name)
	}
	return fmt.Sprintf("%s/%016x", platform, uint64(n)), nil
}

// runMerge runs cargo-merge over the derived base and the set, with the stock sets for the script gate and the set's
// blobs for the table check; it returns the merged manifest's sha256.
func runMerge(mergePath, basePath, baseSum, addPath, addSum, data string, stockSets []string, set, out string) (string, error) {
	args := []string{"-base", basePath, "-base-sha256", baseSum, "-add", addPath, "-add-sha256", addSum, "-out", out,
		"-stock-data", data}
	for _, id := range stockSets {
		args = append(args, "-stock-set", id)
	}
	args = append(args, "-add-blobs", set)
	cmd := exec.Command(mergePath, args...)
	cmd.Stderr = os.Stderr
	raw, err := cmd.Output()
	if err != nil {
		return "", fmt.Errorf("cargo-merge: %w", err)
	}
	var summary struct {
		ManifestSha256 string `json:"manifest_sha256"`
	}
	if err := json.Unmarshal(lastJSONLine(raw), &summary); err != nil || summary.ManifestSha256 == "" {
		return "", fmt.Errorf("cargo-merge's summary: %w", err)
	}
	return summary.ManifestSha256, nil
}

// mapEntries writes one row per merged combat_content entry: the stock set whose (type, name) lists it and the package file
// its frame is in, else the pack blob, else the base blob in the base manifest's folder; a row that is none of these is a
// gap and is counted. The set's blobs are the pack's own.
func mapEntries(frame []byte, data, set, baseBlobs string) ([]string, int, error) {
	plain, err := zstdDecompressBytes(frame)
	if err != nil {
		return nil, 0, err
	}
	var m struct {
		Labels map[string]struct {
			Entries []entry `json:"entries"`
		} `json:"labels"`
	}
	if err := json.Unmarshal(plain, &m); err != nil {
		return nil, 0, err
	}
	ids, err := stockSets(data)
	if err != nil {
		return nil, 0, err
	}
	sets := make([]*radpack.Set, 0, len(ids))
	for _, id := range ids {
		s, _, err := radpack.OpenSet(data, id)
		if err != nil {
			return nil, 0, err
		}
		sets = append(sets, s)
	}
	blobs := filepath.Join(set, "blobs", "sha256")
	liveBlobs := filepath.Join(baseBlobs, "blobs", "sha256")
	combat, ok := m.Labels[combatLabel]
	if !ok || len(combat.Entries) < minEntries {
		return nil, 0, fmt.Errorf("the merged manifest carries no %s entries", combatLabel)
	}
	var rows []string
	gaps := 0
	for _, label := range sortedKeys(m.Labels) {
		if label != combatLabel {
			continue
		}
		for _, e := range m.Labels[label].Entries {
			typ, ok1 := parseHex(e.Type)
			name, ok2 := parseHex(e.Name)
			src := ""
			if ok1 && ok2 {
				for _, s := range sets {
					i := s.Manifest.Find(int64(typ), int64(name))
					if i < 0 {
						continue
					}
					r := s.Manifest.Resources[i]
					pkg := uint32(0)
					if int(r.Chunk) < len(s.Manifest.Chunks) {
						pkg = s.Manifest.Chunks[r.Chunk].Package
					}
					src = fmt.Sprintf("base install %s packages/%s_%d", s.ID, s.ID, pkg)
					break
				}
			}
			if src == "" {
				if _, err := os.Stat(filepath.Join(blobs, e.Sha256)); err == nil {
					src = "pack blob " + e.Sha256
				}
			}
			if src == "" {
				if _, err := os.Stat(filepath.Join(liveBlobs, e.Sha256)); err == nil {
					src = "base blob " + e.Sha256
				}
			}
			if src == "" {
				src = "GAP"
				gaps++
			}
			rows = append(rows, fmt.Sprintf("%s\t%s\t%s\t%s\n", e.Platform, e.Type, e.Name, src))
		}
	}
	return rows, gaps, nil
}

func stockSets(data string) ([]string, error) {
	ents, err := os.ReadDir(filepath.Join(data, "manifests"))
	if err != nil {
		return nil, err
	}
	var ids []string
	for _, e := range ents {
		if !e.IsDir() {
			ids = append(ids, e.Name())
		}
	}
	sort.Strings(ids)
	return ids, nil
}

// baseFolder is the folder the live base's objects are read from: the base manifest's own folder, which holds blobs/sha256
// as a set folder does (the live base is pallet-build's live/live-v2.json.zst beside live/blobs/sha256).
func baseFolder(base string) string {
	return filepath.Dir(base)
}

// mergedObjects names the object each merged combat_content entry takes its bytes from: the set's blob when the set holds
// it, else the live base's. An object in neither folder is an error that names it: the output carries every object its
// combat manifest names. The other labels are the base's as set2 ships them; their objects are not this tool's to copy.
func mergedObjects(frame []byte, set, baseBlobs string) (map[string]string, error) {
	plain, err := zstdDecompressBytes(frame)
	if err != nil {
		return nil, err
	}
	var m struct {
		Labels map[string]struct {
			Entries []entry `json:"entries"`
		} `json:"labels"`
	}
	if err := json.Unmarshal(plain, &m); err != nil {
		return nil, err
	}
	dirs := []string{filepath.Join(set, "blobs", "sha256"), filepath.Join(baseBlobs, "blobs", "sha256")}
	objects := map[string]string{}
	for _, e := range m.Labels[combatLabel].Entries {
		if _, done := objects[e.Sha256]; done {
			continue
		}
		for _, dir := range dirs {
			p := filepath.Join(dir, e.Sha256)
			if _, err := os.Stat(p); err == nil {
				objects[e.Sha256] = p
				break
			}
		}
		if _, ok := objects[e.Sha256]; !ok {
			return nil, fmt.Errorf("%s %s: object %s is in neither %s nor %s", e.Type, e.Name, e.Sha256, dirs[0], dirs[1])
		}
	}
	return objects, nil
}

func writeTar(manifest string, objects map[string]string, out string) (string, int, error) {
	stage, err := os.MkdirTemp(out, ".stage-")
	if err != nil {
		return "", 0, err
	}
	defer os.RemoveAll(stage)
	if err := os.Chmod(stage, dirPerm); err != nil {
		return "", 0, err
	}
	if err := os.MkdirAll(filepath.Join(stage, "blobs"), dirPerm); err != nil {
		return "", 0, err
	}
	if err := os.Chmod(filepath.Join(stage, "blobs"), dirPerm); err != nil {
		return "", 0, err
	}
	objDir := filepath.Join(stage, "blobs", "sha256")
	if err := os.MkdirAll(objDir, dirPerm); err != nil {
		return "", 0, err
	}
	if err := os.Chmod(objDir, dirPerm); err != nil {
		return "", 0, err
	}
	for sha, src := range objects {
		b, err := os.ReadFile(src)
		if err != nil {
			return "", 0, err
		}
		if err := os.WriteFile(filepath.Join(objDir, sha), b, filePerm); err != nil {
			return "", 0, err
		}
		if err := os.Chmod(filepath.Join(objDir, sha), filePerm); err != nil {
			return "", 0, err
		}
	}
	b, err := os.ReadFile(manifest)
	if err != nil {
		return "", 0, err
	}
	if err := os.WriteFile(filepath.Join(stage, "manifest.json.zst"), b, filePerm); err != nil {
		return "", 0, err
	}
	if err := os.Chmod(filepath.Join(stage, "manifest.json.zst"), filePerm); err != nil {
		return "", 0, err
	}
	target := filepath.Join(out, "echocombat-set.tar.zst")
	cmd := exec.Command("bash", "-c", `tar --sort=name --mtime='@0' --owner=0 --group=0 --numeric-owner --format=gnu -cf - blobs manifest.json.zst | zstd -q -19 -T1 -o "$0"`, target)
	cmd.Dir = stage
	cmd.Stderr = os.Stderr
	if err := cmd.Run(); err != nil {
		return "", 0, fmt.Errorf("tar: %w", err)
	}
	b, err = os.ReadFile(target)
	if err != nil {
		return "", 0, err
	}
	return sha256Hex(b), len(b), nil
}

func zstdDecompress(path string) ([]byte, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	return zstdDecompressBytes(b)
}

func zstdDecompressBytes(b []byte) ([]byte, error) {
	dec, err := zstd.NewReader(nil)
	if err != nil {
		return nil, err
	}
	defer dec.Close()
	return dec.DecodeAll(b, nil)
}

func zstdCompress(b []byte) ([]byte, error) {
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithEncoderCRC(false), zstd.WithSingleSegment(true))
	if err != nil {
		return nil, err
	}
	defer enc.Close()
	return enc.EncodeAll(b, nil), nil
}

func lastJSONLine(b []byte) []byte {
	lines := strings.Split(strings.TrimSpace(string(b)), "\n")
	return []byte(lines[len(lines)-1])
}

func sha256Hex(b []byte) string {
	sum := sha256.Sum256(b)
	return hex.EncodeToString(sum[:])
}

func parseHex(s string) (int64, bool) {
	v, err := strconv.ParseUint(strings.TrimPrefix(s, "0x"), hexBase, hexBits)
	if err != nil {
		return 0, false
	}
	return int64(v), true
}

func sortedKeys[T any](m map[string]T) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

// packStockSets is the stock sets the pack records: its own stock_sha256 rows name the two sets it was built from, so the
// merge gate reads those and no id is hardcoded here.
func packStockSets(pack string) ([]string, error) {
	raw, err := os.ReadFile(filepath.Join(pack, "content.json"))
	if err != nil {
		return nil, err
	}
	var c packJSON
	if err := json.Unmarshal(raw, &c); err != nil {
		return nil, err
	}
	var ids []string
	for _, m := range c.Manifests {
		if m.Package != "" {
			ids = append(ids, m.Package)
		}
	}
	if len(ids) == 0 {
		return nil, fmt.Errorf("content.json names no stock manifests")
	}
	sort.Strings(ids)
	return ids, nil
}
