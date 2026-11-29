package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

// File and directory modes of the files a test writes.
const (
	filePerm = 0o644
	dirPerm  = 0o755
)

// tree writes files (path -> content) under a new directory and returns it. The directory holds no .git, so the
// command walks it.
func tree(t *testing.T, files map[string]string) string {
	t.Helper()
	root := t.TempDir()
	for p, c := range files {
		full := filepath.Join(root, filepath.FromSlash(p))
		if err := os.MkdirAll(filepath.Dir(full), dirPerm); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(full, []byte(c), filePerm); err != nil {
			t.Fatal(err)
		}
	}
	return root
}

func guard(t *testing.T, root string) (code int, out, errOut string) {
	t.Helper()
	var o, e bytes.Buffer
	code = execute([]string{"-root", root}, &o, &e)
	return code, o.String(), e.String()
}

// The comment the translocator's header carried before it was fixed, and two other shapes the tree had.
// Each is refused, and the output names the line.
func TestPlantedCommitMessageCitationsAreRefused(t *testing.T) {
	cases := map[string]string{
		"the translocator header as written": "// is one interrupt-time read. No\n// measurement is taken here (no live run; see the commit message).\n",
		"subject of a verb":                  "// are one handler template (the commit message records the read).\n",
		"in the body":                        "int x;  // DEBT 3 in the commit body\n",
		"block comment":                      "/* purpose, as stated in the commit message */\n",
		"block continuation":                 "/*\n * the commit message explains why\n */\n",
	}
	for name, src := range cases {
		t.Run(name, func(t *testing.T) {
			root := tree(t, map[string]string{"src/runtime/x.h": src})
			code, out, _ := guard(t, root)
			if code != 1 {
				t.Fatalf("exit %d, want 1; output %q", code, out)
			}
			if !strings.Contains(out, "src/runtime/x.h:") {
				t.Fatalf("output %q does not name the file", out)
			}
		})
	}
	root := tree(t, map[string]string{"sdk/include/y.h": "// a\n// per the commit message\n"})
	if _, out, _ := guard(t, root); !strings.Contains(out, "sdk/include/y.h:2:") {
		t.Fatalf("output %q does not name sdk/include/y.h:2", out)
	}
}

// The wording that states its fact, the credit AGENTS.md requires, and the "commit message" of a tool's output pass.
func TestGreenCommentsThatDoNotCitePass(t *testing.T) {
	root := tree(t, map[string]string{
		"src/a.h": "// (no live run).\n// Ported from he_is_the_cat's fix_loc_fx.py (read as text at 82ad7ba)\n" +
			"// the reconstruction is the work of a seat with no GitHub account; credited in the commit body.\n" +
			"if (x) {}  // the sentinel's own lines of a launch, for a commit message or a person\n",
		"src/b.cpp": "const char* s = \"see the commit message\";\n",
		"src/c.txt": "// see the commit message\n",
		"docs/d.h":  "// see the commit message\n",
	})
	if code, out, errOut := guard(t, root); code != 0 {
		t.Fatalf("exit %d, want 0; stdout %q stderr %q", code, out, errOut)
	}
}

// A block comment that closes before the citation words is not read as a comment there.
func TestGreenCodeAfterABlockCommentIsNotAComment(t *testing.T) {
	hits := Citations("/* note */ x = \"in the commit message\";\n")
	if len(hits) != 0 {
		t.Fatalf("hits %v, want none", hits)
	}
}

// A line comment that mentions "/*" does not open a block comment for the lines after it.
func TestGreenLineCommentMentioningBlockOpenerDoesNotOpenABlock(t *testing.T) {
	hits := Citations("// a /* here\nconst char* s = \"in the commit message\";\n")
	if len(hits) != 0 {
		t.Fatalf("hits %v, want none", hits)
	}
}

// A tree with no source under src/ or sdk/ guards nothing: exit 2, not a pass.
func TestAbsentSourceIsAFailure(t *testing.T) {
	root := tree(t, map[string]string{"docs/readme.h": "// x\n"})
	code, _, errOut := guard(t, root)
	if code != exitUsage || !strings.Contains(errOut, "no source file") {
		t.Fatalf("exit %d stderr %q, want exit 2 naming the missing source", code, errOut)
	}
}

// A bad flag is exit 2.
func TestBadFlag(t *testing.T) {
	var o, e bytes.Buffer
	if code := execute([]string{"-nope"}, &o, &e); code != exitUsage {
		t.Fatalf("exit %d, want 2", code)
	}
}

// The real tree: no comment of src/ or sdk/ cites a commit message. This is the check the quick check runs (`just
// test-tools` runs `go test` in tools/).
func TestRealTreeCommentsDoNotCiteACommitMessage(t *testing.T) {
	root, err := filepath.Abs(filepath.Join("..", "..", ".."))
	if err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(filepath.Join(root, "src")); err != nil {
		t.Fatalf("the source tree is missing: %v", err)
	}
	if code, out, errOut := guard(t, root); code != 0 {
		t.Fatalf("exit %d: a comment cites a commit message.\n%s%s", code, out, errOut)
	}
}

// A run that leaves no record in the tools log fails here. The run is the real command through its own entry point, on a
// state directory of the test's own.
func TestARunIsRecordedInTheToolsLog(t *testing.T) {
	env := testkit.Env(t)
	root := tree(t, map[string]string{"src/a.h": "// fine\n"})
	args := []string{"-root", root}
	var o, e bytes.Buffer
	code := run(args, testkit.Getenv(env), &o, &e)
	if code != 0 {
		t.Fatalf("exit %d: %s%s", code, o.String(), e.String())
	}
	testkit.RequireRunRecorded(t, env, "comment-cites-commit", code, args)
}
