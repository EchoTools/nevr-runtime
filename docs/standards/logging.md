# nEVR Runtime Logging Standards

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

**Required reading** for ANY agent writing, reviewing, or modifying code
that produces log output in the nevr-runtime repository. Read this BEFORE
adding a `Log()` call, BEFORE reviewing a change that touches logging, and
BEFORE tuning the built-in log filter.

---

## The Log Line Knows What It Is

> _The log line knows what it is, because it carries what it isn't: silence._

This document is structured by negation as much as assertion. A log line
that is missing its identifier is not a log line — it is noise. A
subsystem that produces no log lines is not healthy — it is silently
broken. The "Never" and "Hard Stops" clauses are load-bearing: they are
how an agent triangulates a correct log line.

### This IS

- A binding ruleset for every `Log()` call in `src/` and `sdk/`, and in
  any future component that links `libnevr_core.a`.
- A review gate: a log line that departs from a "Hard Stops" row is a written debt row made in the same turn, not a block
  (`docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md`, rule 5); a departure with no row is rejected in review.
- A definition of what constitutes noise and what a log line
  SHALL carry to be actionable.
- The single authority on log level usage in this project. If you are
  unsure whether something is INFO or DEBUG, the answer is here.

### This is NOT

- A tutorial on the `Log()` function signature. That is in
  `src/core/logging.h` and `AGENTS.md`. This document defines WHAT
  a record carries (its tag, event, fields and message), not how to call
  the function. The record's shape and the structured call are ADR 0027
  (`docs/adr/0027-structured-logging.md`).
- A style preference. A "Hard Stops" departure is written debt, not an exception made silently (ADR 0051 rule 5); the rows are the
  mechanical difference between a log that diagnoses a problem and one
  that wastes the operator's time.
- Optional for "debug prints" or "temporary" log lines. Every log line
  in every `.cpp` and `.h` file is in scope. If it ships, it must meet
  the standard.

### You SHALL

- You **SHALL** use `Log()` as the single entry point. Its structured form,
  `Log(level, tag, event, {fields})`, is specified by ADR 0027 and is not built yet; until it
  is, and for a call site the migration has not reached, the entry point is the printf form
  `Log(EchoVR::LogLevel::level, "format", ...)`. No `printf`, no `fprintf`, no `cerr`, no
  `OutputDebugString`, no `std::cout`. See `src/core/logging.h` and the C++ Mingw Addendum in `AGENTS.md`.
  A plugin is a separate DLL and cannot call `Log()`; its single entry point is the host's
  log function in its context, reached through `plugin_logger.h` (Rule 15).
- You **SHALL** include a subsystem tag on EVERY log line. The tag identifies which
  nEVR component produced the line. See the Subsystem Tags table below.
- You **SHALL** log the outcome. A log line that says "connecting" without a
  corresponding "connected" or "connection failed" is incomplete.
- You **SHALL** log the relevant identifier. Connection index, session ID, XPID
  string, server ID, or request ID — there is always one identifier
  that the operator needs to trace the event through the system.
- You **SHALL** use the correct log level per the Level Guidelines below. When in
  doubt, go one level higher (DEBUG -> INFO, INFO -> WARNING) — a
  too-verbose log can be filtered; a missing log cannot be recovered.
- You **SHALL** log identity at login. Every login/acquisition path SHALL include the
  full platform-identity string (XPID) as a structured field (see Rule 2).

### You SHALL NOT

- You **SHALL NOT** log a bare free-text message with no subsystem tag and no identifier.
  `Log(Info, "Connected")` is not a log line — it is a riddle.
- You **SHALL NOT** log at INFO level inside a hot path (per-frame, per-tick,
  per-connection). Use DEBUG for the narrative detail; emit one INFO
  summary line instead (Rule 12).
- You **SHALL NOT** log a state transition without also logging the state it transitioned
  FROM and TO. "State changed" without the old and new states is
  useless.
- You **SHALL NOT** log an error without the error code. `"Failed to connect"` without
  the `WSAGetLastError` or HRESULT is not actionable.
- You **SHALL NOT** suppress a hook installation failure silently. Hook failures are
  WARNING-level events with the target address, expected prologue, and
  actual bytes (see Rule 5).
- You **SHALL NOT** log raw binary data, hex dumps, or pointer values at INFO level.
  These are DEBUG-level diagnostics and SHALL be gated by a verbosity
  flag or compile-time guard.
- You **SHALL NOT** use `Log(Debug, ...)` for anything you expect an operator to need
  during a production incident. DEBUG is off by default in production
  builds. If an operator needs it, it is INFO.
- You **SHALL NOT** leave a `// TODO: add logging` comment without a N-ledger
  entry. A TODO without a ticket is a wish.

---

## Subsystem Tags

Every record carries a tag identifying the emitting component: the value
of its `tag` key, written without brackets (`NEVR.WS`), and shown in
brackets at the start of its console line and of a printf call's text.
Tags are hierarchical: `[NEVR.COMPONENT]` for nEVR-authored
code, `[COMPONENT]` (no NEVR prefix) for third-party or game-native
subsystems that nEVR annotates. ADR 0027's `Tag` enum is this table, row
for row.

| Tag                   | Component                                     |
| --------------------- | --------------------------------------------- |
| `[NEVR.WS]`           | ws-bridge (WebSocket proxy, login injection); the session router's lines on PC and Quest; one Info `service frames conn=<n> role=<config\|login\|matchmaker> format=<evr\|unknown>` line per service connection at its first frame (`compat/service_frames.h`, #568): `evr` when the frame starts with the EVR marker, `unknown` otherwise (the bridge does not decode a protobuf Envelope, so it never says `protobuf`); written once per connection by the PC bridge's own path and by the router, never per frame. A matchmaker that shares the login session's remote writes none (the login connection's line covers that remote). On the router the `conn` and `role` are those of the connection that owns the remote (the session remote reports conn=0 role=config), and the router's record carries no `[NEVR.WS]` tag of its own on Quest (bare `service frames ...`; on PC the bridge's log hook adds it) |
| `[NEVR.SERVERDB]`     | The game server's ServerDB socket (`server/websocket_client.cpp`: the connection with its URI diagnostics, the disconnect, the Bearer-auth note at Debug) and the registration answer's lines (`server/registration_answer.h`: a registration refused by ServerDB, a ServerDB error or a close before the answer, each with its code and `reconnect_count`) |
| `[NEVR.GAMESERVER]`   | GameServerLib (lobby registration, sessions); the join hold (`server/join_hold.h`, #1737): `join hold on timeout_ms=.. settle_ms=200 hooks=2` or `join hold off reason=<client\|absent\|config_0\|config_invalid>` once at boot, a Warning `join hold not armed name=.. reason=<prologue_mismatch\|detour_failed> expected=.. actual=..` per hook that did not install, `join hold held accept` / `level set enabled` / `released accept reason=<settled\|timeout>` per event (counts and session id only), a Warning `join hold cleared dropped=<n> cause=..` when held accepts are dropped, a Warning `join hold dropped accept count=<n> after_ms=<n> reason=<settled\|timeout> session=<id>` when a due accept had no broadcaster or send function to go to (not delivered), an Info `join hold hook removed name=.. va=.. status=..` or a Warning `join hold hook NOT removed name=.. va=.. status=..` (the detour stays installed and passes every call through) when a failed second detour removes the first, and Debug `join hold load begin\|end pending=<n>`; the server's session-start hold for its content (`server/session_demand.h`, #2242): `session demand started` (Info, with `session`, `level`, `game_type` and `max_wait_ms`), `session demand released` (Info, with `after_ms` and `held_accepts`), `session demand failed` (Warning, with `reason` and `dropped_accepts`; the session ends and the server stays up), `session demand skipped` (Warning, `reason=unreadable_frame`), `session demand replaced` (Warning, with `session` (the held one), `by` (the new start's session) and `dropped_accepts`, when a second start arrives while one is held: the held start is never forwarded and its accepts are dropped) and `session demand dropped` (Warning, with `session`, `ticket`, `cause` and `dropped_accepts`, when the held session's own end drops its held start, which is then never forwarded; another session's end drops nothing) |
| `[NEVR.PATCH]`        | gamepatches (boot hooks, config, CLI, mode); a measurement build's first lines carry `variant=script-hook-calls (a measurement build: never a release)` at Info (ADR 0037 rule 4, ADR 0040), written by no other build |
| `[NEVR.BOOT]`         | Runtime bootstrap; the load timing records (`runtime/hook/load_timing_rules.h`, `docs/reference/load_timing.md`): `level_load` (`level`, `level_hash`, `ms`, `start_ts_ms`, `first_load`) once per level load, `boot_timing` (`engine_ready_ms`, `logged_in_ms`, -1 for a mark that never happened) once per process, `load timing armed` (Info, once: the hook is installed), `load timing hook not installed` (Info, once, `reason=join_hold_hooks_load_level`: the join hold's detour at that address times each load) and `load timing not armed` (Warning; `name`, `va`, `reason`, `expected`, `actual`) when the hook did not install. A field the clock could not measure is `-1`, never `0`. The Quest runtime library's initialize (`src/quest/runtime/runtime_entry.cpp`) writes `runtime_initialize` at Info, once per call, with `identity` (the runtime's `NEVR-BUILD` literal), `variant` and `kind`; a call it refuses writes an Error `runtime_initialize_refused` with `reason` (`host_context`, with the `status` name, or `variant_out_of_range`, with `variant` and `last_variant`) and a `consequence` naming that the sequence did not run |
| `[NEVR.HEADLESS]`     | Headless graphics stub, render-skip patches   |
| `[NEVR.MODULE]`       | Module registry and static modules            |
| `[NEVR.PLUGIN]`       | Plugin loader (discovery, lifecycle) and the lines plugins log through the host (`plugin=<id>`, Rule 15); one Warning `plugin_load plugin=<name> entry=<config entry name> file=<file> outcome=refused reason=<built_in\|blocked\|superseded> [replaced_by=<combat.* keys>] required=<bool>` per config entry that names a DLL the runtime refuses by name, matched after the OS's own name rules (trailing dots and spaces dropped, `.dll` appended to a name with no extension): the external EchoCombat DLLs `DroneFix.dll`, `PowerBoost.dll`, `VeilNet.dll` with `reason=built_in`; `NvrAssetPatches.dll`, `NvrXmlHttpFix.dll`, `NvrGpuRating.dll` with `reason=blocked` (refused until integrated), no `replaced_by`; `EchoCombatContent.dll` and `NvrContentOverlay.dll` with `reason=superseded` (built-in content pack and cargo labels replace them), no `replaced_by`; and `log_filter.dll` / `log-filter.dll` (N89, `reason=superseded`: built-in code replaces them), whose record keeps its older form `SKIPPED <file> - superseded by the built-in log filter. ...`; one table in `ext/builtin_plugin_table.h`; written at Warning before `LoadLibrary` and never fatal, even for a required entry; the login's plugin report carries the reason (`built_in: replaced by <keys>`, `blocked` or `superseded by the built-in log filter`) as that entry's `error`; the plugin API v10 broadcast calls (`ext/plugin_broadcast.cpp`, `docs/reference/plugin-broadcast.md`): one Info `plugin=<id> broadcast listen type=0x<hex16> result=<ok\|empty_owner\|zero_type\|null_handler\|reserved_type\|duplicate_type>` per `broadcast_listen` call (a plugin registers a bounded set at its init, and a final result is not retried), one Info `plugin=<id> broadcast listeners removed count=<n>` each time a plugin's handlers are removed (before its shutdown at unload, and after a failed init; `count=0` says it ran), and one Warning `plugin=<id> broadcast <listen\|send\|authority_peer\|remove_listeners> threw reason=exception result=<n>` when a call caught a standard exception and answered `result` instead (`plugin=unknown` for `authority_peer`, which has no id; the exception's text is never logged, Rule 4); a message body is never logged, and the send path's own records are `[NEVR.PEER]` |
| `[NEVR.TELEMETRY]`    | Telemetry streamer (WebSocket, snapshots)     |
| `[NEVR.XPID]`         | Platform-identity patches (DSC provider)      |
| `[NEVR.CONFIG]`       | Config loading, service redirects; on Quest the sentinel's `http_connect` record, one per `CSysHttp::CreateConnection` the game makes (`quest/redirect/connect_log.h`, nevr-runtime#408): `seq`, `game_host` and `used_host` (host and port only, never a path, query or userinfo), `class` (`api_base`, `api_environment`, `oculus_graph`, `rad_bugsplat`, `amazon_s3`, `readyatdawn_other`, `external`), `decision` (`redirected`, `pass_through`, `refused`, `null_url`), the original's `result` and `host_truncated`, at Info; a burst past the 32-slot ring is one `http_connect_dropped` Warning with the running `total` and a `consequence` |
| `[NEVR.STOP]`         | A command line the run is refused for: the stop line (JSON), exit code 64 |
| `[NEVR.CRASH]`        | Crash recovery, dump, longjmp, and the readable crash report: one `crash: <signal> <module>+<offset> <symbol> report=<path>` line per report (`docs/reference/crash-report.md`) |
| `[NEVR.AUTH]`         | Token acquisition, device-code flow, refresh  |
| `[NEVR.CDN]`          | The CDN on the PC (`src/cdn`, `env_windows.cpp`): one `<event> key=value ...` line per CDN record (`cdn_start`, `cdn_manifest`, `cdn_plan`, `cdn_blob`, `cdn_mounted`, `cdn_done`, ...), the same records the Quest writes through the sentinel log. `cdn_plan` carries `empty_records` per label: the label's records of 0 bytes that name this platform (`PlanLabel` in `src/cdn/cdn_plan.h`). `cdn_mount` is a Warning in two cases. The script gate (`src/cdn/cdn_script_gate.h`, `GatedPolicy` in `src/cdn/cdn_run.cpp`) writes `label=<label> result=refused reason=<script_undelivered\|script_shadowed\|<the registrar's reason>> scripts=<hash16,...> source=<boot\|fetch> consequence=...` once per label it turns off at a mount: a record of the script type (an entry or a record of 0 bytes, whatever its size) names a script that is neither a file under `scripts\` nor one the registrar holds for that label (`script_undelivered`); `script_shadowed` adds `path=` (a file already on disk under a name the label's own `scripts` list names); a registrar refusal carries its own reason and, for `pack_hash`, `pack=<id>`; a label the player turned off writes none. `Mount` (`src/cdn/cdn_store.cpp`) writes `result=refused reason=no_chunk label=<label> empty_records=<n>` once per label whose records of 0 bytes have no mounted object to name a chunk through. `cdn_scripts_gate result=off reason=no_script_dir source=<boot\|fetch>` is an Info line, once for each mount half that ran, when the run has no script folder (the Quest's), so no label is gated. The registrar (`src/cdn/cdn_scripts.h`, `src/runtime/content/cdn_scripts_install.cpp`) writes one `cdn_scripts label=<l> result=<served\|refused> scripts=<n> reason=<ok\|token> consequence="..."` for each label of a manifest that lists scripts for the platform, once per label at each mount (boot and fetch): Info when served, Warning when refused, with `pack=<id>` when the content pack holds the hash (`reason=pack_hash`). Under `-require-signed-plugins` every copy of a label is refused `reason=signed_only` while the manifest is not verified (`ManifestVerified`, KNOWN-WRONG #2787), and that Warning's consequence names the cause and the action. A top-level record refused for having no single label is a `cdn_refused` Warning with `rule=unscoped_empty` (`ReportRefusals` in `src/cdn/cdn_run.cpp`). A manifest `scripts` entry that breaks a rule (`ParseManifest`, `src/cdn/cdn_manifest.cpp`) is a Warning `cdn_refused source=<boot\|fetch> label=<label> index=<n> name=<0x..> rule=<rekey_edits\|image_entry\|stock_hash\|bad_script\|duplicate>` with the consequence "this label is not mounted; its levels run on the game's own data": the label's entries, records of 0 bytes and scripts are all left out, one line per offending entry (`ReportRefusals` in `src/cdn/cdn_run.cpp`; past the single-line cap, one counted line per rule). The default manifest is `v2/manifest.json.zst`; when the CDN answers HTTP 404 for it, `FetchManifestOrLegacy` (`src/cdn/cdn_run.cpp`) writes one Info `cdn_manifest result=fallback from=v2 to=v1 status=404` with the consequence "labels with scripts are not offered; v1's labels mount as before", and the run reads `v1/manifest.json.zst`; any other answer (5xx, a timeout) is the ordinary `cdn_manifest result=failed` and no fallback, and a config that names its own manifest never falls back. No fetch probes the CDN before it fetches: each one (a session's demand, `ResolveDemand` in `src/cdn/cdn_demand.cpp`; the boot fetch, the background fetch and the worker's run, `FetchAndMount` in `src/cdn/cdn_run.cpp`) asks its manifest key once, and a 404 on the default key asks the legacy key once more inside the same fetch. The 404 writes no failed record: the `cdn_manifest result=fallback` record (Info, `status=404`) carries its `ms`. The `cdn_manifest result=loaded` record carries `ms`, the wait of its request. Every failed, refused or cancelled manifest request writes `cdn_manifest` with its `ms`. A dedicated server's boot half (`ServerBoot`, `src/cdn/cdn_run.cpp`, PLAN-v7 5.4 "Server") writes one `cdn_start role=server fetch_ms=<n> result=<ok|deadline|failed> bytes=<n>` after its mount (Info for `ok`, Warning otherwise; `failed` adds `reason=<stalled|undeliverable|no_space|failed>`, the boot fetch's own result words): `deadline` is the wait `kServerBootFetchMs` running out. It adds a `consequence` when the server holds no whole EchoCombat set ("this server holds no EchoCombat set this run: it states no EchoCombat, and every client with one leaves its combat sessions") and, when its cache's set is whole but the fetch did not end `ok`, one saying that set may be older than the CDN's. `cdn_start role=server fetch=none reason=label_off` (Info) says the run turns the pin label off and nothing was fetched; `cdn_start role=server result=off reason=no_cache_dir` (Warning) says the cache directory could not be made; `cdn_start role=server result=off reason=no_nevr_root` (Warning, `src/runtime/lifecycle/cdn_start.cpp`) says the data directory has no nEVR root, so no CDN start runs; the server still writes `kCargoPinNone`; `cdn_start role=server result=refused reason=already_started` (Warning) is a second server start. A client's fetch adds `boot_only_kept=<n>` (the boot-only labels, `boot_only` of the run, whose records differ from the boot set's) to its `cdn_mounted source=fetch` line when it publishes a set; when it publishes nothing and `boot_only_kept` is not 0, it writes one Info `cdn_mounted source=fetch result=unchanged reason=boot_only boot_only_kept=<n>`, so the labels held at boot are never silent. A dedicated server's resolve of one session's demand (`ResolveDemand`, `src/cdn/cdn_demand.cpp`) writes one `cdn_demand` record: at Info `result=ok role=server level=0x<hex> game_type=<name> needed=<n> cache=<n> installed=<n> fetched=<n> bytes=<n> ms=<n>` with the consequence "this session's map and mode run on the manifest's set" (or "this map and mode need nothing from the manifest" when `needed=0`), and at Error `result=failed role=server level=0x<hex> game_type=<name> reason=<token> needed=<n> fetched=<n> ms=<n>` with the consequence "no set is mounted: this session does not start"; the failed line adds `label=`, `name=` and `sha256=` only when a named object caused it, and `reason` is one of the demand's own tokens (`no_mode`, `cache_dir`, `limits`, `manifest_failed`, `manifest_refused`, `archive_unavailable`, `bad_archive`, `over_storage`, `cancelled`, `deadline`), or the token the failing download or prefetch gave (an archive's `cdn_blob` reason, or a prefetch status: `http_failed`, `transport`, `stalled`, `held_size_mismatch`, `hash_mismatch`, `size_mismatch`, `no_space`, `store_failed`). A failed record is at Error, except reason `cancelled` (the caller asked to stop), which is at Warning. A session with level 0 and a mode that places no level fails `no_mode` before any request. The record is one per resolve, never per object. A resolve that publishes its set makes the server's cargo pin that set's (`nevr_cargo_pin::SetDemandSet`, `src/runtime/content/cargo_pin.cpp`, #2792): one Info `cargo_pin role=server source=demand level=0x<hex> from=0x<hex> to=0x<hex> changed=<true\|false>` with its consequence, `to` being `0x3a6a199923324d75` (none) unless the set's pin labels mounted whole; for a session on a level that clients do not compare the pin on (not one of the six, `IsCargoPinLevel`) the consequence says so, and for a session that names no level (`level=0x0`) it says the level a client loads decides. When the session's manifest cannot be had (the request failed or the body was over its cap; not a refused manifest and not a stop, the first-run step's rule `SavedCopyMayServe`), the resolve falls back to the copy the store saved (ADR 0045 decision 10) and writes one Warning before it: `cdn_manifest result=saved_copy source=saved verified=false fetch_reason=<the fetch's reason> sha256=<the saved copy's, its version> age_ms=<since the fetch that last got it, -1 when not measured>`, and the session resolves from the cache; or `cdn_manifest result=no_saved_copy source=saved reason=<no_saved_manifest|no_record|bad_record|saved_mismatch|saved_refused> fetch_reason=<...>`, and the session fails as before. A fetch writes the saved copy's record (`manifest_saved.json`: its sha256 and the wall-clock time) each time it saves or confirms the copy; `cdn_manifest result=record_failed` (Warning) when it cannot. A client that leaves a combat session for the EchoCombat set it does not hold writes one Warning `cargo_skew reason=<reason> level=<hex> pin=<server hex> local=<hex> manifest=<hex\|unknown> notice="<line>"` (PLAN-v7 5.5, R11): the reason is the decision's row (`unchecked`, `not_downloaded`, `server_behind`, `server_none` and the rest), the notice is what the player sees, and `manifest=unknown` says this run has not parsed a manifest yet. The client's boot fetch (`ClientBoot`, `src/cdn/cdn_run.cpp`, PLAN-v7 5.4 "Client start") writes `cdn_start role=client fetch=boot_only result=started reason=<no_saved_manifest|refetch_marker|label_absent|objects_missing> label=<the label the reason names>` at Info, then one `cdn_start role=client fetch=boot_only result=<ok|stalled|ceiling|undeliverable|no_space|failed> fetch_ms=<n> bytes=<n>` (Info for `ok`, Warning otherwise, with its consequence); `cdn_start role=client fetch=none reason=update_last_trial` at Info when a self-update trial's last start makes no boot fetch that a pin label would have needed; and `cdn_boot_state result=write_failed file=<boot_refetch|boot_fetch_stamp>` at Warning when the refetch marker or the boot-fetch stamp cannot be written; and `cdn_start role=client fetch=none reason=update_pending_unreadable cause=<unreadable|too_big|unparsed|runtime_unhashed>` at Info (`src/runtime/lifecycle/cdn_start.cpp`, PLAN-v7 G9) when `update\pending.json` exists but cannot be read, is too big or does not parse, or when the running runtime cannot be hashed to settle the trial: the start is then taken as the self-update trial and makes no boot fetch (the consequence is stated on the line); `update_last_trial` above is the run's own line for the same start. A manifest that lists no `scripts` for `combat_content` (the v1 manifest the run falls back to on a 404 for the default key, or its saved copy at boot) is given the package's list of the four tac-mod scripts (`src/cdn/combat_script_bundle.h`): one `cdn_scripts_bundle source=<boot\|fetch> label=combat_content result=<applied\|withheld> scripts=<n> withheld=<n> consequence="..."` line (Info when `applied`, Warning when `withheld`: a bundled row has no valid `stock_sha256` and its label stays off), and Info `result=unused reason=manifest_lists_scripts` when the manifest lists scripts itself and its list is used. Nothing is written for a platform the table has no row for. |
| `[NEVR.UPNP]`         | UPnP port mapping                            |
| `[NEVR.RESOURCE]`     | Resource override / embedded asset injection |
| `[NEVR.LOGFILTER]`    | The log filter's own health and rate summary |
| `[NEVR.DLLHOOK]`      | LoadLibrary interception                     |
| `[NEVR.SCRIPT]`       | Hooks into the game's script DLLs (`hook/script_hooks.h`, #600): `script load hooks installed` (Info, once, the two `CScriptResource` wraps) or `not installed` (Warning, with `load_bytes` and `free_bytes`); per load of a script with hooks `script hooks installed script=<hash> base=<addr> hooks=<n> slots=<n> pins=<n>` (Info; a pin is a row whose bytes are checked and where nothing is installed), or `script hooks refused` (Warning) after one `hook not installed` Warning per row whose bytes differ (`name`, `rva`, `va`, `expected`, `actual`, Rule 6) and one `slot not replaced` Warning per slot that holds no engine function (`name`, `rva`, `va`, `value`); `slot not put back` (Warning, at the free, with `name`, `va`, `found` and `ours`) when something rewrote a slot after the table replaced it, which then keeps what it holds; `hook row refused` (Warning, at registration, with `script`, `rva`, `name` and `owner`) when a row's script and RVA are already registered by an earlier row, from another table or the same one, or a slot's are (ADR 0039, one owner per hooked function): the first owner's row stays, the refused row is never installed, and no script is taken back to stock for it; `script hooks removed` (Info) before the game frees a hooked script; `script loaded`, `script loaded again`, `script reference freed` and `script freed` (Debug) for every other load and free, with the module `base`; a byte patch (`Register(const Patch*)`, #2242 H-BARR) is checked with the rows and written after them: `patch not installed` (Warning, `name`, `rva`, `va`, `expected` and `actual` (Rule 6): the copy's bytes are not the ones the patch was written against, so none of its rows or patches is installed), `patch not applied` (Warning, `name`, `result`: the write did not hold, the other rows stay), and `script hooks installed` / `script hooks removed` carry `patches=<n>` |
| `[NEVR.PROFILE]`      | Server profile / memory snapshot             |
| `[NEVR.PERF]`         | Frame-time probe (`diagnostics.frame_stats`): the start line and one summary line per 10 s window; in a `mingw-measure` build (`NEVR_MEASURE_SCRIPT_HOOKS`, ADR 0037, never a release) one Info `script_hook calls=<n> frames=<n> row=<name>` line per counted script-hook row after each window line, `calls` that row's calls in the window and `frames` the window's frame count (calls per frame is their quotient, ADR 0038 rule 2); written only while `diagnostics.frame_stats` is on |
| `[NEVR.PEER]`         | nEVR's control messages between a dedicated server and its clients on the game's broadcaster (`compat/peer_message.h`, #2365): `listener registered` (Info, once per broadcaster, with `role`, `message`, `handle`; the symbol and the broadcaster pointer in a Debug `listener detail` line) or `listener not registered` (Warning, the first failure and every 12th after it, with `handle` and `failures`; tried again every 5 s); `<kind> sent` and `<kind> received` (Info, one per message: `role`, `peer`, `bytes`, and `gear` for capabilities, `seq` for ping and pong, `rtt_ms` for a pong); at most 10 messages per peer per 10 s are taken (logged and, for a ping, answered), the rest dropped and counted in the next taken line's `dropped_before`; `message refused` (Warning, with `role`, `peer`, `bytes`, `kind` and `reason`: `empty`, `oversize`, `undecodable`, `unexpected_message`, `unknown_type`, `bad_body`, `wrong_sender`, `not_for_server`; at most 10 per 10 s, the rest counted in the next line's `suppressed`); on a client `authority peer changed from=.. to=..`; on a server `server broadcaster same_as_lobby=..` once (the pointers in a Debug `server broadcaster detail` line) and `session changed`; `poll failed` (Warning) when the poll caught an exception. a typed message (an Envelope whose type is none of the host's own, `compat/peer_message.cpp` `TakeTyped`) from an admitted sender is handed to the handler a plugin registered for its type, and writes one Info `typed received role=<client|server> peer=<n> type=0x<hex16> bytes=<n> owner=<plugin> dropped_before=<n>` after the handler returns (`bytes` is the body's size, `owner` the plugin that registered the type, `dropped_before` is written only when not 0): a typed message has its own bound, at most 10 taken per peer per 10 s, apart from the host kinds' bound, and the rest are dropped with no line and counted in the next taken line's `dropped_before`; a typed message that is refused (`wrong_sender` for a sender the role does not take; `unknown_type` when no handler is registered for its type) writes the one `message refused` Warning with `kind=typed type=0x<hex16>` in place of the kind's name, under the same bound as every refusal. A typed message a plugin sends (`SendTyped`, `compat/peer_message.h`) writes one Debug `typed sent role=<client|server> peer=<n> type=0x<hex16> bytes=<n> result=<n>` per send (`result` is the game's own return code of the send; a plugin may send every frame, so it is not Info), and, when nothing is sent, one Warning `typed not sent role=<client|server> peer=<n> type=0x<hex16> bytes=<n> reason=<zero_type|null_body|oversize|reserved_type|no_broadcaster|no_send_function|encode_failed> status=<n> suppressed=<n>` (`status` is the `NevrBroadcastStatus` value the plugin is given; `no_broadcaster` is status 1, not ready, which a plugin retries on a later frame), under the same bound as every refusal. A message body is never logged, only its size and its validated gear names |
| `[NEVR.FATAL]`        | Fatal-error path (ServerFatal)               |
| `[NEVR.GPU]`          | The GPU-hung notice (`log/gpu_hung_notice.h`, #553, #1846): once per run, when the game reports `DXGI_ERROR_DEVICE_HUNG`, one Warning `the game's graphics device stopped responding` line, also written to the crash record, with `gpu` and `driver`: the game's own System Info values when it printed them first, else the adapter and driver the runtime read for its first `render_config` line (`log/runtime_adapter_note.h`), else `unknown`. A client also shows one dialog; a server or headless run never does |
| `[NEVR.SCENARIO]`     | Scenario-test control endpoint (test builds only; never in a release DLL) |
| `[NEVR.PROBE]`        | The custom-map probes (`runtime/probe/`, CMake option `NEVR_MAP_PROBES`, the `mingw-map-probes` preset; a probe build only, never in a release DLL: `tools/verify_scenario_control_absent.py` checks the string). Every probe is off until `maps_probe.yaml` in the nEVR folder turns it on. One `probe_hello role=<server\|client> config=<read\|missing> build=<supported\|unsupported> rules= skew= skew_expect= skew_version= sublevel= ignored=` line at the first game-thread frame, then per probe: every pin refusal is a Warning `<probe> <what> not pinned va=0x<hex> expected=<hex> actual=<hex\|unreadable> (<consequence>)` (Rule 6; `what` is `zone value store`, `level resource enable`, `level resource disable`, `owner symbol set` or `owner symbol get`), followed by the probe's own summary of it; P-RULES `probe_rules on` or `off reason=not_pinned` (Warning), `probe_level main=<hex> state=<n> frame=<n>` and `probe_rules z0= z1= z2= main= frame=` on a change; P-SUBLEVEL `probe_sub hook=installed` or `hook=refused reason=<enable_not_stock\|disable_not_stock\|enable_patch_failed\|disable_patch_failed\|disable_patch_failed_enable_kept>` (Warning; `*_not_stock` follows the `not pinned` line), `probe_sub src=A base enabled=<n> loaded=<n> frame=<n>` once (the level tables' first reading), `probe_sub src=A add\|del level=<hex> table=<enabled\|loaded> frame=<n>` for each change of the game's level tables, `probe_sub src=B enable\|disable level=<hex> ok= noop= frame=` for each Enable/Disable the game made, `probe_sub late\|extra\|missing ...` for a pair that does not line up, and `probe_sub summary b_events= a_matched= a_late= a_missing= a_extra= pending= dropped=` when the main level changes and at shutdown; P-SKEW `probe_skew server version=<n> pin=<hex>` and `server_set level= pin= frame=` (the server pins `probe@2`), `client expect= version= hook=`, `seen`, `loading`, `loaded`, `unpinned`, `match` and `leave reason=map_skew before_load=<0\|1> [failed=1]`, `off reason=owner_json_not_stock` (Warning; follows the `not pinned` line of the entry that differs), `notice not written frame=<n>` (Warning: the error block could not be written, so the player leaves with no notice). `probe_error reason=<tick_failed\|finish_failed>` (Warning) when a probe frame threw. A line holds hex level ids, frame numbers, counts and states only; a probe build is a measurement build, so its Info lines are per change and never per frame |
| `[NEVR.MAPS]` | The custom-map channel (docs/adr/0048). Every record carries the tag; the event is the word after it. The core's records reach the log through the platform's Env (`src/cdn/env_windows.h` and `src/cdn/windows_map_fs.h` on the PC, sentinel records on the Quest). **Start and summary** (`src/core/map_channel.cpp`, `src/runtime/content/map_channel.cpp`): `map_start reason=not_configured` (Info); `reason=ok` (Info, with `on_demand` (`true` on a client: the boot lists the cached maps and mounts none, a session's request mounts the map it names, ADR 0048 decision 16; `false` on a server), `mounted`, `deferred` and `local`); `reason=bad_key` and `reason=mixed_keys` (Warning, with `detail` and `consequence`); `reason=unsupported_game_build`, `reason=no_root` and `reason=exception` (Warning); `reason=busy` (Info, PC: another process is fetching into the cache); `map_summary stage=mount` (`mounted`, `withdrawn`, `armed`, `refused`: the map ids whose sets the mount refused, which the join hold is told of, and on the PC `kept` and `kept_holds`: the grants and server holds left for the next mount, whose sets it did not take); `map_done reason=exception` (Warning); the Quest service's own sentinel records (`src/quest/cdn/map_service.cpp`): `maps_start result=started` (Info, with `mounted` and `deferred`, written after the boot mount, the pin's tick and the mount observer are installed) and `maps_start result=refused reason=<no_env|already_started>` (Warning), and `maps_mount result=deferred` (Warning, with `waited_ms`, `attempt` and a `consequence`: the game's manifest was not built within one attempt's wait, so no downloaded map is served until it is; the next pass or a session's request waits again, #2764) and `maps_mount result=abandoned` (Warning, with `waited_ms` and a `consequence`: the process is stopping, so no downloaded map is served this run); `map_stop reason=join_timeout` (Warning, PC and Quest: the stop at process exit, `StopChannel` in `src/core/map_channel.h`, did not see the worker's pass end within its wait: `kStopWait` on the PC, `kProcessEndStopWait` on the Quest, inside the process-end hook's before-exit budget, before the self-check report; the Quest's is a sentinel `map_stop` record with `reason` and `consequence`). **Fetch and mount** (`src/core/map_run.cpp`, `src/core/map_derive.cpp`, `src/core/map_index.cpp`): `map_limits`, `map_index`, `map_plan`, `map_manifest`, `map_member`, `map_piece`, `map_ready`, `map_derive`, `map_derive_refused`, `map_mount_group`, `map_mounted`, `map_deferred`, `map_rehash`, `map_gc` and `map_trust_changed`. `map_done` ends each pass with its `outcome` and `reason`, `failed_maps` (each map that failed on its own, `<id>:<reason>`, or `-`) and `mounts_stored` (`true` when what the pass stored mounts: it did not fail, or only maps of its own failed). `map_plan reason=not_needed` (Info): on demand, a map the cache does not hold and no session asked for is left alone. `map_plan reason=not_listed` (Warning, with `id`): a named id the verified manifest does not list for this platform; the fetch fails and fetches nothing. `map_mounted refused=stale` (Warning, with `id`): the cache holds a version no verified manifest lists, so it does not mount; the next fetch stores the listed one. The cache budget (`core/map_run.cpp`, `MakeRoom`, `Evict`): `map_plan reason=over_budget` (Warning, with `needed` and `available`, the bytes the map needs and the room the cache has with every map it may evict gone; nothing is evicted for it) and `map_gc evicted=<key> reason=budget` (Info, with `bytes` and `last_played`, one whole map evicted for room, least recently played first; `never` when it was never played); before them, once per pass that must evict or refuse for room, `map_gc decision=keep` (Info, with `group`, `whole_group`, `evictable`, `kept`, `in_use`: the maps this run mounted, which no fetch evicts, and `asked`: the ids the session asked for). A skipped map is Warning `map_skipped` with `id` and `reason`, except `reason=not_asked` (Info: a cached map no session asked for under `mount_on_demand`, which every client sets: one record for each cached map at a client's boot, and for a listing of a group after a request; a copy no verified manifest lists is `map_mounted refused=stale` instead); `reason=local_map` adds `local_name`, the local level or id that won, and the CDN map is not mounted (ADR 0048 decision 8). **Request entry** (`src/core/map_request.cpp`): `map_request` with `outcome` (`fetched`, `cached`, `failed` or `refused`), `group`, `id` (`-` for a group request), `reason` and `consequence`, the sentence the player is told: Info for `fetched` and `cached`, Warning for `failed` and `refused`; a request for a map stored at the listed version is `outcome=cached reason=mount_only`: it mounts at once with no fetch and outside the worker's gap; a map a request fetched mounts during this run (the consequence says to join the session again when it is ready), and an update to a map this run already mounts at another version is said to apply at the next start (the mounted version stays until then). **Resource sets** (`src/runtime/patch/resource_sets.cpp`): Info `map resource set registered` and `map resource set withdrawn`, Warning `map resource set refused` and `map mount observer threw`. A map's set registered after the first mount is mounted later, on the game's own thread, once the worker has said so (`MountLaterSets`) and the game has asked its first resource: one Info `[NEVR.RESOURCE] resource sets mounted ... later=true earlier_sets=<n>` line (`earlier_sets` is how many sets were mounted before it, the counts are this mount's own) beside the mount's per-set lines; a later mount whose resolver hook is not installed writes the Warning `map resource sets not mounted owners=<owners> reason=no_resolver_hook` and drops the sets it holds. The Quest writes the same facts as `map_set_mount` records with `later=true` and `earlier_sets`. **Scripts** (`src/runtime/content/script_provider.cpp`, `src/runtime/content/map_scripts_install.cpp`): `map script held` (Info); `map script refused` (Warning, `reason=<token>`, the tokens in `src/core/map_script_check.h` and `src/core/script_image_rules.h`); `map script held kind=rekey owner=.. hash=.. file="<the copy>" copy=<kept|written> stock=<hash16>` (Info, once per rekeyed script: the file held and served is a copy of the player's own stock script, made on the device, `kept` when a copy with the pinned digest was already there and `written` otherwise) and, when the copy cannot be made, `map script refused kind=rekey ... reason=<stock_missing|stock_sha_mismatch|bad_copy_dir|copy_unwritable|copy_sha_mismatch|a Register or image-rule token>` (Warning); `map script served` (Info at a script's first load, Debug after it, with `file_len` and `served_under_loader_lock_total`); `map script withdrawn` (Info); `map script dropped` (Warning, `reason=revoked`); `map script policy` (Info once per run, with `caller` (`maps` or `cargo`, whichever set it first), `exe_dir`, `signed_only` and `byte_limit`); `map script policy kept` (Debug, a later caller with the same `signed_only`: `caller`, `first`, `byte_limit`, `kept_byte_limit`); `map script policy refused` (Warning, a later caller with another `signed_only`: `caller`, `first`, `kept_signed_only`; the first facts stay). On the Quest the script records are sentinel records (`map_script`, with `op` `register`, `withdraw` or `drop`, and `map_script_served`) whose first field is `tag` `NEVR.MAPS`, so a reader filters PC and Quest on the one tag (`kMapsTag`, `src/quest/plugin/script_redirect.h`); a digest the manifest revokes is refused `reason=revoked` and an entry held under one is dropped (`op=drop`, `reason=revoked`), or kept with `refused=revoked_not_dropped` when the game has loaded it. **Config aliases** (`src/runtime/content/config_alias_hook.cpp`, `src/runtime/lifecycle/arena_rules_hook.cpp`, `src/core/config_alias.cpp`): Info `config_alias hook installed` (`va`, `source=level_tables`, `refresh`); Warning `config_alias <what> not pinned` (`va`, `expected`, `actual`, a prologue the game build does not match) and `config_alias level enable hook could not be removed`; Warning `config_alias reason=alias_not_found` (`key`, `alias`), `reason=reconcile_failed`, `reason=level_event_failed` and `source=level_events`; Info `config_alias refresh key=mp_arena_rules`; Info `config_alias override key=<round_time\|point_score_celebration_time\|mercy_win_point_spread> map=<id> config_value=<n>`; Debug `config_alias root_check ... equal=<true\|false>`; Warning `config_alias reason=override_log_failed` (`key`, once per process). The core writes Warning `config_alias refused=alias_missing` (`map`, `key`, `alias`), `config_alias conflict` (`key`, `winner`, `loser`) and `config_alias reason=snapshot_cap`. The Quest sentinel's `config_alias` records (`src/quest/sentinel/config_alias_hook.cpp`, `src/quest/sentinel/config_alias_levels.cpp`) are `status=installed` (Info), or Warning `status=off reason=hook_refused` (with `got`), `reason=alias_not_found`, `reason=reconcile_failed` and `reason=tables_unreadable`. **Session pin** (`src/core/map_session_pin.h`, `src/runtime/content/map_session_pin_game.cpp`, `src/quest/cdn/map_pin_game.cpp`; the same record shape on both platforms): `map_skew reason=<version\|updated\|not_mounted\|map_unpinned\|local_map\|leave_scheduled\|leave_failed\|notice_not_written>` with `id` and `level`; a leave also names its session's `pin`, and `old_version` and `new_version` (`-` unless the reason is `updated`); the session's own id is the bridge's `lobby session success` record (Rule 16). `updated` is Warning: the channel lists a newer version of a map this run mounted, so the client leaves even a server on the mounted version and the newer one plays after a restart (ADR 0048 decision 16). `version` and `not_mounted` are Warning, with `pin`, `fetch=true\|false` and the quoted `notice` the player sees, and the client leaves. A `not_mounted` for a cached map no session asked for yet (an on-demand boot's token `not_asked`) has `fetch=true` and the notice `Loading <id>; join again when it is ready.`: the request mounts it, and nothing downloads. `map_unpinned` is Info (the server states no version and the client stays; a map it lists and holds on disk, `not_asked`, is still requested, so a `map_request` record follows and the load is held). `local_map` is Warning, with `pin` and `local` (the path, and the client stays); only the PC reaches it, the Quest logs it if it ever does. `leave_scheduled` is Info. `leave_failed` is Warning, with `retry_ms` and `consequence`. `notice_not_written` is Warning. A PC server writes `session pin set` and `session pin cleared` (Info, with `level` and `pin`). The install state is `map_pin status=off reason=<token> consequence` (Warning): PC tokens `no_game_module`, `owner_setter_mismatch` and `owner_getter_mismatch`; Quest tokens `module_not_loaded`, `no_build_id`, `build_id_mismatch`, `owner_symbol_mismatch`, `return_to_lobby_mismatch` and `frame_work_full`; a byte mismatch adds `name`, `va`, `expected` and `actual` (Rule 6). The Quest writes `map_pin status=on` (Info) when its tick is installed, and `map_pin status=unexpected reason=server_on_quest` (Warning). **Server hold** (`src/core/map_server_hold.h`, `src/runtime/server/map_hold.cpp`, `src/runtime/server/join_hold.cpp`): `map hold off reason=no_group` and `map check group=<id> session=<id>` (Info, a session create whose group is already mounted: the joins wait for its manifest check); `map update group=<id> ids=<ids> reason=mounted_other_version` (Warning, the check found a new version of mounted maps: the hold has no deadline until the session ends, and the server hosts neither version); `map check failed group=<id> reason=<token>` (Warning, the check of a mounted group could not be made because the fetch failed as a whole, for `reason`: the session goes ahead on what is mounted), or, when a hold the failed check does not lift still keeps the joins waiting, `map check failed group=<id> reason=<token> hold=kept held_for=<update\|other_group> held_group=<id>` (Warning, saying why they still wait, #2773); `map group partial group=<id> failed=<id>:<reason>,...` (Warning, the fetch failed only by maps of its own: each is named with its reason, and the rest of the group mounts); `map hold off group=<id> reason=request_refused` (Warning); `map hold armed` (Info, `group`, `timeout_ms`); `map hold released` (Info, `group`, `waited_ms`); `map hold timeout` (Warning, `group`, `set_bytes`, `bytes_fetched`, `timeout_ms` and a `consequence`: the session starts on stock content); `signed_only group=<id> scripts_refused=<n>` (Warning). **Requests** (`src/core/map_request.cpp`, ADR 0048 decision 16; both platforms): one `map_request` record per answer to a request, Info, Warning when refused or failed, with `outcome`, `group`, `id`, `reason` and `consequence` (the words the player is told). On the Quest the Env writes the same record to the sentinel log (`src/cdn/env_posix.cpp`), with the same fields; the pass that serves the requests is `src/core/map_request_serve.h`, the same on the Quest and the PC, and writes no record of its own. A map a request fetches mid-run mounts in the same run on both platforms (`docs/reference/maps-channel.md`), and the consequence says so. **Session group** (`src/core/map_groups.h`): Info `session group <requested\|no_channel\|nil\|not_path_safe> group=<id or none>` on each lobby session success; the nil group and an unsafe group id write `none`. No map file's contents and no script's bytes are logged; an owner or a path is a quoted field (Rule 4). **Join hold** (`src/core/map_session_pin.cpp`, `src/runtime/content/map_session_pin_game.cpp`; ADR 0048 decision 17): a client that joins a session whose map it lacks waits for the download and the mount, then runs the same level load, with no restart. `join_hold status=on name=CR15NetGame::LoadMap` (Info, once: the detour is installed) or `join_hold status=off reason=<prologue_mismatch|detour_failed> name va expected actual consequence` (Warning, Rule 6: the join leaves and joins again, as without the hold); `join_hold state from=none to=held id level pin timeout_ms notice` (Info, once per held join: the level load is skipped); `join_hold state from=held to=released id level waited_ms` (Info: the map mounted and the skipped load ran); `join_hold state from=held to=dropped id level reason waited_ms` (Warning: the session changed, or the load could not be replayed, so nothing runs). The hold ends with a leave, through the one leave owner, as `map_skew reason=<fetch_failed|mount_refused|hold_timeout|replay_failed>` with `id`, `level`, `pin` and the notice, when the fetch of the named map failed, a mount refused its set (`NoteMapsRefused`: no mount serves it this run), the timeout (the ADR 0048 decision 17 rule, `nevr_maps::MapHoldTimeoutMs`) ran out, or the replay found no load to run. The Quest sentinel writes a `join_hold` record with the same keys once its hold is installed; until then it holds nothing (KNOWN-WRONG #2762, `src/quest/cdn/map_pin_game.cpp`). **Same-owner swap** (`src/core/map_swap.cpp`, ADR 0048 decision 3; core only, no caller yet, KNOWN-WRONG #TBD): `map_swap` with `id`, `from`, `to`, `decision` and `keys_loaded`: `decision=defer` (Info, once per waiting swap: a level of the map is loaded, the update is swapped in after it unloads), `decision=swap` (Info: the next load of the map plays the update), `decision=restart` (Warning: a key the engine still holds refuses the swap for the run, and the player is told to restart the game); each carries a `consequence`. **Cargo pin** (PLAN-v7 5.5, R11; `src/core/map_session_pin.cpp`): `cargo pin set pin=<hex>` (Info, a server wrote its cargo pin on change: the set it holds, or `0x3a6a199923324d75` for none); `session pin decision map=<reason\|none> cargo=<reason\|none> leave=<map\|cargo\|none> level=<hex>` (Info, once per (lobby, level, map pin, cargo pin) in a session, written only by a client with a cargo input, so a PC or Quest client without one sees no such line; no cargo input is set on the Quest in this tree). The cargo side's own leave is `cargo_skew` under `[NEVR.CDN]`. The Quest's sentinel log writes the same keys as `cargo_pin status=set pin=<hex>`, `session_pin_decision map= cargo= leave= level=` and `cargo_skew reason= level= pin= local= manifest= notice=` (`src/quest/cdn/map_pin_game.cpp`). |
| `[NEVR.SELFCHECK]`    | Self-checks: one result per run-card check (every build, `compat/self_check.h`) |
| `[NEVR.MENU]`         | Menu text the runtime sets: the nEVR version on the menu's versions panel (`patch/menu_version_label.h`) |
| `[NEVR.SPLASH]`       | A button press skips the splash screen: the Continue element going live, each skip with the button id and how long the button was live (`patch/splash_skip.h`) |
| `[NEVR.EQUIP]`        | The equipment change the game drops, applied again (`patch/equipment_refire_rules.h` is the one definition, `patch/equipment_refire.h` the PC hooks, #2121): at boot one Debug `equipment setter hook installed` line per slot, one aggregate `equipment re-fire hooks: N of 3 installed`, and on a pinned-check failure a Warning `equipment re-fire hook not installed: <name> va=.. reason=bytes_mismatch first_difference=.. expected=.. actual=..` plus an aggregate of 0 (Rule 6); per setter call a Debug `equipment change` record with the verdict (`tracked`, `unchanged`, `not_local`, `server`, `unreadable`) and `read`, `changed`, `local`; per re-fire one Info `equipment re-fired` line with `slot`, the value's name, `handle`, `changes` and `quiet_ms`, or `equipment re-fire skipped` with the `reason` (`component_unreadable`, `component_replaced`, `record_gone`, `record_changed_elsewhere`, `not_local`). Quest (`quest/combat/equip_refire.h`): the sentinel writes `combat_equip_refire_install` (one record, six per-word statuses `weapon_jump` ... `ordnance_glob`), `combat_equip_refire_change` (Debug, with a `word` field `jump_slot` or `glob_dat`, capped at 256 per process and then one `combat_equip_refire_change_cap` Warning), `combat_equip_refire_refired` and `combat_equip_refire_skipped`, with the field names above |
| `[NEVR.COMBAT]`      | The EchoCombat module (`runtime/combat/combat.h`: he_is_the_cat's DroneFix, PowerBoost and VeilNet, ported): one line per feature group at install (`feature enabled`, `feature off`, `feature refused ... reason=`, and `feature disabled` for the three never on), a `combat module started` summary, `hook applied` / `hook refused` per detour with `module`, `name`, `va` and `rva`, `overlap refused` with the write's range and the runtime's range it met (`runtime/combat/write_gate.h`), for the bullet spawn's one detour (`runtime/combat/bullet_spawn_hook.h`, #2336) `bullet spawn hook applied` (Info, once) or `bullet spawn hook not installed` (Warning, `reason=prologue_mismatch` with `expected` and `actual`, `overlap`, or the MinHook stage) with `module`, `va` and `rva`, `bullet spawn filter set` / `cleared` (Info, `filter=<drop|after>`, `module`) and `bullet spawn hook removed` when no filter is left, `balance applied` (with `values`, the sizes and the probe values `magnum_damage`, `magnum_head`, `magnum_refire`, `smg_vent` read back from the merged bytes; the Quest sentinel writes the same facts as the `combat_balance_applied` record, and `combat_balance_skip` with a `reason`) / `balance not applied` per load of mp_weapon_settings, `team ready fix registered script=<hash> hooks=<n> slots=<n>` (Info, once; `combat/team_ready.h`), `DOT FIELD fix registered script=<hash> hooks=<n> pins=<n>` (Info, once; `combat/dot_script.h`), `LOC translocator fix registered script=<hash> hooks=2` (Info, once; `combat/loc_script.h`), `DOT trigger fix registered script=<hash> hooks=2` (Info, once; `combat/dot_trigger.h`; the copy's three trigger events never start their threads, its state changes stop or go to the release node), `shared magazine fix registered script=<hash> hooks=<n> slots=<n>` (Info, once; `combat/shared_magazine.h`), `rules button fix registered script=<hash> hooks=<n> slots=<n>` (Info, once; `combat/rules_button.h`), `rules button: first read on this load field=<matchisarena|matchiscombat> engine=<byte> written=<byte> script=<hash> base=<addr>` (Info, once per flag per load of the podium script), `orb pause fix registered script=<hash> hooks=<n> slots=<n>` (Info, once, when match control starts; `combat/orb_pause.h`), `orb pause: match live from=<unset|0|1> to=<0|1> script=<hash> paused=<0|1|2>` (Info, once per change of the RULES mailbox's match-live byte) and `orb pause: pre-match orbs started|stopped script=<hash> paused=<0|1|2>` (Info, once per change: PAUSE turns the spawn orbs' pre-match orbs on or off), `clock pause fix registered script=<hash> hooks=<n>` (Info, once, when match control starts; `combat/clock_pause.h`), `clock pause: clocks held from=<0|1> to=<0|1> paused=<0|1|2> script=<hash>` (Info, once per change: PAUSE makes the game-mode script's clocks stand still or count again), `point rate fix registered script=<hash> hooks=<n> slots=<n>` (Info, once, when match control starts; `combat/point_rate.h`), `point rate: points rise changed from rate=<quarters> held=<0|1> to rate=<quarters> held=<0|1> paused=<0|1|2> script=<hash>` (Info, once per change: POINT RATE or PAUSE changes how a held capture point's points rise), `capture scores fix registered mode_script=<hash> hooks=<n> point_script=<hash> hooks=<n> pins=<n>` (Info, once, when match control starts; `combat/capture_scores.h`), `capture scores: starting scores changed from blue=<points> orange=<points> to blue=<points> orange=<points> script=<hash>` (Info, once per change of the published scores) and `capture scores: round starts with blue=<points> orange=<points> script=<hash>` (Info, once per round, when a starting score is not 0), `capture time fix registered script=<hash> hooks=<n> pins=<n>` (Info, once, when match control starts; `combat/capture_time.h`), `capture time: T changed from=<seconds> to=<seconds> capture=<seconds> script=<hash>` (Info, once per podium press that changes T), `unlock time fix registered script=<hash> hooks=<n> pins=<n>` (Info, once, when match control starts; `combat/unlock_time.h`), `unlock time: countdown changed from lock=<minutes> held=<0|1> to lock=<minutes> held=<0|1> paused=<0|1|2> map_lock=<minutes> script=<hash>` (Info, once per change of the unlock time in effect or of PAUSE holding the countdown), `station cells fix registered script=<hash> hooks=<n>` (Info, once, when VeilNet starts; `combat/station_cells.h`), `script guards registered guards=<n> server=<bool>` (Info, once, when VeilNet starts) and `script node skipped guard="<name>" script=<hash> node=<id> selected=<symbol> skips=<n>` (Debug, per node a guard keeps; `combat/script_guard.h`), `script guard row script= dispatch= own= nodes= guard=` (Debug, once per guard row planned: its script is held, the row installs when the script loads), and one `PowerBoost settings read config_yaml=<n> shipped=<n> code=<n>` line at start (each key's own source is a Debug `setting <section>.<key>=<value> source=<config.yaml|shipped|code ...>` line, the first time the key is read). the veil wall's checked patch (`combat/wall_script.cpp`, #2242 H-WALL-a): one Warning `wall script patch not applied name=wall_global_len va=0x.. expected=.. actual=.. result=<mismatch|write_failed|written_with_error>` with a `consequence`, written when the wall script's global data length bytes (0x5CC0) do not hold the stock bytes, so the wall runs on its stock data size (Rule 6 fields; `actual` is the bytes found before the write, and `write_error=<Win32 error>` is named on a write that failed or reported one, Rule 10); it is not called in this tree (the patch's show site is not installed), so the line has no call site yet. The point wall (`combat/wall_script.cpp`, #2242 H-WALL-b): `wall_script::Register()`, called once from the veil group (W-REG), writes one Warning `point wall not installed hooks=0 reason=code_caves_needed consequence=...`, because none of the point wall's sites is installed in this tree (KNOWN-WRONG #2760); the point token, POINT's state and the FX queue writer are pure and tested, not called. Cat's own lines carry `module=<dronefix|powerboost|veilnet>` and keep his caps (Debug 5000, Info 20000 lines a module, then one Warning); `barrier copies fix registered copies=2 patches=6` (Info, once: the UMBRAL VEIL and NEUTRON barrier copies' marker and priming-hologram patches, applied when each copy loads, #2242 H-BARR); `server features features=<list\|none>` (Info, a dedicated server, once at combat start: the names it states to clients, which the registration and the lobby settings carry), with ` reason=no_combat_set` when VeilNet started but the server holds no whole EchoCombat set (its boot set pins `kCargoPinNone`, PLAN-v7 5.5 F7): such a server states no EchoCombat (its pin is `kCargoPinNone`, so a client with a set leaves its combat sessions, row 10, once the pin is written) The podium terminal's rules page 2 (`combat/podium_pages.h`, #2242 H-POD-a): one Info `podium pages fix registered script=<hash> hooks=13` at Register, once, when match control starts (the rows install when the terminal loads; 7 rows, and the 6 TEAM READY grey rows of S3, `combat/podium_pages/team_ready_grey.cpp`); a grey node that runs with no script base writes an Error on each such call, `podium TEAM READY grey node ran with no script base` and returns 0 without a run; its rows' refusals are the script table's `[NEVR.SCRIPT]` Warnings (`hook not installed`, with name, rva, va, expected and actual, Rule 6); the TEAM READY row writes one Info `podium TEAM READY pressed while live: PAUSE <on|off> asked count=<n> script=<hash>` per press taken while the match is live (a user event, ADR 0038; the client's VeilNet line `PAUSE on|off asked of the server` is the same press from the client's side, and the server's own record of the ask is `PAUSE on|resuming in 5 s (asked by ...)`, veilnet.cpp:865-866); the other six rows log nothing per event, and the six grey rows log nothing per call (ADR 0038: their call rate is accepted by the owner's ruling; the measurement is owed to the live run). The records of the combat core's components (`src/combat/`, ADR 0050) are listed in each component's doc under `docs/quest/combat/`, and the edge writes them under this tag: the core states a record through its port (`combat/combat_host.h`) and writes no line of its own. The PC edge of that port (`combat/combat_host_windows.h`; `docs/quest/combat/combat_host.md`, "The PC edge") writes five records of its own, each as `[NEVR.COMBAT] <event> role=<server|client> <key>=<value> ...` with no body: an Info `combat broadcast bound listeners=<n>` once its last pending listen is bound (the broadcaster was not up and the edge asked again each frame until the host answered); a Warning `combat broadcast not bound kind=<name> type=0x<hex> status=<not_offered|bad_argument|reserved_type|duplicate_type|send_failed> code=<n> suppressed=<n> consequence="..."` once for each listen that ended final (never asked again), at most 10 in 10 s; a Warning `combat broadcast still pending listeners=<n> waited_ms=<n> consequence="..."` once when a listen has answered not ready for 60 s; an Info `<kind> sent` or `<kind> received` with `kind=<name> peer=<n> bytes=<n> unlogged_before=<n>` per message, at most 10 per (peer, kind) in 10 s (no message is dropped for the bound); and a Warning `message refused kind=<name> peer=<n> bytes=<n> reason=<oversize|undecodable> suppressed=<n>` for a body over 1007 bytes or a null body with a size, at most 10 in 10 s. `kind` is the message's name without `nevr_combat_`, or `unknown`; a record the core states is written under the same tag with the role and its own fields The runtime's one PC edge (`src/runtime/combat/combat_edge.cpp`, S58) writes one Info `[NEVR.COMBAT] combat edge started role=<client\|server>; the combat core ticks each frame, and no combat listener is registered until a binding seam registers one from a frame` when the first frame creates it: the edge's own record, read by `src/runtime/tests/combat_edge_test.cpp`; the listeners' records are the combat host's (`docs/quest/combat/combat_host.md`, "The PC edge"). |
| `[NEVR.UNLOCKS]`      | The new-unlocks clear that must survive an update in flight (`patch/new_unlocks_clear_rules.h` is the one definition, `patch/new_unlocks_clear.cpp` the PC hooks, #2410): at boot one `new unlocks clear hook: N of 1 installed` aggregate (Info when 1, else Warning) and, on a pinned-check failure, a Warning `new unlocks clear hook not installed: <name> va=.. reason=bytes_mismatch first_difference=.. expected=.. actual=..` (Rule 6); when a clear runs while a profile update is unacknowledged one Info `clear held: ...` with `user_id` (the local account's id) and `count` (how many new unlocks it removed), and then exactly one of three Info lines with the same fields, so a held clear always ends in the log: `clear re-armed: ...` after the acknowledgement (a per-frame poll sees the in-flight buffer empty and the list still empty), when the dirty bit is set again so the game sends the clear; `clear superseded: ...` when an add came after the clear and the list is not empty again (that add's own update carries the list); `clear dropped: ...` when the user it was held for is gone or unreadable (nothing is re-armed). A clear with nothing in flight writes no line: the game sends it itself. On Quest (`quest/combat/new_unlocks_clear.cpp`, the same rules) the sentinel log carries `combat_new_unlocks_clear_install` (one per launch: `result` installed, partial or refused, `jump_slot` and `glob_dat` with the hook manager's status, or `why` `module_not_loaded`, `no_build_id`, `build_id_mismatch`, `pin_mismatch` with the `pin`, `frame_work_full`, and the `consequence`) and the four end events `combat_new_unlocks_clear_held`, `combat_new_unlocks_clear_rearmed`, `combat_new_unlocks_clear_superseded` and `combat_new_unlocks_clear_dropped`, each at info with the same `msg` words and `user_id` and `count` as typed fields |
| `[NEVR.CONTENT]`     | The content pack the runtime serves (`runtime/content/content_pack.h`, #1424): one line per run with the decision, `content pack served id=.. version=.. manifests=.. packages=.. scripts=.. files_checked=..` and `no content pack installed` at Info, `content pack refused id=.. reason=<token> detail=".."` at Warning (the tokens are in `docs/reference/content-packs.md`); one `manifest served`, `package served` or `script served` line per file with `id`, `name`, `game_path`, `pack_file` and `count`, Info the first time a file is served and Debug after; a served open the game's function fails is a Warning with its `result`. A pack's file contents are never logged |
| `[NEVR.UITEXTURE]`    | UI, splash and menu textures at their top mip: one line per UI texture naming the mip requested (`patch/ui_texture_mips.h`) |
| `[NEVR.UI]`           | The UI text writer (`patch/ui_text.h`, `patch/ui_text_writer.h`, #896): `text writer ready`/`off` with the three pins, one `text written` or `text dropped` line per request with `actor`, `element`, `bytes` and `attempts`, and `text first write` with the writing thread and the game-loop thread. A text is never logged, only its size |
| `[NEVR.INVITE]`       | Invite codes for the CREATE GAME / JOIN VIA CODE wizard (`patch/invite_wizard.h`, ADR 0017): a code is never logged, only `code_len` and `code_fp` |
| `[NEVR.LOBBY]`        | The lobby-full back-off and the failure-message rewrite, PC and Quest (`patch/lobby_full_backoff.cpp`, `patch/lobby_failure_message_rules.h`; Quest: `social/lobby_full_hooks.cpp`, `social/lobby_full_layout.h`): the join hold and refusal lines, the code-8 page shown, and the decline when the game keeps its own page (`failure message not shown`, Info once per code and reason; each later one is a Debug `page_unchanged` record). A Quest line is a `lobby_full` sentinel record: its fields are `status`, `code`, `reason` and the consequence as `msg` (the decline also carries `title`; `refusal_dropped` also carries `game_status` when there is a lobby client). `refusal_dropped` and `refusal_uncounted` are Info once per process for each code, and Debug after. The Quest caps those Debug repeats and the decline's repeat (`page_unchanged`) at 10 per 10 s per kind (`RepeatLimiter`, `social/lobby_full_layout.h`): the repeats a window does not write are counted, and the count is written as one Debug `repeats_suppressed` record (`record`, `count`, `window_ms` `10000`) before the next refusal or decline record of any kind. The sentinel log has no level gate, so these caps are what bound its disk log and its crash ring. The PC join hold (`join held`) is a Debug line with `reason=refused_last_join`, written on each tick a join is held; the per-refusal Info line (`full lobby: refused N of M`) is its summary. The built-in filter's N78 limiter (`runtime/log/rate_limiter.h`) caps the hold line at 3 per 5 s for one line text, then writes a counted `[NEVR.LOGFILTER] repeated count=<n> window_s=<t>` line |
| `[NEVR.MATCH]`        | What a PC client did with a lobby session success and what became of a join the game queued (`patch/queued_join_log.h`, `patch/queued_join_log_rules.h`, #2163): one Info `session success` line per success with `status_at_arrival`, `status_after`, `session` (the game's own id text, `none` for the nil id), `action` (`joined`, `queued`, `ignored`, `unclassified`) and `reason`; one Info `queued join acted on` line when the game's "Leave For Match" runs, with `result` (`started`: a join request went out for the queued id; `started_nothing_queued`: one went out with no id queued; `not_started`: none went out; the game's own leave set the status to 0, but the queued id stays in the buffer, so a later Leave For Match could still send it); one Info `queued join dropped` line when the lobby status leaves 7 for anything but 8, with `status_to` and `by` (`SwitchTo`, or `End`, which writes status 0 directly; the End that Leave For Match itself runs is not a drop; no join request was sent for the queued session, and its id stays in the buffer, so a later Leave For Match could still send it). Statuses are the game's lobby status numbers (4 creating, 5 finding, 6 joining, 7 join queued, 8 join started). Never a player name or account id; the hook lines carry the expected and actual prologue bytes on a mismatch (Rule 6) |
| `[NEVR.RENDER]`       | The render configuration of a PC client: one `render_config` line at the first rendered frame and one for every change, with the GPU and the rating score the auto-selector reads (`gpu_score`), headset, refresh rate, render target and the game's graphics settings, plus the hooks' own install lines, a one-time `settings_trace` line, and one `gpu_score kept|filled|unrated` line a run, which says the score the selector read and, when unrated, why (`patch/render_config.h`, `patch/render_config_hook.h`, `patch/gpu_score.h`, ADR 0022, #1419) |
| `[NEVR.HOST]`         | The `BugSplat64.dll` host's own JSONL records, in the run's main log (Rule 17): attach decisions, runtime load, crash dump, crash report send (`event` `crash_send`, #1689), the console notice that follows a `game_stop` (`event` `console_notice`, #1533: `reason`, and `written`, whether a console took the plain line), self-update's swap at start (`event` `update_swap`, ADR 0024 section 8: `outcome`, `reason`, `from`, `to`, `files`, `elapsed_ms`), its rollback of a release that did not start (`event` `update_rollback`: `mode`, `outcome`, `reason`, `from` the failed release, `to` the restored one, `boot_attempts`, `files`, `elapsed_ms`; `event` `update_trial`: one per start that loads a pending release without deciding a rollback, `outcome` `counted` or `not_counted`, `reason`, `release`, `boot_attempts`) and the crash capture's marker for it (`event` `crash_marker`: `outcome`, `win32_error`, `path`, `thread`). On Quest the shim's crash handler writes the same event into the run's log through a descriptor opened at arm time (`outcome`, `path`, `thread`, and `errno` in place of `win32_error` on a failed marker; Info when written, Warning when failed). The value of the record's `tag` field; the host writes no `Log()` line |
| `[NEVR.STOP]`         | The one line the `BugSplat64.dll` host writes to standard error when it stops the game or leaves it running without `nevr-runtime.dll` (`runtime/host/stop_line.h`, #1252), with the same facts in the host log. The value of the line's `tag` field; fields and exit codes in "The `NEVR.STOP` line" below |
| `[NEVR.UPDATE]`       | The runtime's half of PC self-update (`lifecycle/update_*.cpp`, ADR 0024 sections 3, 6 and 8, #1200): `update disabled reason=<dev_build\|flag\|config\|host_cannot_swap\|no_root>` once per run; one `update check` line per check with `channel` (always set: the `update.channel` the player named, else `stable`), `channel_source` (`config` when `update.channel` names a known channel, `default` when it is absent, empty or names no known channel, and the check then runs `stable`), `config_channel_rejected=true` in the last case, `current`, `target`, `direction`, `action` (`none`, `staged`, `blocked`, `failed`), `reason` and `elapsed_ms`; one Warning `update channel ignored` with `key=update.channel`, `reason=not_a_channel`, `channel=stable` and `consequence=runs_stable_channel` when `update.channel` names no known channel (the value is never logged; an absent or empty value logs nothing); `update verify` per staged file with `path`, `version`, `ok` and the verifier's `reason`; `update published` with `version` and `files`; `update confirmed` with `version`, `after_ms` and `role`; `update confirm skipped` with the `reason`. A reason is a word; the core's own error text is never a field (Rule 4), it is in `logs\nevr-update.jsonl` (`[NEVR.INSTALL]`) |
| `[NEVR.LOGSEND]`      | The player log upload (`core/log_send.h`, ADR 0030, #1788): one Info line per tap with the file names and sizes, one Info line with the status and the code, a Warning with the status and the transport error or HTTP status on a failure. Never the text of a log, the body or the answer |
| `[NEVR.INSTALL]`      | The core installer's own JSONL run log (`installer/`, ADR 0023): one record per event, appended, never truncated; the value of the record's `tag` field. Never carries a token or a response body |
| `[NEVR.QUESTBUILD]`   | The Quest store build's host tools (`nevr_quest_obb_extract`, `tools/quest_store_build.py`, `tools/quest_store_install.py`, ADR 0042): one JSON line per step on standard output, with `schema`, `ts`, `level`, `tag`, `event` and the step's own fields (digests, byte counts, `ms`); a refusal is the event `refused` with a `code` and a `detail`. Never a key, a passphrase or file contents |
| `[server_timing]`     | Server tick-rate / timing patches             |

**Rule:** If you add a new component, add its tag to this table. If you
are unsure which tag to use, use the nearest existing tag and note it
for review.

### The `NEVR.STOP` line

Every way the host stops the game, and every attach that leaves the game running without the runtime, writes one JSON
object on one line to standard error, once per run, when the process has a standard error handle that takes the write
(`PutStopLine` writes nothing without one). A `-server` operator has a console and no dialog; this is what they read.
The host's records in the main log (Rule 17) carry the same facts whether or not the line is written: in the `game_stop`
record when the host ends the process, and in a `host_not_attached` record when the game keeps running. The line is
built in a fixed buffer (`JsonLine`, no heap, no lock) and written with one `WriteFile`. The exit codes do not change.

| Field             | Meaning                                                                                              |
| ----------------- | ---------------------------------------------------------------------------------------------------- |
| `tag`             | `NEVR.STOP`                                                                                          |
| `ts`, `pid`       | UTC millisecond stamp and process id, as in every host record                                        |
| `event`           | `stop`                                                                                               |
| `stopped`         | `true` when the host ends the process; `false` when the game keeps running without the runtime       |
| `code`            | The exit code, as a number. Absent when `stopped` is `false`                                         |
| `reason`          | One token from the table below                                                                       |
| `host_version`    | The version in the host's own `NEVR-BUILD <version> <commit40>` literal                              |
| `runtime_version` | The version in `nevr-runtime.dll`'s literal when the host read the file, else `not loaded`           |
| `detail`          | What is wrong and where, in words: the path searched, the verifier's own words, the Win32 error or the ABI status. When the runtime is absent from the nEVR root and a `nevr-runtime.dll` sits beside `BugSplat64.dll`, it names that folder, says the host does not load that file and names the root to move it to. A piece that does not fit the detail's buffer is left out whole and the detail ends with `[detail incomplete: a path did not fit]` |
| `log`             | The full path of the host log file that accepted the record (the one destination; a record the main log refused goes to standard error and names no file); the record and the line name the same file. Empty when no log file did |

| `reason`                 | `stopped` | `code`                    | Meaning                                                                         |
| ------------------------ | --------- | ------------------------- | ------------------------------------------------------------------------------- |
| `runtime_absent`         | `true`    | 78                        | No `nevr-runtime.dll` in the nEVR root                                          |
| `runtime_refused`        | `true`    | 78                        | The signature check refused the file, or it could not be read; it is never loaded |
| `dependency_load_failed` | `true`    | 78                        | A DLL that `nevr-runtime.dll` imports could not be loaded                       |
| `load_failed`            | `true`    | 78                        | `LoadLibrary` failed for another cause                                          |
| `missing_entry`          | `true`    | 78                        | The file has no `NEVR_GetRuntimeApi` export                                     |
| `null_descriptor`        | `true`    | 78                        | `NEVR_GetRuntimeApi` returned no descriptor                                     |
| `abi_rejected`           | `true`    | 78                        | The descriptor's ABI version or size was rejected                               |
| `init_failed`            | `true`    | 78                        | `initialize` returned non-zero or threw                                         |
| `update_blocked`         | `true`    | 78                        | A self-update left the nEVR root unfinished and this start could not finish it (ADR 0024): nothing was loaded; `update_reason` in `game_stop` and `detail` name why (`lock_timeout`, `bad_journal`, `journal_unreadable`, `reparse_point`, `move_failed`, `internal_error`, and from a rollback that cannot go back: `no_previous`, `previous_unverified`, `runtime_in_use`, `runtime_not_writable`, `rollback_blocked`, `state_unreadable`, `pending_unreadable`) |
| `no_path`                | `true`    | 78                        | No nEVR root could be formed (no `%LOCALAPPDATA%` that fits)                    |
| `unsupported_image`      | `true`    | 3762421763 (`0xE0420003`) | The process image is not the supported `echovr.exe` build (the image guard)     |
| `host_not_attached`      | `false`   | none                      | The image check, the prologue check or the hook install failed: no detour was installed and the game runs without the runtime. `detail` names the step |

---

## Level Guidelines

| Level   | When to Use                                                                 | Production |
| ------- | --------------------------------------------------------------------------- | ---------- |
| ERROR   | Something is broken and the operator SHALL act. Crash dump, protobuf parse   | Always on  |
|         | failure, module init failure, unrecoverable state.                          |            |
| WARNING | Degraded but running. Hook install failure, config key missing, login       | Always on  |
|         | failure (retryable), retry attempt, suppressed NoNetwork transition.        |            |
| INFO    | **Summary, not narrative.** One line per event that tells the operator       | Always on  |
|         | WHAT happened and whether it succeeded. Startup complete, connection         |            |
|         | established, login succeeded, config loaded, plugin set loaded (count).      |            |
|         | The per-item detail lives at DEBUG; INFO gets the aggregate.                |            |
| DEBUG   | **Narrative detail.** Per-item descriptions, per-request data, on-disk      | **Off**    |
|         | state, pointer values, hex dumps, per-frame counters, per-connection         |            |
|         | diagnostics. The individual boot-step lines (`[NEVR.BOOT] installing X`)    |            |
|         | live here; INFO gets the summary (`boot complete: N hooks`).                |            |

**The level a record carries.** A record's `level` is the level its line was given, mapped in one place,
`src/core/log_level.h` (`nevr_log_level`): the game's CLog levels and `EchoVR::LogLevel` are one numbering (1 debug,
2 info, 4 warning, 8 error; echovr.exe `CLog::DefaultHandler` 0x1400eba20), written `debug`, `info`, `warn`, `error`.
A level with no name is written `unknown` with the number beside it (`level_raw` in the filter's record,
`log/run_log_record.h`; `unknown; level_raw=<n>` after the tag of a boot line); it is never written `info`, and
`min_level` never drops it. A boot line states its level after its tag (Rule 12); one that states none is recorded
`unknown`. The game's error dialog (echovr.exe 0x1400ea730, the box that says the game cannot start) logs its title
and message at info; the runtime hooks it (`log/error_dialog_level.h`), and a line logged while it runs is recorded at
`error` with `game_level` keeping the level the game gave it.

**Anti-patterns by level:**

- **ERROR used for routine failures:** A login rejection with a
  well-defined error code is WARNING, not ERROR. ERROR means "the
  process may not be able to continue." A retryable network timeout is
  WARNING, not ERROR.
- **INFO used for per-item detail:** Individual hook installs,
  per-connection TLS diagnostics, per-frame counters, hex dumps of
  game state — these are DEBUG. INFO is the summary, not the
  narrative. If an operator needs the per-item breakdown, they enable
  DEBUG.
- **WARNING used for expected conditions:** "No plugins directory
  found" on a fresh install is INFO, not WARNING. WARNING means
  "something is not right but the system can cope."
- **DEBUG used for state transitions:** "Connected to ServerDB" is a
  state transition. It is INFO, not DEBUG. The operator needs to know
  when connectivity is established or lost.

---

## Rules

The printf examples in these rules show what a record carries, in the form
the code uses today. Each `key=value` token in them is a field, which the
structured call (ADR 0027) writes as its own JSON key with its own type,
and the leading tag is the record's `tag` key.

### Rule 1: Every log line is a structured claim

Every record carries four things. A record missing any of these is
**naked** and is noise.

1. **WHAT** — the event that occurred (connected, disconnected, failed,
   registered, injected, redirected, loaded, crashed): the record's `event`.
2. **WHERE** — the subsystem tag (see Subsystem Tags table): the record's `tag`.
3. **IDENTIFIER** — the traceable entity (connection index, session ID,
   XPID, server ID, request ID, module name, URI): a field.
4. **OUTCOME** — the result (success/error code, bytes transferred, old
   state -> new state, duration, count): a field.

```cpp
// BEFORE (naked — no identifier, no outcome)
Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] Connected to server");

// AFTER (carries WHAT=connected, WHERE=[NEVR.GAMESERVER], ID=uri, OUTCOME=success)
Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] websocket connected uri=%s conn_id=%d",
    uri, connIndex);

// AFTER, structured (ADR 0027): the event, the tag and each field are JSON keys
Log(Level::Info, Tag::GameServer, "websocket_connected",
    {Str("uri", UrlForDiagnostics(uri)), Int("conn_id", connIndex)});
```

**Where:** This rule applies to every `Log()` call site.

### Rule 2: XPID SHALL be logged at login

The login/acquisition path SHALL log the full platform-identity string
being used. The XPID is the external identifier that ties a log session
to a specific user account — it is the single most important identifier
in the log.

```cpp
// BEFORE — numeric account ID only, no platform prefix or full XPID
Log(EchoVR::LogLevel::Info,
    "[NEVR.WS] Injected LoginRequest (OVR-ORG-%llu, %zu bytes)",
    (unsigned long long)discordId, loginMsg.size());

// AFTER — full XPID string, connection index, byte count
std::string xpid = platformPrefix + "-" + std::to_string(accountId);
Log(EchoVR::LogLevel::Info,
    "[NEVR.WS] login injected xpid=%s platform=%d conn=%d (%s) size=%zu",
    xpid.c_str(), platformCode, connIdx, ConnLabel(connIdx), loginMsg.size());
```

The platform prefix SHALL be derived from the actual platform code in the
login payload, not hardcoded. Platform codes are the game's own
1-indexed numbering (STM=1, DSC=2, XBX=3, OVR_ORG=4, OVR=5, BOT=6, DMO=7);
code 2 is "PSN" in the game's string table and reads "DSC" after the runtime rewrites it.
The bridge logs in as OVR_ORG (code 4), so its XPID is `OVR-ORG-<id>`, except
when the game marks the client No VR (bit 20 of the game's flag word, which
the stock login also reads to send the "N/A" HMD serial): that client logs in
as DMO (code 7) and its XPID is `DMO-<id>`. A login as DSC (code 2) would
produce `DSC-<id>`. `login platform=<code> (<prefix>) no_vr=<0|1> game_flags=0x<hex>`
precedes the `login injected` line and records the flag word the choice was
made from.

**Where:** the injection site is `InstallWebSocketBridge` in
`src/runtime/compat/ws_bridge.cpp` (the `login injected xpid=` log line).

### Rule 3: Silence is not success

A subsystem that produces no log lines is indistinguishable from one
that never ran. Every significant state transition SHALL produce a log
line at the point of transition.

The following transitions are **mandatory** INFO-level log points:

- **Startup:** component initialized, hooks installed, config loaded,
  modules/plugins loaded (each with name and version).
- **Connectivity:** WebSocket connected (with URI and connection index),
  WebSocket disconnected (with numeric close code), WebSocket error (with
  numeric HTTP status/retry fields where available).
- **Registration:** registration request sent (with message type and
  size), registration success received (with server_id),
  registration failure received (with error code and message byte count).
- **Login:** login request injected (with XPID, connection index, and
  size), login success received, login failure received (with status
  code and message byte count).
- **Session:** session created, session started, session ended (each
  with session ID).
- **Shutdown:** component shutting down, hooks removed, connections
  closed.

A component that initializes silently is a component whose failure is
undetectable. Every `Init()` function SHALL log at entry and exit, with
the exit log including success/failure and any relevant state.

### Rule 4: Remote text and response bodies are not log fields, except what this rule names

HTTP response bodies, JSON parser exception text, protobuf error messages,
WebSocket close/error reasons, and callback exception text can echo secrets or
user supplied content. Do not log these values, even at Debug. Keep the
operational signal by logging numeric status/error codes, bounded byte counts,
retry counts, and stable event markers. Three things are logged as values:

- A URL is logged whole, through `UrlForDiagnostics` (userinfo, query and
  fragment included; control characters are written as %XX so one URL is one
  line).
- A network address that parsed (an IP, a port, an endpoint of them) is logged
  as it is.
- A peer's endpoint or lobby id that did not parse, which the operator needs to
  see why a session success was refused, is logged through
  `nevr_remote_text::Escape` (`src/core/remote_text.h`) as a quoted value:
  at most 64 bytes of it, always inside double quotes, each non-printable
  byte, each backslash and each double quote written as `\xNN` (Rule 15's
  `Value` quotes only a value that needs it and writes `\"`, so the two differ), so the text
  cannot end its own field or start another, with its full length beside it
  (`endpoint_len=<n>`, `lobby_len=<n>`, so a cut value says so).

Any other text from a peer stays out of the log. Preserve the original response
and request bytes for protocol handling; this rule changes diagnostics only.

### Rule 5: Noise is a defect

echovr-native log lines are noisy. The built-in log filter exists to suppress
them. If noise is
reaching the production log, the filter is broken and that is a defect.

What constitutes noise:

- **Repeated identical lines.** A log line that appears more than once
  per second with identical content is noise. Use rate-limited summary
  logging instead ("X repeated N times in the last T seconds").
- **Lines with no structured fields.** A log line that carries only a
  free-text message with no identifier, no subsystem tag, and no outcome
  is noise. See Rule 1.
- **Game-native lines that nEVR doesn't annotate.** Lines from
  `echovr.exe` that pass through unmodified, without an nEVR subsystem
  tag or structured wrapper, are noise. The log_filter SHALL suppress
  these in production server builds.
- **Per-item detail at INFO level.** Per-frame, per-tick, or per-connection
  diagnostics at INFO are DEBUG. INFO gets the summary; DEBUG gets the
  narrative (Rule 12).
- **Hex dumps, pointer values, and raw binary at INFO level.** These
  are DEBUG, gated by a verbosity flag.

**Filter audit checklist:**
1. Verify the built-in log filter is capturing game lines (its health line
   reports `game_lines=`; a zero-game-lines warning names its cause: hook not
   installed, hook target taken by another module, or the game idle or blocked)
   configuration.
2. Capture a representative server log from a live session.
3. Count lines per subsystem tag; any tag with >50% of total lines is a
   candidate for rate-limiting or DEBUG demotion.
4. Identify any game-native line (no `[NEVR.*]` prefix) appearing more
   than once per 10 seconds — add a suppression rule.
5. After tuning, re-capture and verify that >80% of lines carry a NEVR
   subsystem tag and a traceable identifier.

### Rule 6: Hook failures are WARNINGS, not silent drops

Hook installation failures (wave0, MinHook, prologue validation) SHALL
be logged at WARNING level with:

- The target address (hex VA).
- The expected prologue bytes (hex).
- The actual bytes at the target (hex).
- The hook name or purpose.

```cpp
// BEFORE (insufficient — missing expected/actual bytes)
Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] Failed to hook function at 0x%llX", targetVa);

// AFTER
Log(EchoVR::LogLevel::Warning,
    "[NEVR.PATCH] hook failed name=%s va=0x%llX expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x",
    hookName, targetVa,
    expected[0], expected[1], expected[2], expected[3],
    actual[0], actual[1], actual[2], actual[3]);
```

At boot completion, aggregate all hook failures into a single summary
line:

```
[NEVR.PATCH] hooks installed: %d succeeded, %d failed (failed: %s)
```

Failures that are benign (target address changed between binary builds,
function removed) SHALL still be logged; an operator seeing a new failure
in the summary cannot distinguish "this was always failing" from "this
just started failing" without a baseline.

**Where:** `src/runtime/patch/binary_bug_fixes.cpp`,
`src/runtime/patch/headless_graphics.cpp`,
`src/runtime/patch/resource_override.cpp`, and
`src/runtime/log/builtin_filter.cpp`.

### Rule 7: The Log() function is the single entry point

`Log()` in `src/core/logging.h` is the mechanism: the structured form of
ADR 0027, and the printf form `Log(EchoVR::LogLevel::level, "format %d", val)`
for a call site not yet migrated. This standard defines what a record
carries and what level to use. No other output mechanism is permitted.

```cpp
// Good — uses Log(), carries all four fields
Log(EchoVR::LogLevel::Info,
    "[NEVR.GAMESERVER] registration response server_id=%llu ip=%s",
    (unsigned long long)serverId, ipAddress.c_str());

// Good — the same record, structured (ADR 0027); a 64-bit id is a string
Log(Level::Info, Tag::GameServer, "registration_response",
    {Id("server_id", serverId), Str("ip", ipAddress)});

// Good — uses FatalError for unrecoverable termination
FatalError("Required module missing", "ws_bridge");

// Bad — never do this
printf("registration response server_id=%llu\n", serverId);
fprintf(stderr, "error: %s\n", what());
OutputDebugStringA("got here");
std::cerr << "failed" << std::endl;
```

### A record's fields are JSON keys (ADR 0027)

A record SHALL be one JSON object on one line: the header keys `schema`, `ts`,
`run` (N80), `level`, `tag` and `event`, an optional `msg`, then each field as
its own key with its own JSON type. A field SHALL NOT be written as text, as
`key=value` text or as JSON inside `msg`; `msg` is a literal sentence that
states the consequence (Category G), never data. The run log is the one file
stream (the built-in filter, `src/runtime/log/builtin_filter.cpp`); the console
line is a rendering of the record, not a second log.

The reason: a record whose subsystem, event and identifiers are prose inside
`msg` can be read only by a regex, and its values have no types. journald's
field list says its `MESSAGE=` "is not supposed to be parsed for metadata", and
the OpenTelemetry log data model keeps a record's Body apart from its
Attributes. ADR 0027 gives the schema, the call, the console rendering, the
migration of every `Log()` call and the prior art.

Today the run log's records (`WriteFileRecord`) carry `ts`, `run` and `level`
and put the whole line in `msg`, and our lines reach that file through the
game's logger (`EchoVR::WriteLog`, captured by the filter's `CLog::PrintfImpl`
hook). ADR 0027's first stage adds the header keys and writes our records
without the game's logger; each migration then moves a call's fields out of
`msg`.

### Rule 8: State transitions log FROM -> TO

Every state machine transition SHALL log both the old state and the new
state. The operator cannot diagnose a stuck state machine from a log
that only says "state changed."

```cpp
// BEFORE (no FROM state)
Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] Session state changed to: started");

// AFTER
Log(EchoVR::LogLevel::Info,
    "[NEVR.GAMESERVER] session state transition from=%s to=%s session_id=%s",
    oldStateName, newStateName, sessionId.c_str());
```

This applies to:
- NetGame state transitions (loading root -> logging in -> logged in ->
  loading global -> lobby).
- WebSocket connection state (disconnected -> connecting -> connected ->
  disconnected).
- Session lifecycle (created -> active -> ended).
- Game mode transitions (lobby -> pregame -> playing -> postgame ->
  lobby).

### Rule 9: Connection-scoped events carry the connection index

Every log line that relates to a specific WebSocket connection SHALL
include the connection index (`conn=%d`). Connections are identified by
index in the ws-bridge (0 = a config socket, 1 = the login socket, 2 and up =
the sockets that share the login session). The index is the slot the socket
took, decided by the request target it asked for (`/config`, `/login`), not by
the order it connected in; the `game socket admitted` line records the target,
the role and the basis for each socket. Without the index, an operator cannot
correlate the connect, message, and disconnect events for a single connection.

```cpp
// BEFORE (no conn index — which connection?)
Log(EchoVR::LogLevel::Info, "[NEVR.WS] Remote open: %s", uri.c_str());

// AFTER
Log(EchoVR::LogLevel::Info, "[NEVR.WS] remote opened conn=%d uri=%s",
    connIdx, uri.c_str());
```

### Rule 10: Error paths log the error code

Every ERROR or WARNING log line that reports a failure SHALL include the
error code that caused it. `"Failed to load module"` without the
`GetLastError()` value is not actionable — the operator cannot
distinguish "file not found" from "access denied" from "out of memory."

```cpp
// BEFORE (no error code)
Log(EchoVR::LogLevel::Error, "[NEVR.MODULE] Failed to load %s", name);

// AFTER
Log(EchoVR::LogLevel::Error,
    "[NEVR.MODULE] load failed name=%s error=%lu path=%s",
    name, GetLastError(), dllPath.c_str());
```

### Rule 11: Config decisions logged at load time

Every config decision that affects runtime behavior SHALL be logged at
INFO level when it is loaded. Log the key and a safe summary, not secret
values. This includes:

- CLI flags (`-server`, `-headless`, `-timestep`, `-telemetry`).
- Config-file overrides (arena round time, mercy score, and service URLs).
- Service redirects (each key and its source and destination URL).
- Module/plugin load decisions (loaded, skipped, failed).

The log is the only record of what configuration decisions the process is
running with. If a decision is not logged, the operator must guess whether
it was applied.

### Rule 12: Bootstrap log lines carry a level prefix

The runtime boots under the DllMain loader lock, where the game's CLog is not
usable. The boot phase runs from `nevr_boot_log_tee::Init()` to
`nevr_boot_log_tee::Close()`, and in it `Log()` itself reports through the boot
tee (stderr and the main log, Rule 17): `Init()` sets `Log()`'s boot sink
(`SetBootLogSink` in `src/core/logging.h`) and `Close()` clears it. Code that
runs both during boot and after it calls `Log()` and never branches on the
phase.

`Log()` in the boot phase puts the level after the subsystem tag
(`[NEVR.PATCH] warn; hook FAILED ...`). A direct
`nevr_boot_log_tee::TeeFprintf` call, for code that runs only in the boot
phase, SHALL embed its level in the format string the same way, so boot lines
are distinguishable from timestamped `Log()` output:

```cpp
// BEFORE (no level — indistinguishable from any other bootstrap line)
nevr_boot_log_tee::TeeFprintf("[NEVR.BOOT] installing crash recovery hooks...\n");

// AFTER
nevr_boot_log_tee::TeeFprintf("[NEVR.BOOT] info; installing crash recovery hooks...\n");
```

The level prefix (`debug;`, `info;`, `warn;`, `error;`) bridges the gap
until the game logger is usable. After the boot phase, all output SHALL use
`Log()`: `TeeFprintf` is a bootstrap mechanism only. A structured record
(ADR 0027) carries its level in its `level` key and has no prefix; the prefix
belongs to printf text only, and goes with it.

### Rule 13: INFO is summary, DEBUG is narrative

Every event that produces multiple log lines SHALL follow this pattern:

- **INFO:** one line that says WHAT happened and the outcome. The
  operator reads INFO to understand system state at a glance.
- **DEBUG:** the per-item narrative that explains HOW it happened.
  Individual steps, measurements, and decisions that the operator only
  needs during deep diagnosis.

```
// INFO — one summary line
[NEVR.PATCH] boot complete: 14 hooks installed, 1 deferred, 1 known-failed
  (optional target unavailable; patch skipped), 0 unexpected

// DEBUG — per-item narrative (gated behind DEBUG level)
[NEVR.BOOT] debug; installing crash recovery hooks
[NEVR.PATCH] debug; CreateProcessA hook installed (crash reporter disabled)
[NEVR.PATCH] debug; CreateProcessW hook installed (crash reporter disabled)
[NEVR.PATCH] debug; ExitProcess hook installed (prevents crash reporter termination)
...
```

This applies to boot sequences, plugin loading, connection setup, and
any multi-step operation. If there are N items, INFO gets one summary
line with the count; DEBUG gets the N individual lines.

### Rule 14: Sensor-encoded level decisions are revisable

Sensors that pin a log level (e.g. "this message SHALL be Debug") encode
a past decision, not a permanent law. When the logging standard evolves,
a sensor that contradicts the current standard is a sensor that needs
updating — not a reason to violate the standard.

If you change a log level and a sensor blocks it, update the sensor in
the same commit. The sensor exists to prevent *drift*, not to prevent
*deliberate revision*.

### Rule 15: Plugins log through the host

A plugin's lines go to the host's `Log()` through `ctx->log` (`NevrLogFn` in
`sdk/include/nevr/plugin_interface.h`, API v6), so they reach the same file, the same filter and the
same level control as the host's own lines. A plugin does not write to stderr, which the host does not
collect, and does not open its own log file. `sdk/include/nevr/plugin_logger.h` is the way to
call it (`PluginLogBind(ctx)` in init, then `PluginLog`, `PluginLogWarning`, `PluginLogError`,
`PluginLogDebug` or `PluginLogFields`).

- **Before the bind.** A line logged before `PluginLogBind(ctx)` is held in memory and written through the host when
  the bind succeeds, in the order it was logged (`plugin_logger.h`). Only a bind that finds no host log writes the held
  lines to stderr.
- **Tag and identity.** The host writes `[NEVR.PLUGIN] plugin=<id> <message> <key>=<value> ...`. `<id>`
  is the host's name for the plugin (the `name` of its `config.yaml` entry), not text the plugin
  chooses, so one plugin cannot write as another and an operator can filter on `plugin=`.
- **In the file.** Today that line is one `Log()` text. Under ADR 0027 the record carries `tag`
  `NEVR.PLUGIN`, `plugin` (the id, set by the host), `event` `plugin_line`, the message as `msg` and
  each field as its own key with a string value; the console line stays as shown above, and the
  plugin ABI does not change.
- **Level.** The plugin names one of `NEVR_LOG_DEBUG`, `NEVR_LOG_INFO`, `NEVR_LOG_WARNING`,
  `NEVR_LOG_ERROR`; the Level Guidelines apply to a plugin as they do to the host. A level outside the
  range is logged as a warning that says so (`level_invalid=<n>`).
- **Fields.** Identifiers and outcomes go in key/value fields (Rule 1), not in the message text. A
  value with a space, `=` or a quote is quoted; a key is `[A-Za-z0-9_.-]`.
- **Message is text.** It is never a format string on the host side. Control characters become
  spaces, so a plugin cannot start a second line, and message, keys and values are capped so a line
  fits the 2048-byte buffer `Log()` uses before the game logger exists; fields past the cap are counted
  in `fields_dropped=<n>`.
- **When.** A plugin has a host log from its init callback (`NevrPluginInit` or `NevrPluginInitEx`)
  on, from any thread, including from `NevrPluginShutdown` with the id and function it kept. There is
  none before init (no context exists) and none from `DllMain`, which runs under the loader lock. A
  host older than v6 passes a context that does not cover `ctx->log`; the plugin logger then falls back
  to stderr (`<prefix> <LEVEL> <message>`), which that host does not collect.
- **Not provided.** A per-plugin log file, and rate limiting or log-once helpers. A plugin that logs
  per frame keeps its own cap (Rule 5, Rule 13).

**Where:** `src/runtime/ext/plugin_loader.cpp` (`HostPluginLog`), `src/runtime/ext/plugin_log.h`.

### Rule 16: The bridge records the lobby requests the client sends and the answers it gets

The bridge writes one Info record for each lobby message that decides where the player ends up, on a client or a server (the PC bridge writes
all four lines; the Quest router writes the two session lines), so a tester's log answers "how many join attempts did this client make, and what did each get". All four lines carry
the tag `[NEVR.WS]` and the connection index (Rule 9):

```
[NEVR.WS] lobby find requested conn=2 mode=<name or 0x..> entrants=3 accounts=OVR-ORG-1,OVR-ORG-2,OVR-ORG-3 current_lobby=<GUID or none> group=<GUID>
[NEVR.WS] lobby join requested conn=3 lobby=<GUID> entrants=1 accounts=OVR-ORG-1
[NEVR.WS] lobby session success conn=3 lobby=<GUID> group=<GUID> party_id=<n|none> party_size=<n> party_leader=<yes|no|unknown> last_request=<find|join|none> last_request_age_ms=<n|none> request_outstanding=<yes|no>
[NEVR.WS] lobby session failure conn=3 code=8 reason=lobby_full group=<GUID> message_bytes=<n> party_id=<n|none> party_size=<n> party_leader=<yes|no|unknown> last_request=<find|join|none> last_request_age_ms=<n|none> request_outstanding=<yes|no>
```

- **Ids, not names.** A lobby or group is its GUID in upper case and the Windows layout, the text the service
  writes as the party data's `lobbyid`; an entrant is its XPID. `current_lobby=none` is a find from no lobby.
- **The outcome is the code.** `code` is the number in the frame and `reason` is the game's own name for it
  (echovr.exe 0x14017d380, `CR15NetClientLobby::LobbySessionFailureCB`: 0 to 13, `lobby_full` is 8); a number
  outside 0 to 13 reads `unknown`. A failure frame carries no lobby id, so a session record names the request it
  answers through `last_request` (below), not through its `conn`.
- **The party and the request a session record names.** `party_id`, `party_size` and `party_leader` are the party
  state when the record is written: `party_id=none party_size=0 party_leader=no` outside a party; `party_leader` is
  `yes` when the owner is the local account, `no` when another account owns the party, and `unknown` while either
  id is still zero. `last_request` is the last find or join the game sent on this client, on any connection, and
  `last_request_age_ms` is the time from that request to this answer (`0` when the clock went backwards).
  `request_outstanding=yes` only for the first answer to that request, so a second answer reads `no`. With no
  request sent since the process started, the three request fields read `none`, `none` and `no`. An answer whose
  record the rate limit suppresses still takes its request (see Rate), so the next written record is correct.
- **Remote text is not a field** (Rule 4). The settings JSON of a request and the message of a failure are
  never read out. A failure's message is counted instead: `message_bytes=<n>` is the number of its bytes before
  the NUL, at most the field's 64, and `0` when the message is empty or absent.
- **A frame the decode cannot read** is a Warning, `lobby <find request|join request|session success|session
  failure> could not be read conn=<n> payload_bytes=<n>`. Nothing is read past the frame's end.
- **Both run modes.** The records are written on a dedicated server as on a client: the same frames reach
  `ObserveSocialFrames` in `src/runtime/compat/ws_bridge.cpp` in either mode, and the per-message lines of
  `LogFrameMessages` are Debug in both (Rule 13).
- **Rate.** The bridge cannot bound how often the game sends a request: its party-follow loop runs from the
  game's own update. Each kind (find, join, success, failure) writes at most 10 records per 10 s window and
  counts the rest. The next lobby frame of any kind after the window ends writes
  `[NEVR.WS] lobby frame records suppressed kind=<find|join|success|failure> count=<n> window_ms=10000`, with
  the exact number of records the window did not write, so requests per second are `(10 + count) / 10` for a
  full window.
- **Not covered.** The create request and the legacy-family symbols (`compat/legacy_codec.h`). The Quest target
  writes the two `lobby session` records, from the answers its router hands the game (`compat/session_router.cpp`,
  wired in `src/quest/net/session_bridge.cpp`), with the same text. It writes no find or join record, so a request
  is not logged on Quest, and its limit counts only the success and failure kinds.

**Where:** `src/runtime/compat/lobby_frame.h` (decode, text, limiter, request tracker, party fields, the session
record, and `ClientLobbyRecords`, which both writers use); `LogClientLobbyMessage` in
`src/runtime/compat/ws_bridge.cpp` (PC) and `Router::LobbyAnswersLocked` in `src/runtime/compat/session_router.cpp`
(Quest). Tests: `WsBridgeLobbyFrameLog` in `src/runtime/tests/test_behavioral.cpp`; `LobbyFrameLimiter`,
`LobbyFrameRequests`, `LobbyFrameText` and `LobbyFrameRecords` in `src/runtime/tests/test_lobby_frame.cpp`; the
`lobby records` cases in `src/quest/tests/session_router_test.cpp`. Both suites compare their output with the
expected lines in `src/runtime/tests/lobby_record_golden.h`, so the two writers' bytes are pinned to one text.

### Rule 17: One log — every record of a process goes into one file

A process writes one main log, `<nevr root>\logs\nevr-<UTC time the process started>.jsonl`
(`src/core/run_log_path.h`; `nevr-pid<hex>.jsonl` when the start time cannot be read). The host, the boot phase, the runtime's filter
and the crash path all append to it, so a run is read from one file in time order, and no record waits in a spool to be replayed.
The host DLL and `nevr-runtime.dll` share no memory, so each derives the name from the process's creation time, which is also what
the run id is built from.

- **What marks a writer.** A host record carries `"tag":"NEVR.HOST"`; a boot-phase record carries `"src":"boot"`; a crash line
  carries `"tag":"NEVR.CRASH"` and `"event":"crash_record"`; the filter's own lines carry `ts`, `run`, `level` and `msg`. A reader
  tells them apart by those keys, never by the file.
- **No other place.** When the folder cannot be made or the file cannot be opened (no `%LOCALAPPDATA%`, a path that does not
  fit, a full disk), the record goes to standard error and a count of the records lost is kept and logged once a file opens. It
  never goes to a folder beside the game, to `%TEMP%` or to a second file. A crash writes no text file: the record in the main log
  is the text. Crash dumps and readable crash reports go only to `<nevr root>\crashes`.
- **Appends are whole lines.** A record is one `WriteFile` with `FILE_APPEND_DATA`, taken under an in-process lock and the named
  mutex `Local\nevr-host-bootstrap-log` (`nevr_run_log::kMutexName`), because Wine does not make a `FILE_APPEND_DATA` write atomic
  and the host's crash-report thread appends while the runtime does. The crash path takes no lock and no heap (N70): it writes a fixed
  buffer to a handle opened when the crash path was armed.
- **Rotation keeps the name.** A file that reaches its size or age limit is renamed `nevr-<timestamp>.<n>.jsonl` and the process
  goes on writing its own name, so the host and the crash path never hold a name that has moved.
- **Quest.** The sentinel writes the same shape to `nevr-<timestamp>.jsonl` in `nevr/logs` below the media or the data folder it
  chose (the `sentinel_log_dir` line says which). Logcat keeps receiving every line.
- **Not covered.** The core installer's own run log (`installer/`, ADR 0023) and the game's own `_local\r14logs`.

**Where:** `src/core/run_log_path.h`, `src/runtime/log/run_log_writer.h`, `src/runtime/host/bootstrap_diagnostics.cpp`,
`src/runtime/lifecycle/crash_recovery.cpp` (`BuildCrashRecord` in `crash_record_line.h`), `src/runtime/log/boot_log_tee.cpp`.
Tests: `test_boot_log_routing.cpp`, `test_bootstrap_diagnostics.cpp`, `test_host_crash_capture.cpp`, `test_host_stop_line.cpp`,
`src/runtime/tests/host_crash/host_crash_test.cpp`.

---

## BEFORE / AFTER Reference

These examples are drawn from actual code in the repository. The BEFORE
column shows the current log line; the AFTER column shows the corrected
form, in the printf form; each `key=value` token in an AFTER is a field the
structured call (ADR 0027) writes as its own key.

| Context | BEFORE | AFTER |
| ------- | ------ | ----- |
| Login injection | `"[NEVR.WS] Injected LoginRequest (OVR-ORG-%llu, %zu bytes)"` | `"[NEVR.WS] login injected xpid=%s platform=%d conn=%d (%s) size=%zu"` |
| WebSocket connected | `"[NEVR.SERVERDB] Connected to ServerDB"` | `"[NEVR.WS] websocket connected uri=%s conn=%d"` |
| WebSocket disconnected | `"[NEVR.SERVERDB] Disconnected from ServerDB (code: %d, reason: %s)"` | `"[NEVR.SERVERDB] Disconnected from ServerDB (code: %u) reconnect_count=%u"` |
| Login success | `"[NEVR.WS] LOGIN SUCCESS"` | `"[NEVR.WS] login success xpid=%s conn=%d session=%s"` |
| Login failure | `"[NEVR.WS] LOGIN FAILURE: status=%llu msg=%.*s"` | `"[NEVR.WS] login failed status=%llu message_bytes=%zu"` |
| Hook failure | `"[wave0] FAILED to hook fcn.0x%llX"` | `"[NEVR.PATCH] hook failed name=%s va=0x%llX expected=%s actual=%s"` |
| Config redirect | `"[NEVR.PATCH] Service redirect [%s]: %s -> %s"` | `"[NEVR.PATCH] service redirect key=%s from=%s to=%s"` |
| Module loaded | `"[NEVR.MODULE] Loaded: %s"` | `"[NEVR.MODULE] loaded name=%s path=%s"` |
| Plugin loaded | `"[NEVR.PLUGIN] Loaded: %s v%u.%u.%u (API v%u)"` | Already compliant — carries name, version, API version |
| Plugin line | `fprintf(stderr, "[my_plugin] hook failed %d", rc)` | `PluginLogFields(NEVR_LOG_WARNING, "hook failed", {{"error", "5"}})` -> `"[NEVR.PLUGIN] plugin=my_plugin hook failed error=5"` |
| Registration | `"[NEVR.GAMESERVER] Received registration success via protobuf: server_id=%llu, ip=%s ip_len=%zu"` | Already compliant — carries server_id and ip (an address that parses as IPv4 or IPv6 as written, anything else through `Escape`) with its length |
| State transition | `"[NETGAME] Logging in..."` | `"[NEVR.PATCH] netgame state from=%s to=%s"` |
| Crash dump | `"=== CRASH DUMP ==="` | `"[NEVR.CRASH] exception code=0x%08lX name=%s rip=0x%llX"` |

---

## Log Volume Budget (per-subsystem, per-event)

| Event                    | Level | Max frequency    | Notes                                       |
| ------------------------ | ----- | ---------------- | ------------------------------------------- |
| State transition         | INFO  | Per-transition   | Log FROM -> TO, once per change             |
| WebSocket connect        | INFO  | Once             | Log URI + conn index                        |
| WebSocket disconnect     | INFO  | Once             | Log numeric close code + reconnect count     |
| WebSocket error          | WARN  | Once per failure | Log numeric status/retries + reconnect count |
| Message forward          | DEBUG | Rate-limited     | Summary every N seconds or N messages        |
| Per-frame diagnostic     | DEBUG | Off in prod      | Gated by verbosity flag                     |
| Login injected           | INFO  | Once per conn    | Log XPID + conn + size                      |
| Lobby find/join request, session success/failure (client and server) | INFO | 10 per kind per 10 s, then counted | Rule 16; the count is the suppressed line |
| Registration request     | INFO  | Once             | Log message type + size                     |
| Registration response    | INFO  | Once             | Log server_id + status                      |
| Hook failure             | WARN  | Once per failure | Log VA + expected + actual                  |
| Config value loaded      | INFO  | Once per key     | Log key + value                             |
| Module/plugin loaded     | INFO  | Once per module  | Log name + path/version                     |
| Crash / exception        | ERROR | On crash         | Log code + RIP + register dump              |
| Memory / pointer value   | DEBUG | Off in prod      | Gated by verbosity flag                     |
| Hex dump                 | DEBUG | Off in prod      | Gated by verbosity flag                     |

---

## Hard Stops

A departure from one of these rows is a written debt row made in the same turn, not a block
(`docs/adr/0051-socket-hooks-network-thread-hot-paths-one-implementation-written-debt.md`, rule 5); a log line that departs from a row with no debt row is rejected in review.

| Problem                                      | Why It's a Stop                   | Fix                                                   |
| -------------------------------------------- | --------------------------------- | ----------------------------------------------------- |
| No subsystem tag                             | Can't trace to component          | Give the call its tag (a printf call: the `[NEVR.COMPONENT]` prefix) |
| No identifier                                | Can't correlate events            | Add a field: `conn`, `xpid`, `session_id`, or equivalent |
| No outcome                                   | Can't tell if it worked           | Add success/error code, state transition, or count    |
| XPID not logged at login                     | Can't identify connecting user    | Log the full XPID string                              |
| Hook failure at DEBUG or not logged          | Silent regression in coverage     | Log at WARNING with VA + expected + actual            |
| State transition without FROM state          | Can't diagnose stuck state        | Log old_state -> new_state                            |
| Error without error code                     | Not actionable                    | Add GetLastError(), HRESULT, or status code           |
| INFO in any hot path or per-item detail       | Floods the log                    | Demote to DEBUG; emit one INFO summary line instead.  |
| printf/fprintf/cerr instead of Log()         | Bypasses structured logging       | Use Log() from logging.h.  Exception: `nevr_boot_log_tee::TeeFprintf` before the game logger exists (Rule 12). |
| Game-native line without an nEVR annotation  | Noise                             | Suppress or wrap with structured fields               |
| Identifiers or outcomes only as message text, or JSON or `key=value` text inside `msg` | A reader must regex them out; no types | Pass each as a typed field (ADR 0027); until the call is migrated, a `key=value` token |
| Config value not logged at load              | Configuration is invisible        | Log at INFO with key + value                          |
| Event with no consequence stated (G)         | Reader can't tell why it matters  | State the "so what," not just the "what"               |
| Field name doesn't match its type (H)        | Misleads at a glance, invites bugs | Rename the field or fix the representation             |
| Raw hex/pointer/hash at INFO+ unresolved (I) | No human meaning at that level    | Resolve to a name, or demote to DEBUG                  |
| Same fact stated twice (J)                   | Wastes the reader's attention     | Merge into one line, or delete the redundant one        |
| Ticket ref standing in for an explanation (K)| Reader must leave the log to understand | Put the explanation in the line; ticket is a footnote |
| Message doesn't parse as English (L)         | Actively confusing                | Reread it as a sentence before shipping                |
| Same failure code explained inconsistently across sites (M) | Reader can't tell benign from urgent | Bring every site up to the best existing explanation |

---

## Message Content Quality (Categories G-M)

Everything above this section governs LEVEL (is this INFO or WARNING?) and
structure (does it have a tag, an identifier, an outcome?). A log line can
satisfy every rule above and still be useless: it can state that an event
happened without saying why an operator should care, or dump a raw hex value
a reader can't act on. This section is a second, orthogonal pass — assume
the level is already right and Rule 1's four fields are already present, and
ask instead: **does the line's CONTENT actually tell the reader what they
need?**

Apply these checks to every new `Log()` call, alongside Rules 1-14.

### Category G: State the consequence, not just the event

"X happened" is not the same claim as "X happened, and here is why it
matters." A log line SHALL answer "so what?" in the line itself — a reader
should never need to already know why a hook/patch/handler exists to
understand why its line is there.

```cpp
// BEFORE — an event with no consequence
Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] CreateProcessW hook installed");

// AFTER — the same event, with the reason it exists
Log(EchoVR::LogLevel::Info,
    "[NEVR.PATCH] CreateProcessW hook installed (crash reporter launch blocked)");
```

This is distinct from Rule 1's OUTCOME field (success/fail/count/bytes) —
OUTCOME says whether the event succeeded; Category G says why the event was
worth doing at all. A line can have a perfect OUTCOME and still fail G:
`"hook installed: 1/1 succeeded"` has an outcome, but not a consequence.

### Category H: Match the field's name to what it actually holds

A field name is a promise about type. `_id` implies an opaque identifier, not
a display string. A bare `=1`/`=0` reads as a count or a flag with no way to
tell which. A "count" field that's secretly a bitmask will eventually get
compared with `==` by someone who trusted the name.

```cpp
// BEFORE — success is a bool, printed as if it were a count
Log(EchoVR::LogLevel::Debug, "[NEVR.WS] frame forwarded success=%d", ok);

// AFTER — the name and the representation agree
Log(EchoVR::LogLevel::Debug, "[NEVR.WS] frame forwarded success=%s", ok ? "true" : "false");

// AFTER, structured (ADR 0027) — a JSON true or false
Log(Level::Debug, Tag::Ws, "frame_forwarded", {Bool("success", ok)});
```

Watch especially for the same field NAME used for two different semantic
TYPES across nearby lines in the same file (e.g. `conn=%d` meaning a
login-order index in most of a file, then `conn=%s` meaning a third-party
library's internal connection-id string a few hundred lines later) — that's
Category H even when each individual line is internally consistent.

### Category I: Resolve mechanism dumps to human meaning

Raw hex, pointer values, symbol hashes, or virtual addresses at INFO or
above, with nothing resolved for a reader who isn't the hook's original
author, are noise wearing the clothes of data.

```cpp
// BEFORE — a real finding: hardcoded placeholder bytes presented as real data
Log(EchoVR::LogLevel::Warning,
    "[NEVR.LOGFILTER] hook verify mismatch expected=00000000 actual=%02x%02x%02x%02x status=%d",
    actual[0], actual[1], actual[2], actual[3], status);

// AFTER — the real expected bytes, and a resolved status name
Log(EchoVR::LogLevel::Warning,
    "[NEVR.LOGFILTER] hook verify mismatch expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x status=%s",
    expected[0], expected[1], expected[2], expected[3],
    actual[0], actual[1], actual[2], actual[3], MH_StatusToString((MH_STATUS)status));
```

If a value genuinely can't be resolved to a name (a truly novel symbol hash
with no corpus entry) and has no operational meaning to anyone but the hook
author, that's a real signal too — but the signal is "this belongs at
DEBUG," not "log it at INFO anyway because it's technically data."

### Category J: One fact, one line

Two or more lines stating the same fact twice — a per-item line immediately
followed by a summary repeating the identical count with nothing new, or a
capstone line that adds nothing after the line before it already said it —
SHALL be merged or deleted.

```cpp
// BEFORE — a real finding: the capstone line is unconditional, even when the
// four failure paths above it set g_bootHookFailed and never early-return
Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] All hooks installed");

// AFTER — the capstone reflects what the failure paths above it actually recorded
Log(EchoVR::LogLevel::Info,
    "[NEVR.PATCH] boot hooks: %d installed, %d failed%s", installedCount, failedCount,
    failedCount > 0 ? " — see WARNING lines above for which" : "");
```

Note the AFTER example is *also* an instance of the general fix for
unconditional summary lines: a summary line's truth value must be computed
from the same state the detail lines above it observed, not asserted
independently.

### Category K: Explain in the line; cite the ticket as a footnote

A ticket reference standing in for an explanation forces the reader to go
find and read the ticket to understand a line in front of them right now.
The explanation belongs in the line. The ticket ref, if kept at all, is a
footnote.

```cpp
// BEFORE — reports an unexplained failure count
[NEVR.PATCH] boot complete: 14 hooks installed, 1 deferred, 1 known-failed, 0 unexpected

// AFTER
[NEVR.PATCH] boot complete: 14 hooks installed, 1 deferred, 1 known-failed
  (optional target unavailable; patch skipped), 0 unexpected
```

### Category L: The sentence has to parse

Read the line as an English sentence, not as a template with blanks filled
in. If a word is missing, it doesn't matter how correct the data is.

```cpp
// BEFORE — a real finding; "behind the game's" has no object
Log(EchoVR::LogLevel::Info,
    "[NEVR.PATCH] Console ctrl handler installed (behind the game's until re-armed)");

// AFTER
Log(EchoVR::LogLevel::Info,
    "[NEVR.PATCH] console ctrl handler installed (behind the game's handler in the chain until re-armed)");
```

### Category M: One failure class, one standard of explanation

The same underlying failure code or condition — `MH_ERROR_ALREADY_CREATED`,
a specific `GetLastError()` value, a parse-error path — hit at more than one
call site SHALL be explained to the same standard everywhere it's caught.
When one site says "benign — a sibling patch already owns this address" and
another site hits the identical code with a bare "hook failed," that's not
two findings, it's one finding with an uneven fix. Search for the failure
constant repo-wide before writing the fix; bring every site up to the best
existing explanation, don't write a new one from scratch at each site.

```cpp
// BEFORE — two sites, same MH_STATUS, two different amounts of information
// site A (mode_patches.cpp): explains it
Log(EchoVR::LogLevel::Warning,
    "[NEVR.PATCH] hook already created at 0x%llX — a sibling patch owns this address, one hook wins, benign",
    va);
// site B (binary_bug_fixes.cpp): doesn't
Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] MH_CreateHook failed");

// AFTER — site B brought up to site A's standard
Log(EchoVR::LogLevel::Warning,
    "[NEVR.PATCH] hook create failed va=0x%llX status=%s%s", va, MH_StatusToString(status),
    status == MH_ERROR_ALREADY_CREATED ? " (a sibling patch owns this address, one hook wins, benign)" : "");
```

---

## References

- The `log_filter.dll` *plugin* is superseded by the built-in
  filter and is refused by the loader. `src/runtime/log/builtin_filter.cpp`
  is the shipping path; do not reintroduce the plugin.
- **`AGENTS.md`** — project conventions, `Log()` usage, subsystem architecture,
  and the C++ Mingw Addendum's structured-output rule.
- **`src/core/logging.h`** — `Log()` and `FatalError()` declarations.
- **`src/core/logging.cpp`** — `Log()` implementation.
- **`docs/adr/0027-structured-logging.md`** — the record schema, the structured `Log()` call, the console
  rendering and the migration of every `Log()` call.
