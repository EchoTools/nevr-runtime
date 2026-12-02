---
# atwd read contract
read: whole
read_via: cat docs/adr/0003-quest-networking-port.md
audience: all
areas: [quest-auth-login, social, quest-hooks]
summary: Login profile, EVR codec and redirect policy are shared by PC and Quest; PC session routing has its own copy by default.
---

# ADR 0003: Quest networking shares the PCVR protocol core and differs only in adapters

Status: accepted. The login-profile builder, the EVR frame codec and the redirect policy are
shared today (`src/runtime/compat/login_profile.{h,cpp}`, `src/runtime/compat/evr_codec.{h,cpp}`,
`src/runtime/lifecycle/service_redirect.{h,cpp}`).
The social facade is implemented and host-tested in `src/quest/social/`; the integration (constructor sequence, `dlopen` hook, login rewrite, token auth, bridge, redirect) is built and host-tested in `src/quest/integration/` and not run on a headset (section Integration). The remaining work is tracked in #158 and the test regime is ADR 0004.

## Context

The Quest client must reach the PCVR community services with Android-specific loading, game ABI, hooks, config, logging and sockets. Duplicated protocol behavior makes the clients diverge.

## Decision

Protocol and social rules live in shared source; platform behavior lives in adapters. Quest uses the same implementation of each nEVR protocol and social rule as PCVR.

## Consequences (target)

The Android/arm64 Quest client reaches the community service, completes config and login, connects to matchmaking, enters a social lobby and supports the Windows client's friends and party behavior. Android supplies its own loader, game ABI, hook installation, logging, config discovery and socket adapter; the original Oculus loader stays available to the game. Scope is the client; the dedicated server and production deployment are out of scope.

Token auth is shared: token model, refresh and device-code loop are platform-neutral in `src/core/` (`auth_token_model.h`, `auth_refresh.{h,cpp}`, `device_auth_flow.{h,cpp}`, `device_poll_response.{h,cpp}`) behind injected HTTP, clock and log interfaces (`auth_types.h`); the Windows `token_auth` module and `src/quest/auth/` both compile them. `src/quest/auth/` holds the Android adapters.

Moved: `docs/reference/quest-auth-adapters.md`.

Token auth (`nevr_quest_token_auth`, started by `integration/production_steps.cpp`, token handed to the login rewrite by `integration/identity_source.cpp`) is tested on the host only (`src/quest/tests/auth_core_test.cpp`, `src/quest/tests/tls_ca_test.cpp`, `just test-quest-shared`). Not established on a headset: the CA directories and the libcurl/OpenSSL stack, process name = package name, write access to the app-internal directory (`/data/user/<n>`), and that the login-error screen shows the sign-in prompt.

### Sign-in prompt in the headset

`QuestTokenAuth` hands each prompt (page, code, expiry) to every mechanism at once (`auth/prompt_presenters.h`, `FanOutPresenter`), so none must work alone. Each logs one `{"event":"login_prompt","mechanism":...,"result":...}` line per attempt, never the code.

Moved: `docs/reference/quest-sign-in-prompt.md`.

The sign-in prompt uses no Android intent, toast or notification: its mechanisms are the game's login-error text and the run log's `login_prompt` record (`auth/prompt_presenters.h`). The sentinel does hold the VM and the activity, read from the game's `android_app` (`android_glue_layout.h`; the permission request, ADR 0009, #947 `42ac611bc`; the first-run Toast, ADR 0011, #807 `2a1b99b0e`); its `JNI_OnLoad` is still not called (it is loaded as a `DT_NEEDED` dependency).

The prompt must also work if the game quits after the failure: an unused code is gone and the next start shows a new one (game text and the run log; no file is written, #2927); a finished sign-in is in the credential cache. The signed-in notice says "Select RETRY to finish.": the login-failed screen's RETRY starts a new login that reads the stored sign-in (`QuestTokenAuth::Token()`). Player steps: `docs/quest/SIGN-IN.md`.

Device-code exposure: shown to the player by design, on the game's login-error text, and in no file (#2927). A release client's run log carries no line with the code: the prompt's record gives the page and the expiry, and the device flow's line the page only. A development build's `login_prompt` record carries the code (`nevr_build::kIsDev`, through `DeviceCodeLogEnabled`) (#2927). The game's own and the sentinel's release lines carry no code, by hook order; the server logs it at Info when verified (`evr_device_auth.go`, `DeviceAuthVerifyRpc`). A minidump may hold it (Breakpad dirs: `sentinel/crash_dir.h`); the client overwrites its own copies (board on withdraw and publish, hook stack copies and block record, flow code and URL, session prompt, presenter texts), not temporaries or library/game copies. The code is the poll credential for five minutes, single use; `DeviceAuthVerifyRpc` signs it in to the caller's account, so a reader can sign this headset in to their own account, not take over the player's. Hence: on screen, and in a development build's `login_prompt` record; never in a release client's log (#2927).

Nothing in the prompt holds the game's login while the player signs in; that belongs to whatever intercepts the login request.

**No exception crosses the thunk.** libr15.so and libpnsovr.so NEED `libc++_shared.so` (libgcc-style unwinder, GCC 4.9.x / clang 5.0, exporting `_Unwind_*`, `__gxx_personality_v0`, `__cxa_throw`); the sentinel does not, and links LLVM libunwind and libc++abi statically (those symbols local; `.eh_frame` has a `zPLR` and a `zR` CIE). A sentinel frame with an LSDA would run the sentinel's personality on the game's unwind context, and the reverse (inferred from the layouts, not run on a device).

1. A frame live while game code runs under a hook is personality-free (`zR`): no try/catch, and no cleanup that needs a landing pad; a destructor-bearing object is allowed only in a `-fno-exceptions` unit, where it adds none (`RunLogin` in `src/quest/login/login_hook.cpp` keeps adapters with destructors live across the game call; `TestLoginHookFramesCarryNoPersonality` checks the result) (live = thunk entry, handler, any sentinel function on the stack across the call into the game). 2. TUs including `callback_thunk.h` build with `-fno-exceptions` (the header refuses otherwise). 3. A hook is a record: `NEVR_HOOK_RECORD(name, Thunk, handler)` in section `nevr_hook_records`; `Thunk::Arm` takes only a record and refuses one outside the section; handlers are `noexcept` function pointers; a throwing callee contains its exception in sentinel-only frames not live across a game call. 4. Install only through `InstallThunk<Thunk>` (`hook_install.h`, `static_assert` on `CallbackThunk`); raw `GotHook::Install` is private, and its friends reach it: `ThunkInstaller` behind `InstallThunk`; the test access class (`GotHookTestAccess`); the plugin hook service's `PluginHandlerInstaller`, which installs a plugin's plain, non-thunk handler (#2001 `8f1382996`, ADR 0034); and `AsmEntryInstaller`, which reaches the private `InstallEntry` for a reviewed assembly entry (`callback_thunk.h` rule 7, #2174 `d2b61cd57`, ADR 0046); `just test-quest-hooks` compiles rule-breaking snippets; `TestRawInstallOnlyInTests` scans `.cpp .cc .cxx .h .hpp .inc` under `src/` (only `src/quest/sentinel/got_hook.h` and `src/quest/tests` may name `GotHookTestAccess`; `PluginHandlerInstaller` only `got_hook.h`, `got_hook.cpp`, `plugin/slot_hook.cpp` and `src/quest/tests`; `AsmEntryInstaller` and `InstallAsmEntry` only `got_hook.h`, `hook_install.h`, `callback_thunk.h`, `src/quest/combat/` and `src/quest/tests`; nothing outside `tests/` includes `src/quest/tests`; a symlink under `src/` fails). 5. A function a handler calls directly that can be on the stack across the game call is personality-free and makes no indirect call into exception-built code.

6. `tests/quest` `TestHookFramesCarryNoPersonality` checks the built library: exactly one record per `CallbackThunk` entry, direct `bl`/`b` edges from entry and handler, fail on any reachable function under a personality-bearing CIE; the one exemption is a function placed in the `nevr_outside_game_call` section by `NEVR_OUTSIDE_GAME_CALL` (`outside_game_call.h`; `ff1b2be63`; the reached set is listed and pinned in `TestHookFramesCarryNoPersonality`, see `docs/reference/quest-hook-frame-contract.md`), plus the libc++ cold throw tail and the Cortex-A53 erratum linker veneers (`frames_sensor_test.go`); there is no name list. Limits: indirect calls are not followed (rule 5 is unchecked); a hook installed another way is invisible (rules 4 and `TestRawInstallOnlyInTests` prevent it); the `#error` in `callback_thunk.h` is advisory (`#undef __cpp_exceptions` defeats it); the frame sensor is the real check. `TestBackendBuiltWithoutExceptions` pins `GotHook`, `ResolveSlot`, logger and reporter to `zR`; `TestStlContract` fails if the sentinel links `libc++_shared.so`.

A hook logs on the game's call path only outside the call into game code: before it calls the original or after the original returned, so the logging call has returned, or has not begun, while game code runs (the frames live across the game call stay personality-free: `callback_thunk.h` rule 1). A hook that can fire often bounds its lines in its own way: the login-prompt hook logs only at a decision or a change (below), the resource-request hook rate-limits its release-build lines (ADR 0018, #1797 `76070716d`), and several combat modules use `LineBudget` (`src/quest/combat/line_budget.h`). The log call is not async-signal-safe (`hook_log.h`), so a hook that a signal handler may reach does not log; it increments an atomic counter, and the reporter thread (`hook_report.h`, created from the constructor before the first hook) logs `reporter_started`, first changes in the first 10 s, `never_fired` for counters still zero then, and one pass a minute for changed counters. The login-prompt hook logs on the call path only at a decision or a change, never per frame, through `sentinel::Emit` (`login_prompt_hook.h`).

The counter table holds 128 counters for the whole program (`sentinel::kMaxReportCounters`); every `RegisterReportCounter` comes before `StartReporter` (a later one, or the 129th, is refused: `register_refused`, `reason` `reporter_running`, `table_full` or `null_argument`). The constructor registers every counter, then starts the reporter once; `StopReporter` forgets the table.

Moved: `docs/reference/quest-hook-reporter.md`.

Moved: `docs/audits/2026-11-27-quest-hook-target-throw-scan.md`.

## Architecture

Shared source, compiled for both targets: config key map/defaults, URL policy, login profile JSON, EVR frame codec, social state, EVR session routing. Typed inputs and events, no game pointers, cross into Windows adapters (Win32 config/log/identity, MinHook + PE addresses, WS transport + game ABI) and Quest adapters (Android config/log/identity, ELF validation + hook backend, WS transport + game ABI).

A shared TU compiles under MinGW and the NDK without Windows headers, MinHook, `EchoVR::g_GameBaseAddress`, `GetModuleFileNameA`, `ResolveModuleProc` or a game object layout. `src/runtime/lifecycle/service_map.cpp` is an extraction candidate. Windows and Quest adapters call the same protocol and state functions.

## Contracts

1. **Configuration.** No game `config.json` is added or depended on (a test shows the Quest path never names one). `src/quest/sentinel/quest_config.{h,cpp}` resolves each key from `config.yaml` in `/sdcard/Android/data/com.readyatdawn.r15/files/`, else the build-embedded value (`cmake/nevr_builtin_defaults.cmake` from `config/public-defaults.env`, configure time only), else absent, parsed by the PC's `nevr_config` (`src/core/nevr_config.cpp`), so the keys are the PC's: `services.socket_uri`, `auth.http_uri`, `auth.http_key`, `auth.server_key`, `social.facade`, plus the Quest-only keys: `social.send_presence_to_meta`, `diagnostics.hardware_dump`, and the ones each feature's ADR names (`graphics.texture_quality`, ADR 0015; `diagnostics.clock_levels_override`, ADR 0037; `assets.whole_game`, ADR 0045; the `combat.*` switches, ADR 0046 decision 4), and the PC's `network.invite_codes` (ADR 0017), which Quest reads with its own default (off). The full list is `kKeys` and the key constants of `src/quest/sentinel/quest_config.cpp` and `docs/reference/example-config.yaml`. No key switches redirect, bridge or login: redirect on when `services.socket_uri` or `auth.http_uri` resolves; bridge when redirect is on and a socket URI resolves; login when bridge is on and a server key resolves; social (default on) needs login. They resolve in that order and a feature losing its prerequisite takes the ones above it down.

Moved: `docs/reference/quest-config.md`.

2. **Identity and wire.** `login_profile.{h,cpp}` (nlohmann::json) and `src/runtime/compat/evr_codec.{h,cpp}` (frame parse/build, LoginRequest layout `[UUID 16][platform 8][account 8][profile JSON][NUL]`, `kBridgeLoginPlatform` 4, bearer-replacing-path test; no Windows, Winsock or logging dependency) are compiled by `ws_bridge.cpp` and `src/quest`; Quest does not copy them. Open: a reviewed serializer and a server-parser round trip. The platform numbering is the server's wire enum; Quest identity values need binary or API evidence.

3. **Session routing.** `src/runtime/compat/session_router.{h,cpp}` is platform-neutral (no Windows/Winsock headers, sockets or threads). Game-side and remote open/frame/close events go in; it owns connection identity (config, login and matchmaker connections share one session remote, at most `Limits::maxMatchmakerConnections` matchmakers), frame order, size limits, bounded queues, backpressure, and on remote end closes every game socket and forgets the session. Transports, login-frame builder and log sink are injected and never called under its lock. No token, password, full login frame or credential URL is logged.

Moved: `docs/reference/session-router.md`.

**Login injection excludes the game's own login.** The router injects a LoginRequest (and a friend-list subscribe after LoginSuccess) only with `Options::buildLogin` (and `subscribeFriendList`), off by default. The PC bridge turns them on because pnsrad sends no login. On Quest the game's own login, rewritten in place (PR #221; NEVR token, NEVR account id, platform 4, the game's own HMD serial), is the only login: `SessionBridge::Config` has no login builder, the router relays the game's frames in order, and `TestQuestDefaultsInjectNothing` pins it. Both would send two logins on one session. The remote upgrade carries the token session's JWT as Bearer; with no JWT the remote session is not started.

`src/quest/net/` holds the Android adapters. `loopback_game_server`: a POSIX WebSocket server on `127.0.0.2` (`kListenAddress`), ephemeral port (RFC 6455, `ws_wire`). Any local app can reach the port and identity is arrival order, so `Start()` draws 128 bits from `getrandom`, `LoopbackUri()` returns `ws://127.0.0.2:<port>/<token>/`, and an upgrade is answered 403 unless the target carries the token (first path segment or query `nevr_token`, constant-time compare) and has no `Origin`. Token and target are never logged; refusals are counted (`RejectedUpgrades()`) and logged once each with a generic reason. No data frame within `idleFirstFrameMs` closes with 1008. The redirect must use `LoopbackUri()`: `nevr_cfg::ResolveRedirect` with `bridgeActive` returns bare `ws://127.0.0.1:<port>`, which has no token and which the game cannot reach.

`remote_ws`: `wss://` only, one connect attempt per session, no retry and no downgrade after a failure.

`curl_ws_connector`: libcurl (Quest vcpkg manifest), peer and host verification always on, TLS 1.2+, redirects off, proxies off (`CURLOPT_NOPROXY "*"`; otherwise libcurl reads `all_proxy`, `https_proxy`, `wss_proxy`), trust from the Android CA directories into `CURLOPT_CAINFO_BLOB` by token auth's loader. The `just verify` sensor (allowlisted `CURLOPT_` literals, each critical option once) is a tripwire; `just test-quest-tls` against real servers is the proof.

The Windows `ws_bridge.cpp` includes the router and hands it game sockets when `network.session_router` is `config` or `all`; by default (`legacy`) it keeps its own copy of these rules (`src/runtime/compat/session_router_mode.h`).

**Which address the game dials (measured).** The game's peers (`SClientData::STcpPeerData::Connect` `0x24fd120`, `SWebSocketData::Connect` `0x2adadbc`, `SServerData::CreatePeer` `0x2505000`) resolve through `CDnsLookup::Lookup` (`0x193856c`) and `NRadEngine::CSysNet::Lookup(char const*, unsigned short)` (`libr15.so` `0xf991a4`; `CDnsResolver::Lookup` `0x1939250` hands numeric hosts to it). It compares the host with `"localhost"` and `"127.0.0.1"` (`CSysString::Compare` `0xf824ac`, whole string, ASCII case-insensitive); on a match or empty host it dials the first running non-loopback IPv4 interface (`ifa_flags & 0x48 == 0x40`), else the first non-loopback IPv4; other hosts go to `getaddrinfo(host, "%hu")` verbatim. So the game never dials `127.0.0.1` (on Quest it dials wlan0 and is refused). The listener binds `127.0.0.2` (Linux/Android route `127.0.0.0/8` to `lo`); `GameDialsHostVerbatim` (`loopback_game_server.h`, `static_assert`) keeps `kListenAddress` out of the substituted set. `libpnsrad.so`, `libpnsradmatchmaking.so` and `libpnsovr.so` carry the same rule. `TestGameDialsTheRedirectUri` must reach the listener.

**How the game carries the token (measured).** `NRadEngine::CWebSocketCodec::SendHandshakeRequest` (`libr15.so` `0x2ad8928`) formats `GET %s HTTP/1.1\r\nHost: %s%s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n` with target `"%s%s%s%s"` = `"/"` (only for an empty path), path, `"?"` (only for a non-empty query), query: path and query go verbatim, no fixed path, no `Origin`, so a path prefix or query parameter reaches the listener and rejecting `Origin` cannot refuse the game. Not established: how callers (`CNSRadService`, `CR15NetGame`) assemble the URI from the config value before `CUriContainer::Parse`; if both path and query were replaced, a per-role port is the alternative. The disassembly's `libr15.so` bytes match the shipped build (sha256 `8dd9a961...1d8b20`) at `0xf991a4` and `0x1939250` only; the Config-string seam addresses did not resolve in the disassembly under that spelling.

**Residual risk.** A process with the game's Android uid can read the token (game memory or redirect value) and connect; other uids cannot without it. The token protects against drive-by local apps and webviews, not code in the game's sandbox.

4. **Game hooks.** The Android adapter records the ELF build ID or SHA-256, module and load bias, validates each instruction, string and relocation, then installs a typed callback. Callbacks use bounded copies, preserve ownership and return semantics, never throw through the game ABI, and defer networking and file I/O out of loader constructors. The exception is the sentinel's ELF constructor (`nevr_sentinel_ctor`), whose steps are in the constructor reference.

Moved: `docs/reference/quest-sentinel-constructor.md`.

Remaining risk: a stall in the headset's FUSE-backed external storage, which non-blocking opens do not bound (not measured on a device). An unknown binary, failed validation or partial install leaves the original call intact and emits one structured error.

5. **Social.** Roster, party and name rules in `src/runtime/compat/social_{roster,party,names}.*` are shared with the Windows facade. The 75-slot Windows facade and `echovr.exe` offsets are not a Quest ABI: `src/quest/social/` is a Quest provider adapter over the same models with the 76-slot Quest vtable. `nevr_social` is declared only when the social feature is effective AND the facade is installed, else 0; the value is `nevr_social_party::kSocialLevel` (`runtime/compat/social_level.h`), set on `Identity::social_level` by the production `IdentitySource` (default 0). The server sends friend presence, recently met, lobby tablet and party data only at level 1 or more (nakama `evr_friend_presence.go:122`, `evr_recently_met.go:181`, `evr_lobby_tablet.go:52`, `evr_pipeline_party_data.go:256`; `LoginProfile.SocialLevel()` in `server/evr/login_request.go`), so level 0 leaves them empty and level 1 without handlers would send messages the Quest cannot parse. What the Quest game does with an unparsed social message is not verified.

## Config-string seam (the first hook)

PCVR detours `EchoVR::JsonValueAsString` (`CJson::String`, `echovr.exe` RVA `0x5fe290`) and applies `RedirectServiceUrl` (`src/runtime/lifecycle/config.cpp`). Quest hooks `NRadEngine::CJson::TString(char const*, char const*, unsigned int) const` (`_ZNK10NRadEngine5CJson7TStringEPKcS2_j`) through its `R_AARCH64_JUMP_SLOT` relocations.

Moved: `docs/reference/quest-config-string-seam.md`.

Moved: `docs/reference/quest-pinned-artifact.md`.

The Quest redirect applies to the eight literal `_host` keys and to `matchmaker_<type>_host` / `matchingservice_<type>_host` with a non-empty type (`src/quest/redirect/service_redirector.h`, `IsServiceHostKey`). It matches by key, not by value like PCVR, because the two libraries make 175 and 62 `TString` calls (169 and 56 `bl` plus 6 tail-call `b` each, one the second read in `MatchmakerUri` at `0x1b216c`), 87 and 28 of the `bl` sites with no statically recovered key, many from per-frame script readers (e.g. `0x23270ac`); a by-value rule would take the cache lock and run the policy for every `ws://` or `https://` string read. The key rule is exhaustive for host keys by the string search. Not verified: whether the NEVR config response carries `match_type_specific_matchmakers` or these keys (no reference in nakama; `match_join_flow.md` says the game may take a match-type URL from that key).

HTTP does not go through `TString`. Addresses below are the file vaddr (pinned) or the disassembly VA (disasm), which is the file vaddr + 0x100000 (`src/quest/sentinel/pinned_targets.h:111`). `https://api.readyatdawn.com` (`libr15.so` `0x126c270` (pinned), `0x128958c` (pinned); `CreateConnection` calls at `0x126c274` (pinned), `0x1289590` (pinned)) and `CR15NetStoreTransactions::InitializeHttp` (key `env` `0x126c214` (pinned); when not `live`, `https://api-%s.readyatdawn.com` `0x126c240` (pinned), call `0x126c25c` (pinned)) go to `CSysHttp::CreateConnection(unsigned long&, char const*)` (defined `0xf96c08` (pinned), JUMP_SLOT `0x36e8028` (pinned)). Its thunk (`Slot::kCreateConnection`, installed with libr15's `TString` slot) sends a URL starting `https://api.` or `https://api-` through `ServiceRedirector::ApplyUrl` (same policy and string pool) to `nevr_http_uri` (never the bridge) before the original connects. After the redirect, four hosts the game must not contact (#2089) are passed to the original as `https://127.0.0.1:9`: `RAD.bugsplat.com` (`RegisterGlobalCrashHandler` `0x108f528` (disasm); `ProcessDumpFiles` `0x108de4c` (disasm)), `s3-us-west-2.amazonaws.com` (`CR15NetPackageDownloadCS::Initialize` `0x226bf58` (disasm)), `graph.oculus.com` (`CR15NetGame::Initialize` `0x1386520` (disasm), `CR15NetMatchmakerQueues::Initialize` `0x138812c` (disasm)), `api-<env>.readyatdawn.com` (`0x136c25c` (disasm)). `CreateConnection` sends nothing (`0x1096c08` (disasm) -> `0x1096c78` (disasm)) and callers continue on a zero result, so the refusal is the address, never an error return. All seven libr15 call sites use the one PLT stub (`0x1021280` (disasm), GOT `0x36e8028` (pinned)). Counters `http_create_connection_refused_{rad_bugsplat,s3,graph,api_env}`. A graph or api host redirected to `nevr_http_uri` is not refused; every other URL passes.

PCVR redirects by value for every key (`config.cpp`, `RedirectServiceUrl`; a key list only for the login override). Quest keeps the shared value policy (`nevr_cfg::ResolveRedirect`) and narrows it to the service keys, so a ws:// value under an unrelated key is never rewritten.

The PLT stub `0xf28e40` resolves to `CJson::TString` at `0xfa2e7c`, not `0x10a2e7c`. The `login_host` fallback string at `0x2bae9b8` (`wss://login.readyatdawn.com/rad/rad15_live`) is not patched: the build tuple is appended at run time (`HandleTString`, `src/quest/redirect/tstring_thunks.cpp`, via `Compose` in `src/quest/redirect/login_fallback.h`). The string locations `0x2baeca2` and `0x2baecf7` are unverified and must not be patched. The disassembly's `source: imported` is not evidence; only the ELF's symbol and relocation tables establish a GOT hook.

`libr15.so` and `libpnsrad.so` do not list `libpnsradmatchmaking.so` in `DT_NEEDED`; `CNSLobby::LoadMatchmakingSupport` (`libpnsrad.so` `0x3c096c`) calls `CModuleLoader::Load` at `0x3c0a3c`; `libr15.so` reads the name as `TString("matchmaking_plugin", "pnsradmatchmaking")` (`0x125e8cc`). The constructor cannot assume it is loaded, so its slot is installed after load, through the hook on libr15's `dlopen` slot (`dlopen_hook.cpp`, `post_load.cpp`).

`GotHook` reaches the seam by symbol after the module loads, so `CNSRadMatchmaking::ConnectMatchmaker` (`0x1b2274`, calling convention unknown) is not a hook site. This covers config-string reads; the HTTP connect redirect is the `CreateConnection` thunk (the `HTTP does not go through TString` paragraph of this section). It does not establish every URL source.

## Login interception

`CNSOVRUser::SendLogInRequest(CJson&)` (`libpnsovr.so` `0x1ec584`) tail-calls `CNSUser::SendLogInRequest(CJson&)` through a BIND_NOW `R_AARCH64_JUMP_SLOT` at GOT `0x6dd1b8` (`_ZN10NRadEngine7CNSUser16SendLogInRequestERNS_5CJsonE`), which `GotHook` takes (`src/quest/login/login_hook.cpp`); `x0` is the `CNSOVRUser`, `x1` the unserialized Oculus login CJson. `SNSLogInRequestv2::Send` (`libr15.so` `0x1932a08`, `libpnsovr.so` `0x382c1c`) then writes `SNSLoginId` (16), `SNSUserID` (16) and the compact JSON in one `CTcpBroadcaster::Send`.

Moved: `docs/reference/quest-login-rewrite.md`.

Members replaced from NEVR identity and the shared `LoginProfile`: `accountid`, `access_token`, `nonce`, `displayname`, `bypassauth`, `desiredclientprofileversion`, `hmdserialnumber`, `nevr_identity`, `nevr_social` (the Oculus token and nonce are replaced, not relayed). Never written or invented: `buildversion`, `appid`, `lobbyversion`, `publisher_lock`; the server classifies the client by them (`SessionParameters.IsPCVR()` is `BuildNumber != StandaloneBuildNumber (630783)`; `evr_lobby_joinentrant.go` sets `UseQuestFlags` only when `!IsPCVR()`; `evr_discord_integrator.go` maps `appid` to a platform). The shared builder's `buildversion` 631547 would make a Quest a PCVR client; the Quest sends 630783 itself (`libpnsovr.so` `0x1ed938`-`0x1ed944`). `system_info|*`: the game's measurement; only members it left out are added.

Open: flows reading the global through `CNSOVRSocial` see the NEVR id for the local member and Oculus org ids for remote members; `OfflineID()` keeps the Oculus id while `AccountID()` is the NEVR id (its virtual callers not traced). The lobby path needs the NEVR id; the Oculus-room path was neither shown to break nor to work. The social package owns this.

Moved: `docs/reference/quest-login-prerequisites.md`.

What restarts a login after a failure is not established from the binary: `LogInFailedCB` switches to "login failed" and a new login comes from the UI script (`CR15NetBeginLoginNode` calls `BeginLogIn`); nothing in the stock game re-enters login on its own. In both smoke runs the process stayed alive over a minute after the failure. The login-prompt hook calls the game's own `BeginLogIn` (what RETRY runs) once when the signed-in notice is on screen and the login may proceed, counted as `login_prompt_login_restarted` (#672).

`libpnsovr.so` has no `DT_NEEDED` on `libr15.so` and defines its own `NRadEngine::CJson` (`SetString` `0x35917c`, `SetInt` `0x35bc14`, `SetBoolean` `0x358ccc`, `Clear` `0x358098`, `TString` `0x358bb4`, `Int` `0x359e24`, `Boolean` `0x35a0a8`, `IsObject` `0x359a6c`). The login CJson is built by `libpnsovr.so`, so the rewrite uses those exports from the `libpnsovr.so` handle, never `libr15.so`'s.

## Endpoint and authentication

One EVR frame protocol: Quest and PCVR run the same game networking code and the service selects no Quest variant. Nakama chooses a format per WebSocket session and its EVR branch handles lobby find/create/join and player sessions, so Quest needs no protobuf matchmaking frame and no mixed-format session. A public endpoint URI may name `/nevr`; a password or account JWT is never embedded.

Routes: (a) token-auth account: `/nevr?format=evr` with `Authorization: Bearer <Nakama account JWT>`, no `discordid/password` query; the `/nevr` ingress forwards the bearer, Nakama validates it and links the login XPID; not `/ws`, whose catch-all replaces Authorization with its server key (issue #52). A configure (PC and Quest) refuses to embed a socket URI that is not `wss://<host>/nevr` (`cmake/nevr_builtin_defaults.cmake`, #65 `e727b2eb9`, kept unconditional when #409 `dacede6c9` removed the `NEVR_REQUIRE_BUILTIN_DEFAULTS` switch); a JWT sent to a `/ws` path (a `config.yaml` override) is logged as a warning by both bridges (`IsBearerReplacingPath`) and is neither refused nor redirected. (b) configured legacy account: `/nevr?format=evr&discordid=<percent-encoded>&password=<percent-encoded>` with `Authorization: Bearer <public socket server key>`; `nevr_serverdb_uri::BuildBridgeCredentialUri` percent-encodes; with URL credentials the bridge chooses the server key over a JWT.

The adapter selects the route from the auth material it has and logs only route names. Missing JWT and missing configured credentials are a login failure, never permission to fabricate an identity. `LoginProfile.access_token` is a profile field, not upgrade auth. Credential-bearing query strings stay out of logs.

## Network behavior

1. Config and login sockets route to loopback; the remote target stays the community WebSocket URI, preserving path and query semantics (`service_map.cpp`, `ws_bridge.cpp`); HTTP asset and API requests do not pass through an EVR listener. Config: `SNSConfigRequestv2`/`SNSConfigSuccessv2`; login: `SNSLogInRequestv2` and `SNSLogInSuccess` or failure. 2. One route is used; with neither a valid JWT nor linked credentials client auth stops; `/ws` with a JWT is not a fallback; server auth is unchanged. 3. One login request per login session; only a valid EVR `SNSLogInSuccess` completes it; a failure allows a retry; the Windows dedicated-server fake success is not client auth. 4. The `libpnsradmatchmaking.so` EVR socket attaches to the authenticated remote login session as on Windows, `format=evr` stays on it; the matchmaker redirect needs a verified post-load install before its first dial, on a dynamic local port; no fixed port or Windows string offset. 5. When the remote closes its game sockets close; a new login gets a new session; a matchmaker close does not destroy a live login callback.

The transport is an in-process loopback bridge for the game's EVR sockets. The Windows bridge runs local config/login and matchmaking listeners and maps matchmaking onto the remote login session (Nakama `LobbySession`). The remote WebSocket/TLS library builds and runs under the NDK through the repo's dependency system (vcpkg).

## Binary and hook discovery gate

Pin fixtures to the pinned artifact; a different artifact needs a new identity check. For every interception collect the disassembly decompilation, callers, callees and xrefs, then independently check `readelf -r/-Ws`, section mapping, bytes or disassembly and load bias. Record calling convention, argument ownership, lifetime, call frequency and failure return.

| Control | Proof to seek | If absent |
| --- | --- | --- |
| Config/login URL before dial | Imported URL or connect boundary, or a verified URL builder or config accessor | A validated internal hook; never rewrite unrelated sockets by hostname. |
| Login frame before encryption | Imported send boundary with an identifiable EVR frame, or a verified `CNSUser` send path | A validated internal hook; never assume an Oculus token authenticates with Nakama. |
| Matchmaker endpoint and frame type | Verified matchmaking config reader or URI builder, or an imported connect boundary | A validated internal hook, or a separately byte-validated fixed string with size and xref proof. |
| Social provider and callbacks | Quest provider vtable and runtime object evidence | Social stays disabled; Windows offsets never cross the ISA. |

`GotHook` suits only a module with a named `R_AARCH64_JUMP_SLOT` or `R_AARCH64_GLOB_DAT` relocation, a build-ID-pinned ELF and a confirmed signature; it cannot hook an arbitrary internal function. An internal hook needs a backend that validates the exact prologue, relocates PC-relative instructions, handles branch range, builds an original-call trampoline, restores page permissions and i-cache coherence, and works under Android's security policy. No blind branch at a cached address. A third-party backend comes through the dependency system and is verified on the real binary. A failed install leaves no partial patch. Hook frequency is measured before any blocking call is added.

Moved: `docs/reference/quest-social-provider.md`.

### Options

1. Select pnsrad as primary provider (the PCVR route; string `pnsovr` at libr15 `0x2ba11f7`, or `-noovr`, which selects `pnsdemo`): `Social`, `IAP` and `RichPresence` resolve against a module exporting none of them, so no social object (`CR15NetGame::Initialize` skips social callback registration on null), pnsovr's login, entitlement and `Users` go too, the #221 login rewrite is replaced, and pnsrad's `Friends`/`Party` stay unreachable. Rejected. 2. Rewrite the remote-member id path (`GotRemoteOrgIdCB`): party and room stay in the Oculus platform, the service never sees a party, and NEVR ids for Oculus org ids need a server mapping the client lacks. Rejected. 3. Replace the `CNSOVRSocial` slots in place (76 `R_AARCH64_ABS64` relocations in `.data.rel.ro`, `_ZTVN10NRadEngine12CNSOVRSocialE` at `0x6a1468`): needs a data-slot write primitive `GotHook` lacks, and the Oculus state machine runs against a half-replaced object. Rejected. 4. **Chosen:** hand the game a different `CNSISocial` object by swapping libr15's `CNSProvider::Social` PLT slot.

### The facade

`src/quest/social/` is the Quest counterpart of the PCVR facade; its design is in the facade reference.

Moved: `docs/reference/quest-social-facade.md`.

What differs from the PC, and why: the object is handed over by a GOT hook on libr15's `CNSProvider::Social`, not an `echovr.exe` patch, with a 76-slot AArch64/Itanium vtable; every game call is isolated in a `-fno-exceptions` unit over plain-data plans because the game and the sentinel carry two unwinders; CJson, invite-gate and provider calls use libr15 exports at pinned addresses; the Quest facade has guards the PC lacks (members past the array hidden, refused and unanswered requests rolled back, a bounded event queue), which the PC reaches through #234 and its later fixes. Everything else (party model, roster, names, login profile, wire building) is the same source.

Accepted regressions against native Quest, final: Oculus deep links stop (`FollowDeepLink`, libpnsovr `0x20460c`, is reached only through `CNSOVRSocial::Update`, which the facade replaces; PCVR has no Oculus deep link); Oculus rich presence advertises NEVR party id, size and joinability (`CNSIRichPresence::Set`, libr15 `0x1919000`, reads the facade's `Id` 26, `MemberCount` 27, +0x250, `Joinable` 23; accepted because it is informational on the Oculus side and an Oculus join is not served; zeroing it needs a `RichPresence` hook this package does not install, pending the owner's call); the invitable-users refresh goes away (`RefreshInvitableUsers`, libpnsovr `0x20455c`); Oculus friends, invites and the Oculus party overlay no longer reach the game.

## Integration

`src/quest/integration/` wires the packages into the sentinel: `entry.cpp` calls `RunSentinelConstructor`, which runs `ctor_sequence.cpp` over the real libraries (`production_steps.cpp`); the sequence is policy over an abstract `Steps`, driven with fakes by `src/quest/tests/integration_sequence_test.cpp`.

**Dependencies.** A failed or skipped piece turns off what needs it and nothing else: token auth failing turns off the login prompt, bridge, login hook, social facade and redirect; the bridge failing does the same, because a redirect to a loopback port nobody listens on, or straight at a TLS endpoint the game cannot speak, is worse than the game's own hosts. Refused counters turn off only their own hook. A `std::exception` from a step is a `threw` outcome and the sequence goes on. The constructor never waits on the network or a thread; its only socket is the loopback listener, because the redirect needs its port before the game reads `config_host`.

Moved: `docs/reference/quest-hook-frame-contract.md`.

**Not run on a headset.** Everything here except the sentinel base (loader shim, Breakpad, clock hook) is built and host-tested only: constructor order against the game's first config read, the `dlopen` hook, the login rewrite, token auth, the TLS connection to the service and the social facade.

## Consequences

- Both targets compile the same portable sources; a Quest copy of URL policy, login transformation, EVR framing or session behavior is rejected by test (ADR 0004).

- Each network feature is on when its target and prerequisites resolve; no key switches it (contract 1). #158 (open) tracks the remaining gates: CJson ABI and hook lifecycle, exact artifact identity, the Quest client identity and auth source, a reviewed binary serialization library with a server-parser round trip, an NDK transport dependency with certificate validation, and Bionic behavior. An unresolved fact is never filled from Windows offsets or method names.
