// Package loadcheck holds the pure rules of ADR 0049's load check: what a build's game will load, read from the bytes the build
// writes, and whether each of those loads resolves in the set a player has. One rule per file; this file is rule D3, the
// redirect libraries of the Quest combat variant (docs/adr/0049-release-load-check.md, rule D3).
//
// No file is read here: a caller hands the set's entry names and the bytes of the libraries the rule reads.
package loadcheck

import (
	"bytes"
	"errors"
	"fmt"
	"strings"
)

// Platform names the Quest APK's ABI, as the rule reports it.
const Platform = "android-arm64"

// LibDir is the directory of the APK's native libraries; every entry name of the set is under it.
const LibDir = "lib/arm64-v8a/"

// RegistrarEntry is the library that registers the nine redirects: the sentinel, which holds the combat area's registration
// (src/quest/combat/script_redirect.cpp).
const RegistrarEntry = LibDir + "libovrplatformloader.so"

// VariantEntry is the variant stamp beside the sentinel (ADR 0040); its bytes are the variant word.
const VariantEntry = LibDir + "libnevr_build_variant.so"

// literalPrefix opens the literal the registering image carries (ADR 0049, D3): NEVR-SCRIPT-REDIRECT <tail> <hash16>,...
const literalPrefix = "NEVR-SCRIPT-REDIRECT "

// hashDigits is the length of each stock hash the literal names: sixteen lower-case hex digits.
const hashDigits = 16

// literalFields is the number of fields after the keyword: the tail, then the hashes.
const literalFields = 2

// Set is one platform's set as the check reads it: every entry name of the APK, and the bytes of the libraries the rule reads.
type Set struct {
	Entries []string
	Files   map[string][]byte
}

// Line is one finding: a target the game will load that the set does not resolve (UNRESOLVED) or cannot be read (UNREADABLE).
type Line struct {
	Result   string
	Platform string
	Kind     string
	Name     string
	NeededBy string
	LookedIn string
}

// String is the line the check prints (ADR 0049, "Decision"): an UNRESOLVED line names the place that needs it and the places
// looked in; an UNREADABLE line names only its input.
func (l Line) String() string {
	if l.Result == "UNREADABLE" {
		return l.Result + " " + l.Platform + " " + l.Kind + " " + l.Name
	}
	return l.Result + " " + l.Platform + " " + l.Kind + " " + l.Name + " needed_by=" + l.NeededBy + " looked_in=" + l.LookedIn
}

// Redirect is the literal the registering image carries: the tail every redirect name ends in, and the sixteen-digit hash of
// each stock library it redirects.
type Redirect struct {
	Tail   string
	Hashes []string
}

// ReadRedirectLiteral finds the NUL-bounded literal NEVR-SCRIPT-REDIRECT <tail> <hash16>,... in the registering image's bytes.
// It refuses an image without one, an image with two, a literal that is not NUL-bounded, a tail that is not a .so name, and a
// hash that is not sixteen lower-case hex digits.
func ReadRedirectLiteral(image []byte) (Redirect, error) {
	marker := append([]byte{0}, literalPrefix...)
	first := bytes.Index(image, marker)
	if first < 0 {
		return Redirect{}, errors.New("no NEVR-SCRIPT-REDIRECT literal")
	}
	if bytes.Index(image[first+1:], marker) >= 0 {
		return Redirect{}, errors.New("two NEVR-SCRIPT-REDIRECT literals")
	}
	body := image[first+1:]
	end := bytes.IndexByte(body, 0)
	if end < 0 {
		return Redirect{}, errors.New("NEVR-SCRIPT-REDIRECT literal is not NUL-bounded")
	}
	rest := strings.TrimPrefix(string(body[:end]), literalPrefix)
	parts := strings.Split(rest, " ")
	if len(parts) != literalFields {
		return Redirect{}, fmt.Errorf("literal has %d fields after the keyword, want the tail and the hashes", len(parts))
	}
	tail := parts[0]
	if !strings.HasSuffix(tail, ".so") || len(tail) <= len(".so") || strings.ContainsAny(tail, ",/") {
		return Redirect{}, fmt.Errorf("tail %q is not a .so name", tail)
	}
	hashes := strings.Split(parts[1], ",")
	for _, h := range hashes {
		if !isHash16(h) {
			return Redirect{}, fmt.Errorf("hash %q is not sixteen lower-case hex digits", h)
		}
	}
	return Redirect{Tail: tail, Hashes: hashes}, nil
}

func isHash16(h string) bool {
	if len(h) != hashDigits {
		return false
	}
	for _, c := range h {
		if !(c >= '0' && c <= '9' || c >= 'a' && c <= 'f') {
			return false
		}
	}
	return true
}

// runsCombat reports whether the variant stamp runs the folded combat code (ADR 0040, ADR 0046 rule 5): the combat stamps.
func runsCombat(variant string) bool {
	return variant == "q15t" || variant == "combat"
}

// CheckRedirect is rule D3. When the set's variant stamp runs the folded combat code, the registering image's literal names the
// redirect library of each hash, and each must be an entry of the set beside its stock twin lib<hash16>.so
// (docs/reference/load-check-rules.md, section 4). A combat stamp whose registering image is absent or has no readable literal is
// one UNREADABLE line. A set whose stamp runs no combat code has no redirect target.
func CheckRedirect(set Set) []Line {
	if !runsCombat(string(set.Files[VariantEntry])) {
		return nil
	}
	present := make(map[string]bool, len(set.Entries))
	for _, e := range set.Entries {
		present[e] = true
	}
	unreadable := Line{Result: "UNREADABLE", Platform: Platform, Kind: "redirect", Name: RegistrarEntry}
	if !present[RegistrarEntry] {
		return []Line{unreadable}
	}
	redirect, err := ReadRedirectLiteral(set.Files[RegistrarEntry])
	if err != nil {
		return []Line{unreadable}
	}
	needed := RegistrarEntry + ":NEVR-SCRIPT-REDIRECT"
	var out []Line
	for _, h := range redirect.Hashes {
		for _, name := range []string{"lib" + h + redirect.Tail, "lib" + h + ".so"} {
			if present[LibDir+name] {
				continue
			}
			out = append(out, Line{
				Result: "UNRESOLVED", Platform: Platform, Kind: "redirect", Name: name,
				NeededBy: needed, LookedIn: "apk:" + LibDir,
			})
		}
	}
	return out
}
