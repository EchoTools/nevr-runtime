<!-- moved from ADR 0003, lines 120-124 (Q3): mechanism/log-line table: reference -->
| Mechanism | What the player gets | Line |
| --- | --- | --- |
| `file` | no file (#2927): the page URL and the expiry; the code only in a development build (`nevr_build::kIsDev`) | `shown` (a stale `device_login.txt` from an older build is removed) |
| `game_error_text` | the prompt as the game's own login-error screen | `published` (`what`: `code`, `signed_in`, `timed_out`, `no_code_shown`) / `refused` / `withdrawn` |


<!-- moved from ADR 0003, lines 128-174 (Q3): disassembly measurements of the game's login-failure path (addresses, states, QuitOnError paths): reference an agent looks up when changing the prompt hooks -->
What the game does, measured on the pinned `libr15.so` and `libpnsovr.so`:

- A login that fails before it is sent (`CNSOVRUser::UpdateInternal`, `libpnsovr.so` `0x1edb64`
  to `0x1edb7c`: code 500, "Log in request failed: One or more prerequisites are missing") calls
  the vtable slot at `0x6a12a0`, `CNSOVRUser::LogInFailed` (`0x1ec5d0`), which tail-calls
  `CNSUser::LogInFailed`; that logs `[LOGIN] %s` and calls the login-failed delegate. A server
  `SNSLogInFailure` reaches the same `CNSUser::LogInFailed` through `LogInFailureCB`
  (`libr15.so` `0x1933928`). The local texts ("Log in request failed: " plus "One or more
  prerequisites are missing", "Failed to get user proof", "Client error", "Cryptography error",
  "Service unavailable") are referenced only on those login paths.
- `CR15NetGame::LogInFailedCB` (`libr15.so` `0x125f298`, whose address `CR15NetGame::Initialize`
  loads from the `GLOB_DAT` at `0x3708518`, at `0x12861c0`) calls `SetDelimitedErrorMessage` through PLT `0xf23510`
  (`R_AARCH64_JUMP_SLOT` `0x36e9170`), then `SwitchTo(-0x5e)`. The other two callers are
  `LoginRemovedCB` (`0x125f9b4`, which acts only when the state is 3 or higher, logged in) and
  `LocalUserProfileErrorCB` (`0x126d588`, only in state 2, logging in).
- `SetDelimitedErrorMessage` (`0x125f768`) splits the message on `'\n'` into at most four lines and
  calls `SetErrorMessage`, which writes the error block at `CR15NetGame+0x63308` (a byte that is 0
  for one line and 1 for two or four, then four 64-byte lines), logs `[NETGAME] %s %s %s %s`, and
  builds a JSON record of the lines in a stack-allocated temporary string that it finishes through
  the temporary's own vtable (the indirect call at `0x12413f4`/`0x1241858`) and frees; the record is
  not passed to a logger or anything else. `CR15NetErrorMessageExpression`
  (`0x23225d0`) copies the block to the UI script.
- The state is the `int` at offset 0 (`SwitchTo`, `0x125b8b4`); `GameStateString` (`0x124d478`)
  names 2 "logging in", 3 "logged in", -94 "login failed", 0 "logged out". Entering -94 runs
  `ScheduleQuitOnError`, whose deferred `QuitOnError` (`0x12713f8`) takes one of three paths:
  - `[CR15Game+0x1f08]` set (`0x1271408`, `cbz` at `0x1271410`): it sets bit `0x200000` in the
    flags word that the pointer at `CR15NetGame+0x2da0` points to (`0x1271404` loads the pointer,
    `0x127140c` the word, `0x1271414`/`0x1271418` set the bit and store it) and returns. No
    multiplayer is ended, no event sent, no quit requested. `CR15NetGame::Update` schedules it
    again when bit 14 of that word is clear (`tbnz` at `0x1294c40`), its argument is 1
    (`0x1294c44`/`0x1294c48`), bit `0x200000` is set and `[CR15Game+0x1f08]` is zero
    (`0x1294c4c`-`0x1294c60`).
  - otherwise it ends multiplayer (`CR15Game::EndMultiplayer`, `0x127144c`), then with
    `[CR15Game+0x7af0]` set sends that game space a component event;
  - or, with it zero, stores 1 at `[*0x376ce08 + 0x16db8]`, the flag `CR15Game::UpdateGame` sets
    when `CVR::ShouldQuit()` returns true (`0x11fb598`-`0x11fb5b4`), that is, a quit request.

  Which path runs on a headset is not measured. A new
  login is started by the UI script (`CR15NetBeginLoginNode::Enter`, `0x231c118`, calls
  `BeginLogIn`), not by `CR15NetGame`. The only `SwitchTo(0)` is in `CR15NetGame::LogOut`
  (`0x1289168`), whose only caller is `~CR15NetGame` (`0x128824c`), whose only caller is
  `CR15Game::ShutdownEngine` (`0x11f4fe4`): a "login failed -> logged out" line is the engine
  shutting down.
- The login-failed page's status script (`lib674f3b71da94770c.so`) copies the error block
  (`CR15NetErrorMessageExpression`, `0x23225d0`) into its four text elements only on the game's error
  event (`delegate_onnetgameerror`, sent from `CR15NetGame::QuitOnError` `0x12713f8`); a block
  rewritten afterwards is not on the screen until that event is sent again.

<!-- moved from ADR 0003, lines 184-258 (Q3): prompt board and the SetDelimitedErrorMessage / Update / EnablePageNode hook design: reference -->
How the prompt gets there (`auth/prompt_board.h`, `sentinel/login_prompt_hook.h`):

- Token auth writes the text to the prompt board, a sequence-locked fixed buffer built without
  exceptions, in one of two modes: `prompt` (the code; after the last code, "Sign-in timed out.
  Restart the game to try again.", or "No sign-in code could be shown. Restart the game to try
  again." when none of the codes could be shown) or `notice` ("Signed in to EchoVRCE. Select RETRY
  to finish.", after a sign-in). A notice replaces a prompt or a notice the screen shows, and is shown for a
  local login failure that arrives while it is on the board (the player signed in while that attempt was
  in flight); on a screen that showed the game's own text and no prompt it is not applied later.
  Publishing rewrites the whole buffer and withdrawing zeroes it.
- A GOT hook on `SetDelimitedErrorMessage` lets the game store and log its own message first, so
  the code never passes through the game's logging. If the game was logging in (state 2), the
  message is exactly one of the local texts above (`src/quest/game_login_failures.h`, which
  `got_pinned_test.cpp` checks against the pinned `libpnsovr.so`; a server-sent message, such as a
  ban or a suspension, is never replaced) and the block holds that message, the instance is
  followed from then on and the game's block saved; if the board holds a `prompt` it is written
  over the block at once.
- A GOT hook on `CR15NetGame::Update` (`0x1294b40`, `R_AARCH64_JUMP_SLOT` `0x36e05f8`, called from
  `CR15Game::UpdateGame` at `0x11fb5cc`, up to four times per game-loop iteration, see below)
  rewrites the followed block while
  that instance is still in -94 and the board or the block has changed: a prompt published after
  the failure, a new code, the signed-in notice (only over a prompt), the timed-out text, or the
  game's saved block when the board is withdrawn. On every call it checks the block still holds
  what the hook last left there. The game writes the same block for other errors (for example
  `CR15NetClientLobby::SwitchTo` from `0x123e950`, `LobbySessionFailureCB` `0x1240fa4`/
  `0x1240fcc`, `LobbyStatusNotifyCB` `0x125fa88`/`0x125fa9c`/`0x125fb58`, `CR15NetGame::SwitchTo`
  `0x125bba4`/`0x125bbe8`/`0x125bc44`, `OnGameSpaceUnloaded`/`Aborted` `0x12939f4`/`0x1293ad4`);
  a block another writer changed is left alone for good, unless it holds one of the local
  login-failure texts again, which is taken up as the game's text and gets the prompt: a new local
  failure the error hook could not take up (its writer flag was held), or one the error hook did
  not take up because the game was not logging in at that moment (already in -94; that call also
  counts `_text_not_local`).
- After a rewrite while the instance is in -94 the Update hook calls `CR15NetGame::QuitOnError` once
  so the status script copies the new text to the screen: at most once per change, not within 50 ms of
  the previous call or the failure's own error event (longer than a loop iteration, so never twice in one frame), only for the followed
  instance and only while it is still in -94, from the game thread. `QuitOnError` is not a GOT
  target; the install proves it (the module's build ID, then its first four instructions, then
  `base + 0x12713f8`) and logs `quit_on_error` in `login_prompt_install`. The extra call also ends
  multiplayer once more (`Ending multiplayer`) and clears flag bits at `+0x2da0`; it switches no state.
- The prompt latch and a GOT hook on `CR15UIPage2EnablePageNode::Enter` (`0x1fc210c`,
  `R_AARCH64_JUMP_SLOT` `0x36c1cf8`; `x0` is the node, `x1` the record, `node == record + 0x20`; the record's
  `+0x10` is the target page's level actor id; the one caller, `BindBranchingNode` `0x2005aa4`, ignores the
  return and the node writes nothing to its script thread). After the player selects RETRY, the
  login-failed page's script starts a login and enables the logging-in page (`logging_in_page`,
  `0xee753e35461e0ef4`); that wakes a script parked since boot (`libfe3f05ac05841a2e.so`, on
  `delegate_onnetgameerror`) which enables the error page (`error_display_page`, `0x4b8a0630361f3ac5`;
  `fatal_error_display_page`, `0xe26415a8c369eb2e`), and the logging-in page has no header and no buttons.
  The hook skips (a plain return) the enable of the error pages while the latch is armed, and the enable of
  the logging-in page while the latch is armed and the login may not proceed. "May proceed" is one
  process-wide word (`quest/login/login_attempt_gate.h`) that the token-auth source publishes and that
  both this hook and the login prerequisites (`IdentitySource::Ready`, `IdentitySource::HoldsAnswers`) read, so they cannot disagree: the
  skip stops in the same instant the login may proceed, and an attempt whose logging-in page was skipped is
  poisoned and fails its prerequisites until the game leaves "logging in", even if the gate turns ready
  meanwhile (otherwise the login would succeed on a screen that cannot show it). The signed-in notice is
  applied to the block only once the login may proceed, so "Select RETRY" never appears while that RETRY
  would be held back. The latch is armed when the Update or error text
  hook writes a prompt or a notice into the error block, cleared as soon as the block holds anything else
  (checked after every write the error text hook sees and on every Update call), and dead for good when
  the game reaches "loading global" (state 4). It does not depend on the followed instance, which is dropped
  when the game leaves "login failed". The latch flag is recomputed only on the game thread, so the hook also
  hashes the live block against the latched hash (lock-free, bracketed by a sequence counter around the
  sentinel's own writes) before it skips anything: a genuine error the game's unhooked `SetErrorMessage`
  wrote in the same frame is never dropped. The hook may run on a task-scheduler worker thread
  (`CScriptCS::UpdateScripts` may use `CComponentSystem::TaskedUpdate`), so it reads atomics only; the
  records at other pages go to the game unchanged.
- The Update and error text hooks run on one thread: each `CncaGame::RunLoop` iteration calls `CR15Game::Update` (vtable
  slot `0x408`) four times, with the arguments 0 to 3 (`0x17ec5ec`, `0x17ec5fc`, `0x17ec610`,
  `0x17ec624`). Only the call with argument 0 updates the login providers (`cbz x1` at
  `0x11fd838`; `CNSProvider::Update` at `0x11fd858`-`0x11fd870` and
  `CR15NetGame::UpdateBroadcaster` at `0x11fd878`, where login failures are delivered); the calls
  reach `CncaGame::Update` (`0x11fd8ac`), which calls `CR15Game::UpdateGame` (slot `0x198`), which
  passes its argument on to `CR15NetGame::Update` (`0x11fb134` keeps it in `x19`, `0x11fb5c8`/
  `0x11fb5cc`). So the Update hook runs up to four times per loop iteration. That the login-failure callbacks run inside those provider and
  broadcaster updates is inferred from the call chain, not traced instruction by instruction; the
  hooks' writer flag does not rely on it.

<!-- moved from ADR 0003, lines 259-267 (Q3): hook logging and counter list: reference. RULING (1) nevr-pm 2026-11-27: 'seventeen counters' (263) stays (login_prompt_hook.h:124 kCounterCount = 17; integration_hooks_test.cpp:228, sum 127 of 128 slots). The stale 'login prompt 14, 66 of the reporter's 96' (1830-1831) is in CUT unit 1823-1840, so it is not in adr.md. -->
- The hook's own code takes no lock. It logs only at a decision or a change (`login_prompt_select`,
  `login_prompt_fallback`, `login_prompt_netgame_state`) and at the page-enter line, which is
  rate-limited. Each of those lines goes through `sentinel::Emit`, which takes `g_mutex` and writes the
  disk record synchronously (`src/quest/sentinel/sentinel_log.cpp:274`, the lock; `:285`, the write).
  Its seventeen counters are `login_prompt_text_shown`, `_text_refreshed`, `_text_kept`,
  `_text_not_local`, `_board_busy`, `_block_not_ours`, the three thunks' fault counters,
  `_error_page_dropped`, `_logging_in_page_dropped`, `_page_passed_armed`, `_error_resent`,
  `_error_resend_unavailable`, `_login_restarted`, `_login_restart_unavailable` and `_select_sent`;
  installing logs one `login_prompt_install` line (or `skipped` when the counters were refused).

<!-- moved from ADR 0003, lines 268-285 (Q3): LOGIN FAILED title hook (login_title_hook.h): reference -->
- The title over the text. The login-failed page is titled `LOGIN FAILED` by a literal in the page's script library
  (`lib7f2363b8976491aa.so`, no build ID, no SONAME): one script node (`execute_node_cfa11df1`, the disassembly `0x10d0e8`)
  builds `string_t("LOGIN FAILED")` and passes it to `EXTERNALFUNCTIONNODE::setparam`. The prompt board carries a title
  with the text (`prompt_board::Publish(..., title)`): `SIGN IN` with the code, `SIGNED IN` with the notice, none with the
  timed-out and no-code texts (`prompt_presenters.h`, `kSignInTitle`, `kSignedInTitle`). A GOT hook
  (`sentinel/login_title_hook.h`) on that library's `string_t::string_t(char const*)` slot (JUMP_SLOT `0x12dd0`, BIND_NOW;
  the constructor is defined in the library, the disassembly `0x10df98`, and copies at most 63 characters into the string's own
  64-byte buffer) hands the original the board's title in place of exactly the literal `LOGIN FAILED`, and the
  game's own text in every other case, so a failure with no title on the board keeps the game's title. The slot's one
  caller is that node (`disasm_callers` on `0x10df98` and the PLT stub `0x104a90`: one edge), so the thunk runs once each
  time the page's title is built; the alternative seam, `setparam`, is a GLOB_DAT function-pointer variable
  (`0x12ea0`) that every script node in the library calls through and takes a `string_t` whose layout we would write. The
  library loads after the sentinel's constructor, so the install is a post-load action (`PostLoadActions::loginTitle`),
  tried after each dlopen until the library is mapped. The PC twin (`7f2363b8976491aa.dll`) holds the same literal,
  but the PC client shows its code in its own sign-in window (`SignInDialog`, `token_auth.cpp`), never on the game's
  login-failed page, so the PC has no title to change. Five counters: `login_title_string_calls`, `_replaced`, `_kept`,
  `_other_text` and `_thunk_faults`; installing logs one `login_title_install` line.
