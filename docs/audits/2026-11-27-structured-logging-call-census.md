<!-- moved from ADR 0027, lines 52-86 (Q3): Call-site census and rg command; baseline for migration, only some rows have a script; 12 vs 13 tags at 64/260 | CONFLICT row 0027-a: the 12 tags here and the 13 at 260/496 disagree, and both are stale at the tip (10 tags, row 0027-a's grep at 1ab81980e); this unit moves verbatim to a dated audit, where the count at f41d66b4e is a dated measurement, so it keeps MOVE; tag removed. -->
### Measured

Counts cover the live sources and count call sites, not comments, declarations or definitions. The rows that
`tools/log_call_census.py <rev>` recounts are reproduced by it at `f41d66b4e0de7e5430bda7a133491be23dad5417` (the
command reads the tree with git only); each recounted row names its scope. The rows marked "not recounted" have no
script yet.

| What | Count |
| --- | --- |
| printf `Log(` calls outside `src/quest/`, `src/runtime/tests/` and `Router::Log` | 1,045 in 63 files: `src/runtime` 983, `src/modules` 54, `src/core` 7, `plugins/common` 1 |
| by level | Info 374, Warning 348, Debug 173, Error 110, an expression (a ternary or a variable) 40 |
| by format (not recounted) | 225 literals with no conversion; 769 with conversions; 48 pass a string built elsewhere through `"%s"`; 3 formats are not literals |
| subsystem (not recounted) | 36 leading tags; 57 calls carry none (the 48 `"%s"` calls and 9 literals). 12 tags in code are not rows of the standard's table: `NEVR.MIC` (61 calls), `NEVR.SOCIAL` (60), `TELEMETRY.DIAG` (32), `NEVR.SERVERDB` (28), `NEVR.ASSET` (13), `NEVR.PARTY` (9), `NEVR.TRACE` (8), `NEVR.ROOT` (8), `NEVR.BOOT` (5), `NEVR.COOPAI` (5), `NEVR.SERVER` (4), `NEVR.EARLYQUIT` (3) |
| identifiers in the text (not recounted) | 523 formats carry a `key=` token; 438 distinct keys (`name` 80, `reason` 66, `va` 51, `error` 33, `conn` 30) |
| text keys that name a header key (not recounted) | `msg` 3, `level` 1, `event` 1, `tag` 1; `error` 33 and `plugin` 9, which section 2 keeps as field keys |
| non-ASCII in formats (not recounted) | 187 formats: U+2014 (em dash) in 186, U+2192 in 1 |
| other writers | `nevr_boot_log_tee::TeeFprintf` 84 calls (54 in `src/runtime/lifecycle/initialize.cpp`); the filter's `BlfLog` 12; `ServerFatal` 11; `FatalError` 10; `VehPrintf` 38 (26 on the runtime's crash path, N70; 12 in the unbuilt `plugins/crash-handler`); `fprintf`/`vfprintf` to stderr 49 outside `src/quest/` (tests, the launcher and the script checker included), 3 of them in `src/runtime/server/gameserver.cpp` printing a `%p` |
| second loggers | a file-local `Log` in `src/runtime/server/messages.cpp` (10 of the 1,045, not recounted) calls `EchoVR::WriteLog` directly, so it skips the boot sink; `Router::Log` in `src/runtime/compat/session_router.cpp` (43 calls) writes to a sink the router is given |
| exception text in a record | 3 calls pass `what()` (`src/runtime/patch/resource_override.cpp`, `src/runtime/patch/invite_wizard_hook.cpp`, `src/runtime/patch/invite_choice_hook.cpp`); Rule 4 names callback exception text |
| plugins | `PluginLog`, `PluginLogWarning`, `PluginLogError`, `PluginLogDebug`, `PluginLogFields`: 76 calls in `src/` and `plugins/` outside tests (the census's scope; the earlier figure, 88, is not reproduced) |
| Quest | `LogFields`/`LogFieldList` 233 calls under `src/quest/` outside tests (the census; the earlier figure, 235, is not reproduced); 74 calls to local `Log` functions (not recounted): members that forward a text line to the sink they are given (`src/quest/auth/session.cpp` 35, `src/quest/net/loopback_game_server.cpp` 19, `src/quest/net/remote_ws.cpp` 6) and the autopilot plugin's helper that calls the host's plugin log (`src/quest/plugins/autopilot/plugin.cpp` 14); 9 `__android_log_*` calls outside tests and stubs |
| tests | 251 uses of text-search helpers (`TestLogContains`, `TestLogContainsAtLevel`, `LogLinesContaining`, `LogContains`, `WaitForLogLines`) in test directories (the census; the earlier figure, 256, and its per-helper split are not reproduced); 5 test files link a `Log` of their own (not recounted) |

The level split is reproduced exactly by:

```sh
rg --pcre2 -U -o --no-filename '(?<![A-Za-z0-9_.>:])Log\(\s*EchoVR::LogLevel::(Debug|Info|Warning|Error)\b' -r '$1' \
  -g '!src/quest/**' -g '!src/runtime/tests/**' -g '!src/runtime/compat/session_router.cpp' \
  src plugins | sort | uniq -c
```

Recount and scope: `python3 tools/log_call_census.py f41d66b4e0de7e5430bda7a133491be23dad5417` prints every recounted row.
Its regexes skip comment lines, trailing `//` comments and definitions (a return type before the name); the rows it does
not cover are marked "not recounted" above.
