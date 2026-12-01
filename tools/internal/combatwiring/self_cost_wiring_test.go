package combatwiring

import (
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"
)

// OVERCHARGE's self-cost (the unit reviewed as a2bd645ea): combat.cpp's TickSelfCost ticks the clock from OnFrame, and the safeguard against the
// damageable system the apply path noted going stale is its out-of-match clear. The system belongs to the match's level, and the game rebuilds it
// between matches; the step's guard cannot tell a freed system from a live one, so the clear is what keeps a tick from reading one from a level
// that ended. Each line is compared whole, the clear is required inside the `!NetGameInGame()` block (body() scopes it, as dronekill_test.go
// does), and that block must precede the clock's Tick in the same function, so a deleted clear, one moved out of its guard, or one moved after
// the Tick fails.
func TestTheSelfCostTicksFromOnFrameAndForgetsTheSystemOutOfAMatch(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	for _, line := range []string{
		"if (!NetGameInGame()) {",
		"nevr_combat::binding_apply_damage_pass::g_last_system.store(nullptr, std::memory_order_release);",
		"if (nevr_combat::binding_apply_damage_pass::t_apply.inApply) return;",
		"TickSelfCost(messages);",
	} {
		if n := exactLineCount(src, line); n != 1 {
			t.Errorf("combat.cpp has the line %q %d times, want 1", line, n)
		}
	}
	const guard = "if (!NetGameInGame()) {"
	const clear = "nevr_combat::binding_apply_damage_pass::g_last_system.store(nullptr, std::memory_order_release);"
	const tick = "g_selfCost.Tick("
	atClear, atTick := strings.Index(src, clear), strings.Index(src, tick)
	if atClear < 0 || atTick < 0 || atClear > atTick {
		t.Errorf("the out-of-match clear (at %d) must sit before the clock's Tick (at %d)", atClear, atTick)
	}
	if block := body(t, src, guard); !strings.Contains(block, clear) {
		t.Errorf("the out-of-match clear (at %d) must sit inside the %q block:\n%s", atClear, guard, block)
	}
	if n := exactLineCount(src, tick); n != 1 {
		t.Errorf("TickSelfCost calls the clock %d times (%q), want 1", n, tick)
	}
}

// The link cone's route (the cone unit and its follow-up): combat.cpp's OnFrame sets the route once the edge's messages are registered, and
// the two sends go to the OVERCHARGE messages. The route line and the two thunks are pinned, so a deleted or moved call fails.
func TestTheLinkConeRouteIsSetFromTheCutover(t *testing.T) {
	t.Parallel()
	src := code(t, "src/runtime/combat/combat.cpp")
	const route = "nevr_combat::binding_update_active_heal_bubble::SetConeRoute(&SendConeLink, &SendConeUnlink, nevr_combat::binding_heal_server::ClientUseState());"
	if n := exactLineCount(src, route); n != 1 {
		t.Errorf("combat.cpp has the cone route line %d times, want 1: %q", n, route)
	}
	for _, fn := range []string{
		"void SendConeLink(const nevr_combat::overcharge::OverchargeLink& link) {",
		"void SendConeUnlink(const nevr_combat::overcharge::OverchargeUnlink& unlink) {",
	} {
		if n := exactLineCount(src, fn); n != 1 {
			t.Errorf("combat.cpp has the cone send %q %d times, want 1", fn, n)
		}
	}
}

// prefixLineCount counts the lines of src that are, once trimmed, want or start with want.
func prefixLineCount(src, prefix string) int {
	n := 0
	for _, line := range strings.Split(src, "\n") {
		if strings.HasPrefix(strings.TrimSpace(line), prefix) {
			n++
		}
	}
	return n
}

// filesNaming returns, relative to the repository root and sorted, every code file under each of dirs whose code (comments removed) names word.
// Code files are the hand-written kinds the tree carries (.h, .hpp, .c, .cc, .cpp, .inc, .lua, .py); a virtual machine's and a script's copies
// would be a second reader too.
func filesNaming(t *testing.T, word string, dirs ...string) []string {
	t.Helper()
	codeExt := map[string]bool{".h": true, ".hpp": true, ".c": true, ".cc": true, ".cpp": true, ".inc": true, ".lua": true, ".py": true}
	var found []string
	for _, dir := range dirs {
		at := filepath.Join(root(t), dir)
		err := filepath.WalkDir(at, func(path string, d fs.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if d.IsDir() {
				return nil
			}
			if !codeExt[filepath.Ext(path)] {
				return nil
			}
			b, err := os.ReadFile(path)
			if err != nil {
				return err
			}
			text := lineComment.ReplaceAllString(blockComment.ReplaceAllString(string(b), ""), "")
			if strings.Contains(text, word) {
				rel, err := filepath.Rel(root(t), path)
				if err != nil {
					return err
				}
				found = append(found, filepath.ToSlash(rel))
			}
			return nil
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	sort.Strings(found)
	return found
}

// Whether OVERCHARGE ships with its cost to its user is the owner's decision, and this pins it to one switch so that decision is one line.
// kSelfCostShips is declared exactly once, its value unconstrained (the owner may flip it); the helper that reads it and the process role is
// defined exactly as written; combat.cpp's Start computes its self-cost flag through that helper on exactly one line, inside Start's own body;
// and no code under src/ or sdk/ names the switch except its declaration and that one gate. A second reader, a second writer, a gate moved
// out of Start or a copied literal breaks this, so the switch is the single point the decision flips at and nothing else changes with it.
func TestTheSelfCostDecisionIsOneSwitch(t *testing.T) {
	t.Parallel()
	const header = "src/combat/overcharge/self_cost.h"
	h := code(t, header)
	const switchLine = "inline constexpr bool kSelfCostShips ="
	if n := prefixLineCount(h, switchLine); n != 1 {
		t.Errorf("%s declares the switch (%q...) %d times, want exactly one: the decision is one line", header, switchLine, n)
	}
	const helper = "constexpr bool SelfCostEnabledFor(bool ships, bool isServer) noexcept { return ships && isServer; }"
	if n := exactLineCount(h, helper); n != 1 {
		t.Errorf("%s defines the switch's reader %d times, want exactly 1: %q", header, n, helper)
	}
	src := code(t, "src/runtime/combat/combat.cpp")
	const gate = "g_selfCostServer = nevr_combat::overcharge::SelfCostEnabledFor(nevr_combat::overcharge::kSelfCostShips, isServer);"
	if n := exactLineCount(src, gate); n != 1 {
		t.Errorf("combat.cpp reads the switch %d times, want exactly 1 (the gate in Start): %q", n, gate)
	}
	if start := body(t, src, "bool Start(bool isServer, std::uintptr_t imageBase) {"); !strings.Contains(start, gate) {
		t.Errorf("the gate is not inside Start's body: %q\n%s", gate, start)
	}
	want := []string{header, "src/runtime/combat/combat.cpp"}
	if got := filesNaming(t, "kSelfCostShips", "src", "sdk"); strings.Join(got, "\n") != strings.Join(want, "\n") {
		t.Errorf("code under src/ and sdk/ names kSelfCostShips in %d files:\n%s\nwant only its declaration and its one gate:\n%s",
			len(got), strings.Join(got, "\n"), strings.Join(want, "\n"))
	}
}
