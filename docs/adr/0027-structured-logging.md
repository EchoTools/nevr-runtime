---
# atwd read contract
read: whole
read_via: cat docs/adr/0027-structured-logging.md
audience: all
areas: [logging]
summary: Log(level, tag, event, fields) is proposed to write one JSON record per line, each field its own key, on PC and Quest.
---

# ADR 0027: structured logging: a record names its event, and each field is its own JSON key

Status: proposed. Tracking issue: #841. Two parts are built: the console code-page fix of section 6 (#1295, 33a936c86) and the retention of section 12 (#1296, d939cba88); the record's schema, call and sink are not (`Log` in `src/core/logging.h` is still the printf form). Supersedes the sub-section "`Log()` does not emit JSON, and that is a decision — not an omission" of Rule 7 in `docs/standards/logging.md`; the pull request that adds this record replaces that sub-section and the passages of the standard that present fields as text inside a message. Related: #570 and #1232 (where the boot log is written), #857 and ADR 0012 (logs folder under the nevr root), #579 (Quest sentinel fields), #598 (plugins log through the host).

A call is `Log(level, subsystem, event, {fields})`; the sink writes each field as its own JSON key, never as text or JSON inside `msg`. A record carries a schema version and the run id (N80). PC and Quest write the same record (#841). The console shows each record as one readable UTF-8 line. Tests assert fields, not text.

Moved: `docs/audits/2026-11-27-structured-logging-call-census.md`.

Reason for superseding: the old sub-section kept `Log()` as text because our lines go through the game's logger, and a second JSON format would double every line. The run log is already JSON, written by the filter; it lacks fields as keys. So one stream is written, the filter's run log, through one encoder; the console line is a rendering of the record, not a second log, and our records stop going through the game's `CLog`. Sentence and data are kept apart as journald does (`MESSAGE=` "is not supposed to be parsed for metadata") and OTel does (body apart from attributes).

## Decision

### 1. The call

Header and source in `src/core/`, namespace `nevr_log`, platform-neutral (no `<windows.h>`): the PC runtime and the Quest build compile the same code (`src/quest/CMakeLists.txt` already compiles platform-neutral `src/core/` sources). Call: `Log(nevr_log::Level, nevr_log::Tag, nevr_log::Event, std::initializer_list<nevr_log::Field> = {}, nevr_log::Msg = {}) noexcept`. `Level` is Debug, Info, Warning, Error. `Tag` is one entry per row of the "Subsystem Tags" table of `docs/standards/logging.md`. `Event` and `Msg` are string literals (event: snake_case ASCII, at most 48 bytes); a `std::string` or `const char*` does not convert, so text known only at run time is never an event or a msg. `Enabled(Level)` is one relaxed atomic load. Fields come from named constructors `Str`, `Int`, `UInt`, `Bool`, `Num`, `Hex`, `Id`, `HexBytes`, `Len`, `Fp`; a string is copied into the record before `Log()` returns. Full sketch: `docs/reference/structured-logging-api.md`.

Moved: `docs/reference/structured-logging-api.md`.

Fields are built by named constructors, not braced `{"key", value}` pairs: a `std::uint64_t` is a count, an image address or an identifier, and only the constructor's name says which. With a braced pair the value's C++ type picks the kind: the Quest sentinel's `LogField` writes a `bool` as `0`/`1` and casts a `uint64_t` to `long long`, and a pair type with a `bool` alternative takes every pointer as a `bool` by a standard conversion. zap ("Structured context as strongly typed Field values"), slog (`KindUint64` apart from `KindInt64`) and TraceLogging (`TraceLoggingInt32`, `TraceLoggingString`) type each field at the call. The event name is a literal, as TraceLoggingWrite requires. No constructor takes a pointer value: `Hex` takes an integer, so a heap address needs an explicit `reinterpret_cast` the source check sees, and the deleted `Bool(key, const T*)` overload closes the one implicit conversion. A Debug call with an expensive argument is guarded with `if (nevr_log::Enabled(Level::Debug))`: arguments are evaluated before the call and the API has no macro to skip them (the addendum: "Use the language, not macros").

The printf form `Log(EchoVR::LogLevel, format, ...)` keeps working until the end state (section 9) and gains `__attribute__((format(printf, 2, 3)))`.

### 2. The record

One JSON object per line, UTF-8, flat; a field is never an object, an array, or JSON or `key=value` text inside `msg`. Header keys: `schema` (number, `1`; raised when a header key's meaning or type changes), `ts` (UTC, ISO 8601 with milliseconds and `Z`), `run` (`GetRunId()`, N80), `level` (`debug`, `info`, `warn`, `error`), `tag` (no brackets, `NEVR.WS`; `EVR` on a game line), `event` (snake_case; `text` for a printf call, `game_line` for a game line), optional `msg` (a literal sentence stating the consequence, Category G; for a printf call its formatted text), `src` (`boot`), `plugin`, `fields_dropped`, `fields_truncated`, `record_error`. Every other key is a field of the event. Key table: `docs/reference/log-record-schema.md`.

Moved: `docs/reference/log-record-schema.md`.

One event, one shape: a (`tag`, `event`) pair always carries the same keys with the same kinds (OTel EventName "SHOULD uniquely identify the event structure (both attributes and body)"; messagetemplates: "the template as an event type"). A source check in `tools/tests/` fails a key with two kinds under one pair, which makes Category H (a field's name matches what it holds) a check.

Reserved keys: the header keys cannot be field keys. A literal one at a call site fails the source check; one arriving at run time (a plugin's key) is dropped and counted in `fields_dropped`. The failure key is `record_error`, not `error`, because 33 formats use `error=` as a field; `plugin=` (9 formats, the plugin loader's lines) already means the plugin's id, so it is one key with one meaning that only a plugin cannot set. Precedent: the installer refuses a reserved key (`installer/src/log.rs`); journald trusted fields (underscore prefix) "cannot be altered by client code".

Numbers are quantities; identifiers are strings. `Int`, `UInt` and `Num` write JSON numbers. RFC 8259 holds integers interoperable only in [-(2**53)+1, (2**53)-1], so a 64-bit identifier (an account, a session, a symbol) is `Id` (decimal string) or `Hex` (`0x` string), as protobuf JSON writes every 64-bit integer as a decimal string. NaN and the infinities are not JSON numbers (RFC 8259) and are written `"NaN"`, `"Infinity"`, `"-Infinity"` (protobuf JSON).

UTF-8: every string is checked and an invalid sequence becomes U+FFFD (RFC 8259 section 8.1: "MUST be encoded using UTF-8"; the host's `Wide` and its `nlohmann::json` `error_handler_t::replace` do the same). The run log's escaper `src/core/json_escape.h` passes every byte at or above `0x20` unchecked. Event names, keys and `msg` literals are ASCII (source check); values may be any UTF-8.

Size: a record is encoded into an 8 KiB buffer on the caller's stack (the size the filter uses for one game line); nothing is allocated. A string value over 1 KiB is cut at a character boundary and counted in `fields_truncated`. A record that still does not fit is never written cut: it becomes its header, `event` and `record_error` `record_too_large`.

Encoder: one hand-written encoder generalised from `nevr_host::JsonLine` (fixed buffer, no heap, no CRT formatting; `Num` uses `std::to_chars`). A deviation from AGENTS.md "No hand-built serialization", for the reason `host_json.h` and `hook_log.h` state: the boot and fatal paths cannot allocate. Paid for as they pay: every test parses every record it captures with `nlohmann::json`.

### 3. Subsystem and event: one vocabulary

The `Tag` enum is the standard's "Subsystem Tags" table, row for row; a test in `tools/tests/` fails on any difference. The change that adds the enum adds a row for each tag the code uses and the table lacks (10 at 1ab81980e by row 0027-a's grep of same-line printf formats: `NEVR.ASSET`, `NEVR.COOPAI`, `NEVR.EARLYQUIT`, `NEVR.MIC`, `NEVR.PARTY`, `NEVR.ROOT`, `NEVR.SERVER`, `NEVR.SOCIAL`, `NEVR.TRACE`, `TELEMETRY.DIAG`; Open question 3). The record carries the tag without brackets (as the host writes `NEVR.HOST`); the console shows brackets. A printf call keeps its bracketed tag in its text and the sink reads the tag from there when it is a row of the table. An event name says what happened, in snake_case (`login_injected`, `hook_failed`, `health`); it is unique within its tag and its text is never built at run time.

### 4. Redaction (Rule 4): the safe form is the short form

Rule 4 redaction: the safe form is the short form. Remote text (a response body, a close or failure reason, a parser's or callback's exception text) is passed to `Len`, which writes only its size as `<key>_bytes`. A value that must stay private but must be matched across records (an invite code) is passed to `Fp`: 8 hex digits of a hash salted with the run id, `<key>_fp` (precedent `CodeFingerprint`, `src/runtime/patch/invite_wizard.h`, FNV-1a over a per-run salt). A URL is `Str(key, UrlForDiagnostics(url))` (`src/runtime/log/url_diagnostics.h`), written whole on one line. A secret config value is never a field; its presence is (`Bool("nevr_http_key_set", ...)`).

The source check fails a call whose arguments contain `what()` or a JSON `dump(`; a `Str` whose key is `token`, `password`, `secret`, `authorization`, `cookie`, `body`, `response`, `payload` or `what`; or a `Str` whose key names a URL (`uri`, `url`, `*_uri`, `*_url`) and whose value does not pass through the URL formatter. Precedent: slog's `LogValuer` makes the safe value the one a type produces.

### 5. Where a record goes

`Log()` checks the level, encodes, and hands the bytes to one sink by phase. (1) Boot phase (`nevr_boot_log_tee::Init()` to `Close()`, N36): the process's main log (`run_log_writer.h`) and the console, both by kernel32 `WriteFile`, so N43 ("kernel32 calls only (no CRT locks)") holds for the console mirror too (today `TeeFprintf` mirrors with the CRT's `vfprintf` and `fflush`, which take the stream lock). (2) After the boot phase: the run log's writer in the built-in filter (set at its init) and the console rendering. Our records no longer pass through `EchoVR::WriteLog`; the game's `CLog::PrintfImpl` hook carries game lines only. With `passthrough_to_engine` set, the console rendering is also handed to the game's original `PrintfImpl`, `%` escaped as `hook_PrintfImpl` does (#841). (3) Before either exists: the console rendering only. One record is one `WriteFile` under one lock: a stated deviation from the addendum's lock-free hot path (Open question 4), because a per-thread buffer needs a flushing thread and loses what it holds at `TerminateProcess` (how a server ends, `ForceFatalExit`), and Rule 13 keeps Info off the per-frame path. A failed write is counted, the health record reports `write_failed`, and the first failure in a run is also put on the console (AGENTS.md Logging rule 4). The crash path (`BreakpointVEH`, `WriteCrashDump`) does not call `Log()` and keeps `VehPrintf` (N70). `ServerFatal` and the fatal handler write one Error record (`tag` `NEVR.FATAL`, `event` `fatal`, the cause as fields) before `ForceFatalExit`.

The boot tee's records carry `src` `boot` and go straight into the main log: nothing is replayed, no boot file exists. The host's records (`tag` `NEVR.HOST`) and the crash path's (`NEVR.CRASH`) append to the same file, `nevr-<UTC process creation time>.jsonl` (`core/run_log_path.h`), under the named mutex `Local\nevr-host-bootstrap-log` (the host DLL and `nevr-runtime.dll` share no memory); a rotation renames the old content to `nevr-<time>.<n>.jsonl`. A record that cannot be written goes to the console and is counted, never to another file (`docs/standards/logging.md`, Rule 17).

### 6. The console

Console line: `<ts> <level> [<tag>] <event> <key>=<value> ... msg="<msg>"`. A printf-form record and a game line render as now (`<ts> <level> <msg>`, tag inside `msg`). A value is bare unless empty or holding a space, `=`, `"` or `\`, when it is quoted with `"` and `\` escaped (the rule of `src/runtime/ext/plugin_log.h`; slog's TextHandler writes `key=value` "easily and unambiguously parsed by machine"); a control character is written as an escape, so one record is one line. Booleans `true`/`false`, numbers decimal, `Hex` as `0x..`. `timestamps` keeps its meaning; `console_color` allows colour and the console writes it only when stderr is a terminal (`runtime/log/console_color_rules.h`); the file never carries ANSI.

The em dash is in 186 formats; its UTF-8 bytes `E2 80 94` read in code page 437 show as `ΓÇö`. Fix, built: `SetConsoleOutputCP(CP_UTF8)` in `PatchEnableHeadless` (`src/runtime/patch/mode_patches.cpp`, right after `AllocConsole`, before the `freopen_s` of `CONOUT$`; #1295, 33a936c86; `tools/tests/test_console_output_cp_wiring.py` reads the call site). That console exists only in headless mode and not with `-no-console`. Under Wine the runtime makes no console (`-no-console` when `ntdll` exports `wine_get_version`, `src/runtime/lifecycle/boot.cpp`). From reading code only; neither the mojibake nor the fix has been seen in a run.

### 7. The filter and collapse

Game lines become records with `tag` `EVR`, `event` `game_line`, the level the game gave and the game's text as `msg`, annotated as now. N77: our records never enter `hook_PrintfImpl`, so `suppress_patterns` (which match game text) cannot delete them; `IsNevrLine` stays as defence for a `[NEVR.` line still arriving through the game's logger. `min_level` applies to every record; a `suppress_channels` entry matches a game line's text prefix, or a record whose `tag` is the entry without brackets.

Moved: `docs/reference/log-filter-records.md`.

N78: a structured record's identity for collapse is its level, tag, event, and the keys and values of its `Str`, `Bool`, `Hex`, `Id` and `HexBytes` fields; `Int`, `UInt` and `Num` fields count by key only, so quantities fold and identities do not (the structured form of the digit folding of `src/runtime/log/rate_limiter.h`, which stays for printf records and game lines; zap samples by "the same level and message"). The summary is a record: `tag` `NEVR.LOGFILTER`, `event` `repeated`, `count`, `window_s`, `repeated_level`, `repeated_tag`, `repeated_event`, and for text `repeated_msg`, the first line.

### 8. Plugins

The plugin ABI does not change (`NevrLogFn`, `NevrLogField` in `sdk/include/nevr/plugin_interface.h`; `NEVR_PLUGIN_API_VERSION` 10; the bump history is the AGENTS.md plugin SDK table). `HostPluginLog` (`src/runtime/ext/plugin_loader.cpp`) writes a record with `tag` `NEVR.PLUGIN`, `plugin` (set by the host, so one plugin cannot write as another, Rule 15), `event` `plugin_line`, the plugin's message as `msg`, and each `NevrLogField` as its own key with a string value: the ABI carries strings, and reading `"5"` as a number would let one key change kind between records. A key is cleaned as `src/runtime/ext/plugin_log.h` does now (a character outside the identifier set becomes `_`); a key that is then reserved is dropped and counted; the caps of `plugin_log.h` hold. The console rendering is the line Rule 15 shows now.

### 9. Migration, in stages
Each stage is its own pull requests and issues; a call site and every reader of its text move in the same pull request.
1. Core: the encoder, the fields, the `Tag` enum with its table test, the section-5 PC sink and the console code page. The printf `Log()` is routed into it: its formatted text is `msg` byte for byte, `tag` is read from the text, `event` is `text`, `msg` stays the last key, so every reader keeps working. The shadow `Log` in `src/runtime/server/messages.cpp` goes (its 10 calls use the global one). The printf form gains `format(printf, 2, 3)`. A ceiling check in `tools/tests/` holds the printf call count and fails a pull request that raises it; each migration lowers it.

2. Boot, then bridge and login, then config, then fatal (`ServerFatal`, the fatal handler, the shutdown lines of `crash_recovery.cpp`). With them move the `score-log.sh` rows, `verify-server.sh`, `launch-client.sh`, `tools/winvm/checks.py`, the N36, N94 and N120 sensors, the Rule 2 sensor (N91), the #515 sensor and the verification text of `AGENTS.md`.

3. The rest of `src/runtime` and `src/modules`, one directory per pull request, with the filter's `BlfLog` lines, the plugin records (section 8) and the scenario steps that match moved lines. `LogFrameMessages` (`src/runtime/compat/ws_bridge.cpp`) moves to Debug on a server as on a client: its comment that a server's message traffic is sparse is stated without a measurement, and the standard's rule against Info on a per-connection path ("You SHALL NOT") governs; Rule 16 is amended to say so. Rule 16's lobby records then run on a server too: the server gate in `ObserveSocialFrames`, the comment above it and the test `AServerGetsNoLobbyRecordFromTheSocialObserver` change in that pull request.

4. End state: no printf `Log()` and no `TeeFprintf` remain, both deleted; a game line's `msg` drops the `[EVR] ` prefix, which `tag` carries. The ceiling check becomes the sensor that forbids the old form: no `Log(EchoVR::LogLevel` call, no `TeeFprintf`, and no `fprintf` or `vfprintf` to stderr in `src/runtime`, `src/core` and `src/modules` outside tests, the console renderer and the crash path. It runs in `tools/tests/` so every pull request runs it, and a `just verify` sensor names it under the next free N-number, built as N93, N99 and N111 require (two stages, comments stripped). D1 is re-pointed at the one definition of the structured `Log`.

In the mixed state a run log holds both forms, told apart by `event`: `text` is a printf call, `game_line` a game line, anything else is structured. A reader that matches text keeps working on unmigrated lines; a reader of a migrated event reads its keys.

### 10. Each reader

Moved: `docs/reference/structured-logging-readers.md`.

### 11. Quest
The Quest build compiles the same encoder and writes the same record; only the sinks are its own, the sentinel's on-disk log and logcat (`__android_log_write`). `LogFields(level, event, {fields})` maps one to one onto `Log()`: a string becomes `Str`, an integer `Int` or `UInt` by its type, a `bool` `Bool` (which ends the `0`/`1` and the cast of unsigned values). `ts_ms` becomes `ts`; its readers move with it: `src/quest/tests/got_hook_test.cpp`, `src/quest/tests/sentinel_host_test.cpp`, `src/quest/sentinel/sentinel_log.cpp` (which drops the key) and the fixtures of `tools/tests/test_quest_autopilot_run.py`. The 74 calls to local `Log` functions and `Router::Log` (compiled into the Quest build too) move to the structured call through the sinks they are given. The Quest's `run` is the process id with the process start time from `/proc/self/stat`, formatted as on PC (`core/run_id.h`).

Moved: `docs/reference/quest-sentinel-log-files.md`.

### 12. Seams this design does not own

Retention, PC: every run's log is kept; the built-in filter deletes the oldest only when the logs folder passes a size cap, 1 GB by default on a client and no cap on a server; the open file is never deleted (`src/runtime/log/log_retention.h`, `src/runtime/log/builtin_filter.cpp`). This follows journald (`SystemMaxUse=` caps at a size, "only archived files are deleted"; `MaxRetentionSec=` is off by default) and replaces the `rotate_keep` count (5) in `PruneOldLogs`; that change lands through its own branch and the local land, not a pull request (AGENTS.md rule 2), and is built (#1296). Quest: the sentinel log rotates and is never deleted (`src/quest/sentinel/sentinel_log.cpp`, ADR 0019).

Out of scope: per-request latency records (AGENTS.md, Logging, rule 1; they are records of this schema written at the request choke point, with fields such as `latency_ms` and `bytes`), and the flight recorder (the seam is the sink, which holds each encoded record and can keep the last N for the crash path to write raw, without `Log()`, N70).

## Tests, failing first
1. Encoder (GTest under Wine for PC; the Quest host tests): every field kind, escaping, invalid UTF-8, a reserved key, the string cap, `record_too_large`, NaN and the infinities, the largest and smallest 64-bit values; each output parsed with `nlohmann::json`, its keys and JSON types asserted.
2. Capturing sink: a test sink keeps parsed records and asserts by key and type (`HasRecord(Tag::Ws, "login_injected", {Str("xpid", "OVR-ORG-1")})`), never by substring; it replaces `TestLogContains` and the link-time `Log` stubs as files migrate. One test drives the same call through the PC and the Quest builds and compares the records (#841).

3. Real binary (AGENTS.md, Logging, rule 6): a GTest executable under Wine links the real sink, makes one call and reads the run-log file it wrote. The live run on a game copy (the PC login test) then shows by key a record with `event` `text`, `tag` `NEVR.WS` and the `LOGIN SUCCESS` text in stage 1, and the `login_injected` and `login_success` events from stage 2.

4. Source checks in `tools/tests/`: the tag table equals the enum; events and keys are literal snake_case ASCII; no reserved key; one shape per (`tag`, `event`); the Rule 4 patterns of section 4; the printf ceiling, then the end-state sensor.

5. Mutants, each caught by a test above: a field dropped from a record; `Hex` or `Id` written as a number; the UTF-8 check skipped; a reserved key let through; a string cut inside a character; a record cut instead of replaced by `record_too_large`; our record sent through `EchoVR::WriteLog` (caught by a test that runs with the `CLog` hook absent and still finds the record); `msg` of a printf record changed by one byte; the N78 identity including an `Int` field (a repeat with a new count stops collapsing); a printf call added (the ceiling).

## Rejected alternatives
- Keep printf and parse `key=value` out of `msg`: our formats are prose with 438 key names, unquoted values that hold spaces, labels in parentheses and em dashes; a parse is a guess and recovers no type.
- Message templates (Serilog, CLEF `@mt`): the event name plays the template's role; C++17 cannot check property names in a format string at compile time, and the record would still lead with prose.
- spdlog: a new dependency whose only structured data is MDC string pairs; it stays text.
- ETW TraceLogging: Windows only, and the run log must be a file every tool reads; its call shape (typed fields, literal event names) is kept.
- `nlohmann::json` per record: a heap allocation and an exception path on the boot and fatal paths that can have neither; kept for tests.
- A nested `fields` object: the requirement is each field its own key, the host and installer already write flat records, reserved keys handle collisions.
- Braced `{"key", value}` fields (the sentinel's `LogField`): the value's C++ type picks the kind (section 1).
- Rust `tracing`: a macro language C++ does not have; its module-path target is our `tag`.

## Open questions for the owner
1. A plugin's event. Recommended: `plugin_line` with the message as `msg` (section 8), later a tail member of `NevrGameContext` (a capability bump past v10; the bump history is the AGENTS.md plugin SDK table) taking an event name and typed fields. Rejected: reading a message that looks like an identifier (the Quest autopilot sends `route_start`) as the event, which changes what a plugin's text means without its author's knowledge.

2. One `run` per process. The host stamps its own 16-hex-digit token (pid, creation time and the performance counter, mixed because Wine reuses pids); the runtime stamps N80's pid and creation time. Two values under one key break Category H across the host's and the runtime's files. Recommended: the runtime takes the host's token through the rendezvous and keeps N80's derivation only when there is no host. Whether the rendezvous can carry it is not checked.

3. The tags the table lacks (10 at 1ab81980e, section 3). Recommended: a row for each in the change that adds the enum, except `TELEMETRY.DIAG`, which breaks the `[NEVR.<AREA>]` rule of `docs/standards/naming.md` and becomes `NEVR.TELEMETRY` with its own events when its 32 calls migrate.

4. The lock. Recommended: accept the deviation from the addendum's lock-free hot path (section 5) and measure the cost per record under Wine in stage 1, idle and under a load that logs.

## What is not known
- Whether `WriteFile` appends from several threads land whole under Wine (the lock serialises our writers in one process).
- The cost of a record (encode and write), idle or under load.

- Whether a server's bridge carries lobby find and join frames, so whether Rule 16's records on a server will be written.
- On the Quest: the run id's derivation, `std::to_chars` for `double` in the NDK's library, and logcat's limit on line length.

## Consequences
- A reader finds a record by `tag`, `event` and its keys; tests assert keys and types; Category H can be checked.
- Our records reach the run log without the game's `CLog` hook, so a missing or taken hook costs game lines only.

- Every record repeats its key names, as TraceLogging events include the event strings inside each event; the retention cap bounds the folder, not the record.

- Stage 1 edits `src/runtime/log/builtin_filter.cpp`, whose `ParseJsonConfig` holds a `catch (...)`, a Hard Stop of the addendum; that pull request names the exception types.

- ADR 0024's runtime lines (`[NEVR.UPDATE] <event> key=value ...`, events such as `update check`) are written with the structured call once stage 1 lands, as snake_case events (`update_check`) under a `NEVR.UPDATE` tag row. ADR 0023's installer log keeps its own writer; its bracketed `tag` and its `run_id` differ from this schema's `tag` and `run`.

Moved: `docs/reference/structured-logging-sources.md`.
