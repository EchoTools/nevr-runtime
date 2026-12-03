package main

// P8 (docs/design/pallets.md section 4, ADR 0055): cargo-publish checks every pallet the manifest names before it sends
// anything, counts pallets apart from blobs, and -by-hash-only never touches the live pointer. Every test runs against the
// fake bucket of main_test.go, which records each S3 call; nothing reaches a network.

import (
	"context"
	"encoding/json"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

const (
	// otherPalletSize is added to a pallet's size to give the manifest a size the file does not have.
	otherPalletSize = 7
	// bytesShort is how many bytes the bucket's copy of a pallet lacks.
	bytesShort = 1
	// stagingV2 is a staging prefix of the v2 layout.
	stagingV2 = "v2-staging/20261203-pallets/"
	// absentPalletSha and absentPalletLen are a pallet that only the bucket holds, and its size.
	absentPalletSha = "9999999999999999999999999999999999999999999999999999999999999999"
	absentPalletLen = 4096
)

// palletManifestJSON is a content manifest that names the given pallets (sha256 -> size) and one entry per blob sha.
func palletManifestJSON(t *testing.T, pallets map[string]int, blobs ...string) []byte {
	t.Helper()
	files := map[string]any{}
	for sha, size := range pallets {
		files[sha] = map[string]any{"size": size}
	}
	entries := make([]map[string]any, 0, len(blobs))
	for _, s := range blobs {
		entries = append(entries, map[string]any{"sha256": s, "platform": "windows-x86_64", "type": "0x1", "name": "0x2",
			"format": "zstd-frame", "size": 1, "bytes": 1, "align": 16})
	}
	doc := map[string]any{"schema": "nevr-cargo-manifest", "schema_version": 1,
		"labels": map[string]any{"game": map[string]any{"entries": entries}}, "empty": []any{}}
	if pallets != nil {
		doc["pallets"] = map[string]any{"format": "nevr-pallet", "version": 1, "files": files}
	}
	b, err := json.Marshal(doc)
	if err != nil {
		t.Fatal(err)
	}
	return b
}

// setWithManifest is writeSet with the manifest frame replaced by the given manifest JSON.
func setWithManifest(t *testing.T, bodies [][]byte, manifest []byte) string {
	t.Helper()
	dir, _ := writeSet(t, bodies)
	if err := os.WriteFile(filepath.Join(dir, manifestFrameName), zstdFrame(t, manifest), testFilePerm); err != nil {
		t.Fatal(err)
	}
	return dir
}

func shaAndSize(t *testing.T, body []byte) (string, int) {
	t.Helper()
	f := zstdFrame(t, body)
	return sha256Hex(f), len(f)
}

func hasSeen(f *fakeS3, entry string) bool { return slices.Contains(f.seen, entry) }

func hasPut(f *fakeS3) bool {
	for _, s := range f.seen {
		if strings.HasPrefix(s, "PUT ") {
			return true
		}
	}
	return false
}

// A pallet the manifest names that is neither in the set nor in the bucket refuses the publish before any key is sent.
func TestAPalletInNeitherTheSetNorTheBucketRefusesBeforeAnythingIsSent(t *testing.T) {
	psha, psize := shaAndSize(t, []byte("pallet"))
	manifest := palletManifestJSON(t, map[string]int{psha: psize})
	dir := setWithManifest(t, [][]byte{[]byte("alpha")}, manifest)
	f, srv := newFake(t)
	cfg := testConfig(srv.URL)
	p, err := buildPlan(dir, cfg.Prefix)
	if err != nil {
		t.Fatal(err)
	}
	_, err = runPublish(context.Background(), cfg, p, quietLog())
	if err == nil || !strings.Contains(err.Error(), psha) {
		t.Fatalf("err = %v, want a refusal that names pallet %s", err, psha)
	}
	if hasPut(f) {
		t.Errorf("something was sent although a pallet is missing: %v", f.seen)
	}
}

// A pallet that is in the bucket already, at its size, lets the publish go on; it is found by a signed HEAD of the key the set's
// blobs go to.
func TestAPalletAlreadyInTheBucketAtItsSizeIsAccepted(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	manifest := palletManifestJSON(t, map[string]int{psha: len(pframe)})
	dir := setWithManifest(t, [][]byte{[]byte("alpha")}, manifest)
	f, srv := newFake(t)
	cfg := testConfig(srv.URL)
	f.objects[blobBase(cfg.Prefix)+blobsDir+psha] = pframe
	p, err := buildPlan(dir, cfg.Prefix)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := runPublish(context.Background(), cfg, p, quietLog()); err != nil {
		t.Fatal(err)
	}
	if !hasSeen(f, "HEAD "+blobBase(cfg.Prefix)+blobsDir+psha) {
		t.Errorf("the pallet was not looked up by HEAD: %v", f.seen)
	}
}

func TestABucketPalletOfAnotherSizeRefusesThePublish(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	manifest := palletManifestJSON(t, map[string]int{psha: len(pframe)})
	dir := setWithManifest(t, [][]byte{[]byte("alpha")}, manifest)
	f, srv := newFake(t)
	cfg := testConfig(srv.URL)
	f.objects[blobBase(cfg.Prefix)+blobsDir+psha] = pframe[:len(pframe)-bytesShort]
	p, err := buildPlan(dir, cfg.Prefix)
	if err != nil {
		t.Fatal(err)
	}
	_, err = runPublish(context.Background(), cfg, p, quietLog())
	if err == nil || !strings.Contains(err.Error(), "size") || !strings.Contains(err.Error(), psha) {
		t.Fatalf("err = %v, want a size refusal that names the pallet", err)
	}
	if hasPut(f) {
		t.Errorf("something was sent: %v", f.seen)
	}
}

// A pallet in the set whose file is not the size the manifest states is refused when the plan is built.
func TestAPalletInTheSetOfAnotherSizeIsRefused(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	manifest := palletManifestJSON(t, map[string]int{psha: len(pframe) + otherPalletSize})
	dir := setWithManifest(t, [][]byte{[]byte("pallet")}, manifest)
	if _, err := buildPlan(dir, testPrefix); err == nil || !strings.Contains(err.Error(), psha) {
		t.Errorf("buildPlan err = %v, want a refusal naming the pallet", err)
	}
}

// -manifest-only sends no blob, so it HEADs the pallets the manifest names as it HEADs the blobs.
func TestManifestOnlyHeadsThePalletsToo(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	dir := t.TempDir()
	if err := os.WriteFile(filepath.Join(dir, manifestFrameName), zstdFrame(t, palletManifestJSON(t, map[string]int{psha: len(pframe)})), testFilePerm); err != nil {
		t.Fatal(err)
	}
	f, srv := newFake(t)
	cfg := testConfig(srv.URL)
	mp, names, err := buildManifestOnlyPlan(dir, cfg.Prefix)
	if err != nil {
		t.Fatal(err)
	}
	if len(names) != 0 {
		t.Fatalf("the pallet was listed as a blob the manifest names: %v", names)
	}
	if _, err := runPublish(context.Background(), cfg, mp, quietLog()); err == nil || !strings.Contains(err.Error(), psha) {
		t.Fatalf("a pallet that is not in the bucket: err = %v", err)
	}
	if hasPut(f) {
		t.Errorf("something was sent: %v", f.seen)
	}
	f.objects[blobBase(cfg.Prefix)+blobsDir+psha] = pframe
	if _, err := runPublish(context.Background(), cfg, mp, quietLog()); err != nil {
		t.Fatalf("a pallet that is in the bucket: err = %v", err)
	}
	if !hasSeen(f, "HEAD "+blobBase(cfg.Prefix)+blobsDir+psha) {
		t.Errorf("no HEAD of the pallet: %v", f.seen)
	}
}

// Under a staging prefix the pallet is looked up at <prefix>blobs/sha256/<hex>, and a copy at the bucket root does not count;
// under v2/ the lookup is at the root.
func TestThePalletIsLookedUpWhereTheSetsBlobsGo(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	manifest := palletManifestJSON(t, map[string]int{psha: len(pframe)})
	for _, tc := range []struct{ prefix, key string }{
		{stagingV2, stagingV2 + blobsDir + psha},
		{livePrefixV2, blobsDir + psha},
	} {
		dir := setWithManifest(t, [][]byte{[]byte("alpha")}, manifest)
		f, srv := newFake(t)
		cfg := testConfig(srv.URL)
		cfg.Prefix = tc.prefix
		p, err := buildPlan(dir, tc.prefix)
		if err != nil {
			t.Fatal(err)
		}
		if tc.prefix == stagingV2 {
			f.objects[blobsDir+psha] = pframe // the root copy is not where this prefix's blobs are
			if _, err := runPublish(context.Background(), cfg, p, quietLog()); err == nil {
				t.Errorf("%s: a pallet at the bucket root satisfied a staging prefix", tc.prefix)
			}
		}
		f.objects[tc.key] = pframe
		if _, err := runPublish(context.Background(), cfg, p, quietLog()); err != nil {
			t.Fatalf("%s: %v", tc.prefix, err)
		}
		if !hasSeen(f, "HEAD "+tc.key) {
			t.Errorf("%s: no HEAD of %s in %v", tc.prefix, tc.key, f.seen)
		}
	}
}

// The summary counts the pallets of the set apart from its blobs, and the pallets the bucket already holds apart again.
func TestTheSummaryCountsPalletsApartFromBlobs(t *testing.T) {
	pframe := zstdFrame(t, []byte("pallet"))
	psha := sha256Hex(pframe)
	manifest := palletManifestJSON(t, map[string]int{psha: len(pframe), absentPalletSha: absentPalletLen})
	dir := setWithManifest(t, [][]byte{[]byte("pallet"), []byte("alpha"), []byte("beta")}, manifest)
	f, srv := newFake(t)
	cfg := testConfig(srv.URL)
	f.objects[blobBase(cfg.Prefix)+blobsDir+absentPalletSha] = make([]byte, absentPalletLen)
	p, err := buildPlan(dir, cfg.Prefix)
	if err != nil {
		t.Fatal(err)
	}
	const wantBlobs, wantPallets, wantInBucket = 2, 1, 1
	if p.Blobs != wantBlobs || p.Pallets != wantPallets || p.PalletBytes != int64(len(pframe)) {
		t.Errorf("plan: blobs %d pallets %d pallet_bytes %d, want %d, %d and %d", p.Blobs, p.Pallets, p.PalletBytes, wantBlobs, wantPallets, len(pframe))
	}
	d := dryRunSummary(p)
	if d.Blobs != wantBlobs || d.Pallets != wantPallets || d.PalletsInBucket != wantInBucket {
		t.Errorf("dry-run summary = %+v", d)
	}
	sum, err := runPublish(context.Background(), cfg, p, quietLog())
	if err != nil {
		t.Fatal(err)
	}
	if sum.Blobs != wantBlobs || sum.Pallets != wantPallets || sum.PalletsInBucket != wantInBucket {
		t.Errorf("run summary = %+v", sum)
	}
}

// -by-hash-only drops the live pointer, <prefix>manifest.json.zst, from the plan and keeps the blobs and the by-hash manifest.
func TestByHashOnlyPlanDropsTheLivePointerAndKeepsTheRest(t *testing.T) {
	for _, prefix := range []string{livePrefix, livePrefixV2, stagingV2} {
		dir, frame := writeSet(t, [][]byte{[]byte("alpha")})
		full, err := buildPlan(dir, prefix)
		if err != nil {
			t.Fatal(err)
		}
		pointer := prefix + manifestFrameName
		if !slices.ContainsFunc(full.Objects, func(o object) bool { return o.Key == pointer }) {
			t.Fatalf("%s: the full plan has no %s", prefix, pointer)
		}
		kept := byHashOnly(full)
		var keys []string
		for _, o := range kept.Objects {
			keys = append(keys, o.Key)
		}
		if slices.Contains(keys, pointer) {
			t.Errorf("%s: the plan still has the live pointer %s", prefix, pointer)
		}
		if want := manifestsDirFor(prefix) + sha256Hex(frame) + manifestFrameExt; !slices.Contains(keys, want) || len(keys) != len(full.Objects)-1 {
			t.Errorf("%s: keys = %v, want the blobs and %s only", prefix, keys, want)
		}
	}
}

// A publish of a by-hash-only plan under v2/ sends the blobs and the by-hash manifest, and the bucket sees no call at all for
// the live pointer: no PUT, no HEAD, no GET.
func TestByHashOnlyPublishNeverTouchesTheLivePointerKey(t *testing.T) {
	for _, prefix := range []string{livePrefixV2, livePrefix} {
		dir, frame := writeSet(t, [][]byte{[]byte("alpha"), []byte("beta")})
		f, srv := newFake(t)
		cfg := testConfig(srv.URL)
		cfg.Prefix = prefix
		p, err := buildPlan(dir, prefix)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := runPublish(context.Background(), cfg, byHashOnly(p), quietLog()); err != nil {
			t.Fatal(err)
		}
		for _, s := range f.seen {
			if strings.HasSuffix(s, " "+prefix+manifestFrameName) {
				t.Errorf("%s: the bucket saw %q: the live pointer was touched", prefix, s)
			}
		}
		if _, ok := f.objects[prefix+manifestFrameName]; ok {
			t.Errorf("%s: the live pointer exists in the bucket", prefix)
		}
		if !slices.Equal(f.objects[manifestsDirFor(prefix)+sha256Hex(frame)+manifestFrameExt], frame) {
			t.Errorf("%s: the by-hash manifest was not stored", prefix)
		}
	}
}

// runBinary runs the built binary over dir under prefix with the given flags, against the fake bucket.
func runBinary(t *testing.T, bin, dir, srvURL, prefix string, flags ...string) (string, error) {
	t.Helper()
	cmd := exec.Command(bin, append([]string{"-dir", dir}, flags...)...)
	cmd.Env = []string{
		"NEVR_CARGO_S3_ENDPOINT=" + srvURL,
		"NEVR_CARGO_S3_BUCKET=" + testBucket,
		"NEVR_CARGO_S3_ACCESS_KEY_ID=" + testKeyID,
		"NEVR_CARGO_S3_SECRET_ACCESS_KEY=" + testSecret,
		"NEVR_CARGO_PUBLIC_BASE=" + srvURL,
		"NEVR_CARGO_PREFIX=" + prefix,
	}
	out, err := cmd.CombinedOutput()
	return string(out), err
}

// The -by-hash-only flag, through main: under v2/ the live pointer is never in a request.
func TestBinaryByHashOnlyUnderV2SendsNoRequestForTheLivePointer(t *testing.T) {
	bin := buildBinary(t)
	dir, frame := writeSet(t, [][]byte{[]byte("alpha")})
	f, srv := newFake(t)
	out, err := runBinary(t, bin, dir, srv.URL, livePrefixV2, "-by-hash-only")
	if err != nil {
		t.Fatalf("%v\n%s", err, out)
	}
	for _, s := range f.seen {
		if strings.HasSuffix(s, " "+livePrefixV2+manifestFrameName) {
			t.Errorf("the bucket saw %q", s)
		}
	}
	if !slices.Equal(f.objects[manifestsKeyDirV2+sha256Hex(frame)+manifestFrameExt], frame) {
		t.Error("the by-hash manifest was not sent")
	}
}

func TestByHashOnlyIsNotCombinedWithReplaceLive(t *testing.T) {
	bin := buildBinary(t)
	dir, _ := writeSet(t, [][]byte{[]byte("alpha")})
	f, srv := newFake(t)
	out, err := runBinary(t, bin, dir, srv.URL, livePrefixV2, "-by-hash-only", "-replace-live", sha256Hex([]byte("x")))
	if err == nil || !strings.Contains(out, "by-hash-only") {
		t.Fatalf("err = %v, output %q: want a refusal that names -by-hash-only", err, out)
	}
	if len(f.seen) != 0 {
		t.Errorf("the refused run still called the bucket: %v", f.seen)
	}
}

// A set whose manifest frame is not valid zstd, or decodes to something that is not a JSON object, is refused when the plan is
// built: the pallet check is never skipped for a manifest that cannot be read.
func TestASetManifestThatDoesNotDecodeOrParseRefusesThePublish(t *testing.T) {
	for name, frame := range map[string][]byte{
		"not valid zstd":      append(append([]byte{}, zstdMagic[:]...), []byte("not a frame")...),
		"not JSON":            zstdFrame(t, []byte("manifest one")),
		"JSON but not object": zstdFrame(t, []byte(`["pallets"]`)),
		"JSON null":           zstdFrame(t, []byte("null")),
	} {
		dir := setWithManifest(t, [][]byte{[]byte("alpha")}, nil)
		if err := os.WriteFile(filepath.Join(dir, manifestFrameName), frame, testFilePerm); err != nil {
			t.Fatal(err)
		}
		f, srv := newFake(t)
		_, err := buildPlan(dir, testConfig(srv.URL).Prefix)
		if err == nil || !strings.Contains(err.Error(), "manifest") {
			t.Errorf("%s: buildPlan err = %v, want a refusal that names the manifest", name, err)
		}
		if len(f.seen) != 0 {
			t.Errorf("%s: the bucket was called: %v", name, f.seen)
		}
	}
}

// -manifest-only with -by-hash-only, through main, under a staging prefix: the by-hash manifest is the only key sent, and the bucket
// sees no request at all for <prefix>manifest.json.zst.
func TestBinaryManifestOnlyByHashOnlyNeverTouchesTheLivePointerKey(t *testing.T) {
	const staging = "v1-staging/"
	bin := buildBinary(t)
	f, srv := newFake(t)
	blobFrame := zstdFrame(t, []byte("alpha"))
	blob := sha256Hex(blobFrame)
	f.objects[blobsDir+blob] = blobFrame
	dir := t.TempDir()
	frame := zstdFrame(t, manifestWithBlobs(blob))
	if err := os.WriteFile(filepath.Join(dir, manifestFrameName), frame, testFilePerm); err != nil {
		t.Fatal(err)
	}
	out, err := runBinary(t, bin, dir, srv.URL, staging, "-manifest-only", "-by-hash-only")
	if err != nil {
		t.Fatalf("%v\n%s", err, out)
	}
	for _, s := range f.seen {
		if strings.HasSuffix(s, " "+staging+manifestFrameName) {
			t.Errorf("the bucket saw %q: the live pointer was touched", s)
		}
	}
	byHash := staging + "manifests/" + sha256Hex(frame) + manifestFrameExt
	if !slices.Equal(f.objects[byHash], frame) {
		t.Error("the by-hash manifest was not sent")
	}
	if f.puts != 1 {
		t.Errorf("PUT count = %d, want 1 (the by-hash manifest only)", f.puts)
	}
}
