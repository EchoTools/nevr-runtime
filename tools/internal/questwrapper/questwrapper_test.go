//go:build unix

// Package questwrapper tests the Quest keystore wrapper tools/quest_keystore.sh, which builds the Go keystore tool and runs it.
package questwrapper

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"
	"testing"
)

// execMode is the mode of the scratch scripts a test writes.
const execMode os.FileMode = 0o755

// TestEachCallGivesTheBinaryANewFileByRename: each call of the wrapper gives build/go-tools/quest-keystore a new file by rename.
// A rewrite in place fails with "Text file busy" while another process runs the binary, which parallel test packages do.
func TestEachCallGivesTheBinaryANewFileByRename(t *testing.T) {
	root, err := filepath.Abs(filepath.Join("..", "..", ".."))
	if err != nil {
		t.Fatal(err)
	}
	wrapper := filepath.Join(root, "tools", "quest_keystore.sh")
	bin := filepath.Join(root, "build", "go-tools", "quest-keystore")
	// The wrapper prints its usage and exits non-zero with no command: the call is for the build, not the result.
	run := func() {
		_ = exec.Command(wrapper).Run()
	}
	inode := func() uint64 {
		st, err := os.Stat(bin)
		if err != nil {
			t.Fatal(err)
		}
		return st.Sys().(*syscall.Stat_t).Ino
	}
	run()
	before := inode()
	run()
	if after := inode(); after == before {
		t.Fatalf("the binary was written in place (inode %d kept), not renamed into place", after)
	}
}

// TestAFailedBuildLeavesNoTemporaryFile: a build that writes its output and then fails leaves no temporary name behind. The fake go
// stands in for one that dies after writing: it creates the -o file (the sixth argument) and exits 1.
func TestAFailedBuildLeavesNoTemporaryFile(t *testing.T) {
	root, err := filepath.Abs(filepath.Join("..", "..", ".."))
	if err != nil {
		t.Fatal(err)
	}
	dir := t.TempDir()
	tools := filepath.Join(dir, "tools")
	fakeBin := filepath.Join(dir, "fakebin")
	for _, d := range []string{tools, fakeBin} {
		if err := os.MkdirAll(d, execMode); err != nil {
			t.Fatal(err)
		}
	}
	script, err := os.ReadFile(filepath.Join(root, "tools", "quest_keystore.sh"))
	if err != nil {
		t.Fatal(err)
	}
	wrapper := filepath.Join(tools, "quest_keystore.sh")
	if err := os.WriteFile(wrapper, script, execMode); err != nil {
		t.Fatal(err)
	}
	fakeGo := "#!/bin/sh\n[ \"$5\" = -o ] && : > \"$6\"\nexit 1\n"
	if err := os.WriteFile(filepath.Join(fakeBin, "go"), []byte(fakeGo), execMode); err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command(wrapper)
	env := make([]string, 0, len(os.Environ()))
	for _, kv := range os.Environ() {
		if !strings.HasPrefix(kv, "PATH=") {
			env = append(env, kv)
		}
	}
	cmd.Env = append(env, "PATH="+fakeBin+string(os.PathListSeparator)+os.Getenv("PATH"))
	if err := cmd.Run(); err == nil {
		t.Fatal("the wrapper exited 0 with a failing build")
	}
	left, err := filepath.Glob(filepath.Join(dir, "build", "go-tools", "quest-keystore.new.*"))
	if err != nil {
		t.Fatal(err)
	}
	if len(left) != 0 {
		t.Fatalf("a failed build left its temporary name behind: %v", left)
	}
}
