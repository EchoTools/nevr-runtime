package treetests

import (
	"reflect"
	"testing"
)

// The walk forms the tests use, and the ones that read no repository file.
func TestPyWalksReadsEachWalkForm(t *testing.T) {
	t.Parallel()
	const head = "ROOT = Path(__file__).resolve().parents[2]\n"
	cases := []struct {
		name string
		text string
		want []string
	}{
		{"parenthesised receiver", head + `for p in sorted((ROOT / "src").rglob("*.cpp")): pass`, []string{"src/**/*.cpp"}},
		{"derived name", head + "QUEST = ROOT / \"src/quest\"\nfor p in QUEST.rglob(\"*\"): pass", []string{"src/quest/**/*"}},
		{"chained literals", head + `x = (ROOT / "src" / "runtime").rglob("*.h")`, []string{"src/runtime/**/*.h"}},
		{"glob", head + `x = (ROOT / ".github/workflows").glob("*.yml")`, []string{".github/workflows/*.yml"}},
		{"iterdir", head + `x = (ROOT / "src" / "host").iterdir()`, []string{"src/host/**"}},
		{"a name of the file's own path", "D = Path(__file__).resolve().parents[2] / \"docs\" / \"adr\"\nx = D.glob(\"*.md\")", []string{"docs/adr/*.md"}},
		{"a default parameter", head + "Q = ROOT / \"src/quest\"\ndef sources(root: Path = Q):\n    return root.rglob(\"*\")", []string{"src/quest/**/*"}},
		{"a loop over directories", head + "for tree in (\"src/quest\", \"src/runtime\"):\n    x = (ROOT / tree).rglob(\"*\")",
			[]string{"src/quest/**/*", "src/runtime/**/*"}},
		{"a loop over patterns", head + "for suffix in (\"*.h\", \"*.hpp\"):\n    x = (ROOT / \"src\").rglob(suffix)",
			[]string{"src/**/*.h", "src/**/*.hpp"}},
		{"a part that is not a literal", head + "x = (ROOT / name(a)).glob(\"*.py\")", []string{"**/*.py"}},
		{"a literal after a part that is not a literal", head + "x = (ROOT / \"src\" / sub(a) / \"tests\").glob(\"*.cpp\")", []string{"src/**/*.cpp"}},
		{"a loop name after a part that is not a literal", head + "for t in (\"a\", \"b\"):\n    x = (ROOT / \"src\" / sub(a) / t).glob(\"*.cpp\")", []string{"src/**/*.cpp"}},
		{"a glob pattern that is not a literal", head + "def f(pat):\n    return (ROOT / \"src\").glob(pat)", []string{"src/**/*"}},
		{"a pattern that holds a literal and more", head + "x = (ROOT / \"src\").rglob(\"*.\" + ext)", []string{"src/**/*"}},
		{"a pattern with a conditional", head + "x = (ROOT / \"src\").glob(pat or \"*.cpp\")", []string{"src/**/*"}},
		{"parents[N] then .parent", "R = Path(__file__).resolve().parents[1].parent\nx = (R / \"src\").rglob(\"*.cpp\")", []string{"src/**/*.cpp"}},
		{"parents[N] then too many .parent", "R = Path(__file__).resolve().parents[1].parent.parent\nx = (R / \"src\").rglob(\"*.cpp\")", nil},
		{"a name rebound to a non-literal", head + "P = \"*.h\"\nP = compute()\nx = (ROOT / \"src\").glob(P)", []string{"src/**/*"}},
		{"a part name rebound to a non-literal", head + "d = \"quest\"\nd = compute()\nx = (ROOT / \"src\" / d).glob(\"*.h\")", []string{"src/**/*.h"}},
		{"glob of every name", head + "x = (ROOT / \"src\").glob(\"*\")", []string{"src/**"}},
		{"a loop with a non-literal element", head + "for d in (\"a\", other):\n    x = (ROOT / \"src\" / d).rglob(\"*.cpp\")", []string{"src/**/*.cpp"}},
		{"a pattern loop with a non-literal element", head + "for s in (\"*.h\", extra):\n    x = (ROOT / \"src\").rglob(s)", []string{"src/**/*"}},
		{"a loop over a name", head + "s = \"*.h\"\nfor s in SUFFIXES:\n    x = (ROOT / \"src\").rglob(s)", []string{"src/**/*"}},
		{"a def parameter named like a literal", head + "s = \"*.h\"\ndef f(s):\n    return (ROOT / \"src\").rglob(s)", []string{"src/**/*"}},
		{"an augmented assignment", head + "s = \"*.h\"\ns += \"pp\"\nx = (ROOT / \"src\").rglob(s)", []string{"src/**/*"}},
		{"a glob that ends in a * segment", head + "x = (ROOT / \"src\").glob(\"quest/*\")", []string{"src/quest/**"}},
		{"git ls-files with a list extended past its end", head + `subprocess.run(["git", "ls-files", "src"] + extra, cwd=ROOT)`, []string{"**"}},
		{"a repository root over several lines", "ROOT = (\n    Path(__file__).resolve().parents[2]\n)\nx = (ROOT / \"src\").rglob(\"*.cpp\")", []string{"src/**/*.cpp"}},
		{"git ls-files as a tuple", head + `subprocess.run(("git", "ls-files", "src"), cwd=ROOT)`, []string{"src", "src/**"}},
		{"git ls-files in a directory of the repository", head + "SRC = ROOT / \"src\"\nsubprocess.run([\"git\", \"ls-files\"], cwd=SRC)", []string{"src/**"}},
		{"an escaped quote does not close a string holding a bracket", "note = \"say \\\" (\"\nROOT2 = ROOT\n" + head + `x = (ROOT / "src").rglob("*.cpp")`, []string{"src/**/*.cpp"}},
		{"a comment with an unclosed bracket before the walk", "# see (the note\n" + head + `x = (ROOT / "src").rglob("*.cpp")`, []string{"src/**/*.cpp"}},
		{"a raw string with an escaped quote and a bracket", `y = re.compile(r"a\"(")` + "\n" + head + `x = (ROOT / "src").rglob("*.cpp")`, []string{"src/**/*.cpp"}},
		{"a docstring with an apostrophe and a bracket", "\"\"\"it's (a\n\"\"\"\n" + head + `x = (ROOT / "src").rglob("*.cpp")`, []string{"src/**/*.cpp"}},
		{"os.walk with a keyword", head + `for r, d, fs in os.walk(ROOT / "docs", topdown=True): pass`, []string{"docs/**"}},
		{"os.walk", head + `for r, d, fs in os.walk(ROOT / "docs"): pass`, []string{"docs/**"}},
		{"git ls-files of the repository", head + `subprocess.run(["git", "ls-files", "-z"], cwd=ROOT)`, []string{"**"}},
		{"git ls-files of a directory", head + `subprocess.run(["git", "-C", str(ROOT), "ls-files", "--", "src/runtime"])`,
			[]string{"src/runtime", "src/runtime/**"}},
		{"git ls-files with an excluding magic pathspec", head + `subprocess.run(["git", "ls-files", ":(exclude)docs"], cwd=ROOT)`, []string{"**"}},
		{"git ls-files with a top-relative magic pathspec", head + `subprocess.run(["git", "ls-files", ":/src"], cwd=ROOT)`, []string{"**"}},
		{"git ls-files with a magic pathspec from a subdirectory", head + "TOOLS = ROOT / \"tools\"\nsubprocess.run([\"git\", \"ls-files\", \":/src\"], cwd=TOOLS)", []string{"**"}},
		{"git ls-files with an option that takes a value", head + `subprocess.run(["git", "ls-files", "--format", "%(path)"], cwd=ROOT)`, []string{"**"}},
		{"git ls-files with a pathspec after --", head + `subprocess.run(["git", "ls-files", "-z", "--", "src"], cwd=ROOT)`, []string{"src", "src/**"}},
		{"git ls-files with a wildcard that ends inside a name", head + `subprocess.run(["git", "ls-files", "src/run*"], cwd=ROOT)`, []string{"src/**"}},
		{"git ls-files in a directory with a part that is not a literal", head + "D = ROOT / \"src\" / mod\nsubprocess.run([\"git\", \"ls-files\", \"foo.h\"], cwd=D)", []string{"src/**"}},
		{"rglob of a name that may be a directory", head + `x = ROOT.rglob("tests")`, []string{"**/tests", "**/tests/**"}},
		{"git ls-files with a wildcard at both ends of a name", head + `subprocess.run(["git", "ls-files", "src/*run*"], cwd=ROOT)`, []string{"src/**"}},
		{"git ls-files with a wildcard pathspec", head + `subprocess.run(["git", "ls-files", "tools/*.py"], cwd=ROOT)`, []string{"tools/**/*.py"}},
		{"a nested parenthesised receiver", head + `x = ((ROOT / "src") / "quest").rglob("*.h")`, []string{"src/quest/**/*.h"}},
		{"two groups in one expression", head + `x = (ROOT / "src").rglob("*.h"); y = (self.a) / (self.b)`, []string{"src/**/*.h"}},
		{"a parent index too large to be a number", "Q = Path(__file__).resolve().parents[99999999999999999999]\nx = Q.glob(\"*\")", nil},
		{"a temporary directory", head + "x = self.out.glob(\"*.so\")\ny = list(tmp.iterdir())", nil},
		{"git ls-files in a temporary repository", head + `subprocess.run(["git", "ls-files"], cwd=tmp)`, nil},
	}
	for _, c := range cases {
		if got := PyWalks(c.text); !reflect.DeepEqual(got, c.want) {
			t.Errorf("%s: PyWalks = %v, want %v", c.name, got, c.want)
		}
	}
}
