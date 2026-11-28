package spec

import (
	"archive/zip"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"hash/crc32"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/axmlfix"
)

// The entry names and words the tests build their APKs from. The stamp and shim names are the package's own constants,
// so a test and Check read the same entry.
const (
	testKind          = "spec-test-kind"
	testKindDup       = "spec-test-duplicate"
	testKindUnknown   = "spec-test-never-registered"
	testKindNoPackage = "spec-test-no-package"
	heldEntry         = "assets/held.bin"
	forbiddenEntry    = "lib/arm64-v8a/libforbidden.so"
	libEntry          = "lib/arm64-v8a/libredirect.so"
	stampObserve      = "observe"
	stampCombat       = "combat"
	testPin           = "REFERENCE_APK"
	testPackage       = "com.example.spec.test"
	otherPackage      = "com.example.spec.other"
	// realBadgingLine is a trimmed fixture in aapt2's badging layout, not a line aapt2 printed: the handover combat APK's
	// package name with only two of its fields (aapt2 prints versionName='4987566' and more on that line). The parse reads
	// only name=, so the other fields do not change its result.
	realBadgingLine = "package: name='com.readyatdawn.r15' versionCode='62000381' versionName=''"
	realPackage     = "com.readyatdawn.r15"
	badgingErrText  = "aapt2 dump badging: exit status 1: ERROR: no AndroidManifest.xml"
	noPackageText   = "sdkVersion:'29'\ntargetSdkVersion:'29'\n"
	baseName        = "base.apk"
	apkName         = "signed.apk"
	notZipText      = "this is not a zip archive"
	baseBytesText   = "the base APK bytes"
	otherBytesText  = "other bytes"
	missingBaseName = "absent-base.apk"
	plainShimText   = "shim code with no mark"
	// An unbounded occurrence of the mark's text: the word with no NUL on either side, which is not the mark.
	unboundedShimText = "xnevr_observe_build_other"
	// testFileMode is the mode a test writes its files with: the owner reads and writes.
	testFileMode os.FileMode = 0o600
	// unregisteredMethod is a zip compression method archive/zip has no decompressor for (it registers zip.Store and
	// zip.Deflate only, and no test of this package registers another), so zip.File.Open of an entry written under it
	// fails with zip.ErrAlgorithm while the archive's central directory still reads.
	unregisteredMethod uint16 = 99
)

// fakeBadging is what the tests' readBadging returns for an APK path: the text, or the error. A path with no entry is an
// error naming it, so a test that forgets its badging fails loudly instead of passing on a default.
var fakeBadging sync.Map

type badgingResult struct {
	text string
	err  error
}

// TestMain replaces readBadging, once for the whole package, with the lookup in fakeBadging: no test runs aapt2 through
// Check, and no test reassigns the variable while another runs.
func TestMain(m *testing.M) {
	readBadging = func(apk string) (string, error) {
		v, ok := fakeBadging.Load(apk)
		if !ok {
			return "", fmt.Errorf("the test gave no badging for %s", apk)
		}
		r := v.(badgingResult)
		return r.text, r.err
	}
	os.Exit(m.Run())
}

// badgingFor is a badging text whose package line names pkg, in aapt2's layout.
func badgingFor(pkg string) string {
	return "package: name='" + pkg + "' versionCode='1' versionName=''\nsdkVersion:'29'\n"
}

// setBadging makes readBadging return text for apk.
func setBadging(apk, text string) { fakeBadging.Store(apk, badgingResult{text: text}) }

// setBadgingError makes readBadging fail with err for apk.
func setBadgingError(apk string, err error) { fakeBadging.Store(apk, badgingResult{err: err}) }

// markedShim is shim bytes holding the NUL-bounded observe mark.
func markedShim() []byte {
	return []byte("shim\x00nevr_observe_build\x00tail")
}

// writeAPK writes a zip at dir/apkName holding entries, with badging naming testPackage, and returns its path.
func writeAPK(t *testing.T, entries map[string][]byte) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), apkName)
	f, err := os.Create(path)
	if err != nil {
		t.Fatalf("create %s: %v", path, err)
	}
	w := zip.NewWriter(f)
	for name, data := range entries {
		e, err := w.Create(name)
		if err != nil {
			t.Fatalf("zip entry %s: %v", name, err)
		}
		if _, err := e.Write(data); err != nil {
			t.Fatalf("zip write %s: %v", name, err)
		}
	}
	if err := w.Close(); err != nil {
		t.Fatalf("zip close: %v", err)
	}
	if err := f.Close(); err != nil {
		t.Fatalf("file close: %v", err)
	}
	setBadging(path, badgingFor(testPackage))
	return path
}

// baseSpec is a spec every entry of fullEntries satisfies.
func baseSpec(stamp string) Spec {
	return Spec{
		Kind:        testKind,
		Stamp:       stamp,
		BasePin:     testPin,
		Libs:        []string{libEntry},
		MustHold:    []string{heldEntry},
		MustNotHold: []string{forbiddenEntry},
		Package:     testPackage,
	}
}

// fullEntries is an APK that passes baseSpec(stamp): the held entry, the lib, the stamp, and a shim that carries the
// mark exactly when the stamp is observe.
func fullEntries(stamp string) map[string][]byte {
	shim := []byte(plainShimText)
	if stamp == stampObserve {
		shim = markedShim()
	}
	return map[string][]byte{
		heldEntry:  []byte(heldEntry),
		libEntry:   []byte(libEntry),
		StampEntry: []byte(stamp),
		ShimEntry:  shim,
	}
}

func refusalsText(rs []Refusal) string {
	var b strings.Builder
	for _, r := range rs {
		b.WriteString(r.Entry + ": " + r.Reason + "\n")
	}
	return b.String()
}

// only returns the one refusal in rs, failing the test unless there is exactly one.
func only(t *testing.T, rs []Refusal) Refusal {
	t.Helper()
	if len(rs) != 1 {
		t.Fatalf("want exactly one refusal, got %d:\n%s", len(rs), refusalsText(rs))
	}
	return rs[0]
}

func TestCheckPassesAFullAPK(t *testing.T) {
	t.Parallel()
	for _, stamp := range []string{stampObserve, stampCombat} {
		if rs := Check(baseSpec(stamp), writeAPK(t, fullEntries(stamp))); len(rs) != 0 {
			t.Errorf("stamp %s: want no refusal, got:\n%s", stamp, refusalsText(rs))
		}
	}
}

func TestCheckRefusesAMissingMustHold(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, heldEntry)
	r := only(t, Check(baseSpec(stampCombat), writeAPK(t, entries)))
	if r.Entry != heldEntry || !strings.Contains(r.Reason, "missing") {
		t.Errorf("want %s missing, got %s: %s", heldEntry, r.Entry, r.Reason)
	}
	if r.Kind != testKind {
		t.Errorf("refusal kind %q, want %q", r.Kind, testKind)
	}
}

func TestCheckRefusesAPresentMustNotHold(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	entries[forbiddenEntry] = []byte(forbiddenEntry)
	r := only(t, Check(baseSpec(stampCombat), writeAPK(t, entries)))
	if r.Entry != forbiddenEntry || !strings.Contains(r.Reason, "must not hold") {
		t.Errorf("want %s must not hold, got %s: %s", forbiddenEntry, r.Entry, r.Reason)
	}
}

func TestCheckRefusesAMissingLib(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, libEntry)
	r := only(t, Check(baseSpec(stampCombat), writeAPK(t, entries)))
	if r.Entry != libEntry || !strings.Contains(r.Reason, "missing") {
		t.Errorf("want %s missing, got %s: %s", libEntry, r.Entry, r.Reason)
	}
}

func TestCheckRefusesAStampMismatchOnceQuotingBothWords(t *testing.T) {
	t.Parallel()
	// The shim carries the mark, so the observe spec's only refusal is the stamp's.
	entries := fullEntries(stampObserve)
	entries[StampEntry] = []byte(stampCombat)
	r := only(t, Check(baseSpec(stampObserve), writeAPK(t, entries)))
	if r.Entry != StampEntry {
		t.Fatalf("refusal entry %q, want %q", r.Entry, StampEntry)
	}
	for _, word := range []string{`"` + stampCombat + `"`, `"` + stampObserve + `"`} {
		if !strings.Contains(r.Reason, word) {
			t.Errorf("stamp refusal %q does not quote %s", r.Reason, word)
		}
	}
}

func TestCheckRefusesAMissingStamp(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, StampEntry)
	r := only(t, Check(baseSpec(stampCombat), writeAPK(t, entries)))
	if r.Entry != StampEntry || !strings.Contains(r.Reason, "missing") {
		t.Errorf("want %s missing, got %s: %s", StampEntry, r.Entry, r.Reason)
	}
}

func TestCheckRefusesAnObserveShimWithoutTheMark(t *testing.T) {
	t.Parallel()
	for name, shim := range map[string][]byte{
		"plain":     []byte(plainShimText),
		"unbounded": []byte(unboundedShimText),
	} {
		entries := fullEntries(stampObserve)
		entries[ShimEntry] = shim
		r := only(t, Check(baseSpec(stampObserve), writeAPK(t, entries)))
		if r.Entry != ShimEntry || !strings.Contains(r.Reason, "no observe mark") {
			t.Errorf("%s shim: want no observe mark, got %s: %s", name, r.Entry, r.Reason)
		}
	}
}

func TestCheckRefusesAnotherStampWhoseShimCarriesTheMark(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	entries[ShimEntry] = markedShim()
	r := only(t, Check(baseSpec(stampCombat), writeAPK(t, entries)))
	if r.Entry != ShimEntry || !strings.Contains(r.Reason, "carries the observe mark") {
		t.Errorf("want carries the observe mark, got %s: %s", r.Entry, r.Reason)
	}
	// The word alone, with no NUL bounds, is not the mark.
	entries[ShimEntry] = []byte(unboundedShimText)
	if rs := Check(baseSpec(stampCombat), writeAPK(t, entries)); len(rs) != 0 {
		t.Errorf("unbounded word refused:\n%s", refusalsText(rs))
	}
}

func TestCheckOrdersRefusals(t *testing.T) {
	t.Parallel()
	entries := map[string][]byte{
		forbiddenEntry: []byte(forbiddenEntry),
		StampEntry:     []byte(stampCombat),
		ShimEntry:      []byte(plainShimText),
	}
	path := writeAPK(t, entries)
	setBadging(path, badgingFor(otherPackage))
	got := Check(baseSpec(stampObserve), path)
	want := []string{heldEntry, libEntry, forbiddenEntry, manifestEntry, StampEntry, ShimEntry}
	if len(got) != len(want) {
		t.Fatalf("want %d refusals, got:\n%s", len(want), refusalsText(got))
	}
	for i, entry := range want {
		if got[i].Entry != entry {
			t.Errorf("refusal %d is %s, want %s:\n%s", i, got[i].Entry, entry, refusalsText(got))
		}
	}
}

func TestCheckRefusesANonZip(t *testing.T) {
	t.Parallel()
	path := filepath.Join(t.TempDir(), apkName)
	if err := os.WriteFile(path, []byte(notZipText), testFileMode); err != nil {
		t.Fatal(err)
	}
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != path || !strings.Contains(r.Reason, "not a readable APK") || !strings.Contains(r.Reason, path) {
		t.Errorf("want not a readable APK naming %s, got %s: %s", path, r.Entry, r.Reason)
	}
	if r.Kind != testKind {
		t.Errorf("refusal kind %q, want %q", r.Kind, testKind)
	}
}

// writeAPKWithBadCRC writes an APK holding entries, with entry bad stored uncompressed under the complement of its
// true CRC-32: the archive opens and the entry opens, and reading it to its end fails with zip.ErrChecksum.
func writeAPKWithBadCRC(t *testing.T, entries map[string][]byte, bad string) string {
	t.Helper()
	return writeAPKWithRawEntry(t, entries, bad, zip.Store, ^crc32.ChecksumIEEE(entries[bad]))
}

// writeAPKWithUnopenableEntry writes an APK holding entries, with entry bad written under unregisteredMethod: the
// archive and its central directory read, and opening the entry fails with zip.ErrAlgorithm.
func writeAPKWithUnopenableEntry(t *testing.T, entries map[string][]byte, bad string) string {
	t.Helper()
	return writeAPKWithRawEntry(t, entries, bad, unregisteredMethod, crc32.ChecksumIEEE(entries[bad]))
}

// writeAPKWithRawEntry writes an APK holding entries, with entry raw written as its bytes under the given compression
// method and CRC-32 (zip.Writer.CreateRaw), so a test chooses how reading that one entry fails.
func writeAPKWithRawEntry(t *testing.T, entries map[string][]byte, raw string, method uint16, crc uint32) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), apkName)
	f, err := os.Create(path)
	if err != nil {
		t.Fatalf("create %s: %v", path, err)
	}
	w := zip.NewWriter(f)
	for name, data := range entries {
		if name == raw {
			continue
		}
		e, err := w.Create(name)
		if err != nil {
			t.Fatalf("zip entry %s: %v", name, err)
		}
		if _, err := e.Write(data); err != nil {
			t.Fatalf("zip write %s: %v", name, err)
		}
	}
	data := entries[raw]
	e, err := w.CreateRaw(&zip.FileHeader{
		Name:               raw,
		Method:             method,
		CRC32:              crc,
		CompressedSize64:   uint64(len(data)),
		UncompressedSize64: uint64(len(data)),
	})
	if err != nil {
		t.Fatalf("zip raw entry %s: %v", raw, err)
	}
	if _, err := e.Write(data); err != nil {
		t.Fatalf("zip raw write %s: %v", raw, err)
	}
	if err := w.Close(); err != nil {
		t.Fatalf("zip close: %v", err)
	}
	if err := f.Close(); err != nil {
		t.Fatalf("file close: %v", err)
	}
	setBadging(path, badgingFor(testPackage))
	return path
}

// The reason names the step that failed and the entry, as readEntry's "read <entry>:" prefix.
func TestCheckRefusesAStampEntryThatCannotBeRead(t *testing.T) {
	t.Parallel()
	path := writeAPKWithBadCRC(t, fullEntries(stampCombat), StampEntry)
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != StampEntry || !strings.Contains(r.Reason, "could not be read") ||
		!strings.Contains(r.Reason, "read "+StampEntry+": ") {
		t.Errorf("want %s could not be read (read %s: ...), got %s: %s", StampEntry, StampEntry, r.Entry, r.Reason)
	}
}

func TestCheckRefusesAShimThatCannotBeRead(t *testing.T) {
	t.Parallel()
	path := writeAPKWithBadCRC(t, fullEntries(stampCombat), ShimEntry)
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != ShimEntry || !strings.Contains(r.Reason, "could not be read") ||
		!strings.Contains(r.Reason, "read "+ShimEntry+": ") {
		t.Errorf("want %s could not be read (read %s: ...), got %s: %s", ShimEntry, ShimEntry, r.Entry, r.Reason)
	}
}

// The two tests below reach readEntry's open error, which the bad-CRC tests above do not (their entries open and fail
// at the read). The reason must carry zip.ErrAlgorithm's text, so a refusal from the read path does not pass for one
// from the open path, and readEntry's "open <entry>:" prefix, which names the step and the entry.
func TestCheckRefusesAStampEntryThatCannotBeOpened(t *testing.T) {
	t.Parallel()
	path := writeAPKWithUnopenableEntry(t, fullEntries(stampCombat), StampEntry)
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != StampEntry || !strings.Contains(r.Reason, "could not be read") ||
		!strings.Contains(r.Reason, "open "+StampEntry+": "+zip.ErrAlgorithm.Error()) {
		t.Errorf("want %s could not be read (open %s: %v), got %s: %s", StampEntry, StampEntry, zip.ErrAlgorithm,
			r.Entry, r.Reason)
	}
}

func TestCheckRefusesAShimThatCannotBeOpened(t *testing.T) {
	t.Parallel()
	path := writeAPKWithUnopenableEntry(t, fullEntries(stampCombat), ShimEntry)
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != ShimEntry || !strings.Contains(r.Reason, "could not be read") ||
		!strings.Contains(r.Reason, "open "+ShimEntry+": "+zip.ErrAlgorithm.Error()) {
		t.Errorf("want %s could not be read (open %s: %v), got %s: %s", ShimEntry, ShimEntry, zip.ErrAlgorithm,
			r.Entry, r.Reason)
	}
}

// repoFile is the bytes of a file of the checkout, named from the repository root. go test runs a package's tests in
// the package's directory, tools/internal/questapk/spec, four levels below the root.
func repoFile(t *testing.T, parts ...string) string {
	t.Helper()
	path := filepath.Join(append([]string{"..", "..", "..", ".."}, parts...)...)
	data, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("read %s: %v", path, err)
	}
	return string(data)
}

// TestEntryNamesAndMarkAreTheSentinelSources holds the three values Check reads to the sentinel's own sources, so a
// rename or a new mark there fails this test instead of leaving Check on the old bytes.
func TestEntryNamesAndMarkAreTheSentinelSources(t *testing.T) {
	t.Parallel()
	variant := repoFile(t, "src", "quest", "sentinel", "build_variant.h")
	for _, want := range []string{
		"`" + StampEntry + "`",
		`kStampFile = "` + filepath.Base(StampEntry) + `"`,
	} {
		if !strings.Contains(variant, want) {
			t.Errorf("build_variant.h does not hold %s", want)
		}
	}
	shimTarget := strings.TrimSuffix(strings.TrimPrefix(filepath.Base(ShimEntry), "lib"), ".so")
	cmake := repoFile(t, "src", "quest", "sentinel", "CMakeLists.txt")
	if want := "OUTPUT_NAME " + shimTarget + ")"; !strings.Contains(cmake, want) {
		t.Errorf("sentinel CMakeLists.txt does not hold %s", want)
	}
	marker := repoFile(t, "src", "quest", "sentinel", "observe_marker.cpp")
	if want := `kMark[] = "\x00` + observeMarkText + `\x00"`; !strings.Contains(marker, want) {
		t.Errorf("observe_marker.cpp does not hold %s", want)
	}
	if string(observeMark) != "\x00"+observeMarkText+"\x00" {
		t.Errorf("observeMark %q is not the text NUL-bounded", observeMark)
	}
}

// repackConsts are the string constants of tools/internal/questrepack/consts.go this package's entry names are made of.
var repackConsts = []string{"abiDir", "variantStamp", "shimName"}

// TestEntryNamesAreTheRepacksLayout holds StampEntry and ShimEntry, directory included, to the code that writes the two
// entries into the APK: the repack's abiDir, variantStamp and shimName (tools/internal/questrepack/consts.go;
// variantEntry and replacedOnPurpose there are abiDir + "/" + the name). The sentinel reads the stamp beside its own
// library and names no directory, so the repack's constants are the directory's source in code. They are unexported,
// so the test reads them from the file with go/parser.
func TestEntryNamesAreTheRepacksLayout(t *testing.T) {
	t.Parallel()
	src := repoFile(t, "tools", "internal", "questrepack", "consts.go")
	file, err := parser.ParseFile(token.NewFileSet(), "consts.go", src, 0)
	if err != nil {
		t.Fatalf("parse questrepack consts.go: %v", err)
	}
	values := map[string]string{}
	ast.Inspect(file, func(n ast.Node) bool {
		spec, ok := n.(*ast.ValueSpec)
		if !ok {
			return true
		}
		for i, name := range spec.Names {
			if i >= len(spec.Values) {
				continue
			}
			lit, ok := spec.Values[i].(*ast.BasicLit)
			if !ok || lit.Kind != token.STRING {
				continue
			}
			if v, err := strconv.Unquote(lit.Value); err == nil {
				values[name.Name] = v
			}
		}
		return true
	})
	for _, name := range repackConsts {
		if _, ok := values[name]; !ok {
			t.Fatalf("questrepack consts.go has no string constant %s", name)
		}
	}
	for entry, want := range map[string]string{
		StampEntry: values["abiDir"] + "/" + values["variantStamp"],
		ShimEntry:  values["abiDir"] + "/" + values["shimName"],
	} {
		if entry != want {
			t.Errorf("entry %s is not the repack's %s", entry, want)
		}
	}
}

func shaHex(b []byte) string {
	sum := sha256.Sum256(b)
	return hex.EncodeToString(sum[:])
}

func writeBase(t *testing.T, data []byte) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), baseName)
	if err := os.WriteFile(path, data, testFileMode); err != nil {
		t.Fatal(err)
	}
	return path
}

func TestCheckBaseAcceptsTheMatchingSHA(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.BaseSHA256 = shaHex([]byte(baseBytesText))
	if rs := CheckBase(s, writeBase(t, []byte(baseBytesText))); len(rs) != 0 {
		t.Errorf("matching base refused:\n%s", refusalsText(rs))
	}
}

func TestCheckBaseRefusesAMismatchNamingPinAndBothSHAs(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.BaseSHA256 = shaHex([]byte(baseBytesText))
	path := writeBase(t, []byte(otherBytesText))
	r := only(t, CheckBase(s, path))
	if r.Entry != path {
		t.Errorf("refusal entry %q, want %q", r.Entry, path)
	}
	for _, want := range []string{testPin, s.BaseSHA256, shaHex([]byte(otherBytesText))} {
		if !strings.Contains(r.Reason, want) {
			t.Errorf("mismatch reason %q does not name %s", r.Reason, want)
		}
	}
}

func TestCheckBaseRefusesAnAbsentFileNamingPathPinAndSHA(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.BaseSHA256 = shaHex([]byte(baseBytesText))
	path := filepath.Join(t.TempDir(), missingBaseName)
	// The reason names the open's own error, so a refusal for some later cause is told apart.
	_, openErr := os.Open(path)
	if openErr == nil {
		t.Fatalf("%s opened; the test needs an absent file", path)
	}
	r := only(t, CheckBase(s, path))
	for _, want := range []string{path, testPin, s.BaseSHA256, openErr.Error()} {
		if !strings.Contains(r.Reason, want) {
			t.Errorf("absent-base reason %q does not name %s", r.Reason, want)
		}
	}
}

// A directory opens on Linux and fails at the first read, so this reaches the read error of the streamed hash, not the
// open error the absent file reaches.
func TestCheckBaseRefusesABaseThatOpensButCannotBeRead(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.BaseSHA256 = shaHex([]byte(baseBytesText))
	path := t.TempDir()
	r := only(t, CheckBase(s, path))
	for _, want := range []string{"could not be read", path, testPin, s.BaseSHA256} {
		if !strings.Contains(r.Reason, want) {
			t.Errorf("unreadable-base reason %q does not name %s", r.Reason, want)
		}
	}
}

// A spec with no base pin (an empty BaseSHA256) accepts no file: it is refused as a mismatch with an empty wanted
// sha256. ADR 0054 decision 3's refusal of an unpinned input, with its own text, is not built (KNOWN-WRONG #2943); this
// pins what CheckBase does today.
func TestCheckBaseRefusesAnEmptyPinAsAMismatch(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.BaseSHA256 = ""
	path := writeBase(t, []byte(baseBytesText))
	r := only(t, CheckBase(s, path))
	want := "base does not match pin " + testPin + ": sha256 is " + shaHex([]byte(baseBytesText)) + ", the pin wants "
	if r.Entry != path || r.Reason != want {
		t.Errorf("empty pin: got %s: %q, want %s: %q", r.Entry, r.Reason, path, want)
	}
}

// registerForTest registers s and removes it when the test ends, so the package can run more than once in a process
// (go test -count=2).
func registerForTest(t *testing.T, s Spec) {
	t.Helper()
	register(s)
	t.Cleanup(func() {
		registryMu.Lock()
		defer registryMu.Unlock()
		delete(registry, s.Kind)
	})
}

func TestGetReturnsTheRegisteredSpecAndNamesAnUnknownKind(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampObserve)
	registerForTest(t, s)
	got, err := Get(testKind)
	if err != nil {
		t.Fatalf("Get(%s): %v", testKind, err)
	}
	if got.Kind != testKind || got.Stamp != stampObserve || got.BasePin != testPin {
		t.Errorf("Get(%s) = %+v", testKind, got)
	}
	if _, err := Get(testKindUnknown); err == nil || !strings.Contains(err.Error(), testKindUnknown) {
		t.Errorf("Get(%s) error %v does not name the kind", testKindUnknown, err)
	}
}

func TestRegisterPanicsOnADuplicateKind(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.Kind = testKindDup
	registerForTest(t, s)
	defer func() {
		p := recover()
		if p == nil {
			t.Fatal("second register of a kind did not panic")
		}
		if msg, ok := p.(string); !ok || !strings.Contains(msg, testKindDup) {
			t.Errorf("panic %v does not name the kind %s", p, testKindDup)
		}
	}()
	register(s)
}

// inputSpec is a spec for an input APK (the base the repack reads): the stamp and shim rules do not apply to it.
func inputSpec(stamp string) Spec {
	s := baseSpec(stamp)
	s.Input = true
	return s
}

func TestCheckInputSkipsAnAbsentStamp(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, StampEntry)
	if rs := Check(inputSpec(stampCombat), writeAPK(t, entries)); len(rs) != 0 {
		t.Errorf("input APK with no stamp refused:\n%s", refusalsText(rs))
	}
}

// Both shim rules are skipped for an input APK: an observe stamp with no shim is not refused for "no observe mark",
// and another stamp whose shim holds the mark is not refused for "carries the observe mark". Each case is otherwise a
// full APK, so the test wants no refusal at all.
func TestCheckInputSkipsTheObserveShim(t *testing.T) {
	t.Parallel()
	observe := fullEntries(stampObserve)
	delete(observe, ShimEntry)
	marked := fullEntries(stampCombat)
	marked[ShimEntry] = markedShim()
	for _, c := range []struct {
		name    string
		stamp   string
		entries map[string][]byte
	}{
		{"observe stamp, no shim", stampObserve, observe},
		{"combat stamp, marked shim", stampCombat, marked},
	} {
		if rs := Check(inputSpec(c.stamp), writeAPK(t, c.entries)); len(rs) != 0 {
			t.Errorf("%s: input APK refused:\n%s", c.name, refusalsText(rs))
		}
	}
}

func TestCheckRefusesAnAbsentObserveShim(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampObserve)
	delete(entries, ShimEntry)
	r := only(t, Check(baseSpec(stampObserve), writeAPK(t, entries)))
	if r.Entry != ShimEntry || !strings.Contains(r.Reason, "no observe mark") {
		t.Errorf("want no observe mark, got %s: %s", r.Entry, r.Reason)
	}
}

func TestCheckInputStillAppliesTheEntryRules(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, StampEntry)
	delete(entries, heldEntry)
	delete(entries, libEntry)
	entries[forbiddenEntry] = []byte(forbiddenEntry)
	got := Check(inputSpec(stampCombat), writeAPK(t, entries))
	want := []struct{ entry, word string }{
		{heldEntry, "missing"},
		{libEntry, "missing"},
		{forbiddenEntry, "must not hold"},
	}
	if len(got) != len(want) {
		t.Fatalf("want %d refusals, got:\n%s", len(want), refusalsText(got))
	}
	for i, w := range want {
		if got[i].Entry != w.entry || !strings.Contains(got[i].Reason, w.word) {
			t.Errorf("refusal %d is %s: %s, want %s with %q:\n%s", i, got[i].Entry, got[i].Reason, w.entry, w.word,
				refusalsText(got))
		}
	}
}

func TestCheckShippedRefusesAnAbsentStamp(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	delete(entries, StampEntry)
	s := baseSpec(stampCombat)
	s.Input = false
	r := only(t, Check(s, writeAPK(t, entries)))
	if r.Entry != StampEntry || !strings.Contains(r.Reason, "missing") {
		t.Errorf("want %s missing, got %s: %s", StampEntry, r.Entry, r.Reason)
	}
}

// The package rule: a badging whose package is not the kind's is refused once, about the manifest, quoting both names.
func TestCheckRefusesAnotherPackageQuotingBoth(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadging(path, badgingFor(otherPackage))
	r := only(t, Check(baseSpec(stampCombat), path))
	want := fmt.Sprintf("package is %q, the kind wants %q", otherPackage, testPackage)
	if r.Entry != manifestEntry || r.Reason != want {
		t.Errorf("got %s: %q, want %s: %q", r.Entry, r.Reason, manifestEntry, want)
	}
}

// A badging that cannot be read is a refusal carrying the read's own error and the wanted package, never a pass.
func TestCheckRefusesABadgingReadFailure(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadgingError(path, errors.New(badgingErrText))
	r := only(t, Check(baseSpec(stampCombat), path))
	for _, want := range []string{"package could not be read", badgingErrText, `"` + testPackage + `"`} {
		if r.Entry != manifestEntry || !strings.Contains(r.Reason, want) {
			t.Errorf("badging read failure: got %s: %q, want %s naming %s", r.Entry, r.Reason, manifestEntry, want)
		}
	}
}

// A badging with no package line is refused, not read as an empty package that some spec might want.
func TestCheckRefusesABadgingWithNoPackageLine(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadging(path, noPackageText)
	r := only(t, Check(baseSpec(stampCombat), path))
	if r.Entry != manifestEntry || !strings.Contains(r.Reason, "no package line") {
		t.Errorf("no package line: got %s: %q", r.Entry, r.Reason)
	}
}

// The parse of a package line in aapt2's layout naming the handover combat APK's package (a trimmed fixture).
func TestBadgingPackageReadsTheRealLine(t *testing.T) {
	t.Parallel()
	got, err := badgingPackage(realBadgingLine + "\n")
	if err != nil || got != realPackage {
		t.Errorf("badgingPackage(%q) = %q, %v; want %q", realBadgingLine, got, err, realPackage)
	}
	// The line is read where aapt2 puts it, among the others, not only as the first line.
	got, err = badgingPackage(noPackageText + realBadgingLine + "\n")
	if err != nil || got != realPackage {
		t.Errorf("badgingPackage after other lines = %q, %v; want %q", got, err, realPackage)
	}
}

// An input APK is not the one the headset installs: its package is not checked, and its badging is not read.
func TestCheckInputSkipsThePackage(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadgingError(path, errors.New(badgingErrText))
	if rs := Check(inputSpec(stampCombat), path); len(rs) != 0 {
		t.Errorf("input APK refused on its package:\n%s", refusalsText(rs))
	}
}

// A shipped Spec built without register, with no Package, is refused about the manifest even when the APK's badging
// names an empty package and every other rule passes: an empty Package is never compared and passed.
func TestCheckRefusesAShippedSpecWithNoPackage(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadging(path, badgingFor(""))
	s := baseSpec(stampCombat)
	s.Package = ""
	r := only(t, Check(s, path))
	if r.Entry != manifestEntry || !strings.Contains(r.Reason, "no package to check against") {
		t.Errorf("a shipped spec with no Package: got %s: %q, want %s naming no package to check against", r.Entry,
			r.Reason, manifestEntry)
	}
}

func TestRegisterPanicsOnAnEmptyPackage(t *testing.T) {
	t.Parallel()
	s := baseSpec(stampCombat)
	s.Kind = testKindNoPackage
	s.Package = ""
	defer func() {
		p := recover()
		if p == nil {
			t.Fatal("register of a kind with no Package did not panic")
		}
		if msg, ok := p.(string); !ok || !strings.Contains(msg, testKindNoPackage) || !strings.Contains(msg, "no Package") {
			t.Errorf("panic %v does not name the kind %s and its missing Package", p, testKindNoPackage)
		}
		if _, err := Get(testKindNoPackage); err == nil {
			t.Errorf("a kind with no Package was registered")
		}
	}()
	register(s)
}

// The label rule's names: a test label, another label, and the lines aapt2 2.20 printed for the pinned reference base
// (the file pinned as REFERENCE_APK_SHA256 in tools/quest_release_base.py) before its rename.
const (
	testLabel         = "Spec Test"
	otherLabel        = "Spec Other"
	pinnedBaseBadging = "package: name='com.readyatdawn.afk' versionCode='4987566' versionName='4987566' " +
		"platformBuildVersionName='6.0-2438415' platformBuildVersionCode='23' compileSdkVersion='23' " +
		"compileSdkVersionCodename='6.0-2438415'\napplication-label:'Echo Combat (port)'\n" +
		"application: label='Echo Combat (port)' icon=''\n"
	pinnedBaseLabel = "Echo Combat (port)"
	noLabelText     = "sdkVersion:'29'\n"
	// identityRefusals is the count when both the package and the label are refused.
	identityRefusals = 2
)

// badgingWith is a badging text in aapt2's layout whose package line names pkg and whose application line names label.
func badgingWith(pkg, label string) string {
	return badgingFor(pkg) + "application-label:'" + label + "'\napplication: label='" + label + "' icon=''\n"
}

// labelledSpec is baseSpec with a label; writeLabelledAPK an APK whose badging names testPackage and label.
func labelledSpec(stamp string) Spec {
	s := baseSpec(stamp)
	s.Label = testLabel
	return s
}

func writeLabelledAPK(t *testing.T, entries map[string][]byte, label string) string {
	t.Helper()
	path := writeAPK(t, entries)
	setBadging(path, badgingWith(testPackage, label))
	return path
}

func TestCheckPassesTheKindsLabel(t *testing.T) {
	t.Parallel()
	if rs := Check(labelledSpec(stampCombat), writeLabelledAPK(t, fullEntries(stampCombat), testLabel)); len(rs) != 0 {
		t.Errorf("the kind's own label refused:\n%s", refusalsText(rs))
	}
}

// The label rule: another launcher label is refused once, about the manifest, quoting both labels.
func TestCheckRefusesAnotherLabelQuotingBoth(t *testing.T) {
	t.Parallel()
	r := only(t, Check(labelledSpec(stampCombat), writeLabelledAPK(t, fullEntries(stampCombat), otherLabel)))
	want := fmt.Sprintf("label is %q, the kind wants %q", otherLabel, testLabel)
	if r.Entry != manifestEntry || r.Reason != want {
		t.Errorf("got %s: %q, want %s: %q", r.Entry, r.Reason, manifestEntry, want)
	}
}

// A badging with no application line is refused for a kind that names a label, never read as a match.
func TestCheckRefusesABadgingWithNoApplicationLine(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadging(path, badgingFor(testPackage)+noLabelText)
	r := only(t, Check(labelledSpec(stampCombat), path))
	if r.Entry != manifestEntry || !strings.Contains(r.Reason, "label could not be read") ||
		!strings.Contains(r.Reason, "no application line") {
		t.Errorf("got %s: %q", r.Entry, r.Reason)
	}
}

// A badging that cannot be read refuses the label too, carrying the read's own error and the wanted label.
func TestCheckRefusesALabelWhoseBadgingCannotBeRead(t *testing.T) {
	t.Parallel()
	path := writeAPK(t, fullEntries(stampCombat))
	setBadgingError(path, errors.New(badgingErrText))
	got := Check(labelledSpec(stampCombat), path)
	if len(got) != identityRefusals || !strings.Contains(got[1].Reason, `label could not be read; the kind wants "`+testLabel+`"`) ||
		!strings.Contains(got[1].Reason, badgingErrText) {
		t.Errorf("want the package and the label refused, the label naming the error:\n%s", refusalsText(got))
	}
}

// A kind with no Label is not checked on it: release's own tests (baseSpec, the combat kind) name no label.
func TestCheckSkipsTheLabelForAKindThatNamesNone(t *testing.T) {
	t.Parallel()
	if rs := Check(baseSpec(stampCombat), writeLabelledAPK(t, fullEntries(stampCombat), otherLabel)); len(rs) != 0 {
		t.Errorf("a kind with no label refused on its label:\n%s", refusalsText(rs))
	}
}

// An input APK skips the label rule as it skips the package rule.
func TestCheckInputSkipsTheLabel(t *testing.T) {
	t.Parallel()
	s := inputSpec(stampCombat)
	s.Label = testLabel
	if rs := Check(s, writeLabelledAPK(t, fullEntries(stampCombat), otherLabel)); len(rs) != 0 {
		t.Errorf("input APK refused on its label:\n%s", refusalsText(rs))
	}
}

// The label comes after the package and before the stamp.
func TestCheckOrdersTheLabelAfterThePackage(t *testing.T) {
	t.Parallel()
	entries := fullEntries(stampCombat)
	entries[StampEntry] = []byte(stampObserve)
	path := writeAPK(t, entries)
	setBadging(path, badgingWith(otherPackage, otherLabel))
	got := Check(labelledSpec(stampCombat), path)
	want := []string{"package is", "label is", "stamp is"}
	if len(got) != len(want) {
		t.Fatalf("want %d refusals, got:\n%s", len(want), refusalsText(got))
	}
	for i, w := range want {
		if !strings.Contains(got[i].Reason, w) {
			t.Errorf("refusal %d is %q, want %q:\n%s", i, got[i].Reason, w, refusalsText(got))
		}
	}
}

// The parse of the label aapt2 printed for the pinned base, where aapt2 puts it, after other lines.
func TestBadgingLabelReadsThePinnedBaseLine(t *testing.T) {
	t.Parallel()
	for _, text := range []string{pinnedBaseBadging, noLabelText + pinnedBaseBadging} {
		if got, err := badgingLabel(text); err != nil || got != pinnedBaseLabel {
			t.Errorf("badgingLabel = %q, %v; want %q", got, err, pinnedBaseLabel)
		}
	}
}

// requireAapt2 skips a test that runs the real aapt2 when it is not on PATH (the repack needs aapt2, so a build host
// has it); writeManifestAPK writes an APK holding entries whose AndroidManifest.xml is a compiled manifest with pkg and
// label.
func requireAapt2(t *testing.T) {
	t.Helper()
	if _, err := exec.LookPath("aapt2"); err != nil {
		t.Skip("aapt2 is not on PATH; the real-badging tests need it")
	}
}

func writeManifestAPK(t *testing.T, pkg, label string, entries map[string][]byte) string {
	t.Helper()
	all := map[string][]byte{}
	for name, data := range entries {
		all[name] = data
	}
	all[manifestEntry] = axmlfix.LabelManifest(pkg, label).Build()
	return writeAPK(t, all)
}

// The real aapt2 prints a compiled manifest's label on the application line badgingLabel reads.
func TestAapt2BadgingLabelOfAFixtureManifest(t *testing.T) {
	t.Parallel()
	requireAapt2(t)
	badging, err := aapt2Badging(writeManifestAPK(t, testPackage, ProductLabel, nil))
	if err != nil {
		t.Fatal(err)
	}
	if got, err := badgingLabel(badging); err != nil || got != ProductLabel {
		t.Errorf("label %q, %v; want %q in:\n%s", got, err, ProductLabel, badging)
	}
}

// ProductLabel is the label the release path writes.
func TestProductLabelIsTheReleasePaths(t *testing.T) {
	t.Parallel()
	if want := `LABEL = "` + ProductLabel + `"`; !strings.Contains(repoFile(t, "tools", "quest_release_base.py"), want) {
		t.Errorf("tools/quest_release_base.py does not hold %s", want)
	}
	if want := `quest-reference-base apk out label="` + ProductLabel + `":`; !strings.Contains(repoFile(t, "justfile"), want) {
		t.Errorf("justfile does not hold %s", want)
	}
}
