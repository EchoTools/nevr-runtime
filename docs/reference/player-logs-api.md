<!-- moved from ADR 0030, lines 59-62 (Q3): request body schema of a new API; looked up when building client and service -->
- **Body.** JSON: `schema` (1), `install_id` (the random id `crash_send.h` already keeps), `build`, `platform`
  (`pc`|`quest`), `headset`, and `files`: a list of `{name, session, truncated, text}` with at most 4 entries,
  `session` being `current` or `previous`. Unknown fields are a 400. The service records the source IP only in its
  request log, not in the document.
