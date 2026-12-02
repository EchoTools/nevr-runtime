---
# atwd read contract
read: whole
read_via: cat docs/adr/0002-crash-report-ingest.md
audience: all
areas: [crash-reports]
summary: Crash spool and deferred uploader are not built; the host and sentinel send the readable report on the next start.
---

# ADR 0002: Crash reports reach the game service through a spool and a deferred uploader

Status: accepted; the HTTPS spool and sink below are not implemented. The readable report is sent by the BugSplat64.dll host and the Quest sentinel straight to nevr-api's `POST /v3/crash-reports` (`docs/reference/crash-report.md`, "Sent to us"); the remote-log channel is not used (`docs/engine/remote-log.md`, section 7). The sink side of this ADR is specified by `tests/crash-ingest/crash_ingest_contract_test.go`.

Neither platform sends a minidump or a spooled report to a crash sink. Windows `WriteCrashDump` (`src/runtime/lifecycle/crash_recovery.cpp`) writes its `[NEVR.CRASH]` lines to `STD_ERROR_HANDLE` and, as records, to the run's main log (b53828e1d, #2072), and `nevr_crash::WriteReport` writes the readable report file to the crashes folder (5e17b08d9, #1610), which the BugSplat64.dll host sends on the next start (`docs/reference/crash-report.md`). Neither is the spool below. Quest's breakpad `DumpCallback` (`src/quest/sentinel/sentinel.cpp`) writes a minidump and `/proc/self/maps` to local files.

Capture writes to local disk from the fault context. A separate uploader, running in an ordinary context, delivers from a spool directory. Delivery is at-least-once; the sink makes it effectively once per `client_report_id`.

Capture and delivery remain separate paths, so the fault handlers never wait on network work. The sink must tolerate retries and enforce uniqueness by `client_report_id`; delivery is not complete until it acknowledges the stored report.

Invariants:
1. No DNS, TLS, HTTP, heap allocation, mutex, `Log()`, loader operation, or thread creation from Windows `BreakpointVEH` / `WriteCrashDump` (N70) or from the spool capture this ADR adds to Quest `DumpCallback`. The shipped Quest `DumpCallback` (`src/quest/sentinel/sentinel.cpp`) copies `/proc/self/maps` with raw I/O, moves the readable report beside the minidump (`FinishCrashReport`: a `rename`; `WriteReport` only when no handler wrote one, and its symbol pass can reach `dladdr` after a raw-address file is published) and writes one `liblog` line (5e17b08d9, #1610).
2. Capture is durable before delivery is attempted.
3. The spool uploader deletes a report only after an acknowledgement: status `200` or `201`, JSON content type, and a nonempty `report_id`. Network errors, malformed acknowledgements, `429` and `5xx` keep it. The shipped sender (`src/core/crash_send.h`, `Classify`; 9b239715f, #1701) takes any 2xx as the acknowledgement and renames the report to `.sent`; `400`, `413` and `422` rename it to `.rejected`; everything else, including a transport failure, keeps it for the next start.
4. Missing or invalid crash configuration disables delivery with one normal-context warning. It never blocks startup or changes crash recovery.
5. Reports go to HTTPS only, except `crash.allow_insecure_for_tests` in a non-release build. Tokens and raw bodies are never logged.

Windows capture: at post-loader initialization, before the VEH is enabled, create a per-process spool directory and pre-open three slot files with a UUID each. `WriteCrashDump` keeps its stderr output and writes identical bytes to the next slot with fixed buffers and raw `WriteFile`, then a commit footer (magic, byte count, checksum) last. The uploader accepts only a valid footer and keeps partial slots for diagnosis. Slot selection is atomic. When all slots are used, one raw stderr warning is emitted and later reports are dropped; unacknowledged evidence is never overwritten. Session ID and version are copied to fixed snapshots during ordinary execution. The VEH capture filter is unchanged. Windows v1 sends text only.

Quest capture: `DumpCallback` stays limited to raw file I/O, the report move and one `liblog` line (invariant 1) and, once the spool exists, writes a completion marker last; a lone `.dmp` is never eligible. The uploader persists `client_report_id` before the first attempt. Upload does not start from the ELF constructor or `JNI_OnLoad`; it starts from an explicit post-loader game lifecycle hook whose first action is a bounded spool scan.

Retry and retention: one uploader at a time, at most 32 reports or 256 MiB per scan, oldest first, a 15-second deadline, no redirects. Backoff is full-jitter exponential from 30 s to 6 h, honoring `Retry-After` on `429`/`503` up to 6 h. Permanent `400`, `401`, `403` and `413` move to `rejected/` with a reason file. Rejected reports are kept 7 days and unacknowledged reports 30 days, under a 512 MiB cap. Only the oldest rejected reports are evicted; if only pending reports remain, capture stops.

Sink: authenticate before parsing, stream binary parts to private storage, commit metadata and artifacts atomically before `201`, and enforce a restart- and race-safe uniqueness constraint on `client_report_id`. Limits: 256 KiB summary, 32 MiB minidump, 8 MiB maps, 41 MiB total (enforced while streaming), 32 parts. Field names, status codes and the acknowledgement shape are the header of `tests/crash-ingest/crash_ingest_contract_test.go`.

Acceptance:
- `just test-crash-ingest-contract` against an isolated staging sink, never production.
- Runtime unit tests: footer validation, corrupt-slot rejection, slot exhaustion, UUID persistence, retry classification, `Retry-After` capping, no deletion on a malformed `2xx`, deletion only after a valid acknowledgement.
- Source-invariant checks. Built: the N70 sensors in the `justfile` reject `Log(` in `BreakpointVEH` and `WriteCrashDump` and module enumeration in `WriteCrashDump` (8fd985fff). With the spool (#1303): checks rejecting networking, heap allocation and thread creation in the capture code of `WriteCrashDump`, `BreakpointVEH` and `DumpCallback` (invariant 1).
- A crash injected on a real run produces a committed record, the next safe pass uploads it exactly once, and the game starts and logs in afterwards.

Out of scope (separate work): Windows binary minidumps, symbolication, alerting and dashboards.
