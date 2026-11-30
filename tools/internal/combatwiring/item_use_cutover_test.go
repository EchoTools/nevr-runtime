package combatwiring

import (
	"regexp"
	"strings"
	"testing"
)

// The item-use cutover (ADR 0050 rows 1 to 5, ADR 0051 rule 1, D16 option (a)): the UMBRAL VEIL, POINT, TRANSLOCATOR and OVERCHARGE
// tokens travel as the item-use relay's typed messages on the game's broadcaster. combat.cpp arms the relay at boot with combat.veil and
// the cells gate, the frame dispatcher runs its frame after the edge's, and the frame installs it on the edge's host with the server's
// match peers from the host's accessor (#2841). The relay's own behaviour is proven on the fake edge (src/combat/item_use/tests); these
// pin the runtime's wiring, which links no test binary.

const (
	combatCpp       = "src/runtime/combat/combat.cpp"
	frameTick       = "src/runtime/frame/tick.cpp"
	peerMessageH    = "src/runtime/compat/peer_message.h"
	peerMessageCpp  = "src/runtime/compat/peer_message.cpp"
	itemUseCutover  = "bool Start(bool wanted, bool isServer) {"
	itemUseOnFrame  = "void OnFrame() {\n  if (!g_armed) return;"
	itemUseArmLine  = "const bool itemUse = item_use_cutover::Start(veilWanted, isServer);"
	itemUseTickLine = "if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat::item_use_cutover::OnFrame();"
)

// combat::Install arms the relay once, from combat.veil and the cells gate (veilWanted), before the translocator fix that rides it.
func TestTheItemUseRelayIsArmedFromTheVeilSwitchAndTheCellsGate(t *testing.T) {
	t.Parallel()
	src := code(t, combatCpp)
	if n := exactLineCount(src, itemUseArmLine); n != 1 {
		t.Errorf("combat.cpp has the line %q %d times, want 1", itemUseArmLine, n)
	}
	if !strings.Contains(src, "const bool veilWanted = at(Group::kVeil).on && cells;") {
		t.Error("veilWanted is no longer combat.veil and the cells gate: the relay's arming would change with it")
	}
	ordered(t, "combat.cpp", src, "const bool veilWanted = at(Group::kVeil).on && cells;", itemUseArmLine,
		"if (itemUse) loc_script_binding::Register();")
	ordered(t, "item_use_cutover::Start", body(t, src, itemUseCutover), "g_armed = wanted;", "g_server = isServer;", "return wanted;")
}

// The frame: nothing until armed; the release drops the relay before anything else runs; the first frame with the edge's host installs it
// with the host's match peers, once; every installed frame runs the relay's own frame.
func TestTheItemUseFrameInstallsOnTheEdgesHostWithTheMatchPeersThenRunsTheRelay(t *testing.T) {
	t.Parallel()
	fn := body(t, code(t, combatCpp), itemUseOnFrame)
	ordered(t, "item_use_cutover::OnFrame", fn,
		"if (!g_armed) return;",
		"nevr_combat::WindowsHost* host = nevr_combat_edge::Host();",
		"if (g_installed && host == nullptr) {",
		"nevr_item_use_relay::Shutdown();",
		"g_installed = false;",
		"g_armed = false;",
		"if (!g_installed) {",
		"if (host == nullptr) return;",
		"inputs.matchPeers = &nevr_peer_message::MatchPeers;",
		"const nevr_combat::HostStatus status = nevr_item_use_relay::Install(*host, g_server, inputs);",
		"g_installed = true;",
		"nevr_item_use_relay::OnFrame();")
	if n := strings.Count(fn, "nevr_item_use_relay::Install("); n != 1 {
		t.Errorf("the frame installs the relay %d times, want 1", n)
	}
	if n := len(regexp.MustCompile(`nevr_item_use_relay::Install\(`).FindAllString(code(t, combatCpp), -1)); n != 1 {
		t.Errorf("combat.cpp installs the relay in %d places, want 1 (the frame)", n)
	}
}

// The dispatcher runs the relay's frame on the game-loop thread, once, after the edge's frame (the edge's host exists by then).
func TestTheDispatcherRunsTheItemUseFrameAfterTheEdge(t *testing.T) {
	t.Parallel()
	src := code(t, frameTick)
	if n := exactLineCount(src, itemUseTickLine); n != 1 {
		t.Errorf("tick.cpp has the line %q %d times, want 1", itemUseTickLine, n)
	}
	ordered(t, "tick.cpp", src,
		"nevr_combat_edge::OnFrame(g_isServer != FALSE, g_isHeadless != FALSE);",
		itemUseTickLine)
}

// #2841: the host's accessor for the server's match peers answers the source's peers only while a lobby exists.
func TestTheMatchPeersAccessorReadsTheSourceAndAnswersNoneWithoutALobby(t *testing.T) {
	t.Parallel()
	if !strings.Contains(code(t, peerMessageH), "std::vector<std::uint64_t> MatchPeers();") {
		t.Error("peer_message.h no longer declares MatchPeers")
	}
	ordered(t, "MatchPeers", body(t, code(t, peerMessageCpp), "std::vector<std::uint64_t> MatchPeers() {"),
		"MatchView view = ReadMatch();", "if (!view.valid) return {};", "return std::move(view.peers);")
}
