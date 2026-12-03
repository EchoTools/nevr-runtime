#pragma once

// Early join hold on the PC dedicated server (#2965; rules in early_join_hold_rules.h, the game's functions in
// docs/reference/join-hold.md "Early join hold"). A detour on CNSLobby::JoinRequestCBHost keeps a join request that reaches the host
// while the session's entrant table does not exist yet, and ReleaseDue gives it to the game's own handler once the table exists, on
// the game thread, or at the bound, when that handler refuses it as the stock game does (reason 4 or 5 with no slot, reason 2 with no pending connection). Install runs once from
// RunDeferredRuntimeBootstrap (boot.cpp); a client logs that it does not apply (N122/N124) and no hook is installed. A second detour,
// on RemovePeer, drops a held join when the game removes its peer. The detours run on the game's own threads; that they are the
// thread that runs ReleaseDue is INFERRED (GameServerLib::Update is called from CNSLobby::Update, server_context.cpp), not read. The
// state is behind one mutex held for constant-time updates only.

namespace nevr_early_join_hold {

void Install(bool isServer);

/// Gives the due joins to the game's handler: all of them once the entrant table exists, or those held past the bound. One atomic
/// read when nothing is held. Game thread (GameServerLib::Update).
void ReleaseDue();

/// The session the log lines name: set at a session create, cleared when the session ends. A join held before its session was created
/// names the previous session or "none".
void OnSessionCreate(const char* sessionId);
void OnSessionEnd();

}  // namespace nevr_early_join_hold
