<!-- moved from ADR 0003, lines 1046-1065 (Q3): login prerequisites and their callback table: reference -->
### Login prerequisites

`CNSOVRUser::LogInInternal` (`0x1ec634`) and, for a pending login, `UpdateInternal` (`0x1ed9e8`)
call `ovr_User_GetUserProof` only when the org-id global `0x70e3e0` is neither 0 nor -1, the
user-name buffer `0x70e470` is neither `"?"` (string `0x61d3cb`) nor empty, and the
`CNSLoggedInUserAccessToken` string is neither `"?"` nor shorter than two bytes. A pending login
that `UpdateInternal` sees with -1, `"?"` user or `"?"` token fails with "One or more prerequisites
are missing" (string `0x556b40`, `0x1edb54`); an empty user or token waits. `GotUserProofCB`
(`0x1ed578`) then calls `SendLogInRequest` through `vtable+0x8` (`0x1ed9c4`), or fails the login with
500 on an error. The three values are fetched by `RadPluginMain` (`0x206960`, `0x2069bc`, `0x206a00`),
which `CSysModule::Load` calls through `dlsym` (`libr15.so` `0x2a9e20c`, `0x2a9e224`) after the `dlopen`
at `0x2a9e1ec` returns, and again by `LogInInternal` when one is missing.

| Prerequisite | Callback (GLOB_DAT slot) | Success path reads | Error path |
| --- | --- | --- | --- |
| org-scoped id | `SCallbacks::GotLoggedInUserOrgIdCb` `0x1ece60` (`0x6e2f10`) | `ovr_OrgScopedID_GetID(ovr_Message_GetOrgScopedID(msg))` into `0x70e3e0` | -1 |
| logged-in user | `SCallbacks::GotLoggedInUserCb` `0x1ecfe4` (`0x6e48a8`) | `ovr_User_GetOculusID(ovr_Message_GetUser(msg))` into `0x70e470` | nothing written |
| access token | `SCallbacks::GotLoggedInUserAccessTokenCb` `0x1ed1c0` (`0x6e43f0`) | `ovr_Message_GetString(msg)` | `"?"` |
| user proof | `CNSOVRUser::GotUserProofCB` `0x1ed578` (`0x6e4340`) | `ovr_UserProof_GetNonce(ovr_Message_GetUserProof(msg))` | login fails, 500 |


<!-- moved from ADR 0003, lines 1066-1077 (Q3): how the prerequisite hooks claim messages: reference -->
Every registration of these callbacks reads its GLOB_DAT slot, and every callback reads the answer
only through Platform SDK imports (JUMP_SLOTs), so `src/quest/login/login_prerequisites.h`,
`login_prerequisites.cpp` and `login_prerequisites_install.cpp` hook the four callback slots,
the eight accessors and the four request functions
(`login_prerequisite_targets.h`; `just test-quest-hooks-pinned` resolves all of them in the pinned
`libpnsovr.so`). The callback handler asks the real `ovr_Message_IsError` first, claims the message
for the duration of the game's callback, and the accessor handlers act only on the claimed message
(or the handle its real accessor returned): an Oculus error makes `ovr_Message_IsError` answer false
and the accessors return a synthesized value; a usable real answer passes through unchanged; an
unusable one (null, empty, `"?"`, an id of 0 or -1) is replaced. The game's own success path then
writes its globals and continues.


<!-- moved from ADR 0003, lines 1078-1089 (Q3): stand-in rule and transient-error bounds: reference -->
A stand-in is used only when all eight accessor hooks are installed AND the identity source reports
a real NEVR login is ready (`IdentitySource::Ready`, a lock-free atomic load by contract, default
false so an unwired source never stands in); otherwise the callback hooks only measure and the
game's own Oculus login failure runs. The stand-ins (`login_standin.h`) are drawn from the kernel's
random source once per process and recognised again by exact comparison. Being per-process-random,
no two headsets share a value, so a leak cannot link one device to another; within one process a
stand-in still identifies that process, which is why the gate and the resets below keep it off the
wire rather than relying on the value being unguessable. A transient Oculus error (the game's own
`error|is_transient` test, re-implemented as a strict JSON walk over `ovr_Error_GetMessage`) is
passed through so the game's own re-request runs, bounded per attempt by `kMaxTransientPasses` and
`kTransientWindowMs`, then stood in so a permanently-transient error still proceeds.


<!-- moved from ADR 0003, lines 1090-1107 (Q3): send gate (FinishLogin / DecideSend) and resets: reference -->
Whether a login goes out is decided at the send, not from a per-attempt flag — the game keeps a
stand-in across attempts (it re-fetches the org id only at -1, the user name and token only at
`"?"`; only the user proof is requested every attempt). The send gate (`FinishLogin` / `DecideSend`,
`login_rewrite.h`) reads the **current** wire state after the rewrite: the account id
`CNSUser::SendLogInRequest` will send (the virtual `AccountID()`), the JSON `access_token` and the
JSON `nonce`. A login whose account id is a stand-in, or 0 or -1, or whose token or nonce is a
stand-in, is refused whatever the outcome and whether or not NEVR is ready; a clean wire is sent. A
`Rewritten` login carries the NEVR account id, token and nonce (and `SetAccountId` is allowed to
overwrite a stood-in org-id global with the NEVR id — `OculusIdMemory` never remembers the stand-in,
putting back the game's `-1` re-fetch marker instead), so it passes. A refused or declined login
resets the stand-ins the game holds to the game's re-fetch markers (org id to `-1`, OfflineID decimal
`0x70e458` cleared, user name to `"?"`) so the next attempt asks Oculus again, and is reported to the
game through `CNSUser::DeferredLogInFailed` (`0x382e44`) with code 500 and the game's own text "Log in
request failed: One or more prerequisites are missing" (libpnsovr `0x556b40`), which runs on the
game's next update outside the OVR callback. A rewritten login replaces the user-name buffer
`0x70e470` and the OfflineID decimal `0x70e458` (`CNSOVRUser::OfflineID`, `0x1ede20`) with the NEVR
values before the send, since the game writes `0x70e458` only on a real org-id fetch.


<!-- moved from ADR 0003, lines 1108-1114 (Q3): ResetHeldStandIns: reference -->
A login attempt that is NOT ready additionally runs `ResetHeldStandIns` (on the first prerequisite
callback), which puts any stand-in still in `0x70e3e0` / `0x70e458` / `0x70e470` back to the game's
re-fetch markers. This covers the case where an earlier ready attempt stood values in but the game
then failed the login on its own path (e.g. `GotUserProofCB`'s error branch calls `vtable+0x10`, never
the hooked send `vtable+0x8`), so a stand-in cannot persist across a later not-ready attempt. A real
Oculus value is never a stand-in, so a working-Oculus device is untouched.


<!-- moved from ADR 0003, lines 1115-1138 (Q3): remaining limits of the stand-in design: reference -->
Limits that remain (all cleared by restarting the game, which draws fresh stand-ins and starts with
`Ready` true from a cached token):
- The access-token engine string is not rewritten (no safe write proven for it), so after a NEVR
  login a stood-in token stays there, read by the `CR15NetMatchmakerQueue` Join/Heartbeat/Leave URLs
  to `graph.oculus.com`. It is a per-process random value. `quest_login_prerequisites_residual` logs
  it once. The gate still refuses any *login* whose JSON token is a stand-in, so this is a matchmaker
  URL value only, not a login identity.
- `CNSOVRSocial::AddMember` / `JoinInternal` / `FollowDeepLink` (libpnsovr) copy `0x70e3e0` and
  `0x70e470` into the local party member record (`[this+0x2e0][0]`, `[this+0x2f8]`), which
  `CR15NetGame::Party()` includes as entrant 0 for `CNSLobby::RequestCreateSession`. These read the
  globals at the moment they run: after a NEVR login the globals hold the NEVR id and name, so the
  member is correct; they would capture a stand-in only if they ran while the globals still held one,
  i.e. during a ready login's in-flight window and under the unmeasured assumption that the social
  update and the OVR callbacks are on different threads. Party/lobby operations occur after login, and
  `FollowDeepLink` needs a launch-intent deep link, so they do not run in the pre-login window in the
  normal flow. The durable fix is the NEVR social facade (separate package): once its hook is
  installed it hands the game a facade instead of libpnsovr's `CNSOVRSocial` on libr15's
  `CNSProvider::Social` slot (`0x36ef528`), so the Oculus `AddMember` path never runs. The constructor
  sequence installs that hook (`InstallSocial`, `src/quest/integration/ctor_sequence.cpp`); a run that skips
  the step (`social_off`, `counters_refused`, `bridge_unavailable`) uses the real object, and this window exists.
- `CNSOVRUser::OfflineID()` (`0x70e458`) is consumed only by `CNSUser::LoadLocalData` / `SaveLocalData`
  / `DeleteLocalData` as one field of a local-storage key and in a log line; it is not sent to the
  server. It is rewritten/reset as above, so it holds a stand-in only in the same in-flight window.


<!-- moved from ADR 0003, lines 1145-1153 (Q3): entitlement request answered locally: reference -->
The entitlement request is answered without Meta. `RadPluginMain` (`0x20671c`) logs "Checking OVR
entitlement..." and calls `ovr_Entitlement_GetIsViewerEntitled` (PLT `0x1afc70`, call sites `0x206824` and
`0x206ae4`) unless the plugin config key `skipentitlement` is nonzero, and discards the request id. Nothing
waits for the answer; its only reader is the message pump (`Update`, `0x207534`), which calls `CSysOS::HardExit(1)`
on an error message of type `0x186b58b1`. The JUMP_SLOT (`0x6df638`) is hooked (`kEntitlementRequest`,
`OnEntitlementRequest`) and the handler returns request id 0 without calling the SDK, so no request leaves and
no message of that type is ever queued. It needs no identity, so it is independent of `IdentitySource::Ready`
and of substitution; `prereq_entitlement_local_calls` counts the requests that did not reach Meta.


<!-- moved from ADR 0003, lines 1154-1166 (Q3): logged-in user id stand-in (#944): reference -->
The logged-in user id is answered when the SDK has none (#944). `RadPluginMain` calls `ovr_GetLoggedInUserID`
once (`0x206828`), stores the result in `0x70e3e8`, logs "[OVR] Logged in user app-scoped id: %llu" and, on 0,
fails the plugin with `OVRLoggedInUserFail` ("There's a problem with the logged in user...", `0x206850` ->
`0x206a5c`), before any login. The other readers of `0x70e3e8` are `ovr_User_GetOrgScopedID` at the login's three
sites, the login member `accountid` (`GotUserProofCB`, `0x1ed740`) and four `CNSOVRSocial` functions. The JUMP_SLOT
(`0x6dc080`) is hooked (`kLoggedInUserId`, `OnLoggedInUserId`): a nonzero id is returned unchanged; a zero is
answered with a per-process stand-in (`StandIn::UserId`) only while local answers are on (the org-id requests that
pass it never reach the SDK) and the social facade's hook is installed (`CNSOVRSocial` is not driven); otherwise the
zero stays and the game fails as before. The rewrite replaces `accountid` with the NEVR account id, and the send
gate refuses a login that still carries the stand-in there (`WireCheck::account_member_stand_in`). One record,
`quest_logged_in_user_id`, says which answer was given and why; `prereq_user_id_calls` and
`prereq_user_id_stand_ins` count the calls and the stand-ins.


<!-- moved from ADR 0003, lines 1167-1191 (Q3): local answers for the four user requests: reference -->
The four user requests are answered without Meta either (local answers, `login_prerequisites.h` namespace
`local`). Once every hook they depend on is in (all four callbacks, eight accessors with `ovr_Message_IsError`,
the four request imports and `ovr_PopMessage`, `ovr_Message_GetType`, `ovr_Message_GetRequestID`,
`ovr_FreeMessage`), a request hook returns a local request id (`0x4E45565200000000 | n`, no SDK id) and queues
it; the pump's `ovr_PopMessage` then returns a **synthetic message handle** (a pointer into a static array)
unless `IdentitySource::HoldsAnswers` holds the answers. They are held only while token auth has a token coming
without the player (starting, refreshing, expired, a failure it retries, a token that ran out), so a login that
token auth will complete waits where it already waits. While the player is awaited, or when no token will come, they
are delivered; the identity is not ready, so the not-ready reset (`ResetHeldStandIns`) withdraws the stand-ins after
each synthetic callback and the game's own `UpdateInternal` fails the login with "One or more prerequisites are
missing", the local failure the sign-in code is written onto (`IsLocalLoginFailure`). The game's own `FulfillRequest` runs the delegate registered under that id; the callback handler treats
the handle as an Oculus error with stand-ins and never consults the real `ovr_Message_GetError` /
`ovr_Error_Get*`; the accessor hooks answer by address; `ovr_Message_GetType` / `GetRequestID` / `FreeMessage`
are answered locally. `tools/pinned_ovr_import_walk.py` walks the pinned library's direct call graph from the
pump, the four callbacks, `FulfillRequest` and the delegate proxies, and `just test-quest-hooks-pinned` fails
when an `ovr_*` import is reachable and not listed in `tools/pinned_ovr_imports.txt` (hooked or guarded), so a
new SDK call on those paths cannot silently see a fake handle. `prereq_pop_message_calls`,
`prereq_local_delivered`, `prereq_local_deferred` (a pop that had an answer ready while the game still held
all eight handles: the answer waits) and `prereq_local_id_collisions` (an SDK request id in the local range)
are the counters. A pending answer takes no storage: local ids are sequential, so the pending set is the id
range not yet popped and a request can neither fail nor reach Meta; a handle exists only while the pump holds
the message. The SDK's own request ids are small per-process counts (recorded device runs: 5, 6, 7 for user,
org id and token, 13-16 for the proof requests), which is why the high word `0x4E455652` is free; an id the
SDK returns there is counted.


<!-- moved from ADR 0003, lines 1192-1215 (Q3): org-scoped id requests from CNSOVRSocial and their refusal: reference -->
`ovr_User_GetOrgScopedID` is also called by `CNSOVRSocial` (`SUserList::Add`, `JoinedCB`, `SyncRoom` twice,
`GotRemoteOrgIdCB`, `AddInvitableUser`, `GotInvitableUserOrgIdCB`, `GotFriendOrgIdCB`,
`GotRecentlyMetUserOrgIdCB`) about other users, with callbacks that are not the login's. Its thunk is a
`CallbackThunk` with `kCaller`: the handler receives the game's return address and answers locally only for
the login's three call sites (`LogInInternal`, the `GotLoggedInUserOrgIdCb` re-request, `RadPluginMain`;
`kOrgRequestLoginReturns` in `login_prerequisite_targets.h`). The nine `CNSOVRSocial` sites
(`kOrgRequestSocialReturns`, compared with `tools/pinned_ovr_sites.txt` by `pinned_ovr_import_walk.py --sites`) are
refused locally once the Social() hook has selected the facade (`quest_social::Counters().selected`, read through
`local::SetSocialSelectedProbe`; independent of local answers being on): the game then drives the facade, not
`CNSOVRSocial` (`Update`, `Initialize` and the Refresh* slots are the only ways into those nine sites), so the lookup
is one nobody asked for and a Meta user id has no NEVR account id to answer it with. A refused request gets an id from its own space (bit 31 of the local id
range, `local::Refuse`), no handle, no queued answer and never reaches the SDK; it is counted as a fault
(`prereq_social_org_refused`) and logged once per call site (`quest_social_org_request_refused`, the offset in
libpnsovr). If one ever ran, its callback would never run: the original object's friend or room batch would wait for
that entry (`GotFriendOrgIdCB` collects a batch), so the refresh would stay "refreshing"; nothing on the facade path
waits on it. With the facade not selected (stock Meta social), and for any caller this build does not know, the
request goes to the SDK as before. The other
three requests have no Social caller. `tools/pinned_ovr_sites.txt` lists every call site of the four requests
in the pinned library and which kind it is; `pinned_ovr_import_walk.py --sites` compares that with the library
and with the header, so a new caller fails `just test-quest-hooks-pinned` until it is classified. Not followed
by the walk: `blr`/`br` and a PLT stub into the library's own exports.
`UpdateInternal` re-issues `ovr_User_GetUserProof` only on the branch where `LogInInternal` did not, and clears
its flag first, so one `GotUserProofCB` runs per `LogIn` call.


<!-- moved from ADR 0003, lines 1240-1250 (Q3): prerequisite log records: reference -->
Each callback logs one `quest_login_prerequisite` record (call, `result` real or synthesized,
`reason`, `accessor`, `ovr_error`, `error_code`, `http_code`; a locally answered one also carries `ready`, 0 when the
not-ready reset withdraws the stand-in it gave) and each request one
`quest_login_prerequisite_request` record (the request id; the first eight per call), so a request
that is never answered shows as a request with no callback. No record carries a token, nonce, user
name or id value. The install logs one `quest_login_prerequisites_install` summary, and the token-auth poll logs one
`quest_login_answers` record (`mode` held or answered, `status` the readiness) on its first pass and each time the
hold changes. Measured on the
host against a fake Platform SDK (`src/quest/tests/login_prerequisites_test.cpp`); not run on a
device.
