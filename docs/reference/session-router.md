<!-- moved from ADR 0003, lines 497-513 (Q3): first-frame role classification rules: protocol reference -->
   **A connection's role is named by its first data frame** (`ClassifyFirstFrame`): the config
   connection always opens with `SNSConfigRequestv2`; a matchmaker connection with one of
   `SNSLobbyMatchmakerStatusRequest`, `FindSessionRequestv11`, `CreateSessionRequestv9`,
   `JoinSessionRequestv7`, `DirectoryRequestJsonv2`, `PendingSessionCancelv2`,
   `PlayerSessionsRequestv5` or `PingResponse`; the login connection sends nothing until
   `LogInRequestv2`. When the adapter knows a connection's role at open it says so (`OpenHint`; the PC
   bridge reads the request target and the listener): a hinted role is final, and a first frame that
   contradicts it is logged once at Warning and not acted on. Without a hint (Quest) the role is
   provisional until that frame, by connection order (0 config, 1 login, later ones matchmaker), so the
   session can open before the game has spoken. A first frame that contradicts the provisional role
   relabels the connection in place on the session it shares: the role, the login connection and the idle
   exemption move with it, and no remote is opened, closed or re-attached. Only `LogInRequestv2` moves a
   connection to login (an unlisted message never takes the login role); a connection relabelled to
   matchmaker is counted against `Limits::maxMatchmakerConnections`. The game opens a new config
   connection after login, and by order that connection is a matchmaker: the first frame makes it a
   config connection on the same session.


<!-- moved from ADR 0003, lines 514-526 (Q3): one-session-remote rules: protocol reference -->
   **One session remote.** Config, login and matchmaker connections share one remote
   (`RemoteOpenRequest::session`), opened by the first config or login connection. A matchmaker attaches
   to it once a login connection has been attached; a matchmaker that arrives before that, or with no
   session, keeps a remote of its own (`standaloneMatchmaker`), which is never the session. A connection
   closing never ends the session: it ends when its remote ends, and then every connection on it, config
   included, is closed and the next connection is a new login. When a connection becomes the login connection
   the previous one, if still open, rides the session as a matchmaker if the adapter did not name its role
   and the matchmaker cap has room; otherwise (a hinted role is final) it is closed. A connection's queued frames
   (`Remote::pending`, never the outbox) leave the queue when it closes. With `Options::buildLogin` set,
   the login is injected when a login connection is attached to an open session that has sent none, at
   attach or at open, whichever comes second; the other connections' frames wait behind it, a config
   connection's do not.


<!-- moved from ADR 0003, lines 527-580 (Q3): routing by role, Unrequire accounting, config-reply matching, ConfigSymbol: protocol reference -->
   **Frames from the session remote are routed by role**, never to the socket that spoke
   last. libpnsovr drops a reply to a login-connection request that arrives on another peer
   (`CNSUser::ProfileSuccessCB` and the other login-peer checks), so login and profile replies,
   document and other-user-profile replies and the login settings (`IsLoginSessionReply`) go to the
   login connection, and are dropped (counted, logged) when it is gone. Lobby traffic goes to the newest
   matchmaker connection, falling back to the login connection. An `STcpConnectionUnrequireEvent`
   lowers the outstanding-request count of the connection it arrives on, and that count is 8 bits: an
   Unrequire with none outstanding wraps it to 255 without a sound, and the login connection's later loss
   then raises "connection lost" instead of being ignored. So the router keeps the game's own count per
   connection (`RequestRaisesRequireCount`: every login-connection send but `LogOut`, `TelemetryEvent` and
   `RemoteLogSetv3`; every matchmaker send but `MatchmakerStatusRequest`, the `PingResponse` included;
   `SNSConfigRequestv2` on the config connection) and never delivers an Unrequire to a connection with
   nothing outstanding; such an Unrequire is dropped and counted (`Stats::droppedUnrequires`; the token-auth poll logs
   `router_unrequire_dropped` with the totals and the increases each time one changed, because the reporter's
   counter table is nearly full).
   **A limit the router cannot remove.** An Unrequire cannot be taken out of a frame. With nakama's
   `DisableLoginMessage` branch (`evr_pipeline_login.go`: the failure and its Unrequire, then a login that
   still succeeds) the success frame's embedded Unrequire arrives after the failure's Unrequire already
   covered the login request, so it reaches the game with nothing outstanding and wraps the game's count; the
   router counts it (`Stats::unmatchedEmbeddedUnrequires`, the `unmatched_embedded_*` fields of the same
   line) and does not prevent it. The same count covers an Unrequire inside a frame the router drops. The service
   pairs an Unrequire with `LoginFailure` (every login failure is a `LoginFailure` frame and then a standalone
   Unrequire), `ChannelInfoResponse`, `DocumentSuccess`, `UpdateProfileSuccess`, config replies
   and its own `LobbyPingRequest`; it sends the Unrequire as a frame of its own from a concurrent goroutine,
   so frames interleave and the router queues, per paired message, the connection that message went to and
   gives each standalone Unrequire to the queue's front. The login reply is one frame, [`LogInSuccess`,
   Unrequire, `SNSLoginSettings`], delivered whole to the login connection; an Unrequire inside a frame lowers
   the count of the connection the frame goes to. `SNSConfigSuccessv2` and `SNSConfigFailurev2` go to the connection that sent the oldest open config
   request with the reply's type and id: the service echoes the request's two strings (the success as two
   symbols, the failure as the strings), so a request the service never answers (nakama drops a rate-limited
   message without a reply) does not shift the replies after it. The Unrequire after a reply goes to the same
   connection. When the oldest open request for that key belongs to a connection that has closed, a live
   connection's open request for the same key takes the reply and both entries go: the key already guarantees a
   reply never reaches a connection that asked for another resource, so a closed connection's stale entry (a
   request the service dropped) must not starve a replacement that asks for the same resource. If the closed
   connection's reply was really in flight, the replacement has what it asked for, and the reply to its own
   request finds no open request and is dropped like any reply nobody asked for (the Unrequires stay
   consistent: the first reply's Unrequire lowers the replacement's count, the second is owed to nobody and is
   dropped). With no live connection waiting on that key, or no open request of that key, the reply is dropped,
   counted (`Stats::configRepliesOrphaned`, `Stats::configRepliesUnmatched`) and logged each time. Open
   requests are kept per session up to 256; past that the oldest unanswered one is forgotten, counted
   (`Stats::configRequestsEvicted`) and logged. A request payload that is not a pad byte and a JSON object with
   string `type` and `id` has no key, and matches only a reply with no key.
   `nevr_evr_codec::ConfigSymbol` reproduces the service's `ToSymbol` (nakama `server/evr/core_packet.go`), sign
   extension of bytes >= 0x80 included (as the game does), because the service computes the reply symbols: it is
   not `EchoVR::CSymbol64Hash`, which differs for the empty string (0 here, its seed there) and for an
   18-character `0x` + 16 hex digits string (parsed here). If the service's hash changes, `ConfigSymbol` changes
   in the same release.
   `ChannelInfoResponse` goes to the login connection (the
   game accepts it on any peer, but its Unrequire has to land where the count is). A `LobbyPingRequest` goes
   to the matchmaker connection and is dropped, with its Unrequire, when there is none: the ping discovery
   sends one on the login session right after the login. `TestSmokeSequenceNewConfigSocketIsConfigAndProfileReplyReachesLogin` and
   `TestServerFramesRouteByRole` pin this.


<!-- moved from ADR 0003, lines 581-602 (Q3): held session (loginGate, idle exemption): protocol reference -->
   **A held session.** Before the player signs in there is no account token, and the login
   connection (silent, long-lived: the game fails over to "service unavailable" after three failed
   connects) must not fail. `Options::loginGate` answers Awaiting, Ready or Refused
   (`TokenIdentitySource::GateFor`, kept current by the token-auth poll as a lock-free atomic).
   Awaiting covers every state in which a token is still to come, including a failure the session
   retries every recovery period (`Snapshot::will_retry`) and an expired token being replaced; only a
   final failure, a stopped session or a token without an account is Refused.
   While it answers Awaiting the router creates the session's record, when the login connection opened it
   (a config connection opens its remote at once and is refused when there is no account),
   but does not open its remote (`Stats::heldRemotes`), and queues what the connections on it send in
   order: a config connection waits with the session until the player has signed in. The login
   connection is silent until the game's `LogInRequestv2` (the game sends none before the player has
   signed in, however long that takes), so the router tells the transport
   (`GameTransport::SetIdleExempt`) that it is never to be closed for sending nothing, held or released,
   for as long as its role is login, provisional or confirmed; a relabel moves the exemption with the
   role. `LoopbackGameServer` then exempts it from `idleFirstFrameMs` (pings are still answered).
   Config, matchmaker and unclassified connections keep the idle close. `ReevaluateHeldLogins`
   (via `SessionBridge::ReevaluateLoginGate`, called when the gate changes) opens the remote on
   Ready and closes every connection on the session with 1011 on Refused. A standalone matchmaker is
   never held: with no token its remote cannot start and it closes with 1011 at once. A connection
   opened while the session has no live login connection is the login connection of that session.


<!-- moved from ADR 0003, lines 611-631 (Q3): lost login session under a silent game (#320): SNSLoginRemovedNotify behavior and its constants: reference -->
   **A lost login session under a silent game (#320).** When the remote session ends and the game's login
   connection has nothing outstanding, `SConnection::DisconnectCB` (`libr15.so` `0x24fc17c`) raises no Lost
   event and the game reconnects the socket without logging in, so the new session would sit
   unauthenticated. The router does not replay a login and keeps no credential: with
   `Options::loginRemovedJson` set (Quest) it keeps the 16-byte account id of the last `LoginSuccess` and
   sends the game an `SNSLoginRemovedNotify` (`nevr_evr_codec::BuildLoginRemovedNotify`) on each
   game socket that reconnects, once per socket. The game's own handler (`CNSUser::LoginRemovedCB` `0x1933a28`,
   `CR15NetGame::LoginRemovedCB` `0x125f908`) acts only on the login peer, for the account it holds, when
   it is logged in: reason 1 shows the JSON `message` on the login-failed screen (`SwitchTo(-94)`), whose
   RETRY runs the game's own login with the current token. Nothing in that path persists anything (every
   call is listed in the PR for #320). The router cannot tell the login socket from the others (connection order and silence are guesses),
   so the notice goes to every socket that reconnects after the loss: on its first frame, or when it has
   stayed silent for `silentNotifyMs` (`Router::OnGameSilent`), once per socket; the game drops it on any
   peer but its login peer. It stays armed until the game sends its own `LoginRequest` or the next session
   answers `LoginSuccess`, and is not armed when the login connection had requests outstanding (the
   game's Lost path, -95, already shows RETRY) or its socket had already closed. The
   fixed part of the frame (0x18 bytes) is derived from the callbacks, not captured: the 4 bytes at `+0x10`
   and the id word order are the constants `kLoginRemovedWord10` and `kLoginRemovedUserIdSwapped`, the first
   things a headset run checks. The player leaves the current lobby when it arrives (`QuitOnError` ->
   `CR15Game::EndMultiplayer`, the same as any login failure from a logged-in state).
