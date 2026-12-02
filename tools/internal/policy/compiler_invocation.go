package policy

import "regexp"

// compilerInvocationV1 is ADR 0041's V1 search (docs/adr/0041-native-code-is-built-by-cmake.md, "Finding a violation"),
// written as a Go pattern: a compiler or linker named by its own name in a recipe, a script or a workflow step.
var compilerInvocationV1 = regexp.MustCompile(`(?:^|[^A-Za-z0-9_.+-])(?:g\+\+|gcc|clang\+\+|clang|ndk-build|windres|x86_64-w64-mingw32-(?:gcc|g\+\+|ld|ar|windres)|aarch64-linux-android[0-9]*-clang(?:\+\+)?)(?:$|[^A-Za-z0-9_+-])`)

// compilerVariableInvocation is a compiler invoked through a variable: a shell expansion of a name a script set to its
// compiler ("$cxx" -O1, $CXX -c), followed by a flag. The assignment that set it (cxx="...clang++") is covered by the V1
// pattern above, whose name it contains.
var compilerVariableInvocation = regexp.MustCompile(`"?\$\{?(?:CXX|CC|cxx|cc)\}?"?[ \t]+-[A-Za-z]`)

// CompilerInvocation reports whether a line of a recipe, a script or a workflow step invokes a compiler or linker, by its
// own name or through a variable the script set to one (ADR 0041, V1).
func CompilerInvocation(line string) bool {
	return compilerInvocationV1.MatchString(line) || compilerVariableInvocation.MatchString(line)
}
