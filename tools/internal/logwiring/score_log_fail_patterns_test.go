package logwiring

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// #2735: score-log.sh matches each row's fail and pass patterns with a case-sensitive grep -E against the console line the
// runtime writes. Each case takes the runtime's own format literal from its source file (the literal that holds the needle),
// turns its printf conversions into a sample value, and asserts that the row's pattern matches that sample. A pattern that
// misses the literal (by case, by a level prefix, or by a stale bracket) fails here, not as an ABSENT row in a real run.

const (
	scoreLogPassField = 3
	scoreLogFailField = 4
	scoreLogRowSep    = "@@"
	printfSampleValue = "7"
	s38Row            = "S38"
)

var (
	printfConversion = regexp.MustCompile(`%[-+ 0#]*[0-9]*(\.[0-9]+)?(z|l|ll|h)?[a-zA-Z]`)
	// literalEscapes turns the C escapes a format literal may hold into the text the console shows.
	literalEscapes = strings.NewReplacer(`\"`, `"`, `\\`, `\`, `\?`, `?`, `\n`, "")
)

type patternCase struct {
	name   string // the subtest name: the row, the field and the runtime line it reads
	row    string // the score-log.sh row id
	field  int    // scoreLogPassField or scoreLogFailField
	source string // repo-relative file that writes the line
	needle string // text the format literal of that line contains
}

var patternCases = []patternCase{
	// Fixed by #2735: the pattern could not match the runtime's own line.
	{"S23/fail", "S23", scoreLogFailField, "src/runtime/server/gameserver_serverdb.cpp", "[NEVR.GAMESERVER] failed to initiate WebSocket connection"},
	{"S24/fail", "S24", scoreLogFailField, "src/runtime/server/gameserver_callbacks.cpp", "[NEVR.GAMESERVER] error received before registration"},
	{"S42/fail", "S42", scoreLogFailField, "src/runtime/patch/xpid_patch.cpp", "[NEVR.XPID] warn; validation FAILED"},
	{"C06/fail", "C06", scoreLogFailField, "src/modules/token_auth/src/token_auth.cpp", "[NEVR.AUTH] failed to write .credentials.json"},
	{"M05/fail CreateDirectoryW", "M05", scoreLogFailField, "src/modules/platform_compat/src/platform_compat.cpp", "[NEVR.PATCH] failed to install CreateDirectoryW hook"},
	{"M05/fail CreateDirectoryA", "M05", scoreLogFailField, "src/modules/platform_compat/src/platform_compat.cpp", "[NEVR.PATCH] failed to install CreateDirectoryA hook"},
	{"S06/fail unexpected bytes", "S06", scoreLogFailField, "src/runtime/patch/pnsrad_enabler.cpp", "[NEVR.PATCH] pnsrad unexpected bytes"},
	{"S06/fail LdrRegisterDllNotification", "S06", scoreLogFailField, "src/runtime/patch/pnsrad_enabler.cpp", "[NEVR.PATCH] pnsrad LdrRegisterDllNotification failed"},
	{"S06/pass init complete", "S06", scoreLogPassField, "src/runtime/patch/pnsrad_enabler.cpp", "[NEVR.PATCH] pnsrad init complete"},
	// Already matched: pinned, so a change to either side that breaks the match is seen here.
	{"S20/fail login failed", "S20", scoreLogFailField, "src/runtime/log/security_diagnostics.h", "[NEVR.WS] login failed status="},
	{"S29/fail no UPnP devices", "S29", scoreLogFailField, "src/runtime/server/upnp.cpp", "[NEVR.UPNP] No UPnP devices found"},
	{"S30/fail connection error", "S30", scoreLogFailField, "src/runtime/server/telemetry_streamer.cpp", "[NEVR.TELEMETRY] Connection error"},
	{"B04/fail hooks failed", "B04", scoreLogFailField, "src/runtime/patch/binary_bug_fixes.cpp", "[NEVR.PATCH] hooks installed: "},
	{"B07/fail zero game lines", "B07", scoreLogFailField, "src/runtime/log/builtin_filter.cpp", "[NEVR.LOGFILTER] CAPTURED ZERO GAME LINES"},
	{"B09/fail partial dll hooks", "B09", scoreLogFailField, "src/runtime/lifecycle/initialize.cpp", "[NEVR.PATCH] warn; dll load hooks PARTIAL"},
	{"B10/fail veh install", "B10", scoreLogFailField, "src/runtime/lifecycle/crash_recovery.cpp", "[NEVR.CRASH] veh install failed"},
	{"B12/fail HandleCrashDump", "B12", scoreLogFailField, "src/runtime/lifecycle/crash_recovery.cpp", "[NEVR.CRASH] hook failed name=HandleCrashDump"},
	{"C03/fail no http config", "C03", scoreLogFailField, "src/modules/token_auth/src/token_auth.cpp", "[NEVR.AUTH] Missing nevr_http_uri or nevr_http_key"},
	{"C05/fail device auth timed out", "C05", scoreLogFailField, "src/core/device_auth_flow.cpp", "[NEVR.AUTH] Device auth timed out"},
	{"C07/fail cached token expired", "C07", scoreLogFailField, "src/modules/token_auth/src/token_auth.cpp", "[NEVR.AUTH] Cached token expired, no refresh token"},
	{"C08/fail token refresh failed", "C08", scoreLogFailField, "src/modules/token_auth/src/token_auth.cpp", "[NEVR.AUTH] token refresh failed during cache load"},
	{"C12/fail no game base address", "C12", scoreLogFailField, "src/runtime/server/gameserver_callbacks.cpp", "[SAVE_LOADOUT] No game base address"},
	{"M04/fail MSXML6 not installed", "M04", scoreLogFailField, "src/modules/platform_compat/src/platform_compat.cpp", "[NEVR.MODULE] MSXML6 pass-through hook NOT installed"},
	{"P03/fail init failed with code", "P03", scoreLogFailField, "src/runtime/lifecycle/boot.cpp", "[NEVR.MODULE] platform_compat: init failed with code"},
}

// readScoreLog returns the text of tests/smoke/score-log.sh.
func readScoreLog(t *testing.T) string {
	t.Helper()
	b, err := os.ReadFile(filepath.Join(root(t), scoreLog))
	if err != nil {
		t.Fatal(err)
	}
	return string(b)
}

// scoreLogField returns field index of the row id, and fails the test when the row is missing or too short to have it.
func scoreLogField(t *testing.T, script, id string, index int) string {
	t.Helper()
	for _, line := range strings.Split(script, "\n") {
		if !strings.HasPrefix(line, id+scoreLogRowSep) {
			continue
		}
		fields := strings.Split(line, scoreLogRowSep)
		if len(fields) <= index {
			t.Fatalf("%s: row %q has %d fields, want field %d", scoreLog, id, len(fields), index)
		}
		return fields[index]
	}
	t.Fatalf("%s has no %s row", scoreLog, id)
	return ""
}

// closingQuote returns the offset of the first unescaped double quote in s, or -1.
func closingQuote(s string) int {
	for i := 0; i < len(s); i++ {
		if s[i] == '\\' {
			i++
			continue
		}
		if s[i] == '"' {
			return i
		}
	}
	return -1
}

// runtimeLineSample returns the text the runtime's format literal holding needle writes, with each printf conversion
// replaced by a sample value. The literal is read from source, never retyped.
func runtimeLineSample(t *testing.T, source, needle string) string {
	t.Helper()
	b, err := os.ReadFile(filepath.Join(root(t), source))
	if err != nil {
		t.Fatal(err)
	}
	for _, line := range strings.Split(string(b), "\n") {
		at := strings.Index(line, needle)
		if at < 0 {
			continue
		}
		open := strings.LastIndex(line[:at], `"`)
		if open < 0 {
			continue
		}
		end := closingQuote(line[at:])
		if end < 0 {
			t.Fatalf("%s: the literal holding %q does not close on its line", source, needle)
		}
		literal := line[open+1 : at+end]
		return printfConversion.ReplaceAllString(literalEscapes.Replace(literal), printfSampleValue)
	}
	t.Fatalf("%s writes no line holding %q (#2735)", source, needle)
	return ""
}

// matchFailure returns why pattern cannot match the runtime line sample, or "" when it matches. An empty pattern is refused:
// grep -E with an empty pattern matches every line, so it would score every run.
func matchFailure(pattern, sample string) string {
	if pattern == "" {
		return "the pattern is empty: nothing to match"
	}
	re, err := regexp.Compile(pattern)
	if err != nil {
		return "the pattern does not compile: " + err.Error()
	}
	if !re.MatchString(sample) {
		return "the pattern does not match the runtime line"
	}
	return ""
}

func TestMatchFailureRefusesAnEmptyOrMismatchedPattern(t *testing.T) {
	cases := []struct {
		name, pattern, sample string
		refused               bool
	}{
		{"empty pattern is refused", "", "[NEVR.X] any line", true},
		{"mismatched pattern is refused", "Failed to x", "failed to x", true},
		{"matching pattern is accepted", "failed to x", "failed to x", false},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := matchFailure(c.pattern, c.sample) != ""; got != c.refused {
				t.Errorf("matchFailure(%q, %q) refused=%v, want %v", c.pattern, c.sample, got, c.refused)
			}
		})
	}
}

func TestScoreLogFailAndPassPatternsMatchTheRuntimeLines(t *testing.T) {
	script := readScoreLog(t)
	for _, c := range patternCases {
		t.Run(c.name, func(t *testing.T) {
			pattern := scoreLogField(t, script, c.row, c.field)
			sample := runtimeLineSample(t, c.source, c.needle)
			if why := matchFailure(pattern, sample); why != "" {
				t.Errorf("%s %s pattern %q against the runtime line %q from %s: %s (#2735)", scoreLog, c.row, pattern, sample, c.source, why)
			}
		})
	}
}

// S38's fail pattern named a line no runtime source writes ("listener may leak"). The row keeps no fail pattern.
func TestScoreLogS38HasNoFailPatternBecauseNoRuntimeLineWritesIt(t *testing.T) {
	script := readScoreLog(t)
	if got := scoreLogField(t, script, s38Row, scoreLogFailField); got != "" {
		t.Errorf("%s %s fail pattern is %q: no runtime source writes that line, so the pattern can never match (#2735)", scoreLog, s38Row, got)
	}
}
