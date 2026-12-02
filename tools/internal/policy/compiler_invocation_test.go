package policy

import "testing"

// The lines are quoted from the tree at 8e9d87ed9: the g++ recipe in justfile:2720, and the variable-named compiler in
// src/quest/combat/check/dronemuzzle.sh:33 and :37. ADR 0041's V1 search must flag every one of them.
func TestCompilerInvocationFlagsEveryWay(t *testing.T) {
	flagged := []string{
		"    g++ -std=c++17 -fsyntax-only -I src src/quest/tests/quest_config_test.cpp",
		`"$cxx" -O1 -fno-exceptions -fno-rtti -fno-stack-protector -Wall -Wextra -Werror -I "$root/src" -static -nostdlib -fuse-ld=lld \`,
		`"$cxx" -std=c++23 -O2 -fno-exceptions -fvisibility=hidden -Wall -Wextra -Werror -I "$root/src" \`,
	}
	for _, line := range flagged {
		if !CompilerInvocation(line) {
			t.Errorf("CompilerInvocation(%q) = false, want true: a compiler is invoked on this line", line)
		}
	}
}

// Lines that name a tool with a similar name, or read a path, are not compiler invocations.
func TestCompilerInvocationLeavesOtherToolsAlone(t *testing.T) {
	clear := []string{
		"clang-format -i src/foo.cpp",
		`echo "$CXX_HOME/bin"`,
		"cmake --build --preset quest-host-shared",
	}
	for _, line := range clear {
		if CompilerInvocation(line) {
			t.Errorf("CompilerInvocation(%q) = true, want false", line)
		}
	}
}
