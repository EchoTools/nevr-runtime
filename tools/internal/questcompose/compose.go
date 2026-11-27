// Package questcompose builds the reference construction of the Quest APK: the wave-2 base with the release delta laid over
// it. The entries of the base, minus META-INF/, come first in the base's order; each name the delta holds takes the delta's
// bytes; the names only the delta holds follow, in the delta's order. The output is stored, not compressed, and every entry
// has FixedTime, so the same two inputs give the same bytes whichever compressor or Go release wrote them.
package questcompose

import (
	"archive/zip"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"strings"
	"time"
)

const (
	zipEpochYear = 1980
	zipEpochDay  = 1
	metaInfDir   = "META-INF/"
	outputMode   = 0o644
)

// FixedTime is the modification time of every output entry: the start of the zip epoch, 1980-01-01 UTC.
var FixedTime = time.Date(zipEpochYear, time.January, zipEpochDay, 0, 0, 0, 0, time.UTC)

// Result says what a composition did and the sha256 of the file it wrote.
type Result struct {
	Entries  int
	Replaced int
	Added    int
	Dropped  int
	SHA256   string
}

// Compose writes the reference construction of basePath and deltaPath to outPath. It refuses before anything is written
// when an input is not a zip, when the base or the delta holds a name twice, when the delta holds a META-INF/ entry, or when
// outPath already exists. The output is created exclusively, so a file another process made is never overwritten, and a
// refusal after the output is created removes only that output. Directory entries are not part of either input's content
// and are not written.
func Compose(basePath, deltaPath, outPath string) (Result, error) {
	base, err := zip.OpenReader(basePath)
	if err != nil {
		return Result{}, fmt.Errorf("base %s: %w", basePath, err)
	}
	defer base.Close()
	delta, err := zip.OpenReader(deltaPath)
	if err != nil {
		return Result{}, fmt.Errorf("delta %s: %w", deltaPath, err)
	}
	defer delta.Close()

	seenBase := map[string]bool{}
	for _, f := range base.File {
		if f.FileInfo().IsDir() || strings.HasPrefix(f.Name, metaInfDir) {
			continue
		}
		if seenBase[f.Name] {
			return Result{}, fmt.Errorf("base %s holds %s twice", basePath, f.Name)
		}
		seenBase[f.Name] = true
	}

	deltaFiles := map[string]*zip.File{}
	var deltaOrder []string
	for _, f := range delta.File {
		if strings.HasPrefix(f.Name, metaInfDir) {
			return Result{}, fmt.Errorf("delta %s holds %s: META-INF/ belongs to the base and is never taken from the delta", deltaPath, f.Name)
		}
		if f.FileInfo().IsDir() {
			continue
		}
		if _, twice := deltaFiles[f.Name]; twice {
			return Result{}, fmt.Errorf("delta %s holds %s twice", deltaPath, f.Name)
		}
		deltaFiles[f.Name] = f
		deltaOrder = append(deltaOrder, f.Name)
	}

	out, err := os.OpenFile(outPath, os.O_WRONLY|os.O_CREATE|os.O_EXCL, outputMode)
	if err != nil {
		if errors.Is(err, fs.ErrExist) {
			return Result{}, fmt.Errorf("%s exists: refusing to overwrite it", outPath)
		}
		return Result{}, fmt.Errorf("create %s: %w", outPath, err)
	}
	res, err := write(out, base, deltaFiles, deltaOrder)
	closeErr := out.Close()
	if err == nil {
		err = closeErr
	}
	if err != nil {
		// This run created outPath (the exclusive create above succeeded), so this run removes it.
		_ = os.Remove(outPath)
		return Result{}, err
	}
	return res, nil
}

// write lays the base and the delta into the zip on out and returns what it wrote and the sha256 of those bytes.
func write(out *os.File, base *zip.ReadCloser, deltaFiles map[string]*zip.File, deltaOrder []string) (Result, error) {
	hash := sha256.New()
	w := zip.NewWriter(io.MultiWriter(out, hash))
	var res Result
	written := map[string]bool{}
	for _, f := range base.File {
		if f.FileInfo().IsDir() {
			continue
		}
		if strings.HasPrefix(f.Name, metaInfDir) {
			res.Dropped++
			continue
		}
		src := f
		if d, ok := deltaFiles[f.Name]; ok {
			src = d
			res.Replaced++
		}
		if err := copyEntry(w, src); err != nil {
			return Result{}, err
		}
		written[f.Name] = true
		res.Entries++
	}
	for _, name := range deltaOrder {
		if written[name] {
			continue
		}
		if err := copyEntry(w, deltaFiles[name]); err != nil {
			return Result{}, err
		}
		res.Entries++
		res.Added++
	}
	if err := w.Close(); err != nil {
		return Result{}, fmt.Errorf("finish the zip: %w", err)
	}
	res.SHA256 = hex.EncodeToString(hash.Sum(nil))
	return res, nil
}

// copyEntry writes one entry, stored, with FixedTime, and its bytes from src.
func copyEntry(w *zip.Writer, src *zip.File) error {
	rc, err := src.Open()
	if err != nil {
		return fmt.Errorf("open %s: %w", src.Name, err)
	}
	defer rc.Close()
	dst, err := w.CreateHeader(&zip.FileHeader{Name: src.Name, Method: zip.Store, Modified: FixedTime})
	if err != nil {
		return fmt.Errorf("write %s: %w", src.Name, err)
	}
	if _, err := io.Copy(dst, rc); err != nil {
		return fmt.Errorf("copy %s: %w", src.Name, err)
	}
	return nil
}
