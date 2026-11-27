<!-- moved from ADR 0003, lines 951-957 (Q3): wire-field table: reference -->

| Wire field | Source on Quest | What the rewrite does |
| --- | --- | --- |
| JSON | the CJson argument | replaces the login fields with the shared `LoginProfile` set, all-or-nothing |
| platform | `[CNSUser+0x90] & 0xf`; the `CNSOVRUser` constructor (`0x1edd68`-`0x1edd74`) stores 4 (OVR_ORG) | checks it is 4 |
| account id | `this->AccountID()` by virtual call (`vtable+0x70`, `0x382b90`/`0x382b9c`); `CNSOVRUser` overrides it (vtable slot `0x6a1300`) with `0x1ede14`: `adrp x8,0x70e000; ldr x0,[x8,#0x3e0]; ret` | writes that global (`0x70e3e0`, filled by `GotLoggedInUserOrgIdCb` from `ovr_OrgScopedID_GetID`) after checking the three instructions, then calls the same virtual to prove the wire value |


<!-- moved from ADR 0003, lines 967-973 (Q3): CJson type rules used by the rollback: reference -->
The CJson type rules the rollback relies on (libr15 `SetString` `0xfa3444`, `SetInt`
`0xfa5edc`; `libpnsovr.so` carries the same code): `SetString` writes over an absent, string
or null path and refuses any other type; `SetInt` writes over an absent, integer or null path
and refuses any other type (a real is refused); a refusal is reported only in the game's log.
`TypeOf` returns 0 for both a null value and an absent path (`Valid` separates them), and maps
1 string, 2 int, 3 real, 4 boolean, 5 array, 6 object (`libpnsovr.so` table `0x582a80`).


<!-- moved from ADR 0003, lines 974-1002 (Q3): account-id global rule (OculusIdMemory, guards, single-thread assumption): reference -->
The account-id global holds the NEVR id from the rewrite until the next login that is not
rewritten. `CNSUser::LogInSuccessCB` (`libpnsovr.so` `0x383a60`-`0x383a8c`) builds
`{[this+0x90], AccountID()}` and compares it with the server's reply; a mismatch drops the
success, so it cannot be restored after a successful send. `CNSOVRUser::LogInInternal`
re-reads the Oculus org id only when the global holds -1 (`0x1ec96c`-`0x1ec984`), so after a
rewritten login the NEVR id stays in the global for later logins in the process. The rule:
the Oculus value is remembered once, before the first write (`OculusIdMemory`), and put back
on every outcome other than `Rewritten`, because the declined login goes out with the Oculus
token and must carry the Oculus account id; a login after a rewritten one is rewritten again
from the current identity. Two guards: the id is put back only while the global still holds
the value the rewrite wrote (a value the game stored in between is left alone), and only a
real id is remembered. 0 (`RadPluginShutdown`) and -1 (the error path and the "fetch again"
marker) are not ids; when the global holds one of them and nothing is remembered the rewrite
is refused, the Oculus login goes out unchanged, and the record says `restored=0`. Every
declined record carries `restored=0|1` (no values). The adapter's mutex serializes its own
accesses only; the game's writers (`0x1ec998`, `0x1ecef0`, `0x1ecf18`, `0x207074`) are not under
it, and the rewrite (set, verify, JSON, restore) is not atomic against them. The login path is
assumed to run on one game thread with no concurrent writer while a login is in flight; that
is an assumption, not a measurement. The -1 gate at `0x1ec980` is not the only way an org-id
fetch starts: one is also issued at plugin init (`ovr_User_GetOrgScopedID` at `0x2069bc`, same
callback key `0x6e2f10`), and the error callback re-issues one at `0x1ecf80` without writing -1
first. What follows from the code (inference, not run): a send needs the global to be neither 0
nor -1. 0 sets `[this+0x170]` to 1 and defers (`0x1ecd14`-`0x1ecd18` to `0x1ecda4`); -1
refetches (`0x1ec980`, `0x1ec998`, `0x1ecd14`) and defers again; a pending login that
`UpdateInternal` sees with -1 goes to `LogInFailed` 500 (`0x1eda10` to `0x1edb54`, `blr` through
`[vtable+0x10]`). So the "refuse to remember 0 or -1" branch can only be reached by a writer
racing between the check and the send, and it never blocks a login the game would otherwise
send.


<!-- moved from ADR 0003, lines 1003-1022 (Q3): readers/writers of the global and callers of AccountID(): address reference -->
Readers and writers of the global, and callers of `AccountID()`, in the pinned build (measured
unless marked; addresses are function starts unless a row says "at"):

| Reader or writer | Effect |
| --- | --- |
| `LogInInternal` (reads at `0x1ec96c`) | re-fetches only when -1 (above) |
| `LogInInternal` (writes at `0x1ec998`) | `str xzr,[x8,#0x18]` with `x8` = `0x70e3c8`, i.e. the global at `0x70e3e0`: writes 0 on the re-fetch path |
| `UpdateInternal` (reads at `0x1eda08` and `0x1edba8`) | -1 leads to `LogInFailed` 500 ("prerequisites are missing", string `0x556b40`); zero waits |
| `GotLoggedInUserOrgIdCb` (writes at `0x1ecef0` and `0x1ecf18`) | -1 on its error path, the org id on success; also writes the decimal Oculus id string at `0x70e458` |
| `RadPluginShutdown` (writes at `0x207074`) | writes 0 |
| `CNSOVRUser::OfflineID()` (`0x1ede20`, vtable slot `+0x78`) | returns the decimal Oculus id string at `0x70e458` (`adrp x0,0x70e000; add x0,x0,#0x458; ret`), written by `GotLoggedInUserOrgIdCb` (`0x1ecf18`-`0x1ecf2c`) and never changed by the rewrite: after a rewrite `AccountID()` is the NEVR id and `OfflineID()` is still the Oculus id. Who calls it through the vtable was not traced |
| `CNSOVRUser::AccountID()` `0x1ede14` | returns it (vtable slot `0x6a1300`) |
| `CNSUser::SendLogInRequest`, `LogInSuccessCB`, `LogInFailureCB`, `LogOut`, `RefreshProfile`, `Profile*CB`, `LoginRemovedCB`, `UniqueName`, `SaveClientProfileChanges`, `CNSIUsers::CreateUser`, `User(UserAccountID)`, `DestroyUserInternal` | call `AccountID()` through `vtable+0x70` |
| `CNSLobby::JoinAcceptedCBClient` (`0x3720c0`), `AddEntrantAcceptedCBClient` (`0x3727a0`) | find the local user by `AccountID()` equal to the entrant id the server sent: the id the server uses is required here |
| `CNSUser::UserID()` | about 60 call sites in `libr15.so` (lobby find, join and create, party, friends, profile, IAP, XPlatformId) |
| `CNSOVRSocial::FollowDeepLink` (`0x1f2ab0`, read at `0x1f2b30`), `EnsureLocalMember` (`0x1f2b98`, at `0x1f2bd0`), `JoinInternal` (`0x1f37ac`, at `0x1f38a4`), `AddMember` (`0x2049f4`, at `0x204a30`) | copy it into `[this+0x2e0][0]`, the local party member; `MemberId` (`0x205260`) and `Host` (`0x2051fc`) hand that to the game, while remote members carry Oculus org ids (`GotRemoteOrgIdCB` `0x1f9090`) |
| `ovr_Room_KickUser`, `SyncRoom`, `ReceiveData` | use `[0x2c8]` (the app-scoped id), not the global: Oculus room calls are not affected (independent review; not re-traced here) |
| `CNSIParty::Update` (`0x369764`), `CNSIRichPresence::Update`, `CNSIFriends::Sent` | call `vtable+0x70` on their own object, not `AccountID()` |
| `libpnsrad.so` `CNSRADFriends`, `CNSRADParty` | use `CNSRADUser` (vtable `0x6f1e00`, `AccountID` = `[this+0x88]` at `0x3cd4c0`), not this global (independent review) |


<!-- moved from ADR 0003, lines 1030-1045 (Q3): hook activation through libr15's dlopen slot (addresses, retry on ModuleNotLoaded): reference -->
## Hook activation

`TryInstallLoginHook` is called by the sentinel from the post-load installs (section
"Integration") with the token-auth `IdentitySource`. The install point is `libr15.so`'s `dlopen` import:
`CSysModule::Load` (`0x2a9e16c`) calls `dlopen@plt` at `0x2a9e1ec` through the BIND_NOW
`R_AARCH64_JUMP_SLOT` at `0x36c6380` (the only `dlopen` reference in `libr15.so`; `readelf -rW`
lists one). A `GotHook` on that slot lets the sentinel run the `libpnsovr.so`-dependent installs
right after the real `dlopen` returns with the module mapped: the login hook, and the
matchmaking redirect once `libpnsradmatchmaking.so` is loaded. The `dlopen` handler calls the
original, and on a non-null handle calls `TryInstallLoginHook(source, build)`; a
`ModuleNotLoaded` result means another module was opened and the install is retried on the
next `dlopen`. The handler must not throw and must not block. The install needs an
`IdentitySource` backed by token auth: until it answers `Ok` the Oculus login is left
unchanged. `SendLogInRequest` is reached only after the game holds four Oculus answers (below);
`TryInstallLoginHook` installs the hooks that measure and, when needed, supply them.


<!-- moved from ADR 0003, lines 1251-1261 (Q3): CJson write behaviour in libpnsovr: reference -->
CJson behaviour for a write, in `libpnsovr.so` (the code the rewrite calls): the setter walks the
`|`-separated path (`0x35ba84`, which branches to `0x364bdc`), and when a parent exists and is
not an object (`ldr w8,[x1]; cbz w8` at `0x364bf8`-`0x364c00`) it logs `$ json path: %s is not an
object.` (string `0x5825b1`) and writes nothing. The parent check in the rewrite is therefore
defensive: with it off, the refused write fails the read-back and the rollback finds nothing to
undo, so real behaviour is the same; the test that exercises the check models a build that would
overwrite the parent, which the game does not do, and does not pin real behaviour. Every setter also refuses when the CJson is
cached (`[this+8] != 0`, `$ json path: %s: ERROR, json db is cached, read only.`, string
`0x5820c0`). The rewrite does not attempt a nested write under a non-object parent, and the
read-back after each write covers the cached case.


<!-- moved from ADR 0003, lines 1262-1276 (Q3): exception-frame split of the login code and its sensor: reference -->
Exception frames. The login code is split by whether it calls into the game. The apply phase
(`login_apply.cpp`: `Observe`, the account-id write and its read-back, the JSON snapshot, write
and rollback, `RewriteLogin`) and the thunk handler (`login_hook.cpp`) are built `-fno-exceptions`:
no frame in them carries a personality or an LSDA, so every frame live while libpnsovr's CJson
functions or the virtual `AccountID()` run sits under the personality-free `"zR"` CIE. The compose
phase (`login_rewrite.cpp`, exceptions enabled) builds the profile and calls no game code;
`ComposePlan` catches every `std::exception` (named types, no catch-all) and returns plain data.
The handler calls observe, compose, apply, then the original, and `ComposePlan` has returned
before the next game call. `tests/quest` `TestLoginHookFramesCarryNoPersonality` pins this on a
probe executable that links the whole login archive: it walks every direct `bl`/`b` edge from every
hook record's entry and handler (`nevr_hook_records`) and fails on any reachable function under a personality-bearing
CIE, except `ComposePlan` (required to be reached and to carry a personality, so the exemption
cannot go stale) and the cold noreturn tail of libc++ (`__throw_length_error`, `terminate`, the
exception allocator).


<!-- moved from ADR 0003, lines 1277-1293 (Q3): residual foreign-exception analysis (static call graph): reference -->
Residual. A foreign exception thrown by the game while these frames are live (libpnsovr's
allocator hooks installed by `CJson::InitializeForGame` `0x357cb0`, or a registered log
callback in `CLoggingData::ExecuteAllCallbacks`) passes through on CFI alone, as it would
without this code. Reachability from the CJson functions the rewrite calls and from `AccountID()`
(`0x1ede14`), from the static call graph of the pinned `libpnsovr.so` (independent review): none
of the 10 CJson functions nor `AccountID()` reaches `__cxa_throw`, `__cxa_allocate_exception`,
`operator new`, terminate or `_Unwind_Resume` by direct edges (39 to 62 functions each); all 8
throw and allocate sites in `libpnsovr.so` are libc++ container code (breakpad
`std::list::push_back` at `0x20ebf0`/`0x20f1ac`, `__throw_length_error` at `0x21059c`/`0x2113c0`,
vector and `__split_buffer`); the unresolved indirect edges are the allocator hooks (`br x2` at
`0x357d28`), three in `CMemBlock::Resize`, two in `ExecuteAllCallbacks`, and one each in
`json_delete` and `fn_5083b0`. The apply phase has no try/catch; a failure of the sentinel's own
allocation there is expected to raise `std::bad_alloc` from libc++'s `operator new` (the library is
built with exceptions, whatever the caller's flags) through `zR` frames, which nothing catches:
the out-of-memory case only, inferred and not run. The
call graph was not run on a device.


<!-- moved from ADR 0003, lines 1294-1296 (Q3): why the global is written instead of a vtable slot: reference -->
`[CNSUser+0x88]` is not the wire account id for a `CNSOVRUser`. A virtual slot is a data
relocation, which `GotHook` does not reach, so the global is written instead.


<!-- moved from ADR 0003, lines 1303-1310 (Q3): the game's own login logging and where the token travels: reference -->
The game logs the outgoing login: `Send` copies the CJson, clears `access_token`, `nonce`,
`authticket`, `authcode`, `authtoken` and `userhash`, and logs the copy at level 2
(`[LOGIN] Logging in %s: %s`, string `0x3173c79`). Any other member is logged in clear, so
the login JSON carries no credential: the server authenticates the session from the WebSocket
upgrade (`session_ws.go` reads `password` from the URL query; `LoginProfile` in
`server/evr/login_request.go` has no `password` member). The NEVR token travels in
`access_token`, which the game's own logger clears.


<!-- moved from ADR 0003, lines 1857-1863 (Q3): post-load installs via the dlopen slot (dlopen_hook.cpp, post_load.cpp, errno, NEVR_OUTSIDE_GAME_CALL): reference -->
**Post-load installs.** The hook on libr15's `dlopen` slot (`dlopen_hook.cpp`, JUMP_SLOT `0x36c6380`,
measured in the store APK's `libr15.so`) calls the real `dlopen` and, for a non-null handle,
`AfterDlopen` (`post_load.cpp`), which runs the login hook install and the matchmaking redirect install
until each settles: `module_not_loaded` is retried after the next `dlopen`, anything else ends the
action. The handler restores `errno`. `AfterDlopen` runs after the game's call has returned and calls
no game code; it is marked `NEVR_OUTSIDE_GAME_CALL`.
