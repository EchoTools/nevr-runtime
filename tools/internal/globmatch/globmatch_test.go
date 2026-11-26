package globmatch

import "testing"

func TestMatchSpansWholeSegmentsOnly(t *testing.T) {
	t.Parallel()
	cases := []struct {
		glob, file string
		want       bool
	}{
		{"**/*.md", "README.md", true},
		{"**/*.md", "docs/x/y.md", true},
		{"**/*.md", "docs/x/y.txt", false},
		{"tools/**/*.go", "tools/x.go", true},
		{"tools/**/*.go", "tools/a/b/c.go", true},
		{"tools/**/*.go", "other/tools/x.go", false},
		{"tools/**/*.go", "tools/a/b.py", false},
		{"**/x", "x", true},
		{"**/x", "a/b/x", true},
		{"**/x", "a/xy", false},
		{"a/**/z", "a/z", true},
		{"a/**/z", "a/q/r/z", true},
		{"a/**/z", "b/z", false},
		{"a/**", "a/z", true},
		{"a/**", "b/a/z", false},
		{"**", "any/where/file.txt", true},
		{"*.go", "x.go", true},
		{"*.go", "a/x.go", false},
		{"src/*.cpp", "src/a.cpp", true},
		{"src/*.cpp", "src/a/b.cpp", false},
		{"src/[ab].cpp", "src/a.cpp", true},
		{"src/[ab].cpp", "src/c.cpp", false},
		{"a**b", "axb", true},
		{"a**b", "a/x/b", false},
	}
	for _, c := range cases {
		if got := Match(c.glob, c.file); got != c.want {
			t.Errorf("Match(%q, %q) = %v, want %v", c.glob, c.file, got, c.want)
		}
	}
}
