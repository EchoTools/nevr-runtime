// Package spec is the one description of a Quest APK kind (observe, profiling, reference, release, combat, ...): the
// base it is built from, the variant word it is stamped with, and the entries it must and must not hold. Each kind is
// a file in this package that calls register from its init(); Check and CheckBase refuse a signed APK or a base file
// that does not fit its kind, and every refusal names the entry it is about.
package spec

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"regexp"
	"sync"
)

// The APK entries every kind is checked on, and the observe mark the shim carries in an observe build. Two tests hold
// them to their sources: TestEntryNamesAndMarkAreTheSentinelSources reads the sentinel's own values (the stamp file in
// src/quest/sentinel/build_variant.h (kStampFile), the shim's OUTPUT_NAME in src/quest/sentinel/CMakeLists.txt, the mark
// in src/quest/sentinel/observe_marker.cpp (kMark)), and TestEntryNamesAreTheRepacksLayout holds both entries, directory
// included, to the repack's abiDir, variantStamp and shimName (tools/internal/questrepack/consts.go).
const (
	// StampEntry holds the variant word the build is stamped with.
	StampEntry = "lib/arm64-v8a/libnevr_build_variant.so"
	// ShimEntry is the platform-loader shim, which carries the observe mark only in an observe build.
	ShimEntry = "lib/arm64-v8a/libovrplatformloader.so"
	// observeStamp is the stamp of the kind whose shim must carry the mark.
	observeStamp = "observe"
	// observeMarkText is the mark's text; the mark is this text with a NUL on each side (observeMark).
	observeMarkText = "nevr_observe_build"
)

// manifestEntry is the APK entry the package name and the launcher label are declared in; a package or label refusal
// is about it.
const manifestEntry = "AndroidManifest.xml"

// ProductLabel is the launcher label a shipped APK of this project carries: the label the release path writes (LABEL in
// tools/quest_release_base.py, passed to the rename by `prepare`; the default of `just quest-reference-base`). The
// pinned base before its rename reads "Echo Combat (port)" (incident I13's build carried it).
const ProductLabel = "Echo VR"

// badgingLabelRE is the application line of `aapt2 dump badging`, `application: label='<label>' icon='...'`, which aapt2
// prints for every manifest (the `application-label:` line it prints only for an APK with a resource table, which a
// fixture manifest does not have); its group is the label.
var badgingLabelRE = regexp.MustCompile(`(?m)^application: label='([^']*)'`)

// badgingLabel is the launcher label on the application line of badging, or an error when badging has none.
func badgingLabel(badging string) (string, error) {
	m := badgingLabelRE.FindStringSubmatch(badging)
	if m == nil {
		return "", errors.New("the badging has no application line")
	}
	return m[1], nil
}

// badgingPackageRE is the package line of `aapt2 dump badging`, `package: name='<package>' versionCode='...' ...`, at the
// start of a line; its group is the package name.
var badgingPackageRE = regexp.MustCompile(`(?m)^package: name='([^']*)'`)

// readBadging returns the text `aapt2 dump badging <apk>` prints. It is a variable so the package's tests give Check
// canned badging text and never depend on aapt2 or a real APK.
var readBadging = aapt2Badging

// aapt2Badging runs `aapt2 dump badging <apk>` and returns what it prints; a failed run is an error carrying aapt2's
// stderr.
func aapt2Badging(apk string) (string, error) {
	out, err := exec.Command("aapt2", "dump", "badging", apk).Output()
	if err != nil {
		var exitErr *exec.ExitError
		if errors.As(err, &exitErr) && len(exitErr.Stderr) != 0 {
			return "", fmt.Errorf("aapt2 dump badging %s: %w: %s", apk, err, bytes.TrimSpace(exitErr.Stderr))
		}
		return "", fmt.Errorf("aapt2 dump badging %s: %w", apk, err)
	}
	return string(out), nil
}

// badgingPackage is the package name on the package line of badging, or an error when badging has no package line.
func badgingPackage(badging string) (string, error) {
	m := badgingPackageRE.FindStringSubmatch(badging)
	if m == nil {
		return "", errors.New("the badging has no package line")
	}
	return m[1], nil
}

// observeMark is the NUL-bounded mark: 0x00 "nevr_observe_build" 0x00. The bounds keep a longer string that only
// contains the text from counting as the mark.
var observeMark = []byte("\x00" + observeMarkText + "\x00")

// Spec describes one kind of Quest APK.
type Spec struct {
	Kind        string   // "observe", "profiling", "reference", "release", "combat", ...
	Stamp       string   // the variant word the build is stamped with, e.g. "observe"
	BasePin     string   // the pins name of the base, e.g. "REFERENCE_APK"
	BaseSHA256  string   // lowercase hex sha256 the base must have
	Libs        []string // required redirect or script libraries (APK entry names); empty means none
	SwitchList  string   // the name of the kind's switch list, for the kind's build; Check does not read it
	MustHold    []string // APK entry names the kind must hold
	MustNotHold []string // APK entry names the kind must not hold
	// Package is the package name a shipped APK of the kind must carry (its AndroidManifest.xml, read from aapt2's
	// badging): a build with another package is refused by the headset as an incompatible update (incident I13: a combat
	// APK carrying com.readyatdawn.afk). register refuses an empty one, and Check refuses it for a shipped kind.
	Package string
	// Label is the launcher label a shipped APK of the kind must carry (read from the same badging): ProductLabel for the
	// release, observe, profiling and combat kinds. Check refuses another label for a shipped kind that names one; a kind
	// with no Label (the reference kind, an Input kind) is not checked on it.
	Label string
	// Input marks an APK the repack reads (the reference base), not one it ships: Check skips the stamp and the
	// observe-shim rules, the package rule and the label rule for it, because the base carries no stamp and is not the
	// APK the headset installs. Every shipped kind leaves it false.
	Input bool
}

// Refusal is one reason an APK or a base file does not fit its kind.
type Refusal struct {
	Kind   string
	Entry  string // the APK entry, or the base path, the refusal is about
	Reason string
}

var (
	registryMu sync.Mutex
	registry   = map[string]Spec{}
)

// register adds s under s.Kind. Each kind file calls register from its init(). A second registration of a kind, or a
// kind with no Package, panics: either is a programming error that must stop the tool before it checks anything.
func register(s Spec) {
	if s.Package == "" {
		panic(fmt.Sprintf("questapk/spec: kind %q is registered with no Package", s.Kind))
	}
	registryMu.Lock()
	defer registryMu.Unlock()
	if _, ok := registry[s.Kind]; ok {
		panic(fmt.Sprintf("questapk/spec: kind %q is registered twice", s.Kind))
	}
	registry[s.Kind] = s
}

// Get returns the registered spec for kind, or an error naming the kind.
func Get(kind string) (Spec, error) {
	registryMu.Lock()
	defer registryMu.Unlock()
	s, ok := registry[kind]
	if !ok {
		return Spec{}, fmt.Errorf("questapk/spec: no spec is registered for kind %q", kind)
	}
	return s, nil
}

// readEntry returns the bytes of the zip entry f.
func readEntry(f *zip.File) ([]byte, error) {
	rc, err := f.Open()
	if err != nil {
		return nil, fmt.Errorf("open %s: %w", f.Name, err)
	}
	defer rc.Close()
	data, err := io.ReadAll(rc)
	if err != nil {
		return nil, fmt.Errorf("read %s: %w", f.Name, err)
	}
	return data, nil
}

// Check reads the signed APK at apk (a zip, read with archive/zip) and returns every refusal, in a fixed order: the
// MustHold entries, then the Libs, then the MustNotHold entries, then the package, then the label, then the stamp, then
// the shim. An Input spec stops after the MustNotHold entries.
func Check(s Spec, apk string) []Refusal {
	zr, err := zip.OpenReader(apk)
	if err != nil {
		return []Refusal{{Kind: s.Kind, Entry: apk, Reason: fmt.Sprintf("%s is not a readable APK: %v", apk, err)}}
	}
	defer zr.Close()
	entries := make(map[string]*zip.File, len(zr.File))
	for _, f := range zr.File {
		entries[f.Name] = f
	}
	refuse := func(entry, reason string) Refusal { return Refusal{Kind: s.Kind, Entry: entry, Reason: reason} }
	var out []Refusal
	for _, name := range s.MustHold {
		if _, ok := entries[name]; !ok {
			out = append(out, refuse(name, "missing from the APK; the kind must hold it"))
		}
	}
	for _, name := range s.Libs {
		if _, ok := entries[name]; !ok {
			out = append(out, refuse(name, "required library missing from the APK"))
		}
	}
	for _, name := range s.MustNotHold {
		if _, ok := entries[name]; ok {
			out = append(out, refuse(name, "present; the kind must not hold it"))
		}
	}
	// An input APK is not a build of ours: it has no stamp and its shim is not ours to mark.
	if s.Input {
		return out
	}
	// A shipped kind with no Package has nothing to compare the APK's package with: a Spec built without register would
	// otherwise pass a badging of `package: name=''`. The package is read from aapt2's badging; a badging that cannot be
	// read is a refusal, never a pass.
	if s.Package == "" {
		out = append(out, refuse(manifestEntry, "the kind has no package to check against; a shipped kind must name its package"))
	} else if badging, err := readBadging(apk); err != nil {
		out = append(out, refuse(manifestEntry, fmt.Sprintf("package could not be read; the kind wants %q: %v", s.Package, err)))
	} else if pkg, err := badgingPackage(badging); err != nil {
		out = append(out, refuse(manifestEntry, fmt.Sprintf("package could not be read; the kind wants %q: %v", s.Package, err)))
	} else if pkg != s.Package {
		out = append(out, refuse(manifestEntry, fmt.Sprintf("package is %q, the kind wants %q", pkg, s.Package)))
	}
	// The launcher label, for a shipped kind that names one, from the same badging; a badging that cannot be read, or
	// that has no application line, is a refusal, never a pass.
	if s.Label != "" {
		if badging, err := readBadging(apk); err != nil {
			out = append(out, refuse(manifestEntry, fmt.Sprintf("label could not be read; the kind wants %q: %v", s.Label, err)))
		} else if label, err := badgingLabel(badging); err != nil {
			out = append(out, refuse(manifestEntry, fmt.Sprintf("label could not be read; the kind wants %q: %v", s.Label, err)))
		} else if label != s.Label {
			out = append(out, refuse(manifestEntry, fmt.Sprintf("label is %q, the kind wants %q", label, s.Label)))
		}
	}
	if f, ok := entries[StampEntry]; !ok {
		out = append(out, refuse(StampEntry, fmt.Sprintf("stamp entry missing from the APK; the kind wants %q", s.Stamp)))
	} else if data, err := readEntry(f); err != nil {
		out = append(out, refuse(StampEntry, fmt.Sprintf("stamp entry could not be read: %v", err)))
	} else if string(data) != s.Stamp {
		out = append(out, refuse(StampEntry, fmt.Sprintf("stamp is %q, the kind wants %q", string(data), s.Stamp)))
	}
	// An absent shim holds no mark.
	var shim []byte
	if f, ok := entries[ShimEntry]; ok {
		data, err := readEntry(f)
		if err != nil {
			return append(out, refuse(ShimEntry, fmt.Sprintf("shim could not be read: %v", err)))
		}
		shim = data
	}
	marked := bytes.Contains(shim, observeMark)
	switch {
	case s.Stamp == observeStamp && !marked:
		out = append(out, refuse(ShimEntry, "the observe kind's shim has no observe mark"))
	case s.Stamp != observeStamp && marked:
		out = append(out, refuse(ShimEntry, fmt.Sprintf("the shim carries the observe mark; the kind's stamp is %q", s.Stamp)))
	}
	return out
}

// fileSHA256 streams the file at path through sha256 and returns the lowercase hex sum; the file is never held whole.
func fileSHA256(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", fmt.Errorf("read %s: %w", path, err)
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

// CheckBase refuses a base file at path whose sha256 is not s.BaseSHA256. A file that cannot be read is refused with
// the path, the pin and the sha256 it must have, so a clean clone is told which file to fetch.
func CheckBase(s Spec, path string) []Refusal {
	got, err := fileSHA256(path)
	if err != nil {
		return []Refusal{{Kind: s.Kind, Entry: path, Reason: fmt.Sprintf(
			"base %s (pin %s) could not be read: %v; it must be the file with sha256 %s", path, s.BasePin, err, s.BaseSHA256)}}
	}
	// An empty BaseSHA256 matches no file's sum: an unpinned spec is refused as a mismatch (KNOWN-WRONG #2943).
	if got == s.BaseSHA256 {
		return nil
	}
	return []Refusal{{Kind: s.Kind, Entry: path, Reason: fmt.Sprintf(
		"base does not match pin %s: sha256 is %s, the pin wants %s", s.BasePin, got, s.BaseSHA256)}}
}
