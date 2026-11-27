<!-- moved from ADR 0021, lines 447-455 (Q3): Dated Quest 2 capture evidence: timestamps, trampoline addresses, its limits -->
  Quest 2 (the run of 2026-10-28, v5.16.1 first launch, 07:09 to 07:41 local time): the sentinel log holds six launches between
  07:38:53 and 07:39:07 local time (`ts_unix_ms` 1793191133724 to 1793191147229), each with two `restore_protect_failed` lines
  and the same two trampolines: `0x000000748dfe9000` for the join hook (target page ending `ba8`) and `0x000000748df5d000` for
  `ui_texture.attach` (target page ending `5c4`), 12 lines in all, none with `trampoline_map` or `trampoline_rx`. The same log's
  later launch of a 5.16.2 development build writes no code and makes no trampoline (`code_write_skipped`). Limits: the sentinel
  log has no device field (`hwdump` is off), so "Quest 2" rests on the run's record and the timestamps; the logcat capture
  of that run has no `NEVR-Sentinel` and no libr15 line at all, so its silence on `execmem` or `execmod` for libr15 proves
  nothing; and neither device has shown a call through a trampoline, because the first call into the patched page faulted
  before reaching it. The first Quest 2 run of this design is the first execution from an anonymous executable page on that OS.
