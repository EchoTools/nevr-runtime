<!-- moved from ADR 0027, lines 340-341 (Q3): Truncation rule for msg and msg_truncated_bytes key; looked up when editing the filter -->
- **Truncation.** `max_line_length` and `truncate_patterns` cut the `msg` of a game line and of a printf record, at a
  character boundary, and the record says so with `msg_truncated_bytes`. A structured record is bounded by section 2.

<!-- moved from ADR 0027, lines 348-351 (Q3): Health and zero_game_lines record keys (N79, N88); looked up when editing the filter -->
- **N79, N88.** The health line becomes `event` `health` with `emitted`, `suppressed`, `suppression_pct`, `game_lines`,
  `interval_s` and `write_failed`; the zero-game-lines warning becomes `event` `zero_game_lines` with `cause`
  (`hook_not_installed`, `hook_taken`, `game_idle`). Both stay driven from the per-frame tick.
