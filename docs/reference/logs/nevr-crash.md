# `[NEVR.CRASH]` records

This doc holds the records of the `[NEVR.CRASH]` tag, and a new record of the tag is written here.

Crash recovery, dump, longjmp, and the readable crash report: one `crash: <signal> <module>+<offset> <symbol> report=<path>` line per report (`docs/reference/crash-report.md`)

The game-loop stall watch (`src/runtime/frame/loop_stall_watch.cpp`) writes one minidump of the process, with every thread's stack, when the game loop has not beaten for 10 s, and the process keeps running:

- `[NEVR.CRASH] game loop stall watch armed loop_thread=<id> timeout_ms=10000`, once, at the loop thread's first beat;
- `[NEVR.CRASH] game loop stall dump written path=<file> stuck_ms=<n> loop_thread=<id> bytes=<n>`, Warning, one per stall;
- `[NEVR.CRASH] game loop stall dump failed stage=<no_root|create_dir|dbgcore|create_file|write_dump> error=<code> stuck_ms=<n> loop_thread=<id>`, Warning;
- `[NEVR.CRASH] game loop stall dump skipped reason=dump_cap dumps=3 stuck_ms=<n>`, Warning, once per run after the third dump.
