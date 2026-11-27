<!-- moved from ADR 0008, lines 118-135 (Q3): Record fields, run token, event list; looked up when reading host logs -->
Every record is one JSON object per line with `tag` (`NEVR.HOST`), `ts` (UTC),
`pid`, `run` and `event`. `run` is a per-process token, 16 hex digits, made once from the process's creation
time, its pid and the performance counter (`GetProcessTimes`, `QueryPerformanceCounter`: kernel32, no heap, no
I/O, so safe under the loader lock). The pid alone does not name a process: Wine reuses pids (the game is pid 32
on every launch, and twelve processes started together got the same twelve pids in every batch), so a reader that
keeps one record per `(pid, seq)` would keep 12 of 72. Every `host_attach` record also carries `seq`, its index in
the process's journal (0 to 7), and a reader keeps one record per `(run, seq)`. The events are `host_attach` (one per decision: `image_check`,
`prologue_check`, `hook_install`; the last two carry the target's `rva` and expected and
actual prologue, and `hook_install` the MinHook `stage` and `mh_status`, and
`hook_bytes: unread` when the hook is live but its first bytes could not be read;
`install_wait`: `signalled`, or `unavailable` / `timeout` with what the load does next;
`detour_entry`, a defect; `set_game_module`, a second call refused; `journal`, how many
decisions a full journal dropped), `runtime_load`
(outcome, path, Win32 error, expected and actual ABI, ABI status, init code, degraded
action, and `loader_lock_held`, which the host reads from the PEB) and `crash_dump`
(written, or each destination that failed and why, suppressed re-entry, dbghelp
unavailable, failed). A record that cannot be written to the main log goes to `stderr`; a record is never
dropped silently, and one too large for the 4 KiB bound is replaced by a marker, not
