package questpins

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const (
	pinnedName   = "RELEASE_DELTA_C32EC08C5D"
	otherName    = "WAVE2_BASE"
	greeting     = "hello"
	greetingSha  = "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"
	wrongSha     = "0000000000000000000000000000000000000000000000000000000000000001"
	pinsFileName = "pins.cmake"
	testFileMode = 0o600
	pinCount     = 2
	dupLineNo    = ":2:"
)

func writeFile(t *testing.T, name, content string) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), name)
	if err := os.WriteFile(path, []byte(content), testFileMode); err != nil {
		t.Fatal(err)
	}
	return path
}

func pinLine(name, sha string) string {
	return `set(NEVR_PIN_` + name + `_SHA256 "` + sha + `")` + "\n"
}

func TestLoadReadsEveryPinAndSkipsCommentsAndBlankLines(t *testing.T) {
	content := "# header comment\n\n" + pinLine(pinnedName, greetingSha) + pinLine(otherName, wrongSha)
	pins, err := Load(writeFile(t, pinsFileName, content))
	if err != nil {
		t.Fatalf("Load: %v", err)
	}
	if got := pins[pinnedName]; got != greetingSha {
		t.Errorf("pins[%s] = %q, want %q", pinnedName, got, greetingSha)
	}
	if got := pins[otherName]; got != wrongSha {
		t.Errorf("pins[%s] = %q, want %q", otherName, got, wrongSha)
	}
	if len(pins) != pinCount {
		t.Errorf("len(pins) = %d, want %d", len(pins), pinCount)
	}
}

func TestLoadRefusesAMalformedPinLineAndNamesItsLine(t *testing.T) {
	cases := map[string]string{
		"uppercase hex":  `set(NEVR_PIN_X_SHA256 "` + strings.ToUpper(greetingSha) + `")`,
		"short hex":      `set(NEVR_PIN_X_SHA256 "2cf24dba")`,
		"no set wrapper": `NEVR_PIN_X_SHA256 "` + greetingSha + `"`,
		"other command":  `include(other.cmake)`,
	}
	for label, line := range cases {
		t.Run(label, func(t *testing.T) {
			content := pinLine(otherName, wrongSha) + line + "\n"
			_, err := Load(writeFile(t, pinsFileName, content))
			if err == nil {
				t.Fatal("Load accepted a malformed line")
			}
			if !strings.Contains(err.Error(), ":2:") {
				t.Errorf("error %q does not name line 2", err)
			}
		})
	}
}

func TestLoadRefusesADuplicatePin(t *testing.T) {
	content := pinLine(pinnedName, greetingSha) + pinLine(pinnedName, wrongSha)
	_, err := Load(writeFile(t, pinsFileName, content))
	if err == nil || !strings.Contains(err.Error(), pinnedName) {
		t.Fatalf("Load did not refuse the duplicate pin %s: %v", pinnedName, err)
	}
	if !strings.Contains(err.Error(), dupLineNo) {
		t.Errorf("error %q does not name the duplicate's line 2", err)
	}
}

func TestVerifyAcceptsAFileThatMatchesItsPin(t *testing.T) {
	pins := Pins{pinnedName: greetingSha}
	path := writeFile(t, "input.bin", greeting)
	if err := Verify(pins, pinnedName, path); err != nil {
		t.Fatalf("Verify refused a matching file: %v", err)
	}
}

func TestVerifyNamesThePinAndBothShasOnAMismatch(t *testing.T) {
	pins := Pins{pinnedName: wrongSha}
	path := writeFile(t, "input.bin", greeting)
	err := Verify(pins, pinnedName, path)
	if err == nil {
		t.Fatal("Verify accepted a file whose sha256 differs from its pin")
	}
	for _, want := range []string{pinnedName, wrongSha, greetingSha} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("error %q does not contain %q", err, want)
		}
	}
}

func TestVerifyRefusesAPinThatIsNotInThePinsFile(t *testing.T) {
	err := Verify(Pins{}, pinnedName, writeFile(t, "input.bin", greeting))
	if err == nil || !strings.Contains(err.Error(), pinnedName) {
		t.Fatalf("Verify did not name the missing pin %s: %v", pinnedName, err)
	}
}

func TestVerifyRefusesAMissingFile(t *testing.T) {
	missing := filepath.Join(t.TempDir(), "absent.bin")
	err := Verify(Pins{pinnedName: greetingSha}, pinnedName, missing)
	if err == nil {
		t.Fatal("Verify accepted a file that does not exist")
	}
	// A clean clone that lacks the file is told which file, which pin and which sha256 it needs.
	for _, want := range []string{missing, pinnedName, greetingSha} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("error %q does not contain %q", err, want)
		}
	}
}

// Both inputs fail. An implementation that reports the last failure, or every failure, names otherName too and fails here.
func TestCheckInputsRefusesAtTheFirstBadInputAndNamesIt(t *testing.T) {
	pins := Pins{pinnedName: greetingSha, otherName: wrongSha}
	first := writeFile(t, "first.bin", "not hello")
	second := writeFile(t, "second.bin", "not hello either")
	err := CheckInputs(pins, []Input{{Pin: pinnedName, Path: first}, {Pin: otherName, Path: second}})
	if err == nil {
		t.Fatal("CheckInputs accepted bad inputs")
	}
	if !strings.Contains(err.Error(), pinnedName) || strings.Contains(err.Error(), otherName) {
		t.Errorf("error %q does not name only the first failing pin %s", err, pinnedName)
	}
}

func TestCheckInputsAcceptsEveryMatchingInput(t *testing.T) {
	pins := Pins{pinnedName: greetingSha}
	inputs := []Input{{Pin: pinnedName, Path: writeFile(t, "a.bin", greeting)}}
	if err := CheckInputs(pins, inputs); err != nil {
		t.Fatalf("CheckInputs refused matching inputs: %v", err)
	}
}

// greetingSha is the sha256 of greeting: the test fixtures depend on it, so it is checked once here.
func TestGreetingShaIsTheSha256OfGreeting(t *testing.T) {
	sum := sha256.Sum256([]byte(greeting))
	if got := hex.EncodeToString(sum[:]); got != greetingSha {
		t.Fatalf("sha256(%q) = %s, want %s", greeting, got, greetingSha)
	}
}

// The repository's own pins file holds the four inputs of the reference APK construction, by their full sha256.
func TestRepositoryPinsFileHoldsTheReferenceInputs(t *testing.T) {
	pins, err := Load(filepath.Join("..", "..", "..", "cmake", "pins.cmake"))
	if err != nil {
		t.Fatalf("Load repository pins: %v", err)
	}
	want := map[string]string{
		"REFERENCE_10_30_APK":      "d0b51a014647643a30469ed318968b17374f39286b7d9ded5723f39299eedb48",
		"WAVE2_BASE":               "be30121cd6d45d62b26058d04b94941ebb143d80d5f92df81517b57a4d4287e1",
		"RELEASE_DELTA_C32EC08C5D": "4d499b127f6fb2fc02ba8109f3e676714356c06f2fa875fca4c939721b218031",
		"LIBVRAPI_WAVE2":           "1212fcea7837111d7ae8ea835f64399f479a50cde89a0f44a003caedae12466a",
		"REFERENCE_CONSTRUCTION":   "e4bb91559ec447f2b29e0d0e87a9bec1ed6bff20074844893badb903efeea9fd",
	}
	for name, sha := range want {
		if got := pins[name]; got != sha {
			t.Errorf("pins[%s] = %q, want %q", name, got, sha)
		}
	}
}
