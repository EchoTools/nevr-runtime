package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/adrindex"
)

// File and directory modes of the files a test writes.
const (
	filePerm = 0o644
	dirPerm  = 0o755
)

// adrFile is a well-formed ADR naming every area of the vocabulary, so G2 and G4 hold for a tree of this one file.
func adrFile() string {
	var names []string
	for _, a := range adrindex.Areas {
		names = append(names, a.Name)
	}
	return "---\n# atwd read contract\nread: whole\nread_via: cat docs/adr/0001-a.md\naudience: all\nareas: [" +
		strings.Join(names, ", ") + "]\nsummary: The decision.\n---\n\n# ADR 0001: a title\n\nStatus: accepted.\n"
}

// adrTree writes files into <root>/docs/adr and returns root.
func adrTree(t *testing.T, files map[string]string) string {
	t.Helper()
	root := t.TempDir()
	d := filepath.Join(root, "docs", "adr")
	if err := os.MkdirAll(d, dirPerm); err != nil {
		t.Fatal(err)
	}
	for name, c := range files {
		if err := os.WriteFile(filepath.Join(d, name), []byte(c), filePerm); err != nil {
			t.Fatal(err)
		}
	}
	return root
}

func runIn(t *testing.T, args ...string) (int, string, string) {
	t.Helper()
	var o, e bytes.Buffer
	state := t.TempDir()
	getenv := func(k string) string {
		if k == "XDG_STATE_HOME" {
			return state
		}
		return ""
	}
	code := run(args, getenv, &o, &e)
	return code, o.String(), e.String()
}

func indexPath(root string) string { return filepath.Join(root, "docs", "adr", adrindex.IndexName) }

// Without -check the command writes INDEX.md, and -check then finds it current.
func TestWriteThenCheckIsCurrent(t *testing.T) {
	t.Parallel()
	root := adrTree(t, map[string]string{"0001-a.md": adrFile()})
	if code, _, errOut := runIn(t, "-root", root); code != exitOK {
		t.Fatalf("write: exit %d (%s)", code, errOut)
	}
	if _, err := os.Stat(indexPath(root)); err != nil {
		t.Fatalf("no index written: %v", err)
	}
	code, out, errOut := runIn(t, "-root", root, "-check")
	if code != exitOK || !strings.Contains(out, "is current") {
		t.Fatalf("check: exit %d out %q err %q", code, out, errOut)
	}
}

// -check on an index that differs is exit 1, names the file and the command that rewrites it, and writes nothing.
func TestCheckOfAStaleIndexIsExitOne(t *testing.T) {
	t.Parallel()
	root := adrTree(t, map[string]string{"0001-a.md": adrFile(), adrindex.IndexName: "edited by hand\n"})
	code, _, errOut := runIn(t, "-root", root, "-check")
	if code != exitDiffers || !strings.Contains(errOut, "differs from the generated text") || !strings.Contains(errOut, "build/go-tools/adr-index") {
		t.Fatalf("exit %d stderr %q", code, errOut)
	}
	if b, err := os.ReadFile(indexPath(root)); err != nil || string(b) != "edited by hand\n" {
		t.Fatalf("-check changed the index: %q %v", b, err)
	}
}

// -check with no INDEX.md is exit 1.
func TestCheckOfAMissingIndexIsExitOne(t *testing.T) {
	t.Parallel()
	root := adrTree(t, map[string]string{"0001-a.md": adrFile()})
	if code, _, errOut := runIn(t, "-root", root, "-check"); code != exitDiffers {
		t.Fatalf("exit %d stderr %q", code, errOut)
	}
}

// A G2 problem is exit 1 with the problem printed, and no index is written.
func TestProblemIsExitOneAndWritesNothing(t *testing.T) {
	t.Parallel()
	bad := strings.Replace(adrFile(), "summary: The decision.\n", "", 1)
	root := adrTree(t, map[string]string{"0001-a.md": bad})
	code, _, errOut := runIn(t, "-root", root)
	if code != exitDiffers || !strings.Contains(errOut, "0001-a.md: no summary") {
		t.Fatalf("exit %d stderr %q", code, errOut)
	}
	if _, err := os.Stat(indexPath(root)); !os.IsNotExist(err) {
		t.Fatalf("an index was written: %v", err)
	}
}

// A directory that cannot be read is exit 2 with a line that names it, also under -check, which writes nothing.
func TestMissingDirectoryIsExitTwo(t *testing.T) {
	t.Parallel()
	code, _, errOut := runIn(t, "-root", t.TempDir(), "-check")
	if code != exitUsage || !strings.Contains(errOut, "adr-index:") || !strings.Contains(errOut, "docs/adr") {
		t.Fatalf("exit %d stderr %q", code, errOut)
	}
}

// A wrong flag is exit 2.
func TestBadFlagIsExitTwo(t *testing.T) {
	t.Parallel()
	if code, _, _ := runIn(t, "-nosuch"); code != exitUsage {
		t.Fatalf("exit %d", code)
	}
}
