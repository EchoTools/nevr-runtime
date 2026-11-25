# `[NEVR.PERF]` records

This doc holds the records of the `[NEVR.PERF]` tag, and a new record of the tag is written here.

Frame-time probe (`diagnostics.frame_stats`): the start line and one summary line per 10 s window; in a `mingw-measure` build (`NEVR_MEASURE_SCRIPT_HOOKS`, ADR 0037, never a release) one Info `script_hook calls=<n> frames=<n> row=<name>` line per counted script-hook row after each window line, `calls` that row's calls in the window and `frames` the window's frame count (calls per frame is their quotient, ADR 0038 rule 2); written only while `diagnostics.frame_stats` is on
