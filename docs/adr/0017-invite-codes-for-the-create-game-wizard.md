---
# atwd read contract
read: whole
read_via: cat docs/adr/0017-invite-codes-for-the-create-game-wizard.md
audience: all
areas: [social]
summary: The game service is proposed to issue and resolve invite codes; a runtime hook would carry the wizard's clicks and join.
---

# ADR 0017: invite codes for the CREATE GAME / JOIN VIA CODE wizard are issued by the game service and carried by a runtime hook

Status: proposed (#906). Decision D1's length N is not settled by this record.

The key words "MUST", "MUST NOT", "SHOULD", "MAY" are used as in `AGENTS.md`.

## Context

The final game builds contain a wizard that no service backs: main-menu cards CREATE GAME and JOIN VIA CODE, then `mnu_master` pages 34 to 41 (code entry, link, experience, arena mode, combat mode, map, settings, share). Facts below are from the disassembly (grades per `docs/standards/verification.md`).

- The game sends nothing a service can answer: a page script logs one click metric per button (panel type `deep_linking` `0x75705bbdb2a10bd7`; events `create_invite`, `join_via_code`; strings `game_type`, `Password`, `Server_region`, `Expires_after`, `join_code`) and holds no URL, route or message name. It reaches the service as `SNSRemoteLogSetv3` (`echovr.exe` `0x140113960`) only when remote logging is on. STATIC (disassembly of all 1,041 binaries of project `echovr`).

- It expects nothing back: the code, expiry and link texts are actors the stock scripts never fill, so the process must write them (`CCanvasUICS::SetText`). UNVERIFIED.

- A join must start in the client: `CR15NetClientLobby::LobbySessionSuccessCB` (`echovr.exe` `0x14017db90`) returns unless the lobby state is 4, 5 or 6, so a `LobbySessionSuccess` pushed at the main menu is dropped (VERIFIED). A client starts a join by the `-lobbyid` block staged in `CR15Game` and read by `BeginMultiplayer` (bound as `BeginMultiplayerLobby`, base+`0xFDDD0`), or by `CR15NetClientLobby::Join(gametype, lobby, team)` (`echovr.exe` `0x140178700`, Quest `0x13462a8`).

- Nakama allocates private games (`LobbyGameServerAllocate` with `MatchSettings`) and joins by match id (`lobbyJoin`, which re-checks the guild via `lobbyAuthorize`), through a permissioned RPC table (`evr_runtime_rpc_registration.go`) and system-owned storage collections. Nothing issues, stores or resolves an invite code.

## Decision

### 1. The service issues the codes

Nakama issues, stores, resolves and revokes the codes, as RPCs and storage in its own idiom. The runtime never issues a code and never builds a route shaped after the wizard.

| RPC | Request | Answer |
| --- | --- | --- |
| `invite/create` | experience, mode, map, region, requested expiry in seconds | code, expiry time, match id |
| `invite/resolve` | code | match id, mode, level; or a refusal |
| `invite/revoke` | code | ok |

A refusal is a nakama RPC error whose message is one stable token: `invalid` (no such code), `expired`, `closed` (revoked, or its match ended), `denied` (guild check, D2), `limit` (D1), `rate` (too many attempts) or `unavailable` (no server available to the player). `map` is a level name string (a number is refused as `invalid`), named by the runtime from the chosen card through the generated symbol cache (`symcache_data.cpp`).

A card with no level, or a level the cache cannot name, is refused with `no_level` and nothing is sent; a mode with no map page sends an empty `map`. `region` is empty: the review page's `Server_region` is display text and no generic region code exists, so the service picks a server by the player's stored pings (#1192 makes the row a list of codes the service offers). The runtime logs only the token of an answer (`docs/standards/logging.md` Rule 4).

- Storage: one object per code in a system-owned collection; key = the code, value = match id, owner user id, group id, expiry, revoked flag. A code is an alias, not derived from the match id: the match id is a 36-character UUID and the entry field is bounded.
- Lifetime: until expiry, owner revoke, or match end, whichever is first. A dead code answers `closed` or `expired`, never `invalid`.
- `invite/create` allocates through the Discord create path and marks the match private (no matchmaker backfill).
- `invite/resolve` is rate limited per user and per source address; a miss costs more than a hit.

#### Decisions (service)

- D1. Code format and lifetime.
  - Alphabet: `A`-`Z` and `2`-`9` without `0 O 1 I L`: 31 symbols (read aloud, typed on a controller). The runtime upper-cases and strips spaces and hyphens before checking it.
  - Length: N, the length the wizard's entry field holds, pending a headset/PC measurement. Not invented.

Moved: `docs/audits/2026-11-26-invite-code-field-length.md`.

  - The field's values (`entry_max_length`, `entry_min_length`) are level-resource data, unreachable by code search (UNVERIFIED). The text container is a 64-byte string copied up to 63 characters (STATIC), so 63 bounds the length. N is measured from the level resource of an install copy or by typing a long code on a running client; the service's length is then set to N, and the client enforces only the alphabet and 63.

  - Expiry: 24 hours by default, 7 days at most. Live codes: at most 5 per user; the sixth `invite/create` answers `limit`.

- D2. A code never bypasses the guild check: after `invite/resolve` the join runs `lobbyAuthorize` as for any join by id, and a player outside the lobby's guild is refused (`denied`).
- D3. No passwords in the first release: the runtime neither reads nor forwards the password field. If added, the create metric MUST be checked for the field first, because nakama journals remote logs.

### 2. A runtime hook carries the wizard to the service

Only the runtime can see the click, write the text and start the join, so the client half is runtime code (`src/runtime/patch/`), not a service configuration and not a plugin detour (#896: no plugin installs a detour of its own).

- Two observation points, each a detour recorded by HookGuard through `PatchDetour`, prologue-validated before it is written, forwarding every call unchanged with no wait and no network call on the game's thread:

  - the remote-log submit (`echovr.exe` `0x140113960`) for the create and join metrics: create holds `Server_region` and `Expires_after` (text such as `3 HOURS`, `30 MINUTES`, `1 DAY`), join holds `join_code` (`<invalid>` when invalid). UNVERIFIED until a capture. One caller (`CR15NetJsonLog::WriteLog`), so per metric event, not per frame (STATIC); the rate under play is measured before the hook ships.

  - the component-event send (`echovr.exe` `0x14050fb60`, `CncaGameSpace::SendComponentEvent`) for the card choices (experience, mode, map) that the metric does not carry reliably. It has many callers, so the hook first rejects every event that is not a card or button event on one of the wizard's eight page owners (the six wizard event symbols), then resolves the sender to an actor name through checked reads (`patch/invite_choices.h`, `patch/invite_choice_hook.cpp`). Its call rate is measured before the hook ships.

- The hook queues a request; a worker thread posts the RPC with the runtime's token and libcurl; the answer is applied from the per-frame dispatcher (N86) on the game-loop thread, so the worker touches no game memory (`nevr_invite_apply::OnFrame` posts the texts to the UI text writer, #896).

- Join on a resolved code: only from the main menu (net game state `LoggedIn`, 3): the dispatcher stages the `-lobbyid` block and runs `BeginMultiplayerLobby` once on the game-loop thread; any other state logs `join not started reason=not_at_menu` (#1401, bacad05ea). A join from a lobby or match through `CR15NetClientLobby::Join` is not built. The join checks the `QueueGameThreadCall` and `BeginMultiplayerLobby` prologues on every offer (`src/runtime/patch/invite_join.h`, `Offer`), not at boot; on a mismatch it logs `join not started reason=prologue` and joins nothing. The two observers install first and then the service starts; when either observer refuses its prologue the service stays off and logs `feature off reason=hook_prologue_mismatch` at Warning, and each request is refused with a line (#1414, fb267dc2b). Client only: nothing is installed on a dedicated server (`-server`).

- Config: `network.invite_codes` in `config.yaml` (N133) is on by default for a client: absent or empty is on; `false`, `off`, `no`, `0` turn it off; `true`, `on`, `yes`, `1` (any letter case) are on; any other value, a list or a map included, is off with a warning (`src/runtime/patch/invite_config.h`, `ParseSwitch`). A key the runtime does not read (misspelling, or a `config.yaml` it rejects) is as if absent, so on. The startup line says `source=default` or `source=config`. No environment variable, no hard-coded host.

Rejected:

- Service only, no hook: it cannot write the code into the client or start a join (a pushed `LobbySessionSuccess` is dropped at the main menu).
- Code = match id: does not fit the entry field.
- Codes over the game's websocket: needs a new message symbol on both sides for what the RPC table already does.
- Out-of-band delivery (a Discord message): moves the experience out of the game; available as a fallback, not in the first release.

#### Decision (client): the package ships the main-menu cards (D4)

D4. The runtime package ships the CREATE GAME and JOIN VIA CODE cards on the main menu; without them the stock menu has no way into the wizard. It is data, so reversible.

The page is served through `RegisterResourceTransform` (`src/runtime/patch/resource_override.cpp`, `src/runtime/patch/menu_cards.cpp`; 9f1b73f9a): a function handed the buffer the loader delivered, which returns the patched copy for every load, keyed by type symbol `0x75e5993f80940cd0` (`CR15UIPage2CR`) and name symbol `0xac360e41e4ede056`, in the resource-load callback, without writing into the install. `RegisterResourceOverride` / `RegisterResourceOverrideFromFile` (whole-resource replacement) are not used for the cards.

The package never carries Ready At Dawn's data: it carries the card elements as our own data (element records and pins), never the stock page or one derived from it. The pins make the cards build-specific: on any other build the cards are off and the log says why. The page is built on the player's machine from the player's own install:

- In memory, at runtime (the way): when the callback delivers the stock page, the runtime checks its sha256 against the pin, inserts the two card elements into a copy and serves the copy. Nothing is written to the install or stored.
- A file derived from the install, only if in-memory cannot work on the build we ship: a build step reads the player's install and serves a patched page written outside it. The change that takes it records why in this record. It still ships no stock bytes.

Unverified, measured before the cards are built: that the callback offers the whole original page (size, final bytes), that a served replacement is applied on the build we ship against, and that the card elements fit a buffer the callback owns. A failure of any is the reason the fallback records.

### 3. Platforms

The service contract is platform-neutral. PC is built first. Quest has the same scripts and the same `Join` body (`libr15.so`, disassembly virtual address `0x13462a8`) and gets its own hook in `src/quest` against the same RPCs. The wizard's texts are written by one writer on both binaries (`patch/ui_text.h`); only the address table and the memory it reads differ (Quest: `quest/invite/ui_text_quest.cpp`).

## Security

Because the feature is on by default on a PC client, even when `config.yaml` is rejected (read as empty), the client sends its signed-in token with each invite RPC to `nevr_http_uri` (fallback: the embedded service address). A plain `http://` address is refused unless its host is loopback. Off: `network.invite_codes: false`, logging `[NEVR.INVITE] feature off reason=turned_off source=config`. Code: `src/runtime/patch/invite_config.h`, `src/runtime/lifecycle/service_config.cpp`, `src/runtime/patch/invite_transport.h`.

## Logging

Every line has the tag `[NEVR.INVITE]` and follows `docs/standards/logging.md` Rules 1, 4, 8, 9 and 10. A code is a bearer secret and a password a credential: a line carries `code_len` and a short fingerprint (`code_fp`), never the text.

The start and off lines say where the switch came from (the other lines are in the code, `src/runtime/patch/invite_service.cpp`):

| Event | Level | Fields |
| --- | --- | --- |
| service on | Info | `source=default\|config`: where the value came from (the default when the key is absent or empty) |
| feature off | Info / Warning | `reason=turned_off` (Info: the key says false), `not_configured` (Info: off with no config behind it), `unrecognised_value`, `hook_prologue_mismatch`, `no_service_address`, `service_address_refused` or `transport_unavailable` (Warning), each with `source=default\|config`; a hook's own `prologue_mismatch` line is separate, without `source=` |

## Not shown

- That the typed code and the create settings are in the metric as sent: no packet has been captured.

- That the runtime's token is accepted by the RPC route as a user session: it authenticates the game connection (`SelectRemoteBearer`); the RPC call with it is not measured.

## Quest observer on MetricLog (#966)

The Quest observer hooks `NRadEngine::NRadGame::NR15Logger::MetricLog(char const*, unsigned long long)` in `libr15.so` through a GOT slot. Addresses are disassembly virtual addresses; pinned = disassembly minus `0x100000` (pins in `src/quest/sentinel/pinned_targets.h`).

Moved: `docs/reference/quest-invite-metriclog-hook.md`.

`x0` is the JSON text, `x1` its length. Why MetricLog and not the submit: `NRadEngine::SNSRemoteLogSetv3::Send` (`libr15.so` `0x130bf00`) copies its argument into a 16-byte field (length capped at `0x10`), so a longer metric does not reach it whole; `MetricLog` gets the whole text and length.

The observer calls the original once, after its own work. The submit is off (`kSubmitEnabled` is `false`): a planned request is logged with `reason=observe_only` and nothing is sent until S3 links the invite service into the Quest hook (`wizard_metric_hook.cpp:28`).

On Quest the observer installs only when `network.invite_codes` (`src/quest/sentinel/quest_config.cpp`) is on; it is off by default and needs login and a service address; otherwise the step is skipped with `reason=feature_off`.

Not shown (Quest observer): that a Quest click reaches `MetricLog` as this JSON with event and panel (no capture exists; tests use the PC's shapes); whether remote logging, when off, returns before `MetricLog` and drops the metric.

Prediction, written before any Quest run: with remote logging on, a click on CREATE GAME or JOIN VIA CODE produces one `invite_click` line from the observer. A click that produces none falsifies `MetricLog` as the hook point; the next candidate is the call chain above `WriteLog`.

## Quest join on a resolved code (#966, slice S4)
The Quest's JOIN VIA CODE ends in the same staged join the PC uses (`src/runtime/patch/invite_join.h`), with libr15's offsets. Glue: `src/quest/invite/join_game_quest.cpp`; host test: `src/quest/tests/invite_join_quest_test.cpp` (`just test-quest-hooks`).

Moved: `docs/reference/quest-invite-join-offsets.md`.

Quest join order (not measured on Quest): `EnableTransitionMenu(game)` then `BeginMultiplayer(game)`, once each, with a 15 s window that refuses a repeat as `busy`. The PC join calls only `EchoVR::BeginMultiplayerLobby(game)` (`src/runtime/patch/invite_join_game.cpp`, `Begin`), so the two joins do not share a menu step. Only `state == 3` (`LoggedIn`, `src/abi/echovr.h:361`) joins; any other state logs `not_at_menu`.

Prediction, written before any headset run: with the feature on and a resolved answer for a match id in progress on the server, the log shows `join started route=stage lobby=<GUID> state_from=3`, then the game's own `[NETGAME]` state change. A join whose state is not 3 logs `join not started reason=not_at_menu`. A stage that does not read back logs `reason=stage_failed` and writes nothing that stays.

Not shown (no headset run): that the Quest's `BeginMultiplayer` joins the match when called this way; that the netgame state at `+0` is 3 at the menu (the value is the PC's enum; Quest uses it via the login-prompt pin `game_layout::kStateOffset`); the `+0x8520` gate semantics beyond the decompile comment (the 281-instruction listing was not re-read); the route check's invalid-id value on Quest (taken as the PC's sixteen zero bytes, not verified in libr15); any run against the production service (U4, the invite RPC with the Quest token).

Not shown: whether the menu event before the begin is what the game does. The reviewed disassembly reading (not re-measured here) finds `EnableTransitionMenu` called by `JoinLobby` (libr15 `0x139682c`) after `Join`, by `SwitchTo` (`0x135b8b4`) right after `FindLobby`, and not by the two `BeginMultiplayer` callers, so the Quest order has no disassembly support yet. The headset run is owed.
