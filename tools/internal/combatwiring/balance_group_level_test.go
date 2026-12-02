package combatwiring

import (
	"strings"
	"testing"
)

// logging.md Rule 11: every config decision that affects runtime behavior is logged at Info when it is loaded. The per-group
// lines of the install are Debug (Rule 13: the completion line carries the on/off list), but the balance group is not on that line:
// it is read when mp_weapon_settings loads, not at install, so its one line stays Info, or `combat.balance: false` leaves no Info
// record that the config turned it off.
func TestTheBalanceGroupsLineStaysInfoBecauseTheCompletionLineDoesNotCarryIt(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	transform := body(t, combat, "bool BalanceTransform(")
	call := strings.Index(transform, "LogGroup(kGroups[static_cast<std::size_t>(Group::kBalance)]")
	if call < 0 {
		t.Fatal("BalanceTransform no longer logs the balance group's decision through LogGroup")
	}
	end := strings.Index(transform[call:], ";")
	if !strings.Contains(transform[call:call+end], "EchoVR::LogLevel::Info") {
		t.Errorf("the balance group's on/off line is not Info:\n%s", transform[call:call+end+1])
	}
}

// logging.md Rule 11 and docs/reference/example-config.yaml: a `combat.*` value that is not a boolean keeps the default, and the line that
// says so (`source=unrecognised`) must reach the Info log although the on/off lines of the groups the completion line carries are Debug:
// LogGroup writes the line above Debug when the source is unrecognised, whatever level the caller gave.
func TestAGroupLineWhoseValueWasUnrecognisedIsNotDebug(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	logGroup := body(t, combat, "void LogGroup(")
	i := strings.Index(logGroup, "Source::kUnrecognised")
	if i < 0 {
		t.Fatal("LogGroup no longer looks at an unrecognised value: `combat.veil: maybe` would be silent at Info")
	}
	// The whole statement: the condition holds for an unrecognised value (and is not weakened with a `false &&`), and the level it sets is Warning.
	const want = "if (wanted.source == Source::kUnrecognised && stateLevel < EchoVR::LogLevel::Warning) stateLevel = EchoVR::LogLevel::Warning;"
	at := strings.Index(logGroup, want)
	if at < 0 {
		t.Errorf("LogGroup does not raise an unrecognised value to Warning: want the statement\n%s\nin\n%s", want, logGroup)
	} else if first := strings.Index(logGroup, "Log("); first < at {
		t.Errorf("LogGroup writes a line before it raises the level of an unrecognised value:\n%s", logGroup)
	}
}

// The two on/off lines of a group are written at the level the caller gave (`stateLevel`), which is what lets the balance group keep Info and
// lets an unrecognised value raise it: a hard-coded level there would make both pins above vacuous.
func TestTheGroupOnAndOffLinesAreWrittenAtTheCallersLevel(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	logGroup := body(t, combat, "void LogGroup(")
	for _, line := range []string{`Log(stateLevel, "[NEVR.COMBAT] feature off name=`, `Log(stateLevel, "[NEVR.COMBAT] feature enabled name=`} {
		if strings.Count(logGroup, line) != 1 {
			t.Errorf("LogGroup does not write %q at the caller's level (stateLevel)", line)
		}
	}
}

// Rule 6: a group the config asked for that did not start is a Warning, never the caller's (Debug) level; and the default level of the
// on and off lines is Debug (Rule 13: the completion line carries the on/off list).
func TestTheRefusalLineIsAWarningAndTheDefaultLevelOfTheGroupLinesIsDebug(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	logGroup := body(t, combat, "void LogGroup(")
	if strings.Count(logGroup, "Log(EchoVR::LogLevel::Warning,\n        \"[NEVR.COMBAT] feature refused name=") != 1 {
		t.Errorf("LogGroup's refusal line is not written at Warning:\n%s", logGroup)
	}
	decl := combat[strings.Index(combat, "void LogGroup("):]
	decl = decl[:strings.Index(decl, ") {")]
	if !strings.Contains(decl, "EchoVR::LogLevel stateLevel = EchoVR::LogLevel::Debug") {
		t.Errorf("LogGroup's default level for the on and off lines is not Debug: %s", decl)
	}
}

// The completion line is what makes the demotion of the per-group lines legitimate (Rule 3, Rule 11, Rule 13): it is the one Info record
// of a group's config decision (`combat.veil: false`), so it stays at Info, counts all four groups the install decides, and prints the
// off list; the drone follow guard's refusal keeps its Warning arm.
func TestTheCompletionLineIsInfoAndNamesTheFourGroupsAndTheOffList(t *testing.T) {
	combat := code(t, "src/runtime/combat/combat.cpp")
	install := body(t, combat, "void Install(")
	for _, want := range []string{
		"Log(EchoVR::LogLevel::Info,\n        \"[NEVR.COMBAT] combat install complete",
		`group(guard && drone, "drone");`,
		`group(veil, "veil");`,
		`group(overcharge, "overcharge");`,
		`group(equip_init_bind::Bound(), "equip_init");`,
		`offGroups.empty() ? "none" : offGroups.c_str()`,
		"Log(guard ? EchoVR::LogLevel::Debug : EchoVR::LogLevel::Warning,",
		// What builds the off list and the counts the line prints: the whole lambda, so a mutation of its body (the append deleted, the
		// condition inverted, a count off) fails here.
		`const auto group = [&offGroups, &groupsOn, &groupsSeen](bool started, const char* name) {
        ++groupsSeen;
        if (started) {
            ++groupsOn;
            return;
        }
        if (!offGroups.empty()) offGroups += ",";
        offGroups += name;
    };`,
		"groupsSeen - groupsOn,",
	} {
		if strings.Count(install, want) != 1 {
			t.Errorf("Install no longer has, exactly once:\n%s", want)
		}
	}
	// offGroups is declared, appended to (in the lambda) and printed, and nowhere else: a clear or a reassignment before the print would
	// silence the off list again.
	if n := strings.Count(install, "offGroups"); n != 7 {
		t.Errorf("offGroups appears %d times in Install, want 7 (the declaration, the lambda capture, three uses in the lambda, two in the print): a new use may reset the list", n)
	}
}
