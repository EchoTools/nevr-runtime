package loadcheck

import (
	"encoding/json"
	"strconv"
	"unicode/utf8"
)

// PluginManifestEntry is the packaged-plugin manifest the repack writes beside the plugins (src/quest/plugin/packaged_plugins.h,
// kManifestFile). Its entries name the plugin libraries the loader opens from the native directory (ADR 0049, rule D7).
const PluginManifestEntry = LibDir + "libnevr_plugin_manifest.so"

// The limits and the schema the loader's parser applies to the manifest (src/quest/plugin/packaged_plugins.h: kMaxManifestBytes,
// kMaxPackagedPlugins; packaged_plugins.cpp, ParseManifest), the length of a sha-256 in hex (IsSha256Hex), and the surrogate
// range of a \u escape (nlohmann's lexer, detail/input/lexer.hpp, the high and low surrogate checks).
const (
	maxManifestBytes   = 64 * 1024
	maxPackagedPlugins = 64
	sha256Digits       = 64
	manifestSchema     = 1
	hexBase            = 16
	hexBits            = 16
	surrogateHighLo    = 0xD800
	surrogateHighHi    = 0xDBFF
	surrogateLowLo     = 0xDC00
	surrogateLowHi     = 0xDFFF
)

// manifestPlugin is one entry of the manifest. A pointer is nil when the loader's parser would refuse the entry for that field.
type manifestPlugin struct {
	Name    *string
	File    *string
	SHA256  *string
	Enabled *bool
	Early   *bool
}

// Inputs the release packager cannot write, so they do not block rule D7 (ADR 0049). Each is pinned by
// TestManifestUnreachableInputsPinTheAnswer in plugin_manifest_test.go, which records what this check answers for it:
//   - a number too large to be finite: the packager writes no number but Schema, the constant 1 (checks.go lines 79 to 89,
//     tools/internal/questrepack/consts.go line 10). In an unknown key this check accepts the document; in schema it refuses it.
//   - a byte-order mark first: the packager's first byte is its opening brace (helpers.go lines 188 to 196, checks.go line 150).
//     This check refuses the document.
//   - a NUL byte and more bytes after the document: the packager writes one value and one newline (Go's encoding/json,
//     stream.go line 235; checks.go lines 146 to 150). This check refuses the document.
//   - nesting deeper than 10000 levels: the packager's depth is three (checks.go lines 79 to 89). This check refuses the document.
//
// Debt, not unreachable, with no issue filed yet: the packager writes a plugin name that is not valid UTF-8 as an escaped U+FFFD
// (Go's encoding/json, encode.go lines 1039 to 1041, through helpers.go lines 188 to 196), and the name check at checks.go lines
// 107 to 108 does not look at UTF-8. The manifest then names a file the staged copy does not have. This check's answer, read from
// the code and not tested: UNRESOLVED for the escaped name, because the APK holds the raw name.
//
// parseManifest reads the manifest the way the loader's parser reads it (src/quest/plugin/packaged_plugins.cpp, ParseManifest):
// keys are looked up exactly, the document is well-formed UTF-8 with no lone surrogate escape (the loader's lexer refuses both),
// and a file folds ASCII letters only when it is compared with another. ok is false on any refusal: the loader uses no part of a
// manifest it refuses, so no plugin of it can be read.
func parseManifest(data []byte) (plugins []manifestPlugin, ok bool) {
	if len(data) > maxManifestBytes || !utf8.Valid(data) {
		return nil, false
	}
	var top map[string]json.RawMessage
	if json.Unmarshal(data, &top) != nil || top == nil || loneSurrogate(data) {
		return nil, false
	}
	var schema *int
	if !field(top, "schema", &schema) || schema == nil || *schema != manifestSchema {
		return nil, false
	}
	var list *[]json.RawMessage
	if !field(top, "plugins", &list) || list == nil || len(*list) > maxPackagedPlugins {
		return nil, false
	}
	seen := make(map[string]bool, len(*list))
	for _, raw := range *list {
		p, good := parsePlugin(raw)
		if !good {
			return nil, false
		}
		// Two entries may not name one file in any case the loader folds.
		key := asciiLower(*p.File)
		if seen[key] {
			return nil, false
		}
		seen[key] = true
		plugins = append(plugins, p)
	}
	return plugins, true
}

// parsePlugin reads one entry: an object with the keys name, file, sha256, enabled and early, each of its type.
func parsePlugin(raw json.RawMessage) (manifestPlugin, bool) {
	var entry map[string]json.RawMessage
	if json.Unmarshal(raw, &entry) != nil || entry == nil {
		return manifestPlugin{}, false
	}
	var p manifestPlugin
	if !field(entry, "name", &p.Name) || !field(entry, "file", &p.File) || !field(entry, "sha256", &p.SHA256) ||
		!field(entry, "enabled", &p.Enabled) || !field(entry, "early", &p.Early) {
		return manifestPlugin{}, false
	}
	if p.Name == nil || *p.Name == "" || p.File == nil || p.SHA256 == nil || p.Enabled == nil || p.Early == nil {
		return manifestPlugin{}, false
	}
	// The file of a packaged plugin is lib<name>.so (plugin_plan.cpp, DefaultFile), one entry of the directory.
	if *p.File != "lib"+*p.Name+".so" || !isOneEntry(*p.File) || !isSHA256Hex(*p.SHA256) {
		return manifestPlugin{}, false
	}
	return p, true
}

// field decodes the value of key in an object. It reports false when the key is absent or its value does not decode into out; a
// JSON null decodes into out, and the caller checks for the nil pointer.
func field(obj map[string]json.RawMessage, key string, out any) bool {
	raw, ok := obj[key]
	return ok && json.Unmarshal(raw, out) == nil
}

// loneSurrogate reports whether a string of the document holds a \u escape that is a lone surrogate: a low surrogate with no high
// one before it, or a high one not followed at once by a low one. The loader's lexer refuses both, and Go's decoder replaces each
// with U+FFFD without an error. It runs once the document has decoded, so every escape it meets is well-formed.
func loneSurrogate(data []byte) bool {
	inString := false
	for i := 0; i < len(data); i++ {
		c := data[i]
		if !inString {
			inString = c == '"'
			continue
		}
		switch c {
		case '"':
			inString = false
		case '\\':
			if i+1 >= len(data) || data[i+1] != 'u' {
				i++ // a one-byte escape: \" \\ \/ \b \f \n \r \t
				continue
			}
			unit := hexUnit(data[i+2 : i+6])
			switch {
			case unit >= surrogateLowLo && unit <= surrogateLowHi:
				return true
			case unit >= surrogateHighLo && unit <= surrogateHighHi:
				if i+12 > len(data) || data[i+6] != '\\' || data[i+7] != 'u' {
					return true
				}
				if low := hexUnit(data[i+8 : i+12]); low < surrogateLowLo || low > surrogateLowHi {
					return true
				}
				i += 6 // the low surrogate's escape, which is read here
			}
			i += 5 // the four hex digits of this escape
		}
	}
	return false
}

// hexUnit is the value of four hex digits, or -1 when they are not four hex digits.
func hexUnit(b []byte) int {
	v, err := strconv.ParseUint(string(b), hexBase, hexBits)
	if err != nil {
		return -1
	}
	return int(v)
}

// asciiLower folds the ASCII letters of s and no other byte, as the loader does (packaged_plugins.cpp, Lower: std::tolower per
// byte in the C locale).
func asciiLower(s string) string {
	b := []byte(s)
	for i, c := range b {
		if c >= 'A' && c <= 'Z' {
			b[i] = c + ('a' - 'A')
		}
	}
	return string(b)
}

// isSHA256Hex reports whether s is a sha-256 written as sixty-four lower-case hex digits.
func isSHA256Hex(s string) bool {
	if len(s) != sha256Digits {
		return false
	}
	for _, c := range s {
		if !(c >= '0' && c <= '9' || c >= 'a' && c <= 'f') {
			return false
		}
	}
	return true
}

// CheckPluginManifest is rule D7, its plugin half: each plugin file the manifest names must be an entry of the APK's native
// directory, whether or not config.yaml enables it (the repack stages every packaged plugin). A manifest the loader's parser
// refuses is one UNREADABLE line. An APK with no manifest packages no plugin, so it has no target.
func CheckPluginManifest(set Set) []Line {
	present := entryMap(set)
	if !present[PluginManifestEntry] {
		return nil
	}
	plugins, ok := parseManifest(set.Files[PluginManifestEntry])
	if !ok {
		return []Line{{Result: "UNREADABLE", Platform: Platform, Kind: "plugin", Name: PluginManifestEntry}}
	}
	var out []Line
	for _, p := range plugins {
		if present[LibDir+*p.File] {
			continue
		}
		out = append(out, Line{
			Result: "UNRESOLVED", Platform: Platform, Kind: "plugin", Name: *p.File,
			NeededBy: PluginManifestEntry + ":" + *p.Name, LookedIn: "apk:" + LibDir,
		})
	}
	return out
}
