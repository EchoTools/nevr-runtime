<!-- moved from ADR 0003, lines 706-726 (Q3): constructor steps, I/O bounds and Breakpad details; also the target of contract 1's pointer -->
   - logs one `sentinel_ctor` record (logcat only);
   - `Arm()`: `mkdir`/`access` on up to four candidate crash-dump directories, then allocates the
     Breakpad exception handler (`new`), outside any `try` block. The `ExceptionHandler` constructor
     (`extern/breakpad/src/client/linux/handler/exception_handler.cc`) allocates a signal stack with
     `calloc` when the thread has none or a smaller one (`InstallAlternateStackLocked`, at least
     16 KiB), installs handlers for `SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, `SIGBUS` and `SIGTRAP`
     (`InstallHandlersLocked`, `kExceptionSignals`), and creates a dump GUID from `getrandom`
     (`GRND_NONBLOCK`) or, failing that, `/dev/urandom` (`extern/breakpad/src/common/linux/guid_creator.cc`);
   - `InitActivation()`: opens `config.yaml` read-only in the app's external files directory and the run's log
     (`nevr-<timestamp>.jsonl`, in `nevr/logs` below it) read-write in append mode. Both opens are non-blocking, the log open
     does not follow symlinks, and each target must be a regular file (a FIFO or device is
     refused, not opened for I/O). The config read is bounded at 64 KiB. A failed log open (a
     missing directory, or a directory or a symlink at the path) is retried at most once per 30 s,
     measured on `CLOCK_MONOTONIC`; a path that opens but is not a regular file (a FIFO or a device)
     is never retried. The catch block of `InitActivation()` allocates nothing, so a failure there
     cannot escape the constructor;
   - registers every counter, then starts the counter reporter thread (the reporter refuses a later
     registration), and only then installs one GOT hook on `libr15.so`'s `clock_gettime` import
     (an `mprotect` of the slot's page). The sequence, with the steps after it that the
     configuration gates, is `integration/ctor_sequence.h`.


<!-- moved from ADR 0003, lines 727-732 (Q3): Arm() bad_alloc and log rotation. RULING (3) nevr-pm 2026-11-27: logging.md Rule 17 and the code stay; at line 729 'the old file keeps a `nevr-sentinel.<unix_ms>` name' is to read 'the rotated file is `nevr-<timestamp>.<n>.jsonl`' (src/quest/sentinel/sentinel_log.cpp:183-192). The text moves verbatim (assemble.py copies a MOVE unit's lines as they are), so this edit is to be made in the target file, not here. -->
   It opens no socket and does no TLS. `Arm()` can still throw `std::bad_alloc` (it allocates
   outside a `try`). The on-disk log is rotated, never deleted: at open once it is 1 MiB or more,
   and in-process once this run has written 1 MiB; the rotated file is named `nevr-<timestamp>.<n>.jsonl`, so every process start that begins with a full log, and every 1 MiB written, leaves one
   more file. A rename that fails is logged once to logcat and retried at most once per 30 s; the
   log keeps growing meanwhile. Nothing prunes them; whether that is acceptable is the owner's decision. The remaining

<!-- moved from ADR 0003, lines 1880-1886 (Q3): stage log events and where they go: reference -->
**Stage logs.** One structured line per stage, with a stable `event`, a `status` and a failure `class`
(`stage_log.h`): `config_loaded`, `clock_hook_installed`, `token_auth_state`, `router_listening`,
`redirect_installed`, `social_hook_installed`, `dlopen_hook_installed`, `libpnsovr_loaded`,
`login_hook_installed`, `matchmaking_redirect_installed`, `router_remote_connected`,
`router_remote_failed`, `login_rewritten`, `login_accepted`, `login_refused`. The hook backend's lines
and the stage lines reach logcat (tag `NEVR-Sentinel`) and the on-disk run log (`nevr/logs/nevr-<timestamp>.jsonl`).



> Edited for nevr-pm Ruling 3: the rotated file is `nevr-<timestamp>.<n>.jsonl` (sentinel_log.cpp:183-192), not `nevr-sentinel.<unix_ms>`. The sentence above continues in ADR 0003 under Remaining risk.
