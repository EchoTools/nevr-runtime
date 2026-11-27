// Package questpins reads the pinned inputs of the Quest APK construction tool and checks files against them.
//
// The pins are cmake/pins.cmake: one set(NEVR_PIN_<NAME>_SHA256 "<64 lowercase hex>") line per pin, comments and blank
// lines allowed, and no other line. The file is read by this package, not by CMake. A line that is not a pin, or a pin
// named twice, is an error that names the line, so a typo cannot silently drop a pin.
package questpins

import (
	"bufio"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"regexp"
	"strings"
)

// pinPattern matches one pin: the name in capitals, digits and underscores, the sha256 as 64 lowercase hex digits.
var pinPattern = regexp.MustCompile(`^set\(NEVR_PIN_([A-Z0-9_]+)_SHA256 "([0-9a-f]{64})"\)$`)

// The submatches of pinPattern: the pin's name, then its sha256.
const (
	nameGroup = 1
	shaGroup  = 2
)

// Pins maps a pin's name (without the NEVR_PIN_ prefix and _SHA256 suffix) to its sha256 in lowercase hex.
type Pins map[string]string

// Input is one file a construction needs: the pin it must match and the path it was given.
type Input struct {
	Pin  string
	Path string
}

// Load reads the pins file. It refuses the first line that is not a pin, comment or blank, and a pin named twice.
func Load(path string) (Pins, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, fmt.Errorf("pins: %w", err)
	}
	defer f.Close()
	pins := Pins{}
	scanner := bufio.NewScanner(f)
	for lineNo := 1; scanner.Scan(); lineNo++ {
		text := strings.TrimSpace(scanner.Text())
		if text == "" || strings.HasPrefix(text, "#") {
			continue
		}
		match := pinPattern.FindStringSubmatch(text)
		if match == nil {
			return nil, fmt.Errorf("%s:%d: not a pin line (want set(NEVR_PIN_<NAME>_SHA256 \"<64 lowercase hex>\")): %q", path, lineNo, text)
		}
		name := match[nameGroup]
		if _, twice := pins[name]; twice {
			return nil, fmt.Errorf("%s:%d: pin %s is named twice", path, lineNo, name)
		}
		pins[name] = match[shaGroup]
	}
	if err := scanner.Err(); err != nil {
		return nil, fmt.Errorf("%s: %w", path, err)
	}
	return pins, nil
}

// Verify refuses unless the file at path has the sha256 that pins names. The error names the pin, its expected sha256
// and the file's actual one.
func Verify(pins Pins, name, path string) error {
	want, ok := pins[name]
	if !ok {
		return fmt.Errorf("pin %s is not in the pins file", name)
	}
	got, err := sha256File(path)
	if err != nil {
		return fmt.Errorf("%s: pin %s expects sha256 %s: %w", path, name, want, err)
	}
	if got != want {
		return fmt.Errorf("%s: pin %s expects sha256 %s, the file's sha256 is %s", path, name, want, got)
	}
	return nil
}

// CheckInputs verifies every input in order and returns the first refusal. It writes nothing: a construction calls it
// before any output is made.
func CheckInputs(pins Pins, inputs []Input) error {
	for _, input := range inputs {
		if err := Verify(pins, input.Pin, input.Path); err != nil {
			return err
		}
	}
	return nil
}

func sha256File(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	hash := sha256.New()
	if _, err := io.Copy(hash, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(hash.Sum(nil)), nil
}
