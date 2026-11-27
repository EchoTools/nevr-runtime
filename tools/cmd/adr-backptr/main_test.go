package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// File and directory modes of the files a test writes.
const (
	filePerm = 0o644
	dirPerm  = 0o755
)

// Exit codes the command documents.
const exitOK = 0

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

// A miss is printed with both numbers, the sentence and the count line, and the exit code stays 0 (the command is report-only).
func TestMissIsPrintedAndExitStaysZero(t *testing.T) {
	root := adrTree(t, map[string]string{
		"0001-old.md": "# ADR 1\n\nStatus: accepted.\n\ntext\n",
		"0002-new.md": "# ADR 2\n\nStatus: accepted. Amends ADR 0001 rule 2.\n\ntext\n",
	})
	code, out, errOut := runIn(t, "-root", root)
	if code != exitOK {
		t.Fatalf("exit %d (%s)", code, errOut)
	}
	for _, want := range []string{"ADR 0002 amends ADR 0001 (status): status of ADR 0001 names no ADR 0002", "sentence: Amends ADR 0001 rule 2.", "adr-backptr: 1 misses in 1 edges over 2 ADRs"} {
		if !strings.Contains(out, want) {
			t.Fatalf("output lacks %q:\n%s", want, out)
		}
	}
}

// A directory that cannot be read is exit 2 with a line that names it.
func TestMissingDirectoryIsExitTwo(t *testing.T) {
	code, _, errOut := runIn(t, "-root", t.TempDir())
	if code != exitUsage || !strings.Contains(errOut, "adr-backptr:") {
		t.Fatalf("exit %d stderr %q", code, errOut)
	}
}
