# `[NEVR.STOP]` records

This doc holds the records of the `[NEVR.STOP]` tag, and a new record of the tag is written here; its fields and reasons are the table in `docs/standards/logging.md`, "The `NEVR.STOP` line".

In the moved text below, "below" means `docs/standards/logging.md`, "The `NEVR.STOP` line" (its fields and reason table), not a part of this doc.

A command line the run is refused for: the stop line (JSON), exit code 64

The one line the `BugSplat64.dll` host writes to standard error when it stops the game or leaves it running without `nevr-runtime.dll` (`runtime/host/stop_line.h`, #1252), with the same facts in the host log. The value of the line's `tag` field; fields and exit codes in "The `NEVR.STOP` line" below
