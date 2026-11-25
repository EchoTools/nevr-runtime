// Command combat-publish is the dry run of the combat set's CDN publish (docs/adr/0045-cdn-texture-delivery.md, decision 5;
// docs/adr/0049-release-load-check.md, section 5). It checks a set that cargo-pack made for the label combat_content, then
// runs cargo-publish with -dry-run, which counts and hashes what it would send and sends nothing.
//
//	go -C tools run ./cmd/combat-publish -set <absolute set dir> -pin <sha256 of its manifest.json.zst> -out <absolute report file>
//	    [-base <absolute live base manifest.json.zst> -base-sha256 <sha256 of the base's manifest.json.zst>]
//
// This command has no upload path: cargo-publish is always run with -dry-run, with every cargo credential removed from its
// environment, and NEVR_CARGO_PREFIX fixed to v2/ (the schema whose labels carry scripts, ADR 0045 decision 5). A set is
// refused, before the dry run starts, in four ways, each exit 1 and named on standard error:
//
//   - no set: -set is not a directory, or holds no manifest.json.zst, or holds no blobs directory;
//   - unpinned file: -pin is not lower-case hex, the manifest frame does not hash to it, or the set's root holds an entry
//     other than manifest.json.zst and blobs (nothing pins it);
//   - wrong label: without -base, the manifest's labels are not exactly the one label combat_content; with -base, it lacks
//     combat_content;
//   - base mismatch: with -base, a label other than combat_content is not in the base, or its value differs from the
//     base's label of the same name (compared by decoded value, not bytes), or the base is not a manifest file.
//
// -base and -base-sha256 go together: the base is a live manifest the merged set rides on (its labels besides combat_content
// are the live ones). With them, the diff of combat_content against the base's combat_content (added, removed, changed,
// unchanged records, the keys of the removed and changed ones, and the names of the scripts the set lists) is checked and
// printed in the one standard-output object. A manifest that is not a zstd frame of JSON is refused as bad manifest. A dry
// run that fails refuses too. Exit 2 is a usage error (a relative path, or a missing flag). On success -out holds one line of
// checks, then cargo-publish's dry-run summary, and standard output is one JSON object naming the report and its sha256
// (and the diff, with -base).
//
// Producing the set is a separate step: cargo-pack -content-pack <pack dir> -label combat_content -platform <platform>
// -out <set> -max-window <bytes>, whose window is the stock chunks' largest (cargo-extract prints it as stock_frames.max_window).
package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"regexp"
	"sort"
	"strings"

	"github.com/klauspost/compress/zstd"
)

const (
	combatLabel       = "combat_content"
	schemaPrefix      = "v2/"
	manifestName      = "manifest.json.zst"
	plainManifestName = "manifest.json"
	blobsName         = "blobs"
	cargoEnvPrefix    = "NEVR_CARGO_"
	reportPerm        = 0o644
	sha256HexLen      = 64
	exitOK            = 0
	exitRefused       = 1
	exitUsage         = 2
	refusedNoSet      = "no set"
	refusedUnpinned   = "unpinned file"
	refusedLabel      = "wrong label"
	refusedBase       = "base mismatch"
	refusedManifest   = "bad manifest"
	refusedPublish    = "dry run failed"
)

var hexName = regexp.MustCompile(fmt.Sprintf("^[0-9a-f]{%d}$", sha256HexLen))

// refusal is a set the command will not publish, with the check that refused it.
type refusal struct {
	kind string
	msg  string
}

func (r refusal) Error() string { return r.kind + ": " + r.msg }

func refuse(kind, format string, args ...any) error {
	return refusal{kind: kind, msg: fmt.Sprintf(format, args...)}
}

// checked is what the checks read from a set that passed; it is the first line of the report.
type checked struct {
	Check          string      `json:"check"`
	Label          string      `json:"label"`
	ManifestSHA256 string      `json:"manifest_sha256"`
	Entries        int         `json:"entries"`
	EmptyRecords   int         `json:"empty_records"`
	Scripts        int         `json:"scripts"`
	Diff           *combatDiff `json:"diff,omitempty"`
}

// baseSpec names the live base manifest a set is widened onto (-base, -base-sha256); an empty path is no base.
type baseSpec struct {
	path string
	pin  string
}

// combatDiff is combat_content against the base's combat_content. A record is keyed platform|type|name; changed means
// its sha256 differs.
type combatDiff struct {
	BaseSHA256  string   `json:"base_sha256"`
	Added       int      `json:"added"`
	Removed     int      `json:"removed"`
	Changed     int      `json:"changed"`
	Unchanged   int      `json:"unchanged"`
	RemovedKeys []string `json:"removed_keys"`
	ChangedKeys []string `json:"changed_keys"`
	Scripts     []string `json:"scripts"`
}

// manifestDoc is the part of a manifest the checks read (src/cdn/cdn_manifest.h): its labels, each kept as raw JSON so a
// label can be compared by value.
type manifestDoc struct {
	Labels map[string]json.RawMessage `json:"labels"`
}

// labelDoc is one label: its records (entries, and the records of 0 bytes) and its scripts.
type labelDoc struct {
	Entries []record `json:"entries"`
	Empty   []record `json:"empty"`
	Scripts []script `json:"scripts"`
}

// record is one entries or empty record of a label; a record of 0 bytes has no sha256.
type record struct {
	Platform string `json:"platform"`
	Type     string `json:"type"`
	Name     string `json:"name"`
	SHA256   string `json:"sha256"`
}

// script is one scripts entry of a label.
type script struct {
	Name string `json:"name"`
}

// readManifest reads the manifest frame at frame, checks it against pin (the lower-case hex sha256 of the frame; what names
// the pin's flag in a refusal) and returns the frame's sha256 and its labels.
func readManifest(frame, pin, what string) (string, map[string]json.RawMessage, error) {
	if !hexName.MatchString(pin) {
		return "", nil, refuse(refusedUnpinned, "%s must be the manifest's sha256 as %d lower-case hex characters", what, sha256HexLen)
	}
	raw, err := os.ReadFile(frame)
	if err != nil {
		return "", nil, refuse(refusedNoSet, "read %s: %v", frame, err)
	}
	sum := sha256.Sum256(raw)
	got := hex.EncodeToString(sum[:])
	if got != pin {
		return "", nil, refuse(refusedUnpinned, "%s hashes to %s, not the pin %s", frame, got, pin)
	}
	dec, err := zstd.NewReader(nil)
	if err != nil {
		return "", nil, err
	}
	defer dec.Close()
	text, err := dec.DecodeAll(raw, nil)
	if err != nil {
		return "", nil, refuse(refusedManifest, "%s is not a zstd frame: %v", frame, err)
	}
	var m manifestDoc
	if err := json.Unmarshal(text, &m); err != nil {
		return "", nil, refuse(refusedManifest, "%s does not parse as JSON: %v", frame, err)
	}
	return got, m.Labels, nil
}

// sortedNames is the label names of a manifest, in order.
func sortedNames(labels map[string]json.RawMessage) []string {
	names := make([]string, 0, len(labels))
	for n := range labels {
		names = append(names, n)
	}
	sort.Strings(names)
	return names
}

// decodeLabel reads one label's records and scripts.
func decodeLabel(raw json.RawMessage) (labelDoc, error) {
	var l labelDoc
	err := json.Unmarshal(raw, &l)
	return l, err
}

// sameValue reports whether two JSON texts hold the same value, whatever their spacing and key order.
func sameValue(a, b json.RawMessage) bool {
	var av, bv any
	if json.Unmarshal(a, &av) != nil || json.Unmarshal(b, &bv) != nil {
		return false
	}
	return reflect.DeepEqual(av, bv)
}

// recordKey is a record's name in a diff: platform|type|name.
func recordKey(r record) string { return r.Platform + "|" + r.Type + "|" + r.Name }

// recordSums maps each record of a label to its sha256; a record of 0 bytes maps to "". A key that is in both arrays keeps
// the entry's sha256.
func recordSums(l labelDoc) map[string]string {
	m := make(map[string]string, len(l.Entries)+len(l.Empty))
	for _, r := range l.Empty {
		m[recordKey(r)] = ""
	}
	for _, r := range l.Entries {
		m[recordKey(r)] = r.SHA256
	}
	return m
}

// diffCombat counts the records of set against base, and names the removed and the changed ones, in key order.
func diffCombat(set, base labelDoc) *combatDiff {
	s, b := recordSums(set), recordSums(base)
	d := &combatDiff{RemovedKeys: []string{}, ChangedKeys: []string{}}
	for k, sum := range s {
		bsum, ok := b[k]
		switch {
		case !ok:
			d.Added++
		case bsum != sum:
			d.Changed++
			d.ChangedKeys = append(d.ChangedKeys, k)
		default:
			d.Unchanged++
		}
	}
	for k := range b {
		if _, ok := s[k]; !ok {
			d.Removed++
			d.RemovedKeys = append(d.RemovedKeys, k)
		}
	}
	sort.Strings(d.ChangedKeys)
	sort.Strings(d.RemovedKeys)
	return d
}

// scriptNames is the names of a label's scripts, in the manifest's order.
func scriptNames(l labelDoc) []string {
	names := make([]string, 0, len(l.Scripts))
	for _, s := range l.Scripts {
		names = append(names, s.Name)
	}
	return names
}

// checkSet refuses a set that is missing, unpinned or holds another label than combat_content, and returns the counts of a
// set that passes.
func checkSet(dir, pin string) (checked, error) { return checkSetWithBase(dir, pin, baseSpec{}) }

// checkSetWithBase is checkSet for a set widened onto base: the set's labels besides combat_content must each be in the base
// and equal to it in value, and the returned checked carries the diff of combat_content against the base's.
func checkSetWithBase(dir, pin string, base baseSpec) (checked, error) {
	if fi, err := os.Stat(dir); err != nil || !fi.IsDir() {
		return checked{}, refuse(refusedNoSet, "%s is not a directory", dir)
	}
	frame := filepath.Join(dir, manifestName)
	if _, err := os.Stat(frame); err != nil {
		return checked{}, refuse(refusedNoSet, "%s holds no %s", dir, manifestName)
	}
	if fi, err := os.Stat(filepath.Join(dir, blobsName)); err != nil || !fi.IsDir() {
		return checked{}, refuse(refusedNoSet, "%s holds no %s directory", dir, blobsName)
	}
	entries, err := os.ReadDir(dir)
	if err != nil {
		return checked{}, refuse(refusedNoSet, "read %s: %v", dir, err)
	}
	for _, e := range entries {
		if n := e.Name(); n != manifestName && n != blobsName {
			return checked{}, refuse(refusedUnpinned, "%s holds %q, which is neither %s nor %s; no pin covers it", dir, n, manifestName, blobsName)
		}
	}
	got, labels, err := readManifest(frame, pin, "-pin")
	if err != nil {
		return checked{}, err
	}
	names := sortedNames(labels)
	if base.path == "" {
		if len(names) != 1 || names[0] != combatLabel {
			return checked{}, refuse(refusedLabel, "the set holds labels %s; it must hold exactly %s", strings.Join(names, ","), combatLabel)
		}
	} else if _, ok := labels[combatLabel]; !ok {
		return checked{}, refuse(refusedLabel, "the set holds labels %s; it must hold %s", strings.Join(names, ","), combatLabel)
	}
	setDoc, err := decodeLabel(labels[combatLabel])
	if err != nil {
		return checked{}, refuse(refusedManifest, "label %s does not parse: %v", combatLabel, err)
	}
	c := checked{
		Check:          "pass",
		Label:          combatLabel,
		ManifestSHA256: got,
		Entries:        len(setDoc.Entries),
		EmptyRecords:   len(setDoc.Empty),
		Scripts:        len(setDoc.Scripts),
	}
	if base.path == "" {
		return c, nil
	}
	baseSum, baseLabels, err := readBase(base)
	if err != nil {
		return checked{}, err
	}
	for _, n := range names {
		if n == combatLabel {
			continue
		}
		bl, ok := baseLabels[n]
		if !ok {
			return checked{}, refuse(refusedBase, "label %s is not in the base %s", n, base.path)
		}
		if !sameValue(labels[n], bl) {
			return checked{}, refuse(refusedBase, "label %s differs from the base's %s", n, base.path)
		}
	}
	baseDoc := labelDoc{}
	if bc, ok := baseLabels[combatLabel]; ok {
		if baseDoc, err = decodeLabel(bc); err != nil {
			return checked{}, refuse(refusedManifest, "base label %s does not parse: %v", combatLabel, err)
		}
	}
	d := diffCombat(setDoc, baseDoc)
	d.BaseSHA256 = baseSum
	d.Scripts = scriptNames(setDoc)
	c.Diff = d
	return c, nil
}

// readBase reads the base manifest a set is widened onto, checked against its pin.
func readBase(base baseSpec) (string, map[string]json.RawMessage, error) {
	if fi, err := os.Stat(base.path); err != nil || fi.IsDir() {
		return "", nil, refuse(refusedBase, "%s is not a manifest file", base.path)
	}
	return readManifest(base.path, base.pin, "-base-sha256")
}

// runner runs a program with an environment and returns its standard output.
type runner func(name string, args []string, env []string) ([]byte, error)

// execRunner is the real runner: the dry run's own standard error goes to this process's.
func execRunner(name string, args []string, env []string) ([]byte, error) {
	cmd := exec.Command(name, args...)
	cmd.Env = env
	cmd.Stderr = os.Stderr
	return cmd.Output()
}

// dryRunEnv is the environment cargo-publish gets: the caller's, without any NEVR_CARGO_ variable, and the prefix.
func dryRunEnv(environ []string, prefix string) []string {
	env := make([]string, 0, len(environ)+1)
	for _, kv := range environ {
		if !strings.HasPrefix(kv, cargoEnvPrefix) {
			env = append(env, kv)
		}
	}
	return append(env, "NEVR_CARGO_PREFIX="+prefix)
}

// writeReport creates the report file and refuses to replace one that exists.
func writeReport(path string, data []byte) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, reportPerm)
	if err != nil {
		return err
	}
	if _, err := f.Write(data); err != nil {
		f.Close()
		return err
	}
	return f.Close()
}

// run checks the set, runs the dry run and writes the report. It returns the exit code.
func run(stdout, stderr io.Writer, dry runner, environ []string, set, pin, out string) int {
	return runWithBase(stdout, stderr, dry, environ, set, pin, out, baseSpec{})
}

// runWithBase is run for a set widened onto base (-base, -base-sha256); an empty base is run.
func runWithBase(stdout, stderr io.Writer, dry runner, environ []string, set, pin, out string, base baseSpec) int {
	if set == "" || out == "" {
		fmt.Fprintln(stderr, "combat-publish: -set and -out are required")
		return exitUsage
	}
	if !filepath.IsAbs(set) || !filepath.IsAbs(out) {
		fmt.Fprintln(stderr, "combat-publish: -set and -out must be absolute paths")
		return exitUsage
	}
	if (base.path == "") != (base.pin == "") {
		fmt.Fprintln(stderr, "combat-publish: -base and -base-sha256 go together")
		return exitUsage
	}
	if base.path != "" && !filepath.IsAbs(base.path) {
		fmt.Fprintln(stderr, "combat-publish: -base must be an absolute path")
		return exitUsage
	}
	c, err := checkSetWithBase(set, pin, base)
	if err != nil {
		fmt.Fprintln(stderr, "combat-publish: refused:", err)
		return exitRefused
	}
	summary, err := dry("go", []string{"run", "./cmd/cargo-publish", "-dir", set, "-dry-run"}, dryRunEnv(environ, schemaPrefix))
	if err != nil {
		fmt.Fprintln(stderr, "combat-publish: refused:", refuse(refusedPublish, "%v", err))
		return exitRefused
	}
	line, err := json.Marshal(c)
	if err != nil {
		fmt.Fprintln(stderr, "combat-publish:", err)
		return exitRefused
	}
	var report bytes.Buffer
	report.Write(line)
	report.WriteByte('\n')
	report.Write(summary)
	if err := writeReport(out, report.Bytes()); err != nil {
		fmt.Fprintln(stderr, "combat-publish: refused:", refuse(refusedPublish, "write report: %v", err))
		return exitRefused
	}
	sum := sha256.Sum256(report.Bytes())
	res, err := json.Marshal(struct {
		Report string      `json:"report"`
		SHA256 string      `json:"sha256"`
		Diff   *combatDiff `json:"diff,omitempty"`
	}{Report: out, SHA256: hex.EncodeToString(sum[:]), Diff: c.Diff})
	if err != nil {
		fmt.Fprintln(stderr, "combat-publish:", err)
		return exitRefused
	}
	fmt.Fprintln(stdout, string(res))
	return exitOK
}

func main() {
	set := flag.String("set", "", "absolute path of the set cargo-pack made for the label combat_content")
	pin := flag.String("pin", "", "the sha256 the set's manifest.json.zst must hold (lower-case hex)")
	out := flag.String("out", "", "absolute path of the dry-run report to write; an existing file is refused")
	base := flag.String("base", "", "absolute path of the live base's manifest.json.zst; the set's other labels must equal its labels in value")
	basePin := flag.String("base-sha256", "", "the sha256 the base's manifest.json.zst must hold (lower-case hex)")
	flag.Parse()
	os.Exit(runWithBase(os.Stdout, os.Stderr, execRunner, os.Environ(), *set, *pin, *out, baseSpec{path: *base, pin: *basePin}))
}
