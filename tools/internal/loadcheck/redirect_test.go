package loadcheck

import (
	"bytes"
	"strings"
	"testing"
)

// stockNine are the nine stock script libraries a combat build redirects (tools/internal/questrepack/consts.go,
// combatRedirectHashes; src/quest/combat/script_redirect_list.h holds the same list).
var stockNine = []string{
	"37f88adb0d8066f7", "3c11128c3bd783dd", "4b65d1b009973281", "6a0f689e5b91c666", "80461e04c6d82c21",
	"812075466da9e147", "954c89b6c61625f6", "a5c64faa725f2334", "ac4cd8e0a786d5c5",
}

// registrarImage is a registering image that carries the literal for tail and hashes. The fixture is written in the literal's
// form (ADR 0049, D3): the image's own bytes are a prefix, the literal, then a NUL. It is made by hand from the measured facts of
// the hook-profile build, not read from a built image.
func registrarImage(tail string, hashes []string) []byte {
	var b bytes.Buffer
	b.WriteString("\x7fELF-registrar-prefix\x00")
	b.WriteString("\x00NEVR-SCRIPT-REDIRECT " + tail + " " + strings.Join(hashes, ",") + "\x00")
	b.WriteString("\x00trailing-bytes\x00")
	return b.Bytes()
}

// set builds a set of the given entries; the registering image and the variant stamp are added by the caller.
func set(entries []string, files map[string][]byte) Set {
	if files == nil {
		files = map[string][]byte{}
	}
	return Set{Entries: entries, Files: files}
}

func arm64(name string) string { return "lib/arm64-v8a/" + name }

// twins are the stock libraries the APK carries (each redirect needs its stock twin in the same APK).
func twins() []string {
	out := make([]string, 0, len(stockNine))
	for _, h := range stockNine {
		out = append(out, arm64("lib"+h+".so"))
	}
	return out
}

// redirectsWithTail are the redirect libraries the APK carries under one tail.
func redirectsWithTail(tail string) []string {
	out := make([]string, 0, len(stockNine))
	for _, h := range stockNine {
		out = append(out, arm64("lib"+h+tail))
	}
	return out
}

func concat(parts ...[]string) []string {
	var out []string
	for _, p := range parts {
		out = append(out, p...)
	}
	return out
}

// resultsOf returns the lines' results, names and their kinds, for exact comparison.
func namesOf(lines []Line) []string {
	out := make([]string, 0, len(lines))
	for _, l := range lines {
		out = append(out, l.Result+" "+l.Kind+" "+l.Name)
	}
	return out
}

func mustEqual(t *testing.T, got, want []string) {
	t.Helper()
	if strings.Join(got, "\n") != strings.Join(want, "\n") {
		t.Fatalf("lines differ\n got:\n  %s\nwant:\n  %s", strings.Join(got, "\n  "), strings.Join(want, "\n  "))
	}
}

// TestQuestRedirectLibrariesMissingRefused: the hook-profile build of v6.17.0 registers nine redirects and carries none of
// their libraries, so the check names all nine (docs/adr/0049, test TestQuestRedirectLibrariesMissingRefused).
func TestQuestRedirectLibrariesMissingRefused(t *testing.T) {
	entries := concat([]string{RegistrarEntry, VariantEntry}, twins())
	s := set(entries, map[string][]byte{
		RegistrarEntry: registrarImage("_q15t.so", stockNine),
		VariantEntry:   []byte("combat"),
	})
	lines := CheckRedirect(s)
	if len(lines) != len(stockNine) {
		t.Fatalf("want one UNRESOLVED line per stock hash, got %d: %v", len(lines), namesOf(lines))
	}
	for i, h := range stockNine {
		l := lines[i]
		if l.Result != "UNRESOLVED" || l.Platform != Platform || l.Kind != "redirect" || l.Name != "lib"+h+"_q15t.so" {
			t.Fatalf("line %d = %+v, want UNRESOLVED redirect lib%s_q15t.so", i, l, h)
		}
		if !strings.HasPrefix(l.NeededBy, RegistrarEntry+":") {
			t.Fatalf("line %d needed_by = %q, want the registering image", i, l.NeededBy)
		}
	}
}

// TestTailIsReadFromTheLiteral: the expected names follow the literal's tail, not a constant (ADR 0049, D3).
func TestTailIsReadFromTheLiteral(t *testing.T) {
	cases := []struct {
		name    string
		tail    string
		present []string
		want    []string
	}{
		{
			name:    "literal _q15t.so and only _nevr.so present: every name carries the literal's tail",
			tail:    "_q15t.so",
			present: redirectsWithTail("_nevr.so"),
			want:    namesOfUnresolved("_q15t.so"),
		},
		{
			name:    "literal _nevr.so and every _nevr.so present: nothing to report",
			tail:    "_nevr.so",
			present: redirectsWithTail("_nevr.so"),
			want:    nil,
		},
		{
			name:    "literal _nevr.so and only _q15t.so present: every name is _nevr",
			tail:    "_nevr.so",
			present: redirectsWithTail("_q15t.so"),
			want:    namesOfUnresolved("_nevr.so"),
		},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			entries := concat([]string{RegistrarEntry, VariantEntry}, twins(), c.present)
			s := set(entries, map[string][]byte{
				RegistrarEntry: registrarImage(c.tail, stockNine),
				VariantEntry:   []byte("combat"),
			})
			mustEqual(t, namesOf(CheckRedirect(s)), c.want)
		})
	}
}

// namesOfUnresolved is the expected output of a set with none of the nine tail libraries.
func namesOfUnresolved(tail string) []string {
	out := make([]string, 0, len(stockNine))
	for _, h := range stockNine {
		out = append(out, "UNRESOLVED redirect lib"+h+tail)
	}
	return out
}

// TestCombatStampWithoutLiteralRefused: a combat stamp whose registering image carries no literal cannot be read this way
// (ADR 0049, D3, TestCombatStampWithoutLiteralRefused): one UNREADABLE line for the registering image.
func TestCombatStampWithoutLiteralRefused(t *testing.T) {
	s := set([]string{RegistrarEntry, VariantEntry}, map[string][]byte{
		RegistrarEntry: []byte("\x7fELF-registrar-without-literal\x00NEVR-BUILD 6.20.0 deadbeef\x00"),
		VariantEntry:   []byte("combat"),
	})
	lines := CheckRedirect(s)
	mustEqual(t, namesOf(lines), []string{"UNREADABLE redirect " + RegistrarEntry})
}

// TestCombatStampWithoutRegistrarRefused: a combat stamp with no registering image at all is unreadable too.
func TestCombatStampWithoutRegistrarRefused(t *testing.T) {
	s := set([]string{VariantEntry}, map[string][]byte{VariantEntry: []byte("q15t")})
	mustEqual(t, namesOf(CheckRedirect(s)), []string{"UNREADABLE redirect " + RegistrarEntry})
}

// TestNoCombatStampNoRedirectTarget: a stamp that runs no combat code has no redirect target, so the check says nothing,
// with or without a literal (the released v6.17.0 registers nothing: docs/adr/0049, the real-artifact acceptance).
func TestNoCombatStampNoRedirectTarget(t *testing.T) {
	for _, stamp := range []string{"", "arena", "perf-probe", "observe"} {
		s := set([]string{RegistrarEntry}, map[string][]byte{RegistrarEntry: []byte("\x7fELF-no-literal\x00")})
		if stamp != "" {
			s.Entries = append(s.Entries, VariantEntry)
			s.Files[VariantEntry] = []byte(stamp)
		}
		if lines := CheckRedirect(s); len(lines) != 0 {
			t.Fatalf("stamp %q: want no lines, got %v", stamp, namesOf(lines))
		}
	}
}

// TestPassesWhenEveryRedirectResolves: a combat build whose redirects and their stock twins are all present has no line.
func TestPassesWhenEveryRedirectResolves(t *testing.T) {
	entries := concat([]string{RegistrarEntry, VariantEntry}, twins(), redirectsWithTail("_nevr.so"))
	s := set(entries, map[string][]byte{
		RegistrarEntry: registrarImage("_nevr.so", stockNine),
		VariantEntry:   []byte("combat"),
	})
	if lines := CheckRedirect(s); len(lines) != 0 {
		t.Fatalf("want no lines, got %v", namesOf(lines))
	}
}

// missingTwinIndex picks the stock hash whose stock twin the test leaves out.
const missingTwinIndex = 4

// TestStockTwinMissingRefused: a redirect library needs its stock twin in the same APK (docs/reference/load-check-rules.md,
// section 4): a missing twin is an UNRESOLVED line naming the twin.
func TestStockTwinMissingRefused(t *testing.T) {
	missingTwin := stockNine[missingTwinIndex]
	var keep []string
	for _, h := range stockNine {
		if h != missingTwin {
			keep = append(keep, arm64("lib"+h+".so"))
		}
	}
	entries := concat([]string{RegistrarEntry, VariantEntry}, keep, redirectsWithTail("_nevr.so"))
	s := set(entries, map[string][]byte{
		RegistrarEntry: registrarImage("_nevr.so", stockNine),
		VariantEntry:   []byte("combat"),
	})
	mustEqual(t, namesOf(CheckRedirect(s)), []string{"UNRESOLVED redirect lib" + missingTwin + ".so"})
}

// TestMalformedLiteralRefused: a literal whose hash is not sixteen lower-case hex digits is unreadable, not a list of names.
func TestMalformedLiteralRefused(t *testing.T) {
	malformed := []struct {
		name string
		hash string
	}{
		{"fifteen digits", "37f88adb0d8066f"},
		{"upper-case hex", "37F88ADB0D8066F7"},
	}
	for _, c := range malformed {
		t.Run(c.name, func(t *testing.T) {
			bad := append([]string(nil), stockNine...)
			bad[0] = c.hash
			s := set([]string{RegistrarEntry, VariantEntry}, map[string][]byte{
				RegistrarEntry: registrarImage("_nevr.so", bad),
				VariantEntry:   []byte("combat"),
			})
			mustEqual(t, namesOf(CheckRedirect(s)), []string{"UNREADABLE redirect " + RegistrarEntry})
		})
	}
}

// TestReadRedirectLiteral: the parser reads the tail and the hashes the literal carries, and refuses what is not a literal.
func TestReadRedirectLiteral(t *testing.T) {
	got, err := ReadRedirectLiteral(registrarImage("_q15t.so", stockNine))
	if err != nil {
		t.Fatalf("ReadRedirectLiteral: %v", err)
	}
	if got.Tail != "_q15t.so" || strings.Join(got.Hashes, ",") != strings.Join(stockNine, ",") {
		t.Fatalf("got %+v", got)
	}
	if _, err := ReadRedirectLiteral([]byte("\x7fELF no literal here")); err == nil {
		t.Fatal("an image with no literal was read")
	}
	if _, err := ReadRedirectLiteral(registrarImage("_nevr", stockNine)); err == nil {
		t.Fatal("a tail that is not a .so name was read")
	}
}

// TestVariantStampRunsCombat: the other stamp that runs the folded combat code is refused the same way when the literal is missing.
func TestVariantStampRunsCombat(t *testing.T) {
	s := set([]string{RegistrarEntry, VariantEntry}, map[string][]byte{
		RegistrarEntry: []byte("\x7fELF no literal"),
		VariantEntry:   []byte("q15t"),
	})
	mustEqual(t, namesOf(CheckRedirect(s)), []string{"UNREADABLE redirect " + RegistrarEntry})
}

// TestLiteralBoundsRefused: two literals, or one without its closing NUL, are not read.
func TestLiteralBoundsRefused(t *testing.T) {
	two := append(registrarImage("_q15t.so", stockNine), registrarImage("_nevr.so", stockNine)...)
	if _, err := ReadRedirectLiteral(two); err == nil {
		t.Fatal("two literals were read")
	}
	unbounded := []byte("\x00NEVR-SCRIPT-REDIRECT _q15t.so " + strings.Join(stockNine, ","))
	if _, err := ReadRedirectLiteral(unbounded); err == nil {
		t.Fatal("a literal with no closing NUL was read")
	}
}

// TestLineFormat: the printed line is the form ADR 0049 names, field for field.
func TestLineFormat(t *testing.T) {
	l := Line{
		Result:   "UNRESOLVED",
		Platform: Platform,
		Kind:     "redirect",
		Name:     "lib37f88adb0d8066f7_q15t.so",
		NeededBy: RegistrarEntry + ":NEVR-SCRIPT-REDIRECT",
		LookedIn: "apk:lib/arm64-v8a/",
	}
	want := "UNRESOLVED android-arm64 redirect lib37f88adb0d8066f7_q15t.so needed_by=lib/arm64-v8a/libovrplatformloader.so:NEVR-SCRIPT-REDIRECT looked_in=apk:lib/arm64-v8a/"
	if got := l.String(); got != want {
		t.Fatalf("String() = %q\nwant       %q", got, want)
	}
}

// TestCheckedLinesPrintTheADRForm: the lines CheckRedirect returns print exactly the form ADR 0049 names, with their input, the
// place that needs it and the places looked in. The name tests above compare only result, kind and name.
func TestCheckedLinesPrintTheADRForm(t *testing.T) {
	entries := concat([]string{RegistrarEntry, VariantEntry}, twins())
	s := set(entries, map[string][]byte{
		RegistrarEntry: registrarImage("_nevr.so", stockNine),
		VariantEntry:   []byte("combat"),
	})
	lines := CheckRedirect(s)
	if len(lines) != len(stockNine) {
		t.Fatalf("want one UNRESOLVED line per stock hash, got %d", len(lines))
	}
	want := "UNRESOLVED android-arm64 redirect lib" + stockNine[0] + "_nevr.so needed_by=" + RegistrarEntry +
		":NEVR-SCRIPT-REDIRECT looked_in=apk:lib/arm64-v8a/"
	if got := lines[0].String(); got != want {
		t.Fatalf("UNRESOLVED String() = %q\nwant                  %q", got, want)
	}

	unreadable := set([]string{RegistrarEntry, VariantEntry}, map[string][]byte{
		RegistrarEntry: []byte("\x7fELF no literal"),
		VariantEntry:   []byte("combat"),
	})
	got := CheckRedirect(unreadable)
	if len(got) != 1 {
		t.Fatalf("want one UNREADABLE line, got %v", namesOf(got))
	}
	wantUnreadable := "UNREADABLE android-arm64 redirect " + RegistrarEntry
	if s := got[0].String(); s != wantUnreadable {
		t.Fatalf("UNREADABLE String() = %q\nwant                   %q", s, wantUnreadable)
	}
}
