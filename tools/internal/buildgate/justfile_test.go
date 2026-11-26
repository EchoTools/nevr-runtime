package buildgate

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The guard of AGENTS.md "Builds": no build or test recipe can run outside the memory gate. Every line of the justfile that
// compiles, links or runs a test runs its command through {{ gate }} (build-gate), so a recipe called on its own is gated and a
// seat cannot bypass the gate by calling one. The one exception is the line of go-tools that builds the gate itself.

const (
	justfileRel = "../../../justfile"
	gateToken   = "GATE"
	gateRef     = `\{\{\s*gate\s*\}\}`
	bootstrap   = "go-tools"
	gateRecipe  = "go-tools"
)

var (
	// hdr is a recipe header: a name at column 0, its parameters (a quoted default may hold a colon) and the first colon that is
	// not the := of an assignment, then the dependencies.
	hdr = regexp.MustCompile(`^(?P<name>[A-Za-z_][\w-]*)(?P<params>(?:"[^"]*"|'[^']*'|[^:\n"'])*?):(?:[^=]|$)(?P<deps>.*)$`)
	// ungated is every command of the guard's scope: a configure or build of CMake, ctest, go test, build, run and vet, cargo, ninja, a
	// vcpkg install, the programs that run tests (the tools' Go test runner, test-changed, the Python test runners) and a test
	// binary under wine.
	ungated  = regexp.MustCompile(`(?:^|[\s;&|(!{@/])(cmake\s+--(?:build|preset)\b|ctest\b|go\s+(?:-C\s+\S+\s+)?(?:test|build|run|vet)\b|cargo\s+(?:build|test|run|check|clippy)\b|ninja\s|\./vcpkg\s+install\b|build/go-tools/test-(?:go-tools|changed)\b|run_tool_tests\.py\b|unittest_ceiling\.py\b|pytest\b|wine\s)`)
	quoted   = regexp.MustCompile(`"[^"]*"|'[^']*'`)
	gateOnly = regexp.MustCompile(gateRef)
	sepSplit = regexp.MustCompile(`&&|\|\||;|\||\(|\)`)
	// bootstrapCmd is the one command that builds the gate without it: the build of ./cmd/build-gate alone, named whole. A
	// recipe line may begin with a shell keyword (else, then, do).
	bootstrapCmd = regexp.MustCompile(`^(?:(?:else|then|do)\s+)?go -C tools build -trimpath -o \.\./build/go-tools/ \./cmd/build-gate$`)
)

// Violation is a line that compiles or tests and does not run through the gate.
type Violation struct {
	Recipe string
	Line   int
	Text   string
	Why    string
}

func (v Violation) String() string {
	return fmt.Sprintf("justfile:%d recipe %s: %s: %q", v.Line, v.Recipe, v.Why, v.Text)
}

// Violations reads the text of a justfile and returns every line that runs a build or a test outside the gate, and every recipe
// with gated lines that does not depend on go-tools (which builds the gate).
func Violations(text string) []Violation {
	var out []Violation
	recipe, recipeDeps, recipeLine := "", "", 0
	gated := map[string]bool{}
	deps := map[string]string{}
	for i, line := range strings.Split(text, "\n") {
		if m := hdr.FindStringSubmatch(line); m != nil && !strings.HasPrefix(line, "set ") && !strings.HasPrefix(line, "export ") {
			recipe, recipeDeps, recipeLine = m[hdr.SubexpIndex("name")], m[hdr.SubexpIndex("deps")], i+1
			deps[recipe] = recipeDeps
			_ = recipeLine
			continue
		}
		if line == "" || !(line[0] == ' ' || line[0] == '\t') {
			if line != "" && line[0] != '#' {
				recipe = ""
			}
			continue
		}
		trimmed := strings.TrimSpace(line)
		if recipe == "" || strings.HasPrefix(trimmed, "#") {
			continue
		}
		raw := gateOnly.ReplaceAllString(line, gateToken) // the words as written: the bootstrap's command is read from these
		code := quoted.ReplaceAllStringFunc(raw, func(s string) string { return strings.Repeat(" ", len(s)) })
		for _, m := range ungated.FindAllStringSubmatchIndex(code, -1) {
			start := m[2]
			segment := code[:start]
			if cut := sepSplit.FindAllStringIndex(segment, -1); len(cut) > 0 {
				segment = segment[cut[len(cut)-1][1]:]
			}
			if strings.Contains(segment, gateToken) {
				gated[recipe] = true
				continue
			}
			if recipe == gateRecipe && bootstrapCommand(raw, start) {
				continue // the bootstrap: it builds the gate alone, so it cannot run through it; every other tool goes through the gate
			}
			out = append(out, Violation{recipe, i + 1, trimmed, "compiles or tests outside {{ gate }}"})
		}
		if strings.Contains(code, gateToken) {
			gated[recipe] = true
		}
	}
	for r := range gated {
		if r == gateRecipe {
			continue
		}
		if !regexp.MustCompile(`(^|\s)` + bootstrap + `(\s|$)`).MatchString(deps[r]) {
			out = append(out, Violation{r, 0, "", "runs through {{ gate }} but does not depend on go-tools, which builds it"})
		}
	}
	return out
}

func TestJustfileRunsEveryBuildAndTestThroughTheGate(t *testing.T) {
	raw, err := os.ReadFile(filepath.FromSlash(justfileRel))
	if err != nil {
		t.Fatal(err)
	}
	text := string(raw)
	if !regexp.MustCompile(`(?m)^gate := .*build-gate"`).MatchString(text) {
		t.Errorf("the justfile does not define gate as the build-gate binary")
	}
	for _, v := range Violations(text) {
		t.Error(v)
	}
}

func TestGuardFindsUngatedLines(t *testing.T) {
	cases := []struct {
		name, text string
		want       int
	}{
		{"cmake build", "build: go-tools\n    cmake --build --preset x\n", 1},
		{"at-prefixed", "build: go-tools\n    @cmake --build --preset x\n", 1},
		{"cmake configure", "build: go-tools\n    cmake --preset x\n", 1},
		{"ctest", "t: go-tools\n    ctest --preset x\n", 1},
		{"go test", "t: go-tools\n    cd a && go test ./...\n", 1},
		{"go build", "t: go-tools\n    go -C tools build -o x ./cmd/y\n", 1},
		{"cargo", "t: go-tools\n    cargo test --locked\n", 1},
		{"ninja", "t: go-tools\n    ninja -C b -t targets all\n", 1},
		{"vcpkg", "t: go-tools\n    ./vcpkg install --triplet=x\n", 1},
		{"wine", "t: go-tools\n    log=$(WINEDEBUG=-all timeout -k 10 30 wine \"$1\")\n", 1},
		{"test-go-tools", "t: go-tools\n    exec env A=b build/go-tools/test-go-tools -C tools -- x\n", 1},
		{"test-changed", "t: go-tools\n    env A=\"b\" build/go-tools/test-changed \"$@\"\n", 1},
		{"go run", "t: go-tools\n    cd x && go run . regenerate\n", 1},
		{"go test with -C", "t: go-tools\n    go -C tools test -count=1 ./cmd/x\n", 1},
		{"go vet", "t: go-tools\n    go -C tools vet ./...\n", 1},
		{"a python test runner", "t: go-tools\n    python3 tools/run_tool_tests.py tools/tests/a.py\n", 1},
		{"the unittest runner", "t: go-tools\n    python3 tools/unittest_ceiling.py discover\n", 1},
		{"pytest", "t: go-tools\n    python3 -m pytest x\n", 1},
		{"cargo run", "t: go-tools\n    cargo run --release\n", 1},
		{"gated test-changed", "t: go-tools\n    env A=\"b\" {{ gate }} build/go-tools/test-changed \"$@\"\n", 0},
		{"gated go run", "t: go-tools\n    cd x && {{ gate }} go run . regenerate\n", 0},
		{"the second of two", "t: go-tools\n    cd s && {{ gate }} cmake --preset a && cmake --build --preset a\n", 1},
		{"after a pipe", "t: go-tools\n    echo x | cmake --build y\n", 1},
		{"gate on the line before is not the gate", "t: go-tools\n    {{ gate }} true\n    cmake --build y\n", 1},
		{"gated but no go-tools", "t:\n    {{ gate }} cmake --build y\n", 1},
		{"gated", "t: go-tools\n    {{ gate }} cmake --build y\n", 0},
		{"gated, env first", "t: go-tools\n    A=\"b c\" {{gate}} cargo build\n", 0},
		{"gated chain", "t: go-tools\n    (cd s && {{ gate }} cmake --preset a && {{ gate }} cmake --build --preset a)\n", 0},
		{"gated, after ||", "t: go-tools\n    {{ gate }} cmake --preset a \\\n        || {{ gate }} cmake --preset a\n", 0},
		{"gated, timeout wraps wine", "t: go-tools\n    log=$(W=1 {{ gate }} timeout -k 10 30 wine \"$1\" 2>&1)\n", 0},
		{"gated, systemd-run wraps the deadline and wine", "t: go-tools\n    {{ gate }} systemd-run --user -- \"$d\" -binary \"$(basename \"$1\" .exe)\" -- wine \"$1\" | tee \"$l\"\n", 0},
		{"a comment", "t: go-tools\n    # cmake --build y\n", 0},
		{"a quoted word", "t: go-tools\n    echo \"run go test and cmake --build\"\n", 0},
		{"the bootstrap builds the gate alone", "go-tools:\n    go -C tools build -trimpath -o ../build/go-tools/ ./cmd/build-gate\n", 0},
		{"the whole tool set is not the bootstrap", "go-tools:\n    go -C tools build -trimpath -o ../build/go-tools/ ./cmd/...\n", 1},
		{"a bare build of the rest on the bootstrap's line is not the bootstrap", "go-tools:\n    go -C tools build -trimpath -o ../build/go-tools/ ./cmd/build-gate && go -C tools build -trimpath -o ../build/go-tools/ ./cmd/...\n", 1},
		{"a lookalike command name is not the bootstrap", "go-tools:\n    go -C tools build -trimpath -o ../build/go-tools/ ./cmd/build-gate-foo\n", 1},
		{"a quoted extra package on the bootstrap line is not the bootstrap", "go-tools:\n    go -C tools build -trimpath -o ../build/go-tools/ ./cmd/build-gate \"./cmd/...\"\n", 1},
		{"the recipe's else line with the bootstrap and the gated rest", "go-tools:\n    else go -C tools build -trimpath -o ../build/go-tools/ ./cmd/build-gate && {{ gate }} go -C tools build -trimpath -o ../build/go-tools/ ./cmd/...\n", 0},
		{"another go build in go-tools is not the bootstrap", "go-tools:\n    go -C tools build -o x ./cmd/y\n", 1},
		{"an assignment is not a recipe", "x := \"a\"\ny: go-tools\n    {{ gate }} go test ./...\n", 0},
	}
	for _, c := range cases {
		if got := Violations(c.text); len(got) != c.want {
			t.Errorf("%s: %d violations %v, want %d", c.name, len(got), got, c.want)
		}
	}
}

func TestViolationNamesRecipeAndLine(t *testing.T) {
	v := Violations("a: go-tools\n    echo ok\nb: go-tools\n    echo ok\n    cmake --build x\n")
	if len(v) != 1 || v[0].Recipe != "b" || v[0].Line != 5 || !strings.Contains(v[0].String(), "justfile:5 recipe b") {
		t.Fatalf("got %v", v)
	}
}

// bootstrapCommand reports whether the command that holds byte start of raw (one recipe line) is the bootstrap's command.
// Each command is the text between the separators around it, so a bare build on the same line does not borrow the bootstrap's
// exemption.
func bootstrapCommand(raw string, start int) bool {
	from := 0
	if cut := sepSplit.FindAllStringIndex(raw[:start], -1); len(cut) > 0 {
		from = cut[len(cut)-1][1]
	}
	to := len(raw)
	if cut := sepSplit.FindStringIndex(raw[start:]); cut != nil {
		to = start + cut[0]
	}
	return bootstrapCmd.MatchString(strings.TrimSpace(raw[from:to]))
}
