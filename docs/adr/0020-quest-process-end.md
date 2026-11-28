---
# atwd read contract
read: whole
read_via: cat docs/adr/0020-quest-process-end.md
audience: all
areas: [quest-hooks]
summary: A GOT hook on android_main ends the Quest process with _exit when it returns; not yet observed on a headset.
---

# ADR 0020: the Quest process ends when the game's android_main returns

Status: accepted, implemented (`src/quest/sentinel/process_end_hook.{h,cpp}`, #621). On in every Quest build, no feature flag. Not yet observed on a headset: the Prediction section is what the first run must show.

## Context
The stock activity is a bare `NativeActivity`. The native-activity glue (`libr15.so`, thread entry containing `0xf79a4c`) calls `android_main` (`0xf784c4`) through libr15's PLT (`JUMP_SLOT 0x36eb4c8`) and ignores the result. `android_main` runs `Main`, shuts the engine down, asks the activity to finish when `app->destroyRequested` (`+0x64`) is 0 (`ANativeActivity_finish`, `0xf787b0`), pumps the looper until the destroy, and returns. Nothing on that path calls `exit`, so the process stays alive with no activity, and our threads (token-auth poll, the auth worker, the bridge) keep running in it.

The stock engine cannot run a second `android_main` in one process: `CFileTypes::InitializeDirectories` (`0x11eb0f0`) runs once per process (only caller `CEngine::InitGlobals`; the second run's log lacks its `Hardcoded project path` line), and `NRadCrypt::Shutdown` (`0xf9cd60`) calls `OPENSSL_cleanup` (`0xf9cd98`), after which `X509_STORE_new` fails. Every relaunch into the leftover process therefore fails initialisation (`Failed to find package manifest file //android/manifests/...`) and finishes its own activity, until a force-stop. The first launch of a fresh install fails the same way for another reason (storage permission not yet granted, so the package manifest cannot be read): a separate issue.

## Decision
One GOT hook on libr15's `android_main` slot (`LibR15AndroidMain`, build-ID pinned like the others). The handler calls the original; when it returns, for any reason:

1. Log `{"event":"android_main_returned","action":"ending_process","exit_code":0}`. When `EndWithExitCode` ends the process (a failed first-run data step, which can run before `android_main` returns) the line is `{"event":"android_main_returned","action":"ending_process","exit_code":1,"reason":"<reason>"}`.

2. Run the before-exit callback on a helper thread and wait for it at most 500 ms. The integration registers `OnGameProcessEnd` there: it ends the plugin entries still pending as `not_started` (ADR 0019), then calls `ReportAndroidMainReturned`, which reports the self-check `android_main_returned` (its Info line, `self_check` in the sentinel's log, is the record) and flushes the unit once. The remote string is best effort and the ADR does not promise it: `ConnectorRemoteTransport::Send` only queues the frame for the connection's worker (`net/remote_ws.cpp`); the game has usually closed the login connection while shutting down (`SessionBridge`'s `Close` clears the login gate, `net/session_bridge.cpp`, so `SendToLogin` refuses); and `_exit` does not wait for the worker. Draining the queue would need a new 'frame written' signal through the router's transport interface and would not help when the login connection is already closed, so it is not built.

3. End the process with `_exit(0)`, as libr15's own failure paths end it with `exit(0)` (`0x1a6f124`, `0x1a70d08`). `_exit` runs no static destructors: our threads and leaked objects are live. A failed first-run data step ends the same way through `EndWithExitCode(1, reason)`: `_exit(1)`, so the launcher and `adb` see a failure.

A new process is the only reset that works: stopping our threads would not change the engine's once-per-process state, and clearing the engine's destroy flag or statics would re-run initialisation in a used process, which cannot undo `OPENSSL_cleanup`. Steps 1 to 3 are reached from the handler only through function pointers, so no personality-bearing frame is live across game code (`callback_thunk.h`, rules 1 and 5; the frame sensor follows direct edges only).

## What our Quest code writes, and what the cut does to it
The credential cache (`.credentials.json` in the app files dir; `FileCredentialStore::Save`) and the hardware dump report (off by default; `quest/diag/hwdump_run.cpp`) are written with `AtomicWrite` (`auth/file_store.cpp`). No `device_login.txt` is written (#2927); `FileLinkPresenter::Present` removes a stale one, and `Clear` unlinks it. The sentinel's on-disk log (`sentinel/sentinel_log.cpp`) is `O_APPEND` lines with rotation by `rename`. A crash dump and its `.maps` copy (`sentinel/sentinel.cpp` `SnapshotMaps`) are an `O_TRUNC` write inside the breakpad callback only, not reached by this exit.

`AtomicWrite` (`auth/atomic_write.cpp`) writes a fresh temp file (`O_EXCL`, `O_NOFOLLOW`, mode 0600), `fsync`s it, renames it over the target and `fsync`s the directory; a stale temp from a cut is unlinked by the next write. A process ended mid-write therefore leaves the previous file whole; the newest token may be lost, as in a crash, and is asked for again at the next sign-in. The log is append-only diagnostics, not sign-in state: a cut can truncate its last line, and logcat has the same line. So the exit waits for no in-flight write. Acceptance: `process_end_hook_test.cpp` ends a real process 60 times under a writer saving 192 KiB payloads the way the credential cache is saved, and requires a whole file every time.

## Prediction
First launch of a fresh install (storage permission not yet granted), pid A. Required lines: the constructor's `{"event":"process_end_install","result":"installed"}` and `install_process_end` ok (`steps_ok` 19 where it was 18); the sign-in lines saying `code shown`. Then, after `APP_CMD_DESTROY`, the `NEVR-Sentinel` line `android_main_returned` with `"action":"ending_process"` and the Info line of the self-check `android_main_returned` (a second pid A line, written by the report); the process dies. Nothing from pid A follows the self-check line, and no pid A line is later than about 600 ms after the `android_main_returned` line (the callback's 500 ms bound plus the exit). The relaunch after the grant starts a new pid B with a `sentinel_ctor`, the `Hardcoded project path (rad15 => rad15) for android` warning, no `X509_STORE_new failed`, no `Initialization Error`, no `wm_finish_activity ... app-request`, and `Displayed ... MainActivity`. A relaunch with no `Start proc`, a missing `process_end_install` `installed` line, or a pid A line later than the window falsifies it.

## Not claimed
That the first launch works (it needs the permission); that no other path keeps a process alive (four exit and kill sites in libr15 are not traced to their callers); what the platform does with an activity-less process; and whether Horizon applies the permission grant after the requesting process (pid A) has died while the GrantPermissionsActivity is still up (stock: the dialog starts at 14:06:52.379 and the grants are logged at 14:06:55-56). If it does not, the relaunch after the grant still fails its permission check and #640 is the fix; the headset run decides it.
