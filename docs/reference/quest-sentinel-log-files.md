<!-- moved from ADR 0027, lines 421-425 (Q3): Sentinel on-disk log naming and location; looked up when building the Quest sink -->
(`core/run_id.h`). The sentinel's on-disk log is one file for each process, `nevr-<UTC time of its first open>.jsonl` in
`nevr/logs` below the game's files folder (the media folder first, else the data folder; the `sentinel_log_dir` line says
which), with the PC main log's header (`ts`, `run`, `level`, `tag`); a size rotation renames the old content to
`nevr-<time>.<n>.jsonl`. The previous session's log is the file before it. There is no `nevr-sentinel.log` and no session file.
