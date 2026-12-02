package policy

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// attachWiringFile is the boot's install site of the two game hooks (ADR 0034 H2).
const attachWiringFile = "src/runtime/lifecycle/initialize.cpp"

// attachWiringWindow is how far, in bytes, an AttachRecorded call's name or the call itself may sit from a bare attach.
const attachWiringWindow = 300

const attachRecordedCall = "nevr_hook_guard::AttachRecorded("
const bareAttachOnTarget = "nevr_hooking::Attach(reinterpret_cast<PVOID*>(&EchoVR::"

var attachWiringTargets = []string{"BuildCmdLineSyntaxDefinitions", "PreprocessCommandLine"}

// attachWiringProblems reports each game hook whose install is not recorded: no AttachRecorded call names it, or a bare
// attach on it sits with no AttachRecorded call before it.
func attachWiringProblems(src string) []string {
	var problems []string
	for _, target := range attachWiringTargets {
		literal := `"` + target + `"`
		named := false
		for i := 0; ; {
			j := strings.Index(src[i:], attachRecordedCall)
			if j < 0 {
				break
			}
			at := i + j
			if strings.Contains(src[at:min(len(src), at+attachWiringWindow)], literal) {
				named = true
			}
			i = at + len(attachRecordedCall)
		}
		if !named {
			problems = append(problems, "no AttachRecorded call names "+literal)
		}
		bare := bareAttachOnTarget + target + ")"
		for i := 0; ; {
			j := strings.Index(src[i:], bare)
			if j < 0 {
				break
			}
			at := i + j
			if !strings.Contains(src[max(0, at-attachWiringWindow):at], attachRecordedCall) {
				problems = append(problems, "bare Attach on "+target+" is not inside an AttachRecorded call")
			}
			i = at + len(bare)
		}
	}
	return problems
}

// TestInitializeRecordsItsTwoGameHooks: at this tree both game hooks are installed through AttachRecorded.
func TestInitializeRecordsItsTwoGameHooks(t *testing.T) {
	data, err := os.ReadFile(filepath.Join(repoRoot(t), attachWiringFile))
	if err != nil {
		t.Fatal(err)
	}
	if problems := attachWiringProblems(string(data)); len(problems) > 0 {
		t.Errorf("%s: %s", attachWiringFile, strings.Join(problems, "; "))
	}
}

// TestBeforeTheFixTheTwoHooksAreFlagged: the pre-fix lines of 8e9d87ed9 (initialize.cpp:575 and :579, a bare Attach each)
// are flagged, so the check would have caught the breach.
func TestBeforeTheFixTheTwoHooksAreFlagged(t *testing.T) {
	const base = `  BOOL r1 = nevr_hooking::Attach(reinterpret_cast<PVOID*>(&EchoVR::BuildCmdLineSyntaxDefinitions),
                             reinterpret_cast<PVOID>(BuildCmdLineSyntaxDefinitionsHook));
  BOOL r2 = nevr_hooking::Attach(reinterpret_cast<PVOID*>(&EchoVR::PreprocessCommandLine),
                             reinterpret_cast<PVOID>(PreprocessCommandLineHook));
`
	if problems := attachWiringProblems(base); len(problems) != 4 {
		t.Errorf("the pre-fix text has two bare attaches and no record: want 4 problems (2 per hook), got %d: %v", len(problems), problems)
	}
}
