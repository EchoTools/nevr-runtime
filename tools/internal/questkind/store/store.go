// Package store is the store kind of the Quest APK construction tool. It checks the inputs of a store build against their
// pins (the OBB against the stock-data pin, the APK as a zip) and records the sha256 of every input in a manifest. The
// repack itself is still the repo's android-repack-apk recipe: RecipeArgs gives the arguments the tool passes to it, so the
// recipe is the one the release build has always used, not a second copy of it.
package store

import (
	"archive/zip"
	"bufio"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

const (
	schemaVersion  = 1
	kindName       = "store"
	recipeName     = "android-repack-apk"
	stockOBBKey    = "obb_sha256"
	stockOBBPrefix = stockOBBKey + " "
	shaPattern     = "^[0-9a-f]{64}$"
	// recipeOptionalArgs is the number of empty optional arguments the store build passes after the shim and the work
	// directory (justfile quest-store-build, the android-repack-apk call).
	recipeOptionalArgs = 11
	signedName         = "r15_nevr-sentinel_signed.apk"
	parentDir          = ".."
)

var shaRegexp = regexp.MustCompile(shaPattern)

// Inputs are the paths of one store build's inputs; each is given by the caller, and nothing has a default.
type Inputs struct {
	APK      string
	OBB      string
	Keystore string
	Shim     string
	StockPin string
}

// Record is one input or output: its path as given, its sha256 in lowercase hex and its size in bytes.
type Record struct {
	Path   string `json:"path"`
	Sha256 string `json:"sha256"`
	Bytes  int64  `json:"bytes"`
}

// Manifest records what a store build was made from and, after the repack, what it made.
type Manifest struct {
	Schema int               `json:"schema"`
	Kind   string            `json:"kind"`
	Recipe string            `json:"recipe,omitempty"`
	Inputs map[string]Record `json:"inputs"`
	Output *Record           `json:"output,omitempty"`
}

// ReadStockOBBSha returns the obb_sha256 the stock-data pin file names. It refuses a file without that line, or whose value
// is not 64 lowercase hex digits.
func ReadStockOBBSha(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", fmt.Errorf("stock pin %s: %w", path, err)
	}
	defer f.Close()
	scanner := bufio.NewScanner(f)
	for scanner.Scan() {
		line := strings.TrimSpace(scanner.Text())
		if !strings.HasPrefix(line, stockOBBPrefix) {
			continue
		}
		sha := strings.TrimSpace(strings.TrimPrefix(line, stockOBBPrefix))
		if !shaRegexp.MatchString(sha) {
			return "", fmt.Errorf("stock pin %s: %s is not 64 lowercase hex digits: %q", path, stockOBBKey, sha)
		}
		return sha, nil
	}
	if err := scanner.Err(); err != nil {
		return "", fmt.Errorf("stock pin %s: %w", path, err)
	}
	return "", fmt.Errorf("stock pin %s has no %s line", path, stockOBBKey)
}

// CheckInputs records every input and refuses the first one that does not hold: a missing or non-regular file, an APK that
// is not a zip, or an OBB whose sha256 is not the stock pin's. It writes nothing.
func CheckInputs(in Inputs) (Manifest, error) {
	wantOBB, err := ReadStockOBBSha(in.StockPin)
	if err != nil {
		return Manifest{}, err
	}
	m := Manifest{Schema: schemaVersion, Kind: kindName, Inputs: map[string]Record{}}
	for _, input := range []struct {
		name, path string
		zipped     bool
	}{
		{"apk", in.APK, true},
		{"obb", in.OBB, false},
		{"keystore", in.Keystore, false},
		{"shim", in.Shim, false},
	} {
		rec, err := record(input.path)
		if err != nil && input.name == "obb" {
			return Manifest{}, fmt.Errorf("obb input %s: the stock pin %s expects sha256 %s: %w", input.path, in.StockPin, wantOBB, err)
		}
		if err != nil {
			return Manifest{}, fmt.Errorf("%s input %s: %w", input.name, input.path, err)
		}
		if input.zipped {
			if err := checkZip(input.path); err != nil {
				return Manifest{}, fmt.Errorf("%s input %s is not a zip: %w", input.name, input.path, err)
			}
		}
		if input.name == "obb" && rec.Sha256 != wantOBB {
			return Manifest{}, fmt.Errorf("obb input %s: sha256 %s, the stock pin expects %s", input.path, rec.Sha256, wantOBB)
		}
		m.Inputs[input.name] = rec
	}
	return m, nil
}

// RecipeArgs returns the arguments of the android-repack-apk call the store build makes: the APK, the shim and the work
// directory, then the optional arguments left empty.
func RecipeArgs(apk, shim, workdir string) []string {
	args := []string{recipeName, apk, shim, workdir}
	for i := 0; i < recipeOptionalArgs; i++ {
		args = append(args, "")
	}
	return args
}

// SignedOutput is the file the repack writes into its work directory.
func SignedOutput(workdir string) string {
	return filepath.Join(workdir, signedName)
}

func record(path string) (Record, error) {
	info, err := os.Stat(path)
	if err != nil {
		return Record{}, err
	}
	if !info.Mode().IsRegular() {
		return Record{}, fmt.Errorf("%s is not a regular file", path)
	}
	f, err := os.Open(path)
	if err != nil {
		return Record{}, err
	}
	defer f.Close()
	hash := sha256.New()
	size, err := io.Copy(hash, f)
	if err != nil {
		return Record{}, err
	}
	return Record{Path: path, Sha256: hex.EncodeToString(hash.Sum(nil)), Bytes: size}, nil
}

func checkZip(path string) error {
	r, err := zip.OpenReader(path)
	if err != nil {
		return err
	}
	return r.Close()
}

// RecipeName is the repo recipe the store build runs for the repack.
const RecipeName = recipeName

// RecordFile returns the record of one file, for the output the repack wrote.
func RecordFile(path string) (Record, error) {
	return record(path)
}

// ValidWorkdir refuses a work directory the recipe cannot resolve from the repository root: an absolute path, or one that
// climbs out of it. The recipe resolves its workdir as "$root/<workdir>".
func ValidWorkdir(workdir string) error {
	if filepath.IsAbs(workdir) {
		return fmt.Errorf("workdir %s is absolute: the recipe resolves it under the repository root, so give a relative path", workdir)
	}
	clean := filepath.Clean(workdir)
	if clean == parentDir || strings.HasPrefix(clean, parentDir+string(filepath.Separator)) {
		return fmt.Errorf("workdir %s climbs out of the repository root", workdir)
	}
	return nil
}
