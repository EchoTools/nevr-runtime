package loadcheck

import (
	"fmt"
	"strings"
	"testing"
)

// invalidByte is a byte no UTF-8 sequence contains.
const invalidByte = 0xff

// hexDigits holds every lower-case hex digit, so a fixture hash that is well-formed exercises both of the digit ranges.
const hexDigits = "0123456789abcdef"

// manifestSHA is a well-formed sha-256 for the fixtures below; the rule does not hash the file.
var manifestSHA = strings.Repeat(hexDigits, sha256Digits/len(hexDigits))

// pluginEntry is one entry of the manifest as the repack writes it (src/quest/plugin/packaged_plugins.cpp, ParseManifest).
func pluginEntry(name, file string) string {
	return fmt.Sprintf(`{"early":false,"enabled":true,"file":%q,"name":%q,"sha256":%q}`, file, name, manifestSHA)
}

// manifestDocument is a manifest of schema 1 holding the given entries, in order.
func manifestOf(entries ...string) []byte {
	return []byte(`{"plugins":[` + strings.Join(entries, ",") + `],"schema":1}`)
}

// withManifest is an APK holding the manifest and the given plugin files.
func withManifest(manifest []byte, files ...string) Set {
	entries := map[string][]byte{PluginManifestEntry: manifest}
	for _, f := range files {
		entries[LibDir+f] = []byte("plugin")
	}
	return apk(entries)
}

const pluginLine = "UNRESOLVED android-arm64 plugin %s needed_by=lib/arm64-v8a/libnevr_plugin_manifest.so:%s looked_in=apk:lib/arm64-v8a/"

// TestManifestAbsentNamesNothing: an APK with no manifest packages no plugin, so it has no plugin target.
func TestManifestAbsentNamesNothing(t *testing.T) {
	wantLines(t, CheckPluginManifest(apk(map[string][]byte{LibDir + "libfoo.so": []byte("plugin")})))
}

// TestManifestPluginsResolve: each plugin the manifest names is an entry of the APK: nothing is refused.
func TestManifestPluginsResolve(t *testing.T) {
	set := withManifest(manifestOf(pluginEntry("foo", "libfoo.so")), "libfoo.so")
	wantLines(t, CheckPluginManifest(set))
}

// TestManifestPluginMissingRefused: a plugin the manifest names and the APK lacks is one UNRESOLVED line, naming the manifest
// entry and the plugin as the place that needs it.
func TestManifestPluginMissingRefused(t *testing.T) {
	set := withManifest(manifestOf(pluginEntry("foo", "libfoo.so")))
	wantLines(t, CheckPluginManifest(set), fmt.Sprintf(pluginLine, "libfoo.so", "foo"))
}

// TestManifestEveryMissingPluginNamedInOrder: each missing plugin gets its own line, in manifest order; the present one none.
func TestManifestEveryMissingPluginNamedInOrder(t *testing.T) {
	set := withManifest(manifestOf(
		pluginEntry("bar", "libbar.so"), pluginEntry("foo", "libfoo.so"), pluginEntry("baz", "libbaz.so"),
	), "libfoo.so")
	wantLines(t, CheckPluginManifest(set),
		fmt.Sprintf(pluginLine, "libbar.so", "bar"),
		fmt.Sprintf(pluginLine, "libbaz.so", "baz"),
	)
}

// TestManifestDisabledPluginStillNamed: the rule does not read `enabled`: a packaged plugin the repack staged must be in the
// APK whether or not config turns it on (ADR 0049, D7: each plugin the manifest names).
func TestManifestDisabledPluginStillNamed(t *testing.T) {
	entry := `{"early":false,"enabled":false,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}`
	wantLines(t, CheckPluginManifest(withManifest(manifestOf(entry))), fmt.Sprintf(pluginLine, "libfoo.so", "foo"))
}

// TestManifestNonASCIIIsNotFolded: the loader folds ASCII only (packaged_plugins.cpp, Lower, std::tolower per byte), so two files
// that differ only in a non-ASCII letter are two files, and the loader reads this manifest: nothing is refused.
func TestManifestNonASCIIIsNotFolded(t *testing.T) {
	manifest := manifestOf(pluginEntry("É", "libÉ.so"), pluginEntry("é", "libé.so"))
	wantLines(t, CheckPluginManifest(withManifest(manifest, "libÉ.so", "libé.so")))
}

// TestManifestPairedSurrogatesRead: a surrogate pair is one code point, which the loader reads (lexer.hpp:345 to 355), so it is
// not refused.
func TestManifestPairedSurrogatesRead(t *testing.T) {
	manifest := []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib\ud83d\ude00.so","name":"\ud83d\ude00","sha256":"` + manifestSHA + `"}],"schema":1}`)
	wantLines(t, CheckPluginManifest(withManifest(manifest, "lib😀.so")))
}

// TestManifestEscapedBackslashIsNotAnEscape: an escaped backslash is one character, and the u after it is text, so this manifest
// reads (the note is an unknown key, which the loader ignores).
func TestManifestEscapedBackslashIsNotAnEscape(t *testing.T) {
	manifest := []byte(`{"plugins":[],"note":"\\ud800","schema":1}`)
	wantLines(t, CheckPluginManifest(withManifest(manifest)))
}

// TestManifestFoldsEveryASCIILetter: the duplicate check folds every ASCII letter the loader folds, Z included, so a file in upper
// case and the same file in lower case are one file, and the manifest is refused.
func TestManifestFoldsEveryASCIILetter(t *testing.T) {
	manifest := manifestOf(pluginEntry("z", "libz.so"), pluginEntry("Z", "libZ.so"))
	wantLines(t, CheckPluginManifest(withManifest(manifest)), "UNREADABLE android-arm64 plugin lib/arm64-v8a/libnevr_plugin_manifest.so")
}

// unreachableDepth is a nesting deeper than the Go decoder accepts (encoding/json, maxNestingDepth, 10000 levels).
const unreachableDepth = 10001

// nestedDocument is a manifest whose unknown key holds an array nested n levels deep.
func nestedDocument(n int) []byte {
	return []byte(`{"plugins":[],"schema":1,"x":` + strings.Repeat("[", n) + strings.Repeat("]", n) + `}`)
}

// TestManifestUnreachableInputsPinTheAnswer pins what this check answers for the four manifest inputs that the release packager
// cannot write, so they do not block rule D7. The packager writes the manifest only in writePluginManifest and manifestBytes
// (tools/internal/questrepack/checks.go lines 96 to 150), with the types at checks.go lines 79 to 89, the serializer at
// tools/internal/questrepack/helpers.go lines 188 to 196, and the constant at tools/internal/questrepack/consts.go line 10.
// The tests say what the check answers, not that the check agrees with the loader.
func TestManifestUnreachableInputsPinTheAnswer(t *testing.T) {
	const unreadable = "UNREADABLE android-arm64 plugin lib/arm64-v8a/libnevr_plugin_manifest.so"
	cases := []struct {
		name     string
		manifest []byte
		want     []string
	}{
		// 1. A number too large to be finite. The packager writes no number but Schema, which is the constant 1 (checks.go lines 79
		// to 89, consts.go line 10). In an unknown key the check reads the value as raw text and accepts the document; in schema the
		// decoder refuses it.
		{"number too large in an unknown key", []byte(`{"plugins":[],"schema":1,"x":1e400}`), nil},
		{"number too large in schema", []byte(`{"plugins":[],"schema":1e400}`), []string{unreadable}},
		// 2. A byte-order mark first. The packager's first byte is the opening brace (helpers.go lines 188 to 196, checks.go line 150).
		{"byte-order mark first", []byte("\xef\xbb\xbf" + `{"plugins":[],"schema":1}`), []string{unreadable}},
		// 3. A NUL byte and more bytes after the document. The packager writes one value and one newline (Go's encoding/json,
		// stream.go line 235), and nothing after it (checks.go lines 146 to 150).
		{"NUL and more bytes after the document", []byte(`{"plugins":[],"schema":1}` + "\x00" + "x"), []string{unreadable}},
		// 4. Nesting deeper than 10000 levels. The packager's depth is three (checks.go lines 79 to 89).
		{"nesting deeper than 10000 levels", nestedDocument(unreachableDepth), []string{unreadable}},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			wantLines(t, CheckPluginManifest(withManifest(c.manifest)), c.want...)
		})
	}
}

// TestManifestAtItsLimitsIsRead: a manifest of exactly the largest size the loader reads, and one of exactly the most plugins,
// are read in full: their plugins resolve, and nothing is refused.
func TestManifestAtItsLimitsIsRead(t *testing.T) {
	const prefix = `{"plugins":[],"pad":"`
	const suffix = `","schema":1}`
	padding := strings.Repeat("x", maxManifestBytes-len(prefix)-len(suffix))
	largest := []byte(prefix + padding + suffix)
	if len(largest) != maxManifestBytes {
		t.Fatalf("fixture is %d bytes, want %d", len(largest), maxManifestBytes)
	}
	wantLines(t, CheckPluginManifest(withManifest(largest)))

	entries := make([]string, 0, maxPackagedPlugins)
	files := make([]string, 0, maxPackagedPlugins)
	for i := 0; i < maxPackagedPlugins; i++ {
		name := fmt.Sprintf("p%d", i)
		entries = append(entries, pluginEntry(name, "lib"+name+".so"))
		files = append(files, "lib"+name+".so")
	}
	wantLines(t, CheckPluginManifest(withManifest(manifestOf(entries...), files...)))
}

// TestManifestRefusals: a manifest the loader's parser refuses (src/quest/plugin/packaged_plugins.cpp, ParseManifest) names
// nothing it can be read for: one UNREADABLE line for the manifest.
func TestManifestRefusals(t *testing.T) {
	const unreadable = "UNREADABLE android-arm64 plugin lib/arm64-v8a/libnevr_plugin_manifest.so"
	tooMany := make([]string, maxPackagedPlugins+1)
	for i := range tooMany {
		tooMany[i] = pluginEntry(fmt.Sprintf("p%d", i), fmt.Sprintf("libp%d.so", i))
	}
	cases := map[string][]byte{
		"not json":              []byte(`{"schema":1,`),
		"schema 2":              []byte(`{"plugins":[],"schema":2}`),
		"schema 1.0":            []byte(`{"plugins":[],"schema":1.0}`),
		"no plugins":            []byte(`{"schema":1}`),
		"plugins not an array":  []byte(`{"plugins":{},"schema":1}`),
		"entry without file":    []byte(`{"plugins":[{"enabled":true,"early":false,"name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"file not lib<name>.so": manifestOf(pluginEntry("foo", "libbar.so")),
		"file names a path":     manifestOf(pluginEntry("a/b", "liba/b.so")),
		"empty name":            manifestOf(pluginEntry("", "lib.so")),
		"sha256 upper case":     []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":"foo","sha256":"` + strings.ToUpper(manifestSHA) + `"}],"schema":1}`),
		"sha256 63 digits":      []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA[:sha256Digits-1] + `"}],"schema":1}`),
		"sha256 65 digits":      []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `0"}],"schema":1}`),
		"entry without enabled": []byte(`{"plugins":[{"early":false,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"entry without early":   []byte(`{"plugins":[{"enabled":true,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"enabled not a boolean": []byte(`{"plugins":[{"early":false,"enabled":"yes","file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"duplicate file":        manifestOf(pluginEntry("foo", "libfoo.so"), pluginEntry("FOO", "libFOO.so")),
		"too many plugins":      manifestOf(tooMany...),
		"too large":             []byte(`{"plugins":[],"pad":"` + strings.Repeat("x", maxManifestBytes) + `","schema":1}`),
		// The loader's parser looks keys up exactly (packaged_plugins.cpp, entry.find and doc.find), so a key in another case is absent.
		"top-level key Schema":  []byte(`{"plugins":[],"Schema":1}`),
		"top-level key Plugins": []byte(`{"Plugins":[],"schema":1}`),
		"entry key NAME":        []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","NAME":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"entry key SHA256":      []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":"foo","SHA256":"` + manifestSHA + `"}],"schema":1}`),
		// The loader's lexer refuses ill-formed UTF-8 in a string, and any byte that is not part of the document (nlohmann, lexer.hpp:232).
		"invalid UTF-8 in a name":          []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib` + "\xff" + `.so","name":"` + "\xff" + `","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"invalid UTF-8 after the document": append(manifestOf(), invalidByte),
		// The loader's lexer refuses a surrogate escape that is not a pair (lexer.hpp:361, 367, 375); Go's decoder replaces it with U+FFFD.
		"lone high surrogate":               []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib\ud800.so","name":"\ud800","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"lone low surrogate":                []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib\udc00.so","name":"\udc00","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"high surrogate then not a low one": []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib\ud800\u0041.so","name":"\ud800\u0041","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"lone high surrogate then text":     []byte(`{"plugins":[{"early":false,"enabled":true,"file":"lib\ud800Xudc00.so","name":"\ud800Xudc00","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"schema null":                       []byte(`{"plugins":[],"schema":null}`),
		"plugins null":                      []byte(`{"plugins":null,"schema":1}`),
		"entry name null":                   []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":null,"sha256":"` + manifestSHA + `"}],"schema":1}`),
		"entry file null":                   []byte(`{"plugins":[{"early":false,"enabled":true,"file":null,"name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"entry sha256 null":                 []byte(`{"plugins":[{"early":false,"enabled":true,"file":"libfoo.so","name":"foo","sha256":null}],"schema":1}`),
		"entry enabled null":                []byte(`{"plugins":[{"early":false,"enabled":null,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
		"entry early null":                  []byte(`{"plugins":[{"early":null,"enabled":true,"file":"libfoo.so","name":"foo","sha256":"` + manifestSHA + `"}],"schema":1}`),
	}
	for name, manifest := range cases {
		t.Run(name, func(t *testing.T) {
			wantLines(t, CheckPluginManifest(withManifest(manifest)), unreadable)
		})
	}
}
