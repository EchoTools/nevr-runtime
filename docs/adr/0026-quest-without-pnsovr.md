---
# atwd read contract
read: whole
read_via: cat docs/adr/0026-quest-without-pnsovr.md
audience: all
areas: [quest-auth-login, social, quest-hooks]
summary: The Quest build is proposed to drop libpnsovr; libr15's provider calls would be answered on its side, on libpnsrad.
---

# ADR 0026: The Quest build never loads libpnsovr; the game runs on the rad provider, as on PC

Status: proposed (#944). Step 1 is built in part, behind `diagnostics.pnsrad_provider` (default off; development builds only, #1220 `b2c2f0d51`): the `Create` rename, the `ProviderID` and `UserProviderID` `OVR` answers, and a `Destroy` hook (section 1); the `CNSUser::LogIn` answer, steps 2 to 4 and the headset run are not built, and the shipped build still loads `libpnsovr.so`. "Prediction" is what the first headset run must show; "What this does not know" lists what no measurement in this tree covers.

## Context

`libpnsovr.so` is the only APK library that calls Meta's platform SDK: `nm -D --undefined-only` counts 170 `ovr_*` imports in it and none in `libr15.so`, `libpnsrad.so` or `libpnsradmatchmaking.so`. The store entitlement check is in it: `RadPluginMain` (0x20671c) calls `ovr_PlatformInitializeAndroid` (0x2067ac), `ovr_Entitlement_GetIsViewerEntitled` (0x206824) and `ovr_GetLoggedInUserID` (0x206828); its `Update` (0x207534) pumps `ovr_PopMessage` (0x20754c, 0x207588) and calls `CSysOS::HardExit` (0x207624).

Everything this tree does on Quest to log in, stand in for missing Oculus answers and replace the social object depends on that library: the login rewrite hooks `CNSUser::SendLogInRequest` inside it (ADR 0003, "Login interception"); the login prerequisites hook its `ovr_*` imports (#1183, `src/quest/login/login_prerequisites*`); the social facade is selected by comparing a vtable pointer with its `CNSOVRSocial` (`src/quest/social/social_install.cpp`); #1154 maps the 79 edits the community patcher makes to it (`tools/quest_patcher_sites.tsv`). Each is a contract with Meta's SDK and a Meta-built binary and can break when either changes.

PC has none of this: `src/runtime/patch/pnsrad_enabler.cpp` rewrites the provider names `pnsovr` and `pnsdemo` to `pnsrad`, so `pnsovr.dll` is never loaded, and repairs what pnsrad does not do for an online login.

## Decision

The Quest build never loads `libpnsovr.so` and stops shipping it. Every place `libr15.so` calls into the provider is answered on libr15's side, through libr15's own GOT slots (`R_AARCH64_JUMP_SLOT`, BIND_NOW, the `GotHook` backend), never by a hook inside a provider library and never by a write to a code page. The provider libr15 loads in pnsovr's place is its own `libpnsrad.so`, already shipped and loaded on every run, which is the PC design. Once nothing loads it, `libpnsovr.so` and Meta's `libovrplatformloader_orig.so` leave the APK (see "Migration").

Addresses are ELF vaddrs in the pinned store build: `libr15.so` build ID `b243509c08ce677aeb95fa348016949b3fc45230` (the disassembly shows libr15 0x100000 higher). Read with `readelf -rW`, `nm -D` and `aarch64-linux-gnu-objdump -d`; PC addresses from the installed `pnsrad.dll` (sha256 `2410095d...`).

Moved: `docs/reference/quest-provider-create.md`.

## 1. The Create hook

libr15's JUMP_SLOT for `CNSProvider::Create` (0x36f01a8; both calls are in `CR15Game::Initialize`) is answered by ours: when the name is `pnsovr` or `pnsdemo` it calls the original with `pnsrad` and a null json, exactly the call libr15 makes for the RAD provider; any other name passes through. The platform handle then holds libpnsrad, as on PC. Either call order ends the same: the first loads libpnsrad and runs its `RadPlugin*` entries once; the second finds the module (`CSysModule::FindModule`, 0x2819d74), returns 0 and runs no `RadPlugin*` entry, so both handles name one module. At shutdown `CR15Game::ShutdownEngine` destroys three handles, two of them libpnsrad, so the `Destroy` slot is answered as well (#1220). `InitGlobals` runs once per `Create`, twice in all, as on PC (`echovr.exe` `CNSProvider::Create` 0x140606690, loader 0x14105ab40 skips `RadPlugin*` on a `GetModuleHandleA` hit). `dlopen("libpnsovr.so")` is never called, so `RadPluginMain` (SDK init, entitlement check) and `Update`'s `HardExit` never run.

Rejected: refusing or redirecting `dlopen`. A refused load makes `Create` fail and zero the handle, so every platform call becomes an error path no run exercises; a redirected one gives libpnsrad's entries the pnsovr json. The `Create` slot hands libr15 the state the PC game is in.

Moved: `docs/reference/quest-provider-slots.md`.

## 2. Null provider objects

Per the slot table, the answers after the change are libpnsrad's, ours (`Social` facade, `OVR` provider id, `LogIn`) or null (`IAP`, `RichPresence`, as on PC). The four `Initialize` calls null-check the result at the call site on both games (Quest +0x64770 `Users`, +0x647b8 `IAP`, +0x647c0 `RichPresence`, +0x647c8 `Social`; PC `CR15NetGame::Initialize` 0x140173820 at 0x140173a06, 0x140173f00, 0x140174070, 0x1401740b1). About 12 later PC consumers were sampled and all null-check; about 150 were not read.

## 3. The rad provider carries the game, as on PC

`libpnsrad.so` exports `Users`, `Friends`, `Party`, `Activities`, `AllowGuests`, `ProviderID`, `UserProviderID`, `Mic*` and `Voip*`, and not `IAP`, `RichPresence`, `Social` or `CheckEntitlement`. PC `pnsrad.dll` has the same gaps. Each change PC makes to run on it is answered on Quest from libr15's side (table of changes: `docs/reference/quest-pnsrad-port-changes.md`).

Moved: `docs/reference/quest-pnsrad-port-changes.md`.

The rad login gate: `CNSRADUser::LogInInternal` (libpnsrad 0x1fd8ac) calls `CSysNet::HasInternet`; nonzero fails the login with 400 "Bad log in request: Unsupported provider" (0x1fd8bc-0x1fd8d0, string 0x61f93d); zero calls `CTcpBroadcaster::RequireConnection`. libr15's `HasInternet` (0xf989fc) asks Android's connectivity service, so it is nonzero on an online headset. PC's twin is the same: `pnsrad.dll` 0x180085b40 calls 0x1800a00e0 (Network List Manager `GetConnectivity`, nonzero on bit 0x40, IPv4 internet) and fails with the same string (0x180222ea8) — the `jne` PC NOPs.

Nothing in rad sends a login: `CNSRADUser`'s vtable (address point 0x6f1e10) has slot 0 `LogInInternal`, slot 1 `CNSUser::SendLogInRequest` (0x3ca208), slot 3 `CNSUser::UpdateInternal` (0x3ca6f4, a bare `ret`); libpnsrad never calls `SendLogInRequest`. Past the gate rad only opens the connection. On PC the bridge supplies the `LoginRequest` (N91); on Quest today pnsovr's `CNSOVRUser` sends it from its own `UpdateInternal` (ADR 0003, "Login interception").

The Quest answer: libr15's `CR15NetGame::LogIn` (0x125ea7c) builds the login json and calls `CNSUser::LogIn` through JUMP_SLOT 0x36ca730 (one call, 0x125ebb4). The slot binds at libr15 load, before any provider exists, to libr15's own copy (0x19349a0). Ours takes it: it sets the user's identity (`[+0x88]` NEVR account id, `[+0x90]` platform 4, `OVR_ORG`), adds the login members pnsovr used to add, sets flag 0x2 as `LogIn` does, and calls libr15's `CNSUser::SendLogInRequest` (0x1932838) on the open login connection. The internet gate is never reached, so nothing inside libpnsrad is written. Members come from the shared `LoginProfile` builder into a fresh json; `buildversion` stays 630783 (the server reads it to classify the client as Quest); `appid` is captured by the `Create` hook before it drops that json. Per-member table: `docs/reference/quest-login-json.md`.

Moved: `docs/reference/quest-login-json.md`.

## 4. The ovr_* imports

The APK's `classes.dex` loads only `r15` and `vrapi` and has no `com/oculus/platform` class, so the Java side does not use the platform SDK. After the change nothing imports an `ovr_*` symbol, so `libovrplatformloader_orig.so` is needed by nothing and leaves the APK with libpnsovr. The sentinel keeps the `libovrplatformloader.so` name, which libr15 still lists as `DT_NEEDED`. `libvrapi.so` is Meta's VR runtime, not the platform SDK, and stays.

## Migration

Each step is its own PR, tests first; the build stays shippable after each.

1. The libr15 answers, behind the Create hook (#1220): `CNSProvider::Create` (rename), `CNSProvider::Destroy` (a handle already destroyed is only closed; two handles now hold libpnsrad and a second `RadPluginShutdown` faults in `VoipShutdown`, #1220), `ProviderID` and `UserProviderID` (`OVR`), `CNSUser::LogIn` (our login; not built). Tests: pinned-slot tests in `got_pinned_test.cpp` for the four slots; unit tests of the name rule (`pnsovr`, `pnsdemo` renamed; `pnsrad` and others untouched; null json); a login test that parses the json the builder makes and checks every member in `docs/reference/quest-login-json.md`; a mutant per changed line.

2. The facade selects on a null `Social()` (#1221), as the PC facade does, instead of pnsovr's vtable pointer (`SelectSocialObject`, `social_install.cpp`, today selects only an object whose vtable is `CNSOVRSocial`'s). `SetPnsovrBias` lets the facade's `Initialize` read pnsovr's provider word (`kPnsovrProviderSymbolVaddr`); that word becomes the `OVR` symbol the `ProviderID` slot answers. The RichPresence trace (#393) and the presence names built on it (#1185) lose pnsovr's object; that PR decides the replacement from what `SyncRichPresence` does with a null object.

Moved: `docs/runbooks/quest-pnsovr-retirement.md`.

3. Retire what lived on pnsovr (#1222), in the same PR as the headset run that shows step 1 logging in (list: `docs/runbooks/quest-pnsovr-retirement.md`). In `tools/quest_patcher_sites.tsv` all 79 rows (8 from `libpnsovr.so.yaml`, 71 from `license_patch.yaml`) are covered by "not loaded (ADR 0026)"; the checker accepts that cover only while the repack recipe ships no `libpnsovr.so`.

4. Stop shipping (#1223) `libpnsovr.so` and `libovrplatformloader_orig.so`: the repack recipe drops both, the sentinel's added `DT_NEEDED` goes, and `tools/cmd/quest-repack-libs` and its tests follow.

## Prediction

On a headset, a build with steps 1 and 2, from cleared data (`pns_provider_create` and the `original` field are added by this design; names are proposals until the PR that adds them):

- one `pns_provider_create` line per platform `Create`, with `"asked":"pnsovr"`, `"loaded":"pnsrad"`, `"handle_nonzero":1`, and one with `"asked":"pnsrad"` passed through;
- no `libpnsovr_loaded` line, and no line from the login prerequisites or the libpnsovr login hook;
- no `Bad log in request: Unsupported provider` in the game's log;
- one `quest_login_send` line from the new path, then the game's own `NetGame switching state (from logging in, to logged in)`;
- `social_install` selected with `"original":"null"`;
- voice: `CR15NetVoipBroadcasterCS` records through libpnsrad (`MicCreate` succeeds; a listener hears the player).

A login that fails at `LogInSuccessCB` or in `LoginIdResponseCB` (the two checks PC NOPs) falsifies the claim that setting the identity first makes them pass; the next step is reading those two functions in libr15, not trying a variant.

## What this does not know

- The about 150 consumers of the `Users`, `IAP`, `RichPresence` and `Social` pointers that were not read; PC runs with the last three null, whether a Quest-only consumer dereferences one unchecked is not shown.
- What libpnsrad's `InitGlobals` does when it runs a second time on Quest (PC does this every run).
- Whether the server accepts a login without the Oculus `nonce` proof (the NEVR identity already replaces it on both platforms, ADR 0003); the headset run confirms it.
- The OpenSL ES microphone on a current Horizon OS: the game requests the permission it needs (#947); whether recording works is the voice check above.
- What libr15 does with its `graph.oculus.com` HTTP connection (opened before it asks for `IAP`) when `IAP` is null; nothing found sends on it.
- What `SyncRichPresence` (libr15 0x1260424) shows under a player's name when `RichPresence` is null (null on every PC run).

## Consequences

The login is built by our code on both platforms. Quest gives up Meta's microphone for the game's own OpenSL ES one; anything else the Oculus platform gave that NEVR does not (Oculus friends and rooms, Oculus presence) was already replaced by the facade.
