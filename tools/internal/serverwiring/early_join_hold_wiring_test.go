package serverwiring

import (
	"strings"
	"testing"
)

// #2965: the early join hold's call sites and its glue are checked by source, because no test target links
// src/runtime/server/early_join_hold.cpp (it needs the game image) or the files that call it. The host test test_early_join_hold
// drives the gate's rules (early_join_hold_rules.h); these pin what it cannot see: where the release runs, where the session is
// named, that both detours go in or neither, that a join the gate does not hold reaches the game's handler, that the copy is the
// request's own size and that a removed peer's join is dropped before the game's RemovePeer runs. The helpers are this package's
// (root, read, stripComments, body, before, squash).

const (
	earlyHoldSource = "src/runtime/server/early_join_hold.cpp"
	gameServerFile  = "src/runtime/server/gameserver.cpp"
	callbacksFile   = "src/runtime/server/gameserver_callbacks.cpp"
	bootFile        = "src/runtime/lifecycle/boot.cpp"
)

func TestEarlyJoinReleaseRunsAfterTheSessionStartIsForwardedInUpdate(t *testing.T) {
	t.Parallel()
	update := body(t, stripComments(read(t, gameServerFile)), "VOID GameServerLib::Update(")
	if n := strings.Count(update, "nevr_early_join_hold::ReleaseDue()"); n != 1 {
		t.Fatalf("Update calls nevr_early_join_hold::ReleaseDue %d times, want once", n)
	}
	before(t, update, "PollSessionDemand()", "nevr_early_join_hold::ReleaseDue()")
}

func TestEarlyJoinSessionIsNamedAtCreateAndClearedAtEnd(t *testing.T) {
	t.Parallel()
	callbacks := stripComments(read(t, callbacksFile))
	create := callbacks[strings.Index(callbacks, "case gameservice::v1::Envelope::kLobbySessionCreate"):]
	create = create[:strings.Index(create, "case gameservice::v1::Envelope::kLobbySessionEvent")]
	if !strings.Contains(create, "nevr_early_join_hold::OnSessionCreate(") {
		t.Error("the session create does not call nevr_early_join_hold::OnSessionCreate")
	}
	end := body(t, stripComments(read(t, gameServerFile)), "void GameServerLib::EndServerSession(")
	if !strings.Contains(end, "nevr_early_join_hold::OnSessionEnd()") {
		t.Error("EndServerSession does not call nevr_early_join_hold::OnSessionEnd")
	}
}

func TestEarlyJoinInstallFollowsTheJoinHoldInstall(t *testing.T) {
	t.Parallel()
	boot := stripComments(read(t, bootFile))
	const call = "nevr_early_join_hold::Install(g_isServer != FALSE)"
	if !strings.Contains(boot, call) {
		t.Fatalf("boot.cpp does not call %q", call)
	}
	before(t, boot, "nevr_join_hold::Install(", call)
}

func TestEarlyJoinInstallArmsBothDetoursOrNeither(t *testing.T) {
	t.Parallel()
	install := squash(body(t, stripComments(read(t, earlyHoldSource)), "void Install(bool isServer)"))
	before(t, install, "nevr_patch_addresses::CNSLOBBY_REMOVE_PEER, kRemovePeerPrologue", "nevr_patch_addresses::CNSLOBBY_JOIN_REQUEST_CB_HOST, kJoinRequestPrologue")
	if !strings.Contains(install, "PatchRetire(AddressOf(nevr_patch_addresses::CNSLOBBY_REMOVE_PEER))") {
		t.Error("Install does not remove the RemovePeer detour when the join detour fails to install")
	}
	before(t, install, "PatchRetire(", "g_active.store(true")
}

func TestEarlyJoinDetourGivesTheGameAJoinTheGateDoesNotHold(t *testing.T) {
	t.Parallel()
	detour := squash(body(t, stripComments(read(t, earlyHoldSource)), "void __fastcall JoinRequestDetour("))
	if !strings.Contains(detour, "pass = g_gate.Admit(TableExists(lobby), std::move(held)) == Verdict::kPassThrough;") {
		t.Error("the join detour does not take its verdict from the gate with the entrant table's existence")
	}
	const pass = "if (pass) { g_original(lobby, request); return; }"
	if !strings.Contains(detour, pass) {
		t.Errorf("the join detour does not run the game's handler on a pass-through: want %q", pass)
	}
	if !strings.Contains(detour, "request->count) * kEntrantBytes") {
		t.Error("the join detour does not copy count * kEntrantBytes entrant bytes, the request's own size")
	}
}

func TestEarlyJoinRemovePeerDropsTheHeldJoinBeforeTheGamesRemovePeerRuns(t *testing.T) {
	t.Parallel()
	detour := squash(body(t, stripComments(read(t, earlyHoldSource)), "void __fastcall RemovePeerDetour("))
	before(t, detour, "g_gate.DropPeer(peer)", "g_originalRemovePeer(lobby, peer, reason);")
}
