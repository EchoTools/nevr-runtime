<!-- moved from ADR 0027, lines 398-410 (Q3): Per-reader migration table; looked up while migrating each reader -->
### 10. Each reader

| Reader | What happens |
| --- | --- |
| `tests/smoke/score-log.sh` | unchanged by stage 1; a row moves to a key match (`"event":"login_success"`) in the pull request that migrates its line; the row's comment keeps the regex's "verified against real output" rule |
| `verify-server.sh`, `launch-client.sh`, `tools/winvm/checks.py` | the same: a phrase becomes the migrated line's console form (`login_injected xpid=...`) or a key match over the run log when its line migrates; `to logged in` and `rad15_live failed` are game lines and stay text |
| `AGENTS.md` verification text | stage 2 rewrites it to the config and login events, with the scripts |
| scenario steps | a `wait_log` or `expect_log` step keeps its regex over the console until its line migrates; the console form of section 6 keeps a migrated line matchable by `event` and `key=value`, and the harness gains a key match over the run log |
| `tools/host_stop_cause.py` | reads the logs folder: the host's records are in each process's main log |
| `tools/quest_autopilot_run.py` and its test | move with the Quest stage and with the plugin records (section 8) |
| `just verify` sensors, `tools/verify_log_rules.py`, the `tools/tests/` files | each is re-pointed in the pull request that changes the text or form it reads (Rule 14) |
| GTests | a capturing sink replaces the substring helpers and the `Log` stubs as their files migrate |
