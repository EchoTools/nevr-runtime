package patchwiring

import (
	"strings"
	"testing"
)

// S58: the PC combat edge's two runtime wires, read as source. The edge's behaviour is src/runtime/tests/combat_edge_test.cpp; what
// stays here is the glue the host test cannot reach without the frame dispatcher and the plugin loader: the frame dispatcher calls
// the edge once per frame on the game-loop thread, UnloadPlugins shuts the edge down before it unloads a plugin, the runtime's
// owner is leaked (no static destructor runs at DLL detach), and the edge is built into the runtime.

const (
	combatEdgeGlue   = "src/runtime/combat/combat_edge.cpp"
	combatEdgeTick   = "src/runtime/frame/tick.cpp"
	combatEdgeLoader = "src/runtime/ext/plugin_loader.cpp"
	combatEdgeCall   = "nevr_combat_edge::OnFrame(g_isServer != FALSE, g_isHeadless != FALSE);"
	combatEdgeGuard  = "if (loop != 0 && loop == GetCurrentThreadId()) " + combatEdgeCall
)

func TestTheTickCallsTheEdgeOnTheGameLoopThreadOnce(t *testing.T) {
	t.Parallel()
	text := code(t, combatEdgeTick)
	mustContain(t, text, combatEdgeGuard, combatEdgeTick)
	if n := strings.Count(text, "nevr_combat_edge::OnFrame("); n != 1 {
		t.Errorf("%s calls nevr_combat_edge::OnFrame %d times, want once", combatEdgeTick, n)
	}
}

func TestTheEdgeIsTickedAfterTheModulesAndPlugins(t *testing.T) {
	t.Parallel()
	// The edge is created on the first frame; a plugin or module that ticks on that frame sees no edge yet, as the tests state.
	text := code(t, combatEdgeTick)
	before(t, text, "TickModules(", "nevr_combat_edge::OnFrame(")
}

func TestUnloadPluginsShutsTheEdgeDownBeforeThePluginLoop(t *testing.T) {
	t.Parallel()
	text := code(t, combatEdgeLoader)
	body := functionBody(t, text, "void UnloadPlugins() {", combatEdgeLoader)
	mustContain(t, body, "nevr_combat_edge::Shutdown();", combatEdgeLoader+" (UnloadPlugins)")
	before(t, body, "nevr_combat_edge::Shutdown();", "for (auto it = g_plugins.rbegin()")
	if n := strings.Count(text, "nevr_combat_edge::Shutdown("); n != 1 {
		t.Errorf("%s calls nevr_combat_edge::Shutdown %d times, want once", combatEdgeLoader, n)
	}
}

func TestTheRuntimesOwnerIsNeverDestroyed(t *testing.T) {
	t.Parallel()
	// A static owner would be destroyed at DLL detach, under the loader lock, after ExitProcess ended the other threads; its
	// release takes the dispatch table's mutex and the log's locks, which an ended thread may hold forever. The owner is leaked,
	// as ws_bridge.cpp leaks its listener holders, so no destructor runs there. The host test reaches only a local owner.
	text := code(t, combatEdgeGlue)
	body := functionBody(t, text, "detail::EdgeOwner& Owner() {", combatEdgeGlue)
	mustContain(t, body, "static detail::EdgeOwner& owner = *new detail::EdgeOwner();", combatEdgeGlue+" (Owner)")
	if n := strings.Count(text, "static detail::EdgeOwner "); n != 0 {
		t.Errorf("%s holds a destructible static EdgeOwner %d times, want none", combatEdgeGlue, n)
	}
	if strings.Contains(text, "EdgeOwner::~EdgeOwner()") {
		t.Errorf("%s defines an EdgeOwner destructor; it must stay the defaulted one in combat_edge.h, which removes nothing", combatEdgeGlue)
	}
}

func TestTheEdgeIsBuiltIntoTheRuntime(t *testing.T) {
	t.Parallel()
	mustContain(t, read(t, "src/runtime/CMakeLists.txt"), `"combat/combat_edge.cpp"`, "src/runtime/CMakeLists.txt")
	mustContain(t, read(t, "justfile"), "test_combat_edge.exe", "justfile")
}

// functionBody returns the text from the opening line of a function to its closing brace at column 0.
func functionBody(t *testing.T, text, opening, where string) string {
	t.Helper()
	start := strings.Index(text, opening)
	if start < 0 {
		t.Fatalf("%s has no %q", where, opening)
	}
	end := strings.Index(text[start:], "\n}\n")
	if end < 0 {
		t.Fatalf("%s: %q has no closing brace", where, opening)
	}
	return text[start : start+end]
}
