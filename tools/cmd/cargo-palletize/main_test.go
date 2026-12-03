package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"log/slog"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"

	"github.com/klauspost/compress/zstd"
)

const (
	platPC       = "windows-x86_64"
	platQuest    = "android-arm64"
	testDirPerm  = 0o755
	testFilePerm = 0o644
	bodyBase     = 300
	// entryBytes is the decompressed size every test entry states; the tool never reads it.
	entryBytes  = 1024
	testExitOK  = 0
	testExitBad = 1
	exitUsage2  = 2
	hexLen      = 64
)

func quiet() *slog.Logger { return slog.New(slog.NewJSONHandler(io.Discard, nil)) }

func shaOf(b []byte) string {
	s := sha256.Sum256(b)
	return hex.EncodeToString(s[:])
}

// frameOf is a zstd frame of a body made of n repeats of seed, so each test object has its own size and bytes.
func frameOf(t *testing.T, seed string, n int) []byte {
	t.Helper()
	enc, err := zstd.NewWriter(nil)
	if err != nil {
		t.Fatal(err)
	}
	defer enc.Close()
	return enc.EncodeAll([]byte(strings.Repeat(seed, n)), nil)
}

// testBlob is one test blob: its frame, its sha256 and the entry that names it.
type testBlob struct {
	frame []byte
	sha   string
}

func newObject(t *testing.T, seed string, n int) testBlob {
	t.Helper()
	f := frameOf(t, seed, n)
	return testBlob{frame: f, sha: shaOf(f)}
}

// entry is the JSON of one manifest entry for the object, with extra keys appended (", \"pallet\": ...").
func (o testBlob) entry(platform, name, extra string) string {
	return fmt.Sprintf(`{"platform":"%s","type":"0x4a4c32c49300b8a0","name":"%s","format":"zstd-frame","sha256":"%s","size":%d,"bytes":%d,"align":16%s}`,
		platform, name, o.sha, len(o.frame), entryBytes, extra)
}

// labelSpec is one label of a test manifest.
type labelSpec struct {
	name    string
	entries []string
}

func manifestText(pallets string, labels ...labelSpec) string {
	var b strings.Builder
	b.WriteString(`{"schema":"nevr-cargo-manifest","schema_version":1,`)
	if pallets != "" {
		b.WriteString(`"pallets":` + pallets + `,`)
	}
	b.WriteString(`"labels":{`)
	for i, l := range labels {
		if i > 0 {
			b.WriteByte(',')
		}
		fmt.Fprintf(&b, `"%s":{"entries":[%s],"scripts":[]}`, l.name, strings.Join(l.entries, ","))
	}
	b.WriteString(`},"empty":[]}`)
	return b.String()
}

// rig is one run: a manifest file, a blobs folder and an output folder.
type rig struct {
	t        *testing.T
	manifest string
	sha      string
	blobs    string
	out      string
}

func newRig(t *testing.T, text string, objs ...testBlob) *rig {
	t.Helper()
	dir := t.TempDir()
	r := &rig{t: t, blobs: filepath.Join(dir, "blobs-in"), out: filepath.Join(dir, "out")}
	if err := os.MkdirAll(filepath.Join(r.blobs, "blobs", "sha256"), testDirPerm); err != nil {
		t.Fatal(err)
	}
	for _, o := range objs {
		if err := os.WriteFile(filepath.Join(r.blobs, "blobs", "sha256", o.sha), o.frame, testFilePerm); err != nil {
			t.Fatal(err)
		}
	}
	enc, err := zstd.NewWriter(nil)
	if err != nil {
		t.Fatal(err)
	}
	defer enc.Close()
	frame := enc.EncodeAll([]byte(text), nil)
	r.manifest = filepath.Join(dir, "manifest-in.json.zst")
	if err := os.WriteFile(r.manifest, frame, testFilePerm); err != nil {
		t.Fatal(err)
	}
	r.sha = shaOf(frame)
	return r
}

// result is what one run gave.
type result struct {
	code   int
	stdout string
	stderr string
}

func (r *rig) run(extra ...string) result {
	r.t.Helper()
	args := append([]string{"-manifest", r.manifest, "-manifest-sha256", r.sha, "-blobs", r.blobs, "-out", r.out}, extra...)
	var so, se bytes.Buffer
	code := run(args, &so, &se, quiet())
	return result{code, so.String(), se.String()}
}

// summaryLine is the one JSON line the tool prints.
type summaryLine struct {
	ManifestSha256 string   `json:"manifest_sha256"`
	Pallets        int      `json:"pallets"`
	Objects        int      `json:"objects"`
	Bytes          int64    `json:"bytes"`
	PalletSha256   []string `json:"pallet_sha256"`
}

func (r *rig) ok(extra ...string) (summaryLine, map[string]any) {
	r.t.Helper()
	res := r.run(extra...)
	if res.code != testExitOK {
		r.t.Fatalf("exit %d, stderr:\n%s", res.code, res.stderr)
	}
	var s summaryLine
	if err := json.Unmarshal([]byte(strings.TrimSpace(res.stdout)), &s); err != nil {
		r.t.Fatalf("stdout is not one JSON line: %q: %v", res.stdout, err)
	}
	frame, err := os.ReadFile(filepath.Join(r.out, "manifest.json.zst"))
	if err != nil {
		r.t.Fatal(err)
	}
	if got := shaOf(frame); got != s.ManifestSha256 {
		r.t.Errorf("printed manifest sha256 %s, the file hashes to %s", s.ManifestSha256, got)
	}
	return s, r.decode(frame)
}

func (r *rig) decode(frame []byte) map[string]any {
	r.t.Helper()
	dec, err := zstd.NewReader(nil)
	if err != nil {
		r.t.Fatal(err)
	}
	defer dec.Close()
	text, err := dec.DecodeAll(frame, nil)
	if err != nil {
		r.t.Fatal(err)
	}
	var doc map[string]any
	if err := json.Unmarshal(text, &doc); err != nil {
		r.t.Fatal(err)
	}
	return doc
}

// placed is one entry of the output with the pallet it was given.
type placed struct {
	label, platform, name, sha string
	pallet                     string
	offset                     int
	hasPallet                  bool
	size                       int
}

func entriesOf(t *testing.T, doc map[string]any) []placed {
	t.Helper()
	var out []placed
	labels := doc["labels"].(map[string]any)
	for name, v := range labels {
		for _, e := range v.(map[string]any)["entries"].([]any) {
			m := e.(map[string]any)
			p := placed{label: name, platform: m["platform"].(string), name: m["name"].(string), sha: m["sha256"].(string), size: int(m["size"].(float64))}
			if pl, ok := m["pallet"]; ok {
				p.pallet = pl.(string)
				p.offset = int(m["pallet_offset"].(float64))
				p.hasPallet = true
			}
			out = append(out, p)
		}
	}
	return out
}

func palletFiles(doc map[string]any) map[string]int {
	out := map[string]int{}
	p, ok := doc["pallets"].(map[string]any)
	if !ok {
		return out
	}
	for sha, v := range p["files"].(map[string]any) {
		out[sha] = int(v.(map[string]any)["size"].(float64))
	}
	return out
}

func (r *rig) palletBytes(sha string) []byte {
	r.t.Helper()
	b, err := os.ReadFile(filepath.Join(r.out, "blobs", "sha256", sha))
	if err != nil {
		r.t.Fatal(err)
	}
	return b
}

func (r *rig) outFiles() []string {
	var names []string
	ents, err := os.ReadDir(filepath.Join(r.out, "blobs", "sha256"))
	if err != nil {
		return nil
	}
	for _, e := range ents {
		names = append(names, e.Name())
	}
	return names
}

func (r *rig) outputIsEmpty() bool {
	ents, err := os.ReadDir(r.out)
	return err != nil || (len(ents) == 0) || (len(ents) == 1 && ents[0].Name() == "blobs" && len(r.outFiles()) == 0)
}

// fixture is two PC labels of two objects and one object, and one Quest label.
type fixture struct {
	a1, a2, b1, q1 testBlob
	text           string
}

func newFixture(t *testing.T) fixture {
	t.Helper()
	f := fixture{
		a1: newObject(t, "a1", bodyBase),
		a2: newObject(t, "a2-extra", bodyBase*2),
		b1: newObject(t, "b1", bodyBase*3),
		q1: newObject(t, "q1", bodyBase*4),
	}
	f.text = manifestText("",
		labelSpec{"label_a", []string{f.a1.entry(platPC, "0x01", ""), f.a2.entry(platPC, "0x02", ""), f.q1.entry(platQuest, "0x03", "")}},
		labelSpec{"label_b", []string{f.b1.entry(platPC, "0x04", "")}})
	return f
}

func (f fixture) all() []testBlob { return []testBlob{f.a1, f.a2, f.b1, f.q1} }

// checkReader holds the output to the C++ reader's rules (docs/design/pallets.md section 1): every placement names a pallet the
// output lists, ends inside it, no two objects of a pallet overlap, and the bytes at the offset are the object's blob.
func checkReader(t *testing.T, r *rig, doc map[string]any, blobs map[string][]byte) {
	t.Helper()
	files := palletFiles(doc)
	type span struct{ from, to int }
	spans := map[string][]span{}
	for _, e := range entriesOf(t, doc) {
		if !e.hasPallet {
			continue
		}
		size, ok := files[e.pallet]
		if !ok {
			t.Errorf("entry %s names pallet %s, which pallets.files does not list", e.name, e.pallet)
			continue
		}
		if e.offset+e.size > size {
			t.Errorf("entry %s ends at %d, past its pallet's size %d", e.name, e.offset+e.size, size)
			continue
		}
		pallet := r.palletBytes(e.pallet)
		if len(pallet) != size || shaOf(pallet) != e.pallet {
			t.Errorf("pallet %s: the file is %d bytes and hashes to %s", e.pallet, len(pallet), shaOf(pallet))
		}
		if want, have := blobs[e.sha], pallet[e.offset:e.offset+e.size]; !bytes.Equal(want, have) {
			t.Errorf("entry %s: the bytes at offset %d are not the blob of %s", e.name, e.offset, e.sha)
		}
		for _, s := range spans[e.pallet] {
			if e.offset < s.to && s.from < e.offset+e.size && !(s.from == e.offset && s.to == e.offset+e.size) {
				t.Errorf("entry %s overlaps another object of pallet %s", e.name, e.pallet)
			}
		}
		spans[e.pallet] = append(spans[e.pallet], span{e.offset, e.offset + e.size})
	}
}

func blobMap(objs ...testBlob) map[string][]byte {
	m := map[string][]byte{}
	for _, o := range objs {
		m[o.sha] = o.frame
	}
	return m
}

func TestPalletBytesAtEachOffsetAreTheBlobAndTheNameIsTheSha(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, doc := r.ok()
	checkReader(t, r, doc, blobMap(f.all()...))
	if len(palletFiles(doc)) != s.Pallets || s.Pallets == 0 {
		t.Errorf("summary says %d pallets, the manifest lists %d", s.Pallets, len(palletFiles(doc)))
	}
	for _, e := range entriesOf(t, doc) {
		if !e.hasPallet {
			t.Errorf("entry %s was not placed", e.name)
		}
	}
	if s.Objects != len(f.all()) {
		t.Errorf("objects = %d, want %d", s.Objects, len(f.all()))
	}
	var total int64
	for _, o := range f.all() {
		total += int64(len(o.frame))
	}
	if s.Bytes != total {
		t.Errorf("bytes = %d, want the sum of the placed objects' frames %d", s.Bytes, total)
	}
}

func TestAPalletIsWrittenAtTheBlobMode(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, doc := r.ok()
	if s.Pallets == 0 {
		t.Fatal("no pallet was written")
	}
	for sha := range palletFiles(doc) {
		info, err := os.Stat(filepath.Join(r.out, "blobs", "sha256", sha))
		if err != nil {
			t.Fatal(err)
		}
		if got := info.Mode().Perm(); got != filePerm {
			t.Errorf("pallet %s has mode %o, want the blob mode %o", sha, got, filePerm)
		}
	}
}

func TestOutputKeepsEveryOtherByteOfEachEntryAndOfTheDocument(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	_, doc := r.ok()
	var want map[string]any
	if err := json.Unmarshal([]byte(f.text), &want); err != nil {
		t.Fatal(err)
	}
	labels := doc["labels"].(map[string]any)
	for name, v := range labels {
		body := v.(map[string]any)
		for _, e := range body["entries"].([]any) {
			m := e.(map[string]any)
			delete(m, "pallet")
			delete(m, "pallet_offset")
		}
		if !reflect.DeepEqual(body, want["labels"].(map[string]any)[name]) {
			t.Errorf("label %s changed beyond the pallet keys", name)
		}
	}
	if !reflect.DeepEqual(doc["empty"], want["empty"]) || doc["schema"] != want["schema"] {
		t.Error("a top-level key changed")
	}
}

func TestGroupsByPlatformAndLabel(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, doc := r.ok()
	const wantPallets = 3 // (PC, label_a), (Quest, label_a), (PC, label_b)
	if s.Pallets != wantPallets {
		t.Fatalf("pallets = %d, want %d: one per (platform, label)", s.Pallets, wantPallets)
	}
	groups := map[string]map[string]bool{}
	for _, e := range entriesOf(t, doc) {
		if groups[e.pallet] == nil {
			groups[e.pallet] = map[string]bool{}
		}
		groups[e.pallet][e.platform+"/"+e.label] = true
	}
	for pallet, g := range groups {
		if len(g) != 1 {
			t.Errorf("pallet %s mixes groups %v", pallet, g)
		}
	}
}

func TestGroupPlatformCutsByTheCapOnly(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, doc := r.ok("-group", "platform")
	const wantPallets = 2 // PC (both labels) and Quest
	if s.Pallets != wantPallets {
		t.Fatalf("-group platform gave %d pallets, want %d (one per platform)", s.Pallets, wantPallets)
	}
	pc := map[string]bool{}
	for _, e := range entriesOf(t, doc) {
		if e.platform == platPC {
			pc[e.pallet] = true
		}
	}
	if len(pc) != 1 {
		t.Errorf("the PC objects of two labels are on %d pallets, want 1", len(pc))
	}
	checkReader(t, r, doc, blobMap(f.all()...))
}

func TestPlatformFlagPlacesOnlyThatPlatformAndGroupPlatformMakesOnePallet(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, doc := r.ok("-platform", platPC, "-group", "platform")
	if s.Pallets != 1 {
		t.Fatalf("-platform %s -group platform gave %d pallets, want exactly 1", platPC, s.Pallets)
	}
	for _, e := range entriesOf(t, doc) {
		if (e.platform == platPC) != e.hasPallet {
			t.Errorf("entry %s of %s: placed = %v", e.name, e.platform, e.hasPallet)
		}
	}
	if s.Objects != 3 {
		t.Errorf("objects = %d, want the 3 PC objects", s.Objects)
	}
	for _, name := range r.outFiles() {
		if name == f.q1.sha {
			t.Error("the Quest blob was copied although only PC was placed")
		}
	}
	checkReader(t, r, doc, blobMap(f.all()...))
}

func TestPlatformFlagLeavesAnotherPlatformsObjectsOutOfTheBlobsRequirement(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.a1, f.a2, f.b1) // no Quest blob in -blobs
	if res := r.run("-platform", platPC); res.code != testExitOK {
		t.Fatalf("a Quest blob that is not placed was required: exit %d\n%s", res.code, res.stderr)
	}
}

func TestUnknownGroupIsRefusedAndNothingIsWritten(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	res := r.run("-group", "size")
	if res.code != exitUsage2 || !strings.Contains(res.stderr, "-group") {
		t.Errorf("exit %d, stderr %q: want a refusal that names -group", res.code, res.stderr)
	}
	if !r.outputIsEmpty() {
		t.Error("something was written")
	}
}

func TestCapCutsPalletsAndALargerObjectIsAlone(t *testing.T) {
	t.Parallel()
	// Three objects whose frames have one size, so the cap can be exactly two of them.
	x1, x2, x3 := newObject(t, "x1", bodyBase), newObject(t, "x2", bodyBase), newObject(t, "x3", bodyBase)
	if len(x1.frame) != len(x2.frame) || len(x2.frame) != len(x3.frame) {
		t.Fatalf("the three test frames differ in size: %d %d %d", len(x1.frame), len(x2.frame), len(x3.frame))
	}
	text := manifestText("", labelSpec{"label_a", []string{x1.entry(platPC, "0x01", ""), x2.entry(platPC, "0x02", ""), x3.entry(platPC, "0x04", "")}})
	r := newRig(t, text, x1, x2, x3)
	// An object that makes a pallet exactly the cap stays; the next one starts a new pallet.
	limit := len(x1.frame) + len(x2.frame)
	s, doc := r.ok("-max-pallet-bytes", fmt.Sprint(limit))
	if s.Pallets != 2 {
		t.Fatalf("pallets = %d, want 2 (two objects fill the cap exactly, the third starts another)", s.Pallets)
	}
	for sha, size := range palletFiles(doc) {
		if size > limit {
			t.Errorf("pallet %s is %d bytes, over the cap %d", sha, size, limit)
		}
	}
	// A cap below every object: each object is a pallet of its own, however large.
	r2 := newRig(t, text, x1, x2, x3)
	s2, _ := r2.ok("-max-pallet-bytes", "1")
	if s2.Pallets != 3 {
		t.Errorf("an object over the cap: pallets = %d, want 3 (one each)", s2.Pallets)
	}
}

func TestEntriesAlreadyOnAPalletAreUntouchedAndTheirPalletIsKept(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	const oldPallet = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
	const oldSize = 5000
	placedEntry := f.a1.entry(platPC, "0x01", fmt.Sprintf(`,"pallet":"%s","pallet_offset":7`, oldPallet))
	pallets := fmt.Sprintf(`{"format":"nevr-pallet","version":1,"files":{"%s":{"size":%d}}}`, oldPallet, oldSize)
	text := manifestText(pallets, labelSpec{"label_a", []string{placedEntry, f.b1.entry(platPC, "0x04", "")}})
	r := newRig(t, text, f.b1) // a1's blob is not in -blobs: it is on a pallet already
	s, doc := r.ok()
	if s.Pallets != 1 || s.Objects != 1 {
		t.Errorf("pallets = %d objects = %d, want 1 and 1 (only b1 is new)", s.Pallets, s.Objects)
	}
	files := palletFiles(doc)
	if files[oldPallet] != oldSize || len(files) != 2 {
		t.Errorf("pallets.files = %v, want the old pallet kept and one new", files)
	}
	for _, e := range entriesOf(t, doc) {
		if e.sha == f.a1.sha && (e.pallet != oldPallet || e.offset != 7) {
			t.Errorf("an already placed entry moved to %s at %d", e.pallet, e.offset)
		}
	}
}

func TestAnUnplacedEntryOfAPlacedShaGetsThatPlacementAndNoNewPallet(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	const oldPallet = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
	pallets := fmt.Sprintf(`{"format":"nevr-pallet","version":1,"files":{"%s":{"size":5000}}}`, oldPallet)
	text := manifestText(pallets, labelSpec{"label_a", []string{
		f.a1.entry(platPC, "0x01", fmt.Sprintf(`,"pallet":"%s","pallet_offset":7`, oldPallet)),
		f.a1.entry(platPC, "0x99", ""), // the same frame under a second name
	}})
	r := newRig(t, text)
	s, doc := r.ok()
	if s.Pallets != 0 || s.Objects != 0 {
		t.Errorf("pallets = %d objects = %d, want none: the object is already placed", s.Pallets, s.Objects)
	}
	for _, e := range entriesOf(t, doc) {
		if !e.hasPallet || e.pallet != oldPallet || e.offset != 7 {
			t.Errorf("entry %s: pallet %q offset %d, want the existing placement", e.name, e.pallet, e.offset)
		}
	}
}

func TestOneObjectUnderTwoNamesIsLaidOutOnce(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	text := manifestText("", labelSpec{"label_a", []string{f.a1.entry(platPC, "0x01", ""), f.a1.entry(platPC, "0x99", "")}})
	r := newRig(t, text, f.a1)
	s, doc := r.ok()
	if s.Objects != 1 {
		t.Errorf("objects = %d, want 1", s.Objects)
	}
	es := entriesOf(t, doc)
	if len(es) != 2 || es[0].pallet != es[1].pallet || es[0].offset != es[1].offset {
		t.Errorf("the two names do not share one placement: %+v", es)
	}
}

func TestTwoPlacementsOfOneShaAreRefused(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	const palletX = "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
	const palletY = "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd"
	pallets := fmt.Sprintf(`{"format":"nevr-pallet","version":1,"files":{"%s":{"size":5000},"%s":{"size":5000}}}`, palletX, palletY)
	text := manifestText(pallets, labelSpec{"label_a", []string{
		f.a1.entry(platPC, "0x01", fmt.Sprintf(`,"pallet":"%s","pallet_offset":0`, palletX)),
		f.a1.entry(platPC, "0x02", fmt.Sprintf(`,"pallet":"%s","pallet_offset":0`, palletY)),
	}})
	r := newRig(t, text)
	if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, f.a1.sha) {
		t.Errorf("exit %d, stderr %q: want a refusal naming the object", res.code, res.stderr)
	}
	if !r.outputIsEmpty() {
		t.Error("something was written")
	}
}

func TestABlobThatDoesNotHashToItsNameOrHasAnotherSizeIsRefusedAndNothingIsWritten(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	for name, mutate := range map[string]func(r *rig){
		"wrong bytes": func(r *rig) {
			p := filepath.Join(r.blobs, "blobs", "sha256", f.b1.sha)
			bad := append([]byte{}, f.b1.frame...)
			bad[len(bad)-1] ^= 0xff
			if err := os.WriteFile(p, bad, testFilePerm); err != nil {
				t.Fatal(err)
			}
		},
		"missing": func(r *rig) {
			if err := os.Remove(filepath.Join(r.blobs, "blobs", "sha256", f.b1.sha)); err != nil {
				t.Fatal(err)
			}
		},
	} {
		r := newRig(t, f.text, f.all()...)
		mutate(r)
		if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, f.b1.sha) {
			t.Errorf("%s: exit %d, stderr %q: want a refusal naming the blob", name, res.code, res.stderr)
		}
		if !r.outputIsEmpty() {
			t.Errorf("%s: something was written: %v", name, r.outFiles())
		}
	}
	// The blob hashes to its name, but the entry states another size.
	text := manifestText("", labelSpec{"label_a", []string{strings.Replace(f.a1.entry(platPC, "0x01", ""), fmt.Sprintf(`"size":%d`, len(f.a1.frame)), `"size":1`, 1)}})
	r := newRig(t, text, f.a1)
	if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, "size") {
		t.Errorf("a size that is not the entry's: exit %d, stderr %q", res.code, res.stderr)
	}
	if !r.outputIsEmpty() {
		t.Error("a size mismatch left files behind")
	}
}

func TestPlacedBlobsAreCopiedBesideThePallets(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	s, _ := r.ok()
	for _, o := range f.all() {
		got, err := os.ReadFile(filepath.Join(r.out, "blobs", "sha256", o.sha))
		if err != nil || !bytes.Equal(got, o.frame) {
			t.Errorf("blob %s was not copied byte for byte: %v", o.sha, err)
		}
	}
	// A pallet of one object is that object's frame, so it has the object's name: count the names, not the files made.
	names := map[string]bool{}
	for _, o := range f.all() {
		names[o.sha] = true
	}
	for _, sha := range s.PalletSha256 {
		names[sha] = true
	}
	if len(r.outFiles()) != len(names) {
		t.Errorf("%d files under blobs/sha256, want %d (every object and every pallet by name)", len(r.outFiles()), len(names))
	}
}

func TestTheManifestIsRefusedWhenItsPinIsWrongOrTheOutputExists(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	r := newRig(t, f.text, f.all()...)
	r.sha = strings.Repeat("0", hexLen)
	if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, "pinned") {
		t.Errorf("a wrong pin: exit %d, stderr %q", res.code, res.stderr)
	}
	r2 := newRig(t, f.text, f.all()...)
	if err := os.MkdirAll(r2.out, testDirPerm); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(r2.out, "manifest.json.zst"), []byte("keep"), testFilePerm); err != nil {
		t.Fatal(err)
	}
	if res := r2.run(); res.code != testExitBad {
		t.Errorf("an existing output manifest: exit %d, want a refusal", res.code)
	}
	if got, _ := os.ReadFile(filepath.Join(r2.out, "manifest.json.zst")); string(got) != "keep" || len(r2.outFiles()) != 0 {
		t.Errorf("the refusal replaced the manifest or wrote pallets first")
	}
}

func TestAPalletsKeyOfAnotherFormatIsRefused(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	text := manifestText(`{"format":"other","version":1,"files":{}}`, labelSpec{"label_a", []string{f.a1.entry(platPC, "0x01", "")}})
	r := newRig(t, text, f.a1)
	if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, "pallets") {
		t.Errorf("exit %d, stderr %q", res.code, res.stderr)
	}
}

func TestAnEntryWithOnlyOneOfTheTwoPlacementKeysIsRefused(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	text := manifestText("", labelSpec{"label_a", []string{f.a1.entry(platPC, "0x01", `,"pallet_offset":4`)}})
	r := newRig(t, text, f.a1)
	if res := r.run(); res.code != testExitBad || !strings.Contains(res.stderr, "pallet_offset") {
		t.Errorf("exit %d, stderr %q", res.code, res.stderr)
	}
}

func TestMissingFlagsAreAUsageError(t *testing.T) {
	t.Parallel()
	var so, se bytes.Buffer
	if code := run([]string{"-out", "x"}, &so, &se, quiet()); code != exitUsage2 {
		t.Errorf("exit %d, want %d", code, exitUsage2)
	}
}
