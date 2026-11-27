package treetests

import (
	"slices"
	"testing"
)

// found is the tags the automaton reports for text, sorted.
func found(patterns []string, text string) []int32 {
	b := newAutomatonBuilder()
	for i, p := range patterns {
		b.add(p, int32(i))
	}
	var got []int32
	b.build().scan(text, func(tag int32) { got = append(got, tag) })
	slices.Sort(got)
	return got
}

// The automaton reports every pattern that occurs, including one that is a suffix of another through a node that ends no pattern:
// "abc" is a node (the prefix of "abcz") that ends nothing, and "c" ends a pattern that "xabc" contains (#2881). Red under a
// mutant that follows only the first output link.
func TestAutomatonReportsAPatternThatIsASuffixThroughANodeThatEndsNone(t *testing.T) {
	t.Parallel()
	patterns := []string{"xabc", "abcz", "c"}
	if got, want := found(patterns, "xabc"), []int32{0, 2}; !slices.Equal(got, want) {
		t.Errorf("found %v in %q, want %v", got, "xabc", want)
	}
	if got, want := found(patterns, "abcz"), []int32{1, 2}; !slices.Equal(got, want) {
		t.Errorf("found %v in %q, want %v", got, "abcz", want)
	}
	if got := found(patterns, "xab"); len(got) != 0 {
		t.Errorf("found %v in %q, want nothing", got, "xab")
	}
}

// Two patterns that are the same string both report, and a pattern is found more than once in a text and reported once.
func TestAutomatonReportsEachTagOnce(t *testing.T) {
	t.Parallel()
	if got, want := found([]string{"ab", "ab", "b"}, "ababab"), []int32{0, 1, 2}; !slices.Equal(got, want) {
		t.Errorf("found %v, want %v", got, want)
	}
}
