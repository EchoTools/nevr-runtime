// Package ndkreaders checks that the justfile's recipes find the pinned Android NDK themselves: a recipe reads the
// ANDROID_NDK_HOME variable only as an override of the directory `just ndk-home` prints, never on its own.
package ndkreaders

import (
	"os"
	"regexp"
	"strings"
	"testing"
)

const (
	justfilePath = "../../../justfile"
	variableName = "ANDROID_NDK_HOME"
	commentLead  = "#"
)

// allowedReads are the only lines of the justfile that name the variable: the override that falls back to `just ndk-home`,
// the export a configure step makes for CMake's presets, and the check of _require-ndk, which names the install.
var allowedReads = []*regexp.Regexp{
	regexp.MustCompile(`ndk="\$\{ANDROID_NDK_HOME:-\$\(just ndk-home`),
	regexp.MustCompile(`^\s*export ANDROID_NDK_HOME="\$ndk"\s*$`),
	regexp.MustCompile(`^\s*@\[ -n "\$\{ANDROID_NDK_HOME:-\}" \] \|\| \{ just ndk-home`),
}

func readJustfile(t *testing.T) []string {
	t.Helper()
	data, err := os.ReadFile(justfilePath)
	if err != nil {
		t.Fatalf("read %s: %v", justfilePath, err)
	}
	return strings.Split(string(data), "\n")
}

// TestNoRecipeReadsTheVariableExceptAsAnOverride fails on every line that names the variable outside the allowed forms.
func TestNoRecipeReadsTheVariableExceptAsAnOverride(t *testing.T) {
	t.Parallel()
	for n, line := range readJustfile(t) {
		if !strings.Contains(line, variableName) || strings.HasPrefix(strings.TrimSpace(line), commentLead) {
			continue
		}
		allowed := false
		for _, re := range allowedReads {
			if re.MatchString(line) {
				allowed = true
				break
			}
		}
		if !allowed {
			t.Errorf("%s:%d reads %s without the pinned NDK: %s", justfilePath, n+1, variableName, strings.TrimSpace(line))
		}
	}
}

// TestNdkHomeIsARecipeThatChecksTheInstall: the recipe exists, and it refuses an install that does not hold the pin's
// source.properties, naming the recipe that installs it.
func TestNdkHomeIsARecipeThatChecksTheInstall(t *testing.T) {
	t.Parallel()
	text := strings.Join(readJustfile(t), "\n")
	if !strings.Contains(text, "\nndk-home:\n") {
		t.Fatal("the justfile has no ndk-home recipe")
	}
	if !strings.Contains(text, `[ -f "$dir/source.properties" ]`) {
		t.Error("ndk-home does not check the pinned install's source.properties")
	}
	if !strings.Contains(text, "run just toolchain-ndk") {
		t.Error("ndk-home does not name the recipe that installs the NDK")
	}
}

// TestToolchainNdkInstallsUnderTheWorkRoot: the pinned NDK is installed under the work root, not a home cache.
func TestToolchainNdkInstallsUnderTheWorkRoot(t *testing.T) {
	t.Parallel()
	text := strings.Join(readJustfile(t), "\n")
	if !strings.Contains(text, `--pin tools/ndk.pin --root "$NEVR_RUNTIME_WORK_ROOT/toolchain"`) {
		t.Error("toolchain-ndk does not install the pinned NDK under the work root")
	}
}
