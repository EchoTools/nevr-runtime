# `[NEVR.LOGSEND]` records

This doc holds the records of the `[NEVR.LOGSEND]` tag, and a new record of the tag is written here.

The player log upload (`core/log_send.h`, ADR 0030, #1788): one Info line per tap with the file names and sizes, one Info line with the status and the code, a Warning with the status and the transport error or HTTP status on a failure. Never the text of a log, the body or the answer
