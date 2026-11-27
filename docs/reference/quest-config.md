<!-- moved from ADR 0003, lines 465-478 (Q3): rejection conditions, log lines and host-test notes of the Quest config reader: reference -->
   down with it, and each logs `forced off reason=<name>`. A YAML error, an unknown top-level key, a top level that
   is not a mapping, a malformed `plugins` list, an unset `${VAR:?}`, nesting deeper than 64 levels, more than
   100,000 nodes once aliases are expanded, or a file over 64 KiB rejects the file whole: embedded values, the default
   features, one Error line `config file=<path> rejected reason=<token> (embedded defaults stay)` where the token is
   `nevr_config`'s class of failure (`ReasonToken`), never the parser's text.
   Every key source, requested and effective feature state, and rejection is logged by key or
   feature name, never by value, to logcat tag `NEVR-Sentinel` and to the run's log (`nevr-<timestamp>.jsonl` in `nevr/logs` below the
   files directory), as one JSON object per line, and the log names the file it read
   (`config file=<path> loaded`, or `absent, using embedded defaults`). A value the file gives as the empty
   string is rejected and cannot clear an embedded default. A `nevr-quest.json` in the
   same directory is not read; the log says once that it is present and ignored. The sentinel constructor reads the file once (contract 4 states the constructor's I/O
   limits). `sentinel_host_test` runs
   the constructor-then-main order, the non-regular-file paths and the log-failure paths on the
   host; the read has not been run on a headset.

<!-- moved from ADR 0003, lines 1757-1762 (Q3): the social switch and its forced-off reason login_not_enabled: config reference -->
The social switch (`quest_config.*`): the feature `social`, read from `social.facade` in `config.yaml` (the PC's key and
default, true). Its prerequisite is the login feature being effective (the facade is only meaningful with an account
and the service connection behind it); otherwise it is forced off with the logged reason `login_not_enabled`. The
config test vectors cover: login without its server key forcing social off, the chain from a missing socket URI, and
`social.facade: false`. The only consumer is the install call above.
