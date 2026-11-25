// Command combat-publish is the dry run of the combat set's CDN publish (docs/adr/0045-cdn-texture-delivery.md, decision 5;
// docs/adr/0049-release-load-check.md, section 5). It checks a set that cargo-pack made for the label combat_content, then
// runs cargo-publish with -dry-run, which counts and hashes what it would send and sends nothing.
//
//	go -C tools run ./cmd/combat-publish -set <absolute set dir> -pin <sha256 of its manifest.json.zst> -out <absolute report file>
//
// This command has no upload path: cargo-publish is always run with -dry-run, with every cargo credential removed from its
// environment, and NEVR_CARGO_PREFIX fixed to v2/ (the schema whose labels carry scripts, ADR 0045 decision 5). A set is
// refused, before the dry run starts, in three ways, each exit 1 and named on standard error:
//
//   - no set: -set is not a directory, or holds no manifest.json.zst, or holds no blobs directory;
//   - unpinned file: -pin is not lower-case hex, the manifest frame does not hash to it, or the set's root holds an entry
//     other than manifest.json.zst and blobs (nothing pins it);
//   - wrong label: the manifest's labels are not exactly the one label combat_content.
//
// A manifest that is not a zstd frame of JSON is refused as bad manifest. A dry run that fails refuses too. Exit 2 is a
// usage error (a relative path, or a missing flag). On success -out holds one line of checks, then cargo-publish's dry-run
// summary, and standard output is one JSON line naming the report and its sha256.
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
	Check          string `json:"check"`
	Label          string `json:"label"`
	ManifestSHA256 string `json:"manifest_sha256"`
	Entries        int    `json:"entries"`
	EmptyRecords   int    `json:"empty_records"`
	Scripts        int    `json:"scripts"`
}

// manifestText is the part of the manifest the checks read (src/cdn/cdn_manifest.h): its labels and their lists.
type manifestText struct {
	Labels map[string]struct {
		Entries []json.RawMessage `json:"entries"`
		Empty   []json.RawMessage `json:"empty"`
		Scripts []json.RawMessage `json:"scripts"`
	} `json:"labels"`
}

// checkSet refuses a set that is missing, unpinned or holds another label than combat_content, and returns the counts of a
// set that passes.
func checkSet(dir, pin string) (checked, error) {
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
	if !hexName.MatchString(pin) {
		return checked{}, refuse(refusedUnpinned, "-pin must be the manifest's sha256 as %d lower-case hex characters", sha256HexLen)
	}
	raw, err := os.ReadFile(frame)
	if err != nil {
		return checked{}, refuse(refusedNoSet, "read %s: %v", frame, err)
	}
	sum := sha256.Sum256(raw)
	got := hex.EncodeToString(sum[:])
	if got != pin {
		return checked{}, refuse(refusedUnpinned, "%s hashes to %s, not the pin %s", manifestName, got, pin)
	}
	dec, err := zstd.NewReader(nil)
	if err != nil {
		return checked{}, err
	}
	defer dec.Close()
	text, err := dec.DecodeAll(raw, nil)
	if err != nil {
		return checked{}, refuse(refusedManifest, "%s is not a zstd frame: %v", manifestName, err)
	}
	var m manifestText
	if err := json.Unmarshal(text, &m); err != nil {
		return checked{}, refuse(refusedManifest, "%s does not parse as JSON: %v", manifestName, err)
	}
	names := make([]string, 0, len(m.Labels))
	for n := range m.Labels {
		names = append(names, n)
	}
	sort.Strings(names)
	if len(names) != 1 || names[0] != combatLabel {
		return checked{}, refuse(refusedLabel, "the set holds labels %s; it must hold exactly %s", strings.Join(names, ","), combatLabel)
	}
	l := m.Labels[combatLabel]
	return checked{
		Check:          "pass",
		Label:          combatLabel,
		ManifestSHA256: got,
		Entries:        len(l.Entries),
		EmptyRecords:   len(l.Empty),
		Scripts:        len(l.Scripts),
	}, nil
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
	if set == "" || out == "" {
		fmt.Fprintln(stderr, "combat-publish: -set and -out are required")
		return exitUsage
	}
	if !filepath.IsAbs(set) || !filepath.IsAbs(out) {
		fmt.Fprintln(stderr, "combat-publish: -set and -out must be absolute paths")
		return exitUsage
	}
	c, err := checkSet(set, pin)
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
		Report string `json:"report"`
		SHA256 string `json:"sha256"`
	}{Report: out, SHA256: hex.EncodeToString(sum[:])})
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
	flag.Parse()
	os.Exit(run(os.Stdout, os.Stderr, execRunner, os.Environ(), *set, *pin, *out))
}
