<!-- moved from ADR 0003, lines 761-765 (Q3): PLT/slot/call-site table: address reference -->
| Quest ELF | Defined function | PLT entry and JUMP_SLOT | Call sites |
| --- | --- | --- | --- |
| `libr15.so` | `0xfa2e7c` | PLT `0xf28e40`, slot `0x36ebe08` | `CR15NetGame::BeginLogIn` at `0x1291b10` and `0x1291b28` reads `login_host`, then `loginservice_host`; `Initialize` reads `configservice_host`. |
| `libpnsradmatchmaking.so` | `0x209484` | PLT `0x19c200`, slot `0x6b4768` | `CNSRadMatchmaking::ConnectMatchmaker` at `0x1b22b8` and `0x1b22d0` reads `matchmaker_host`, then `matchingservice_host`, with more host lookups in its match-type handling. |


<!-- moved from ADR 0003, lines 779-783 (Q3): argument registers and borrowed-pointer lifetime: reference -->
Argument registers at the call sites: CJson object in `x0`, key in `x1`, fallback in `x2`, a
zero flag in `w3`. A missing key returns the fallback unchanged in `x0`; a found key returns the
pointer from `json_string_value`. Callers pass the returned `x0` straight into the next lookup
or `CUriContainer::Parse`, so both pointers are borrowed and a replacement must stay valid
across that second lookup and the URI parse. Replacement storage is process-lifetime

<!-- moved from ADR 0003, lines 788-800 (Q3): return value and lifetime from the disassembly; unhooked overloads: reference -->
Return value and lifetime, from the disassembly of both copies (`libr15.so` `0xfa2e7c`,
`libpnsradmatchmaking.so` `0x209484`): `this` is saved from `x0`, the key from `x1`, the fallback
from `x2`, the flag from `w3`. A lookup helper (`0xfa0950`, `0x207f58`; no symbol at either
address, `CJson::PopulateCache` is at `0xfa06b0` and `0x207cb8` and also calls it) looks the key
up; if it finds a node whose type word is 2 (string) the result is `json_string_value` of that node
(`0xfa2efc`, `0x209504`), a pointer into the `CJson`'s own value, else the result is the caller's
`x2` unchanged. A nonzero `w3` only adds an error log line for a missing key (`0xfa2f08`). The
function returns that pointer in `x0` (`0xfa2f78`) and neither copies nor transfers ownership, so a
fallback or a stored value has the lifetime its owner gives it, and a replacement has to outlive
the caller's next lookup and `CUriContainer::Parse`. Other overloads are imported and not hooked:
`libr15.so` also imports `TString(void*, char const*)` (JUMP_SLOT `0x36e92d0`) and
`TString(CSymbol64, char const*)` (`0x36fa288`); `libpnsradmatchmaking.so` imports only the
`CSymbol64` one (`0x6bb458`).

<!-- moved from ADR 0003, lines 801-827 (Q3): the _host key tables, built-in defaults and per-match-type key formats: reference -->

Keys. Each of the eight literal `_host` key strings in the two libraries has the xrefs below (`libr15.so` also holds `radserverdb_host` at `0x2ba0b25`, referenced only by `CJson::SetString` at `0x11f871c` and `0x11f87ac`, never read through `TString`); each is
either a `CJson::TString` first argument or a `CJson::SetString` first argument (the latter at `libr15.so`
`0x11f85fc` and `0x11f868c` for `config_host` and `login_host`, `0x11f871c` and `0x11f87ac` for
`radserverdb_host`, which `CR15Game::PreprocessCommandLine` writes). In each `TString` pair the
first call's fallback is the game's built-in `wss://` default and the second call's fallback is the
first call's result, which then goes to `CUriContainer::Parse`.

| Library | Caller (call site) | Key read first, then second | Built-in default (fallback of the first read) |
| --- | --- | --- | --- |
| `libr15.so` | `Initialize` (`0x1286060`, `0x1286078`) | `config_host`, `configservice_host` | `wss://config.readyatdawn.com/rad/rad15_live` |
| `libr15.so` | `VerifyServerLoginConnection` (`0x12508bc`, `0x12508d4`) and `BeginLogIn` (`0x1291b10`, `0x1291b28`) | `login_host`, `loginservice_host` | `wss://login.readyatdawn.com/rad/rad15_live` |
| `libr15.so` | `LogInSuccess` (`0x126cd1c`, `0x126cd34`) and the function at `0x1289ac8` (`0x128a790`, `0x128a7a8`); both addresses lie inside `CR15NetGame::BeginMultiplayer(SR15NetMatchSettings const&)` (`0x128960c`, 9712 bytes) | `transaction_host`, `transactionservice_host` | `wss://transaction.readyatdawn.com/rad/rad15_live` |
| `libpnsradmatchmaking.so` | `MatchmakerUri` (`0x1b2150`) and `ConnectMatchmaker` (`0x1b22b8`, `0x1b22d0`) | `matchmaker_host`, `matchingservice_host` | `wss://matchmaker.readyatdawn.com/rad/rad15_live` |

`libpnsradmatchmaking.so` also builds two keys per match type with `MakeTStrPrintF`: the formats
`matchingservice_%s_host` (string `0x530ac2`) and `matchmaker_%s_host` (`0x530ada`), referenced at
`0x1b2184`, `0x1b219c` (`MatchTypeSpecificMatchmakerUri`, read at `0x1b21c0` and `0x1b21d4`) and
`0x1b24e0`, `0x1b24f4` (the per-match-type loop in `ConnectMatchmaker`, read at `0x1b2510` and
`0x1b2524` with fallback `''`, the result chained as the next fallback and passed to
`CUriContainer::Parse` at `0x1b2538`). The game compares the plain host to
`matchmaker.readyatdawn.com` (`0x530b3c`) at `0x1b2698` and only on a match builds
`matchmaker-%s.readyatdawn.com` from `match_type_specific_matchmakers|%s|host_suffix`; with
`matchmaker_host` redirected that branch is not taken (inferred, not run). These two formats and the
eight literals are the only `_host` key formats in the strings of the three Quest libraries
checked (`libr15.so`, `libpnsradmatchmaking.so`, `libpnsrad.so`; `strings -a | grep '%s.*host'`).


<!-- moved from ADR 0003, lines 840-851 (Q3): the four TString definitions and the paths that can still reach Ready At Dawn: reference -->
Four libraries define `CJson::TString(char const*, char const*, unsigned int)`: `libr15.so` and
`libpnsradmatchmaking.so` (hooked), and `libpnsrad.so` (JUMP_SLOT `0x72bc58`, 49 `bl` and 11 `b` sites)
and `libpnsovr.so` (`0x6db090`, 58 and 5), which are not hooked and read no endpoint key that this
analysis found. Paths that can still reach Ready At Dawn with the redirect on, measured from the ELFs:
- reads made before the slot is hooked (see the caller's contract);
- HTTP (below);
- the unhooked `TString(CSymbol64, char const*)` overload: 15 `bl` sites in `libr15.so` (slot
  `0x36fa288`) and 5 in `libpnsradmatchmaking.so` (`0x6bb458`); four of the `libr15.so` sites are script
  expressions that read config strings by a script-supplied symbol (`CR15NetConfigStringExpression`,
  `CJsonConfigString*`). A search for the endpoint keys' symbol hashes found nothing, but it had no
  positive control, so a script path to an endpoint is not excluded;
- the `TString(void*, char const*)` overload: 4 `bl` sites in `libr15.so` (`0x36e92d0`).

<!-- moved from ADR 0003, lines 875-881 (Q3): evidence for the service-status and matchmaker-queue strings (#408, #414): reference -->
graph or api host sent to `nevr_http_uri` is not refused; every other URL passes. The strings of the game's service-status request
(`status/services,news?env=%s&projectid=rad14`, `libr15.so` `0x2baa0d2`) and of its matchmaker queue API
(`ready_at_dawn/join_queue`, `poll_queue_position`, `leave_queue`, `0x2bad4ea`, `0x2bad390`, `0x2bad547`) are in
`libr15.so`, and the PC build sends both on the connection `InitializeHttp`-style code opens to the same base
URL, so this redirect is what lets nakama answer them on Quest (nevr-runtime#408, #414); which libr15 function
sends each on Quest is not decoded here.


<!-- moved from ADR 0003, lines 887-919 (Q3): redirect hook implementation (exception split, cache of 16, caller contract). RULING (4) nevr-pm 2026-11-27: the parenthetical at 910-912 ('entry.cpp starts the reporter right after ... ahead of that StartReporter;') is to be deleted (src/quest/integration/ctor_sequence.cpp:172-227: the single StartReporter); 908-909 and 1823-1824 stay. The text moves verbatim (assemble.py copies a MOVE unit's lines as they are), so this edit is to be made in the target file, not here. -->
Quest hook (`src/quest/redirect`). `tstring_thunks.cpp` is the only redirect file that includes
`callback_thunk.h` and `pinned_targets.h`, so it is built with `-fno-exceptions`: its `noexcept`
handler calls the game's original and then one `noexcept` function pointer (`ApplyFn`,
`tstring_thunks.h`), and has no landing pad. The pointer is set by `hook_adapter.cpp` (exceptions
enabled), which holds the installation, the redirector's lifetime and `ApplyActive`, which hands the
key and the result to `ServiceRedirector::Apply`. The call is indirect on purpose: the callee's frames
are sentinel-only and never on the stack across a call into the game, but they do carry a
personality (they catch), so a direct call would put them in the frame sensor's walk
(`TestHookFramesCarryNoPersonality`), which follows direct edges only. `Apply` catches
`std::exception` in its own frames; an exception of any other type would reach the `noexcept`
boundary and terminate, and nothing it calls throws one. Nothing in a hooked call logs: the
thunks and `Apply` only count, and `RegisterRedirectCounters` hands the counters to the reporter
thread. `just test-quest-redirect` checks that `tstring_thunks.o` has no `zPLR` frames and runs the
test under ThreadSanitizer, where deleting the cache lock fails it. `Apply` returns the original pointer unchanged for any other key, when
the redirect feature is off, for a value the policy declines, and on any failure (a value over 512
bytes, a pool refusal, an exception), counting the fault and never logging (a hooked call does not log). For a
redirected value it returns a pointer from the stable string pool, so the same value always maps to
the same address for the rest of the process. The first sight of each distinct value runs the policy
and may intern one string; up to 16 values are remembered, and the game's four built-in defaults are
resolved when the hooks are installed, so the normal reads allocate nothing. The sentinel installs the
redirect through `InstallRedirectHooksWith` (a bridge probe that reports the loopback listener) from
`integration/production_steps.cpp`. The caller's contract (also in `hook_adapter.h`): register the
counters before `StartReporter`; install from the sentinel's ELF constructor so it precedes
`CR15NetGame::Initialize`, which reads `config_host` at `0x1286060` (a value read earlier stays as
parsed; this rests on Bionic constructor ordering and is not tested on a headset); install
`libpnsradmatchmaking` by hooking libr15's dlopen slot (JUMP_SLOT `0x36c6380`, the string
"pnsradmatchmaking") and calling `InstallMatchmakingRedirect` after the real call returns, which is
early enough because `ConnectMatchmaker` (`0x1b22b8`) re-reads the host on every connect. A failed
install keeps the redirector and the next call retries the slot that is not installed; a poisoned
slot is logged and not retried. When all 16 cache entries were computed under the current bridge
state, a further distinct value is not remembered and each read of it runs the policy again.



> Edited for nevr-pm Ruling 4: the parenthetical about entry.cpp starting the reporter is deleted (ctor_sequence.cpp:172-227: the single StartReporter).
