<!-- moved from ADR 0024, lines 79-95 (Q3): update folder file table and who writes each file; looked up when touching state -->
### 2. Layout: `update\` in the root

| Path under the root | Written by | What it is |
| --- | --- | --- |
| `update\state.json` | host, runtime, installer (under the lock, by rename) | `channel`, `current` (version, runtime sha256), `owned` (relative path and sha256 of each file self-update placed), `discards` (count per release), `quarantine` (version, runtime sha256, reason, time) |
| `update\staging\<version>\` | core | the verified members of one release, complete or absent (built as `<version>.partial-<pid>`, renamed when every member passed) |
| `update\staged.json` | runtime | published last: the release, its files and their sha256; its existence is the signal "there is something to swap" |
| `update\previous\<version>\` | host | the files the last swap moved out, one generation |
| `update\failed\<version>\` | host | the files a rollback moved out, kept for the report that follows |
| `update\pending.json` | host | a swapped release not yet confirmed started: `to`, `from`, `boot_attempts`, `failed_reason` |
| `update\crashed` | host crash capture | an empty file; the swapped release crashed while `pending.json` existed |
| `update\swap.json` | host | the journal of a swap or rollback in progress |
| `update\lock` | host, runtime, installer | held from the host's first read of `update\` until its runtime is mapped, and around every write to `update\` |
| `update\manifest\` | core | the updater's own copy of the manifest, signature and version floor (the core's state directory) |
| `update\work\` | core | the download area: the release zip while it downloads (a cut-off download's `.part` stays for a resume) and until it is verified and extracted; emptied after a stage |
| `logs\nevr-update.jsonl` | core | the core's `[NEVR.INSTALL]` records for the updater's runs |
