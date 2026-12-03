// Command cargo-palletize lays the objects of a content manifest onto pallets (docs/adr/0055-pallets.md, build spec
// docs/design/pallets.md section 4). A pallet is one file of whole zstd frames end to end, each byte-identical to the object's
// own blob; the manifest says where each object is (`pallet`, `pallet_offset` on its entries, `pallets` at the top).
//
//	cargo-palletize -manifest <manifest.json.zst> -manifest-sha256 <hex> -blobs <dir> -out <dir>
//	                [-max-pallet-bytes <n>] [-platform <name>] [-group label|platform]
//
// The manifest is a zstd frame pinned by its sha256. The objects to place are the distinct sha256s that no entry places yet (an
// object any entry already places is never laid out again: one object, one pallet, ADR 0055 decision 3), each kept with the first
// entry that names it in document order. They are grouped, cut into pallets by the size cap and written; an entry whose object is
// placed gets `pallet` and `pallet_offset`, whether the object was placed by this run or by an earlier one.
//
// -group label (the default) cuts a pallet from one (platform, label) at a time, because a client takes a pallet whole and mounts
// only its own platform's records. -group platform puts every label of one platform in one group, so the cut is by the size cap
// alone. -max-pallet-bytes (default 256 MiB) caps a pallet; an object larger than it is a pallet of its own. -platform limits the
// run to one platform: only that platform's entries are read for objects to place, and only they get placement keys; every other
// entry is written as it was. Empty means every platform.
//
// -blobs is a folder holding blobs/sha256/<hex> (what cargo-extract writes). Every object to place is read from it and must hash
// to its name and have the size its entry states, all checked before anything is written. -out then holds the whole set
// cargo-publish -dir <out> sends: the new pallets at blobs/sha256/<pallet sha256>, a copy of each placed object's blob beside
// them (the per-object blobs stay published, ADR 0055 decision 8), and manifest.json.zst, one zstd frame, which is refused when it
// exists. Standard output is one JSON line: the manifest's sha256 and the counts of new pallets, placed objects and bytes.
//
// Exit codes: 0 done; 1 refused; 2 usage; 74 the run log failed (internal/runlog).
package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"math/bits"
	"os"
	"path/filepath"
	"regexp"
	"sort"

	"github.com/klauspost/compress/zstd"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

const (
	schemaName     = "nevr-cargo-manifest"
	schemaVersion  = 1
	manifestName   = "manifest.json.zst"
	palletsFormat  = "nevr-pallet"
	palletsVersion = 1
	sha256HexLen   = 2 * sha256.Size
	exitRefused    = 1
	exitUsage      = 2
	dirPerm        = 0o755
	filePerm       = 0o644
	mib            = 1 << 20
	// defaultMaxPalletMiB is the pallet size cap of docs/adr/0055-pallets.md open question 1 (proposed, not measured).
	defaultMaxPalletMiB = 256
	groupLabel          = "label"
	groupPlatform       = "platform"
	tmpPrefix           = ".palletize-tmp-"
	keySchema           = "schema"
	keySchemaVer        = "schema_version"
	keyPallets          = "pallets"
	keyLabels           = "labels"
	keyEntries          = "entries"
	keyEmpty            = "empty"
)

var hexSha = regexp.MustCompile(fmt.Sprintf("^[0-9a-f]{%d}$", sha256HexLen))

func main() {
	os.Exit(runlog.Run("cargo-palletize", os.Getenv, os.Stderr, func(log *slog.Logger) int {
		return run(os.Args[1:], os.Stdout, os.Stderr, log)
	}))
}

// summary is the one line cargo-palletize prints.
type summary struct {
	ManifestSha256 string   `json:"manifest_sha256"`
	ManifestBytes  int      `json:"manifest_frame_bytes"`
	Pallets        int      `json:"pallets"`
	Objects        int      `json:"objects"`
	Bytes          int64    `json:"bytes"`
	PalletSha256   []string `json:"pallet_sha256"`
}

type options struct {
	manifest, manifestSha, blobs, out string
	maxPallet                         int64
	platform, group                   string
}

func run(args []string, stdout, stderr io.Writer, log *slog.Logger) int {
	fs := flag.NewFlagSet("cargo-palletize", flag.ContinueOnError)
	fs.SetOutput(stderr)
	var o options
	fs.StringVar(&o.manifest, "manifest", "", "the manifest frame (manifest.json.zst)")
	fs.StringVar(&o.manifestSha, "manifest-sha256", "", "the sha256 the manifest frame must hash to")
	fs.StringVar(&o.blobs, "blobs", "", "a folder holding blobs/sha256/<hex> for every object to place")
	fs.StringVar(&o.out, "out", "", "the output folder: new pallets and placed blobs under blobs/sha256/, and "+manifestName)
	fs.Int64Var(&o.maxPallet, "max-pallet-bytes", defaultMaxPalletMiB*mib, "the size cap of a pallet; an object larger than it is a pallet alone")
	fs.StringVar(&o.platform, "platform", "", "place only this platform's objects, and give placement keys only to its entries (empty: every platform)")
	fs.StringVar(&o.group, "group", groupLabel, "how objects are grouped before they are cut into pallets: label (one group per platform and label) or platform (one per platform)")
	if err := fs.Parse(args); err != nil {
		return exitUsage
	}
	if o.manifest == "" || o.blobs == "" || o.out == "" || fs.NArg() != 0 || !hexSha.MatchString(o.manifestSha) || o.maxPallet < 1 {
		fmt.Fprintln(stderr, "usage: cargo-palletize -manifest <frame> -manifest-sha256 <hex> -blobs <dir> -out <dir> [-max-pallet-bytes <n>] [-platform <name>] [-group label|platform]")
		return exitUsage
	}
	if o.group != groupLabel && o.group != groupPlatform {
		fmt.Fprintf(stderr, "cargo-palletize: -group %q: it is %s or %s\n", o.group, groupLabel, groupPlatform)
		return exitUsage
	}
	res, err := palletize(o)
	if err != nil {
		fmt.Fprintln(stderr, "cargo-palletize:", err)
		log.Error("refused", "err", err.Error())
		return exitRefused
	}
	line, err := json.Marshal(res)
	if err != nil {
		fmt.Fprintln(stderr, "cargo-palletize:", err)
		return exitRefused
	}
	fmt.Fprintln(stdout, string(line))
	log.Info("palletized", "pallets", res.Pallets, "objects", res.Objects, "bytes", res.Bytes, "manifest_sha256", res.ManifestSha256)
	return 0
}

// kv is one member of a JSON object, with its value's exact bytes.
type kv struct {
	key string
	val json.RawMessage
}

// members reads a JSON object's members in document order.
func members(raw []byte) ([]kv, error) {
	dec := json.NewDecoder(bytes.NewReader(raw))
	if t, err := dec.Token(); err != nil || t != json.Delim('{') {
		return nil, errors.New("not a JSON object")
	}
	var out []kv
	for dec.More() {
		t, err := dec.Token()
		if err != nil {
			return nil, err
		}
		key, ok := t.(string)
		if !ok {
			return nil, fmt.Errorf("expected a key, read %v", t)
		}
		var v json.RawMessage
		if err := dec.Decode(&v); err != nil {
			return nil, err
		}
		out = append(out, kv{key, v})
	}
	return out, nil
}

// entry is one manifest entry: its exact bytes and the fields palletize reads.
type entry struct {
	raw      json.RawMessage
	platform string
	sha      string
	size     int64
	label    string
	at       *placement // nil when the entry carries none
	newAt    *placement // the placement this run gives it
}

type placement struct {
	pallet string
	offset uint64
}

type label struct {
	name    string
	body    []kv
	entries []*entry // the entries value, in order
}

type manifest struct {
	top    []kv
	files  map[string]uint64 // pallets.files, nil when the manifest has no pallets key
	labels []*label
}

// framedText checks a frame against its pinned sha256 and returns the text it frames.
func framedText(frame []byte, pinned string) ([]byte, error) {
	if got := sha256Hex(frame); got != pinned {
		return nil, fmt.Errorf("the manifest frame has sha256 %s, not the pinned sha256 %s: refused before it is read", got, pinned)
	}
	dec, err := zstd.NewReader(nil)
	if err != nil {
		return nil, err
	}
	defer dec.Close()
	text, err := dec.DecodeAll(frame, nil)
	if err != nil {
		return nil, fmt.Errorf("the manifest frame does not decode: %w", err)
	}
	return text, nil
}

func sha256Hex(b []byte) string {
	s := sha256.Sum256(b)
	return hex.EncodeToString(s[:])
}

// parseManifest reads the manifest. A top-level key it does not know is refused (nothing is dropped), a pallets object of another
// format or version is refused, and so is an entry with one of `pallet` and `pallet_offset` and not the other.
func parseManifest(text []byte) (*manifest, error) {
	top, err := members(text)
	if err != nil {
		return nil, fmt.Errorf("manifest: %w", err)
	}
	m := &manifest{top: top}
	for _, k := range top {
		switch k.key {
		case keySchema, keySchemaVer, keyEmpty:
		case keyPallets:
			if m.files, err = parsePallets(k.val); err != nil {
				return nil, err
			}
		case keyLabels:
			if m.labels, err = parseLabels(k.val); err != nil {
				return nil, err
			}
		default:
			return nil, fmt.Errorf("manifest: top-level key %q is not one cargo-palletize knows, so it is refused rather than dropped", k.key)
		}
	}
	return m, nil
}

func parsePallets(raw []byte) (map[string]uint64, error) {
	var doc struct {
		Format  string `json:"format"`
		Version int    `json:"version"`
		Files   map[string]struct {
			Size uint64 `json:"size"`
		} `json:"files"`
	}
	d := json.NewDecoder(bytes.NewReader(raw))
	d.DisallowUnknownFields()
	if err := d.Decode(&doc); err != nil {
		return nil, fmt.Errorf("pallets: %w", err)
	}
	if doc.Format != palletsFormat || doc.Version != palletsVersion {
		return nil, fmt.Errorf("pallets: format %q version %d, want %q version %d: refused rather than dropped", doc.Format, doc.Version, palletsFormat, palletsVersion)
	}
	files := make(map[string]uint64, len(doc.Files))
	for sha, f := range doc.Files {
		if !hexSha.MatchString(sha) || f.Size == 0 {
			return nil, fmt.Errorf("pallets: file %q with size %d is not a sha256 and a size above 0", sha, f.Size)
		}
		files[sha] = f.Size
	}
	return files, nil
}

func parseLabels(raw []byte) ([]*label, error) {
	named, err := members(raw)
	if err != nil {
		return nil, fmt.Errorf("labels: %w", err)
	}
	var out []*label
	for _, n := range named {
		body, err := members(n.val)
		if err != nil {
			return nil, fmt.Errorf("label %s: %w", n.key, err)
		}
		l := &label{name: n.key, body: body}
		for _, k := range body {
			if k.key != keyEntries {
				continue
			}
			var raws []json.RawMessage
			if err := json.Unmarshal(k.val, &raws); err != nil {
				return nil, fmt.Errorf("label %s: entries: %w", n.key, err)
			}
			for _, r := range raws {
				e, err := parseEntry(r, n.key)
				if err != nil {
					return nil, err
				}
				l.entries = append(l.entries, e)
			}
		}
		out = append(out, l)
	}
	return out, nil
}

func parseEntry(raw json.RawMessage, labelName string) (*entry, error) {
	var f struct {
		Platform string  `json:"platform"`
		SHA256   string  `json:"sha256"`
		Size     int64   `json:"size"`
		Pallet   *string `json:"pallet"`
		Offset   *uint64 `json:"pallet_offset"`
	}
	if err := json.Unmarshal(raw, &f); err != nil {
		return nil, fmt.Errorf("label %s: entry: %w", labelName, err)
	}
	if !hexSha.MatchString(f.SHA256) {
		return nil, fmt.Errorf("label %s: entry sha256 %q is not %d lower-case hex characters", labelName, f.SHA256, sha256HexLen)
	}
	e := &entry{raw: raw, platform: f.Platform, sha: f.SHA256, size: f.Size, label: labelName}
	if (f.Pallet == nil) != (f.Offset == nil) {
		return nil, fmt.Errorf("label %s: entry %s has only one of pallet and pallet_offset", labelName, f.SHA256)
	}
	if f.Pallet != nil {
		e.at = &placement{*f.Pallet, *f.Offset}
	}
	return e, nil
}

// object is one object to lay out.
type object struct {
	sha  string
	size int64
}

// plannedPallet is a pallet to write: its objects in order.
type plannedPallet struct {
	objects []object
}

func palletize(o options) (*summary, error) {
	frame, err := os.ReadFile(o.manifest)
	if err != nil {
		return nil, err
	}
	text, err := framedText(frame, o.manifestSha)
	if err != nil {
		return nil, err
	}
	m, err := parseManifest(text)
	if err != nil {
		return nil, err
	}
	placed, err := knownObjects(m)
	if err != nil {
		return nil, err
	}
	objs := objectsToPlace(m, o, placed)
	pallets := cut(objs, o)
	outManifest := filepath.Join(o.out, manifestName)
	if _, err := os.Stat(outManifest); err == nil {
		return nil, fmt.Errorf("%s exists: it is never replaced", outManifest)
	}
	if err := verifyBlobs(o.blobs, pallets); err != nil {
		return nil, err
	}
	bdir := filepath.Join(o.out, "blobs", "sha256")
	if err := os.MkdirAll(bdir, dirPerm); err != nil {
		return nil, err
	}
	res := &summary{}
	files := map[string]uint64{}
	for sha, size := range m.files {
		files[sha] = size
	}
	for _, p := range pallets {
		sha, size, offsets, err := writePallet(bdir, o.blobs, p)
		if err != nil {
			return nil, err
		}
		files[sha] = uint64(size)
		res.Pallets++
		res.Bytes += size
		res.PalletSha256 = append(res.PalletSha256, sha)
		for i, ob := range p.objects {
			placed[ob.sha] = placement{sha, offsets[i]}
			if err := copyBlob(o.blobs, bdir, ob.sha); err != nil {
				return nil, err
			}
			res.Objects++
		}
	}
	giveKeys(m, o, placed)
	out, err := encode(m, files)
	if err != nil {
		return nil, err
	}
	outFrame, err := encodeFrame(out)
	if err != nil {
		return nil, err
	}
	if err := writeOnce(outManifest, outFrame); err != nil {
		return nil, err
	}
	res.ManifestSha256 = sha256Hex(outFrame)
	res.ManifestBytes = len(outFrame)
	return res, nil
}

// knownObjects builds the placement of each object sha256 from the entries that carry one (two different placements of one
// sha256 are refused). Entries of one sha256 that state two sizes are refused too.
func knownObjects(m *manifest) (map[string]placement, error) {
	placed := map[string]placement{}
	sizes := map[string]int64{}
	for _, l := range m.labels {
		for _, e := range l.entries {
			if prev, ok := sizes[e.sha]; ok && prev != e.size {
				return nil, fmt.Errorf("object %s is listed with size %d and with size %d", e.sha, prev, e.size)
			}
			sizes[e.sha] = e.size
			if e.at == nil {
				continue
			}
			if prev, ok := placed[e.sha]; ok && prev != *e.at {
				return nil, fmt.Errorf("object %s is placed on pallet %s at %d and on pallet %s at %d: one object lives on one pallet", e.sha, prev.pallet, prev.offset, e.at.pallet, e.at.offset)
			}
			placed[e.sha] = *e.at
		}
	}
	return placed, nil
}

// group is the objects of one (platform, label), or of one platform, in document order.
type group struct {
	key     string
	objects []object
}

// objectsToPlace returns the distinct objects no entry places, grouped, each in the group of the first entry that names it. With
// -platform only that platform's entries are read.
func objectsToPlace(m *manifest, o options, placed map[string]placement) []group {
	var groups []*group
	byKey := map[string]*group{}
	seen := map[string]bool{}
	for _, l := range m.labels {
		for _, e := range l.entries {
			if (o.platform != "" && e.platform != o.platform) || seen[e.sha] {
				continue
			}
			if _, ok := placed[e.sha]; ok {
				continue
			}
			seen[e.sha] = true
			key := e.platform
			if o.group == groupLabel {
				key = e.platform + "\x00" + e.label
			}
			g := byKey[key]
			if g == nil {
				g = &group{key: key}
				byKey[key] = g
				groups = append(groups, g)
			}
			g.objects = append(g.objects, object{e.sha, e.size})
		}
	}
	out := make([]group, len(groups))
	for i, g := range groups {
		out[i] = *g
	}
	return out
}

// cut turns each group into pallets: objects are appended until the next would pass the cap, and an object larger than the cap
// is a pallet alone.
func cut(groups []group, o options) []plannedPallet {
	var out []plannedPallet
	for _, g := range groups {
		var cur plannedPallet
		var curBytes int64
		for _, ob := range g.objects {
			if len(cur.objects) > 0 && curBytes+ob.size > o.maxPallet {
				out = append(out, cur)
				cur, curBytes = plannedPallet{}, 0
			}
			cur.objects = append(cur.objects, ob)
			curBytes += ob.size
		}
		if len(cur.objects) > 0 {
			out = append(out, cur)
		}
	}
	return out
}

func blobPath(blobs, sha string) string { return filepath.Join(blobs, "blobs", "sha256", sha) }

// verifyBlobs reads every object to place, and refuses one that is missing, does not hash to its name or has another size than
// its entry states. Nothing is written until every object has passed.
func verifyBlobs(blobs string, pallets []plannedPallet) error {
	for _, p := range pallets {
		for _, ob := range p.objects {
			f, err := os.Open(blobPath(blobs, ob.sha))
			if err != nil {
				return fmt.Errorf("blob %s: %w", ob.sha, err)
			}
			h := sha256.New()
			n, err := io.Copy(h, f)
			f.Close()
			if err != nil {
				return fmt.Errorf("blob %s: %w", ob.sha, err)
			}
			if got := hex.EncodeToString(h.Sum(nil)); got != ob.sha {
				return fmt.Errorf("blob %s holds bytes that hash to %s", ob.sha, got)
			}
			if n != ob.size {
				return fmt.Errorf("blob %s is %d bytes, but its entry states size %d", ob.sha, n, ob.size)
			}
		}
	}
	return nil
}

// writePallet writes the objects end to end to a temporary file in dir, hashes the file and renames it to its sha256. It returns
// the pallet's sha256, its size and the offset of each object.
func writePallet(dir, blobs string, p plannedPallet) (string, int64, []uint64, error) {
	tmp, err := os.CreateTemp(dir, tmpPrefix+"*")
	if err != nil {
		return "", 0, nil, err
	}
	name := tmp.Name()
	fail := func(err error) (string, int64, []uint64, error) {
		tmp.Close()
		os.Remove(name)
		return "", 0, nil, err
	}
	h := sha256.New()
	var pos int64
	var offsets []uint64
	for _, ob := range p.objects {
		src, err := os.Open(blobPath(blobs, ob.sha))
		if err != nil {
			return fail(fmt.Errorf("blob %s: %w", ob.sha, err))
		}
		oh := sha256.New()
		n, err := io.Copy(io.MultiWriter(tmp, h, oh), src)
		src.Close()
		if err != nil {
			return fail(err)
		}
		if got := hex.EncodeToString(oh.Sum(nil)); got != ob.sha {
			return fail(fmt.Errorf("blob %s changed while it was read: it hashed to %s", ob.sha, got))
		}
		offsets = append(offsets, uint64(pos))
		pos += n
	}
	if err := tmp.Close(); err != nil {
		os.Remove(name)
		return "", 0, nil, err
	}
	if err := os.Chmod(name, filePerm); err != nil {
		os.Remove(name)
		return "", 0, nil, err
	}
	sha := hex.EncodeToString(h.Sum(nil))
	if err := os.Rename(name, filepath.Join(dir, sha)); err != nil {
		os.Remove(name)
		return "", 0, nil, err
	}
	return sha, pos, offsets, nil
}

// copyBlob copies the object's blob into the output beside the pallets, through a temporary file renamed to its name.
func copyBlob(blobs, dir, sha string) error {
	src, err := os.Open(blobPath(blobs, sha))
	if err != nil {
		return fmt.Errorf("blob %s: %w", sha, err)
	}
	defer src.Close()
	tmp, err := os.CreateTemp(dir, tmpPrefix+"*")
	if err != nil {
		return err
	}
	if _, err := io.Copy(tmp, src); err != nil {
		tmp.Close()
		os.Remove(tmp.Name())
		return err
	}
	if err := tmp.Close(); err != nil {
		os.Remove(tmp.Name())
		return err
	}
	if err := os.Chmod(tmp.Name(), filePerm); err != nil {
		os.Remove(tmp.Name())
		return err
	}
	return os.Rename(tmp.Name(), filepath.Join(dir, sha))
}

// giveKeys sets, on each entry of the run's platform whose object is placed and that has no placement keys, the placement of its
// object. An entry that already carries keys is not touched.
func giveKeys(m *manifest, o options, placed map[string]placement) {
	for _, l := range m.labels {
		for _, e := range l.entries {
			if e.at != nil || (o.platform != "" && e.platform != o.platform) {
				continue
			}
			if at, ok := placed[e.sha]; ok {
				e.newAt = &at
			}
		}
	}
}

// withKeys is the entry's exact bytes with the two placement keys appended.
func (e *entry) withKeys() (json.RawMessage, error) {
	if e.newAt == nil {
		return e.raw, nil
	}
	raw := bytes.TrimRight(e.raw, " \t\r\n")
	if len(raw) == 0 || raw[len(raw)-1] != '}' {
		return nil, fmt.Errorf("entry %s is not a JSON object", e.sha)
	}
	var b bytes.Buffer
	b.Write(raw[:len(raw)-1])
	fmt.Fprintf(&b, `,"pallet":"%s","pallet_offset":%d}`, e.newAt.pallet, e.newAt.offset)
	return b.Bytes(), nil
}

// encode writes the manifest: its members in their order, `pallets` after schema_version (in place when it was there), and each
// label as it was with its entries replaced.
func encode(m *manifest, files map[string]uint64) ([]byte, error) {
	var b bytes.Buffer
	b.WriteByte('{')
	first := true
	put := func(key string, val []byte) error {
		if !first {
			b.WriteByte(',')
		}
		first = false
		k, err := json.Marshal(key)
		if err != nil {
			return err
		}
		b.Write(k)
		b.WriteByte(':')
		b.Write(val)
		return nil
	}
	for _, k := range m.top {
		val := []byte(k.val)
		switch k.key {
		case keyPallets:
			val = encodePallets(files)
		case keyLabels:
			enc, err := encodeLabels(m)
			if err != nil {
				return nil, err
			}
			val = enc
		}
		if err := put(k.key, val); err != nil {
			return nil, err
		}
		if k.key == keySchemaVer && m.files == nil && len(files) > 0 {
			if err := put(keyPallets, encodePallets(files)); err != nil {
				return nil, err
			}
		}
	}
	b.WriteByte('}')
	if !json.Valid(b.Bytes()) {
		return nil, errors.New("the output manifest is not valid JSON")
	}
	return b.Bytes(), nil
}

func encodeLabels(m *manifest) ([]byte, error) {
	var b bytes.Buffer
	b.WriteByte('{')
	for i, l := range m.labels {
		if i > 0 {
			b.WriteByte(',')
		}
		name, err := json.Marshal(l.name)
		if err != nil {
			return nil, err
		}
		b.Write(name)
		b.WriteString(":{")
		for j, k := range l.body {
			if j > 0 {
				b.WriteByte(',')
			}
			key, err := json.Marshal(k.key)
			if err != nil {
				return nil, err
			}
			b.Write(key)
			b.WriteByte(':')
			if k.key != keyEntries {
				b.Write(k.val)
				continue
			}
			raws := make([]json.RawMessage, 0, len(l.entries))
			for _, e := range l.entries {
				raw, err := e.withKeys()
				if err != nil {
					return nil, err
				}
				raws = append(raws, raw)
			}
			enc, err := json.Marshal(raws)
			if err != nil {
				return nil, err
			}
			b.Write(enc)
		}
		b.WriteByte('}')
	}
	b.WriteByte('}')
	return b.Bytes(), nil
}

// encodePallets writes the pallets object, the files in sha256 order.
func encodePallets(files map[string]uint64) []byte {
	shas := make([]string, 0, len(files))
	for sha := range files {
		shas = append(shas, sha)
	}
	sort.Strings(shas)
	var b bytes.Buffer
	fmt.Fprintf(&b, `{"format":"%s","version":%d,"files":{`, palletsFormat, palletsVersion)
	for i, sha := range shas {
		if i > 0 {
			b.WriteByte(',')
		}
		fmt.Fprintf(&b, `"%s":{"size":%d}`, sha, files[sha])
	}
	b.WriteString("}}")
	return b.Bytes()
}

// writeOnce creates the file and refuses to replace one that exists.
func writeOnce(path string, data []byte) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, filePerm)
	if err != nil {
		return fmt.Errorf("%s: %w", path, err)
	}
	if _, err := f.Write(data); err != nil {
		f.Close()
		return err
	}
	return f.Close()
}

// encodeFrame is the manifest as one zstd frame whose header states the content size (the form cargo-merge writes).
func encodeFrame(text []byte) ([]byte, error) {
	window := max(uint64(1)<<bits.Len64(uint64(max(len(text), 1))-1), zstd.MinWindowSize)
	enc, err := zstd.NewWriter(nil, zstd.WithEncoderLevel(zstd.SpeedBestCompression), zstd.WithWindowSize(int(window)),
		zstd.WithEncoderCRC(false), zstd.WithSingleSegment(true))
	if err != nil {
		return nil, err
	}
	defer enc.Close()
	return enc.EncodeAll(text, nil), nil
}
