---
# atwd read contract
read: whole
read_via: cat docs/adr/0024-pc-self-update.md
audience: all
areas: [pc-self-update, pc-host-runtime, installer]
summary: Proposed, release builds only. The runtime stages a verified release; the host would swap it in and roll back.
---

# ADR 0024: PC self-update: the runtime stages a verified release in the nevr root, the host swaps it in at the next launch

Status: proposed. Tracking issue: #1200. Builds on ADR 0012 (static install folder and the nevr root, #575) and ADR 0023 (core install method and its C ABI, #1140). Amends ADR 0012: "A last-known-good copy of `nevr-runtime.dll` is out of scope until there is a reason for one" no longer holds, and the root layout of ADR 0012 gains the `update\` folder of section 2 ("Layout"). Amends ADR 0008: the host and the runtime that run together agree on the ABI major and are not always one release (section 1). Amends ADR 0023 section 6: its C ABI gains `NevrPcStage`, `NevrStage` and `NevrPcDiscard` (section 3; `installer/include/nevr_install.h:65,81,86`).

## Requirement
A player on PC runs the build their channel names, without an installer. At start the runtime checks whether the signed manifest names a different release for its channel, downloads and verifies it; at the next launch the host puts it in place and loads it. Four things hold in every case:
1. Nothing is written into the game folder: every file lives under `%LOCALAPPDATA%\nevr\echovr`, so no administrator right is needed and a `Program Files` or Steam install stays untouched.
2. Nothing unverified runs: a loaded file was named by the signed manifest (sha256, size), carries the release signer's Authenticode signature (the ADR 0010 verifier), and passed both checks again in the host after it sat on disk.
3. A runtime that does not start is replaced by the one that did, and a failed release is not offered again.
4. Every case leaves a log line that proves it ("Failure cases").

## Context
The host loads `nevr-runtime.dll`, verifies it with the pinned Authenticode policy and calls its `initialize` (`src/runtime/host/runtime_load.cpp`, `RuntimeLoader::Load`). Any outcome but `kLoaded` ends the game (`DegradedAction` `stop_game`, exit 78). Nothing in the host looks for a different runtime or puts one back.

## Decision
### 1. What updates, and what never does
| File | Self-update | Why |
| --- | --- | --- |
| `nevr-runtime.dll` in the root | yes | the part that changes (ADR 0012) |
| plugin DLLs this updater put in `plugins\` | yes, when the release lists them and they are signed | "Plugins" |
| `BugSplat64.dll` (the host) | **no** | in the game folder and the trust anchor; only the installer replaces it |
| `echovr_server.exe`, scripts, docs, `install-nevr-runtime.exe` | no | not loaded by the game; `pc install` writes a copy of `install-nevr-runtime.exe` beside `BugSplat64.dll`, which the host verifies and runs as `pc stage` in a child process to fetch an absent runtime (ADR 0012, "A missing runtime is fetched"); only the installer replaces that copy |
| anything a player or third party put in `plugins\` | never touched | not in the ownership list ("Ownership", item 7) |

The host and runtime speak one versioned ABI (ADR 0008); self-update runs a runtime under a host from an earlier release, so what runs together is a pair that agrees on the ABI major. A release whose runtime needs a newer host cannot be reached by self-update: the new host comes from the installer. Self-update does not detect this beforehand; the load does (`abi_rejected`, `load_failed`), and rollback puts the working runtime back and remembers the refusal. A player on a build older than the first release carrying this record runs the installer once.

Moved: `docs/reference/pc-self-update-layout.md`.

### 2. Layout
The runtime stays at the top of the root and plugins stay in `plugins\` (ADR 0012, #855, #856); `update\` is new and holds only what self-update needs. File table: `docs/reference/pc-self-update-layout.md`.

### 3. The check

```mermaid
flowchart TD
    S[runtime deferred bootstrap finished] --> D{disabled?}
    D -->|dev build, -no-update, update.enabled false, host cannot swap| X1[one line: update disabled reason]
    D -->|no| W[worker thread, off the game thread]
    W --> C[core: manifest chain, steps 1 to 7, channel release]
    C -->|manifest unreachable| X2[update check failed reason, nothing changed]
    C --> E{release equals current, or quarantined}
    E -->|yes| X3[update check none]
    E -->|no| F[core: fetch windows-zip, step 8 on it and every member]
    F -->|any check fails| X4[staging removed, nothing published]
    F --> G[runtime: Authenticode on each staged file, production policy with denylist]
    G -->|fails| X5[staging removed, discard counted in the core's stage state]
    G --> H[runtime: publish staged.json, last]
```

- **When.** Once per launch, on a worker thread the runtime starts after its deferred bootstrap (client: the graphics device exists; server: after the first original call). Never in `DllMain`, never on the game thread, never before the boot-state limit of N146. Bounds: manifest and artifact caps are the core's (1 MiB, 1 KiB, the entry's `size`), the core's own timeouts (20 s to connect, 60 s per read, no cap on the whole stage) and the worker's 120 s for the whole stage, one attempt; a result after the 120 s is not published (`update check action=failed reason=timeout`). A failure ends the worker; the next launch retries. The game never waits for it.

- **What it stages.** The release the channel names. It is the current one when the version string and the runtime sha256 in the entry's `contents` both equal the running runtime's; then nothing is fetched. Otherwise it stages in either direction: a withdrawn release is replaced by the older one the channel points at, the only way a bad release is taken back from players. The log says `direction`.

- **Release builds only.** A dev build (`NEVR-PLUGIN-TRUST dev`) never updates, so a developer's runtime is not replaced by a signed one. Exception, the Quest dev source: `update.base` (and `update.pins`) in `config.yaml` give a dev build its own manifest host and trusted keys, and a dev build with a valid base updates from it. On Quest a release build ignores both keys and says so (`update source outcome=ignored reason=release_build`, `ResolveSource`, `src/core/update/policy.cpp`, `src/quest/runtime/update_wiring.cpp`; 842c60f76); the pinned release keys and host never change. PC reads neither key: `StartProcessWorker` (`src/runtime/lifecycle/update_process.cpp`) takes no base or pins, a PC config that sets them is not counted as an unknown key (`src/core/nevr_config.cpp`), and nothing is logged about them. The host's fetch of an absent runtime is not an update and runs in a dev build too: no developer's runtime is present to protect, and the fetched file is verified with no unsigned allowance (ADR 0012).

- **Which channel.** `update.channel` in `config.yaml` when it is a channel name (1 to 64 letters, digits, `-` or `_`; `IsChannelName` in `src/core/update/policy.h`), else `stable`: absent, empty and non-name values all run `stable`, and a value that is not a channel name is a Warning (`update channel ignored`). The channel the installer records in `update\state.json` (`pc install --channel`) is not the choice: a player who installed from `beta` and has no `update.channel` runs `stable`; the installer's record is kept as written. The launch option `-set-release-channel <channel>` writes `update.channel` into the root's `config.yaml` before this check and before the host's fetch of an absent runtime, keeping every other key and comment; a value that is not a channel name changes nothing and is logged with the accepted name rule (`channel_option`, ADR 0012, `core/update/channel_config.h`).

- **Off switches.** `update.enabled: false` in `config.yaml` and the `-no-update` flag, for operators and testers.

- **A host that cannot swap.** `NevrHostContext` gains a `capabilities` word appended after `reserved`; `kMinor` becomes 2; the word is read only when `DescriptorCovers` proves it. Bit 0: this host performs the staged swap and puts back a release that does not start. A runtime started by an older host sees no bit and stages nothing, so a 6.5 MB download that nothing would apply never happens. `RuntimeRendezvous::Install` sets the bit; the context's `struct_size` is 80 (`kHostContextV1_2Size`); `HostCapabilities` reads the word only from a context that covers it.

**C ABI addition** (a row in ADR 0023 section 6): `NevrPcStage(session, root_dir, current_json, &result_json)`. `current_json` is the running runtime (version, sha256) and the quarantine list; `result_json` is `{"action":"none"|"staged"|"blocked","version","direction","files":[{"path","size","sha256"}],"reason"}`. It runs steps 1 to 8 for the channel's `windows-zip`, extracts exactly `nevr-runtime.dll` and the members under `plugins/` into `update\staging\<version>.partial-<pid>`, re-reads each file and compares size and sha256 with the entry's `contents`, then renames the folder to `<version>`. A member not listed, a member name that is not a plain relative path, or a second `windows-zip` is a refusal. CLI: `install-nevr-runtime pc stage --root DIR`, so a test or operator runs it without the game. The core is a static library inside `nevr-runtime.dll`: one signed file, no extra DLL for the plugin gate to verify. The runtime owns `staged.json` because the Authenticode check sits between the core's work and the publish, which takes the lock.

- **Two independent threads.** The check thread runs `RunCheck` once and ends. The confirmation thread waits (mutex and condition variable, `src/core/update/worker.cpp`) for the mark the per-frame dispatcher raises (`nevr_update::OnFrame`) 10 s after its first call, then runs `UpdateConfirm` once. A check stuck inside the core, which cannot be cancelled, never keeps a swapped release from being confirmed. The workers are never destroyed: a destructor at `DLL_PROCESS_DETACH` would join them under the loader lock.

- **A staged file that fails Authenticode is a discard, not a quarantine.** The staging is removed and the runtime tells the core (`NevrPcDiscard`, `install-nevr-runtime pc discard`); the core records the release's version and runtime sha256 in `update\manifest\discards.json`, and the next `NevrPcStage` answers `none` reason `discarded` and fetches nothing until the channel names other bytes. A file that could not be read (a scanner's lock) is not a verdict: nothing is recorded and the next launch retries. The runtime still writes only `UpdateConfirm`'s keys to `state.json`. Log: `update discard` with `version`, `recorded`.

- **Late results.** A result that arrives after the 120 s, or turns late while it is verified, publishes nothing and removes its staging folder (`update check action=failed reason=timeout`).

- **No root.** Without `%LOCALAPPDATA%` the worker starts no thread and logs `update disabled reason=no_root` at Warning: neither check nor confirmation may look for the update folder at the root of a drive.

### 4. The swap
The host runs it once per start, before `RuntimeLoader::Load` probes the runtime path. When `update\` does not exist it does nothing and writes nothing.

1. **Lock, held through the load.** When `update\` exists the host opens `update\lock` exclusively (`CreateFileW`, share mode 0, delete on close) before it reads anything else, retrying every 100 ms up to 30 s, and keeps it until `LoadLibraryExW` of the runtime returns; it releases before `initialize`. A second host so cannot move the runtime between the first host's probe and load. After 30 s a host that sees no `swap.json` loads without touching `update\`; one that sees `swap.json` stops with a log line, because the root may be half moved. The runtime takes the same lock around `staged.json` publication and `UpdateConfirm`, never while it downloads.

2. **Paths are confined.** The host composes every path itself from a closed vocabulary and never uses a path read from a file: the runtime is `nevr-runtime.dll`; a plugin is `plugins\<name>.dll` with `<name>` in `[A-Za-z0-9._-]{1,64}`; a version is `[0-9A-Za-z.+-]{1,64}` (stricter name rules: `src/core/update/names.h`). `staged.json` and `swap.json` store roles and relative names only; a value outside the vocabulary discards the file. `update\`, `update\staging`, `update\previous` and `plugins\` must not be reparse points: one that is blocks the swap (`reason=reparse_point`). Moves use `MoveFileExW` without `MOVEFILE_COPY_ALLOWED`, so a move across volumes fails and the journal undoes it (`reason=move_failed`).

3. **Re-verification.** For every file in `staged.json` the host opens `update\staging\<version>\<path>` with `FILE_SHARE_READ`, compares size and sha256 with `staged.json`, and runs `nevr_plugin_signature::VerifyPluginFile` with `nevr_plugin_pins::PinnedPolicy()` (no denylist; the runtime's `ProductionPolicy` adds it). The files sit on disk between launches in a folder the player can write, so the runtime's earlier check is not enough. `staged.json` is an index, not an authority: its sha256 only guards against a torn write; the signature is the anchor. The check that decides what runs is the load's own: verification handles are closed before the renames, and `RuntimeLoader::Load` verifies the file now in the root and holds it open through the load. The check before the swap decides only whether to swap, so garbage is never put over a working runtime. A failed check removes `staged.json`, adds one to the release's `discards` count in `state.json` (three discards quarantine it, so a scanner's lock or one flipped byte does not block a release for good) and loads what is in the root. Every JSON file the host reads from `update\` is capped at 64 KiB.

4. **In use.** The swap, like the rollback, needs the root's runtime not to be running in another process (a dedicated server beside a client shares the root). The host tests it by opening `nevr-runtime.dll` for write with `FILE_SHARE_READ`: a file mapped as an image refuses it. A refusal defers the work and leaves `staged.json` for a later start.

5. **The journal.** `swap.json` has a `kind` (`swap` or `rollback`), the two releases and a `phase`. It is written and flushed before the first move, rewritten at each phase, removed last. A `swap` has phases `out` (each owned root file moves to `update\previous\<from>\`, the older generation deleted first; `<from>` is the version in the `NEVR-BUILD` literal of the runtime moved out), `in` (each staged file moves to its place in the root) and `done`. At `done` the host writes `pending.json` (`boot_attempts: 1`), removes `staged.json`, the empty staging folder and any stale `crashed`, then `swap.json`.

6. **Recovery.** A start that finds `swap.json` acts by `kind` and `phase`. A `swap` in `out` or `in` is undone to the last whole state (moved-in files go back to staging, moved-out files back to the root) and the start goes on with `staged.json` present, so the swap runs again. A `swap` in `done` only finishes its cleanup. A `rollback` is never undone, it is completed (the failed release's files go to `update\failed\`, the previous ones come back, then `pending.json` and `crashed` are removed and `state.json` records the quarantine), so a failed release does not return because a rollback was interrupted. A journal that does not parse, or names a role or version outside the vocabulary, is not executed: the host stops with `reason=bad_journal`.

7. **Ownership.** `nevr-runtime.dll` is always owned. A plugin is owned when `state.json` lists it with a sha256 equal to the file in the root; one not listed, or whose bytes differ from the listing, is foreign. A staged path that is foreign blocks the whole swap (`update_swap outcome=blocked reason=foreign_file`). No stranger's file is moved, replaced or deleted.

8. **State writes.** `state.json` is written only under the lock, by a temporary file and a rename. Writers: the host (swap, rollback, discards), the runtime (`UpdateConfirm`) and the installer. A `state.json` that does not parse (a hand edit or damage; a writer cannot tear it) is replaced by one rebuilt from the running runtime with `owned` reduced to the runtime, and the host says so.

9. **A root that cannot be named blocks the swap.** A root runtime without a `NEVR-BUILD` version (or no runtime at all) blocks it (`reason=no_from_version`): `update\previous\<from>\` is named by that version and a rollback needs a named release to go back to, so a root the host cannot name is left to the installer. A version outside the vocabulary blocks it too (`reason=bad_from_version`): it is read from a file nothing has verified yet, so it is never a path and never logged.

   - **A file that cannot be read is not a damaged file.** A file of `update\` that exists but cannot be opened or read (another program holds it, access denied) is recorded with its `win32_error`: a journal stops the start (`journal_unreadable`); a `staged.json` stays and nothing is counted (`deferred reason=staged_unreadable`); a `state.json` is neither rebuilt nor written over and nothing is swapped without it (`deferred reason=state_unreadable`), though an interrupted swap is still undone and a `done` cleanup waits. A JSON file nested deeper than 16 is damaged and never parsed (`kMaxJsonDepth`).

   - **In use.** Only a sharing violation on the write-open of item 4 means another process runs the runtime (`deferred reason=runtime_in_use`); any other refusal blocks the swap (`reason=runtime_not_writable`).

10. **Left-overs.** Before it starts, the core's stage removes `<version>.partial-*` folders not touched for 10 minutes and any `staging\<version>` that no `staged.json` points at.

### 5. Plugins
A staged plugin is a member under `plugins/` of the release zip; the host swaps one in only when `VerifyPluginFile` accepts it. The release pipeline does not sign plugins (N147), so no plugin is swapped today and the zip lists none. The mechanism (ownership, journal, rollback, the same swap as the runtime, in the same set so a release is never half applied) is built and tested on fixtures with a test signature through the test policy; it has no real input until a plugin ships signed. Plugins load from the root's `plugins\` (#856), where the swap puts them. A plugin a release stops listing moves to `previous\` with the rest. Unsigned third-party plugins keep loading by the rules of ADR 0010 and are not part of this.

### 6. Start confirmation and rollback
A swapped release is `pending` until the runtime says it started.

**The mark.** The runtime confirms when the per-frame dispatcher (`DispatchPerFrameWork`, `src/runtime/frame/tick.cpp`, live on client and server) has run 10 s after its first call. `UpdateConfirm()` takes the lock, checks that `pending.json`'s `to.sha256` equals the sha256 of the file this process loaded, writes `state.json` (`current` = the new release), removes `pending.json` and `crashed`, and logs `update confirmed`. A runtime that is not the pending one confirms nothing. 10 s is a chosen constant, not a measurement.

**R1, same start (the runtime never ran).** After a swap, the load outcome `runtime_refused`, `runtime_absent`, `load_failed` or `dependency_load_failed` means no line of the new runtime ran. The host rolls back and loads the previous runtime in the same process: the game starts, on the old release.

**R1, next start (the runtime was mapped).** For `missing_entry`, `null_descriptor`, `abi_rejected` and `init_failed` (including a runtime that rejects the host context) the module's `DllMain` and static initializers ran. Production never frees a runtime (`src/runtime/lifecycle/dllmain.cpp`), so the host does not free it. It records `failed_reason` in `pending.json` and the start ends as today (exit 78) with a stop notice: NEVR was updated, could not start, was put back; start the game again. The next start rolls back.

**R2, the next start.** With `pending.json` present, the host rolls back before loading when `failed_reason` is set, or `crashed` exists, or `boot_attempts` is already 2; otherwise it adds one to `boot_attempts` and loads the pending release again. A new release gets two starts to reach the mark. The rollback, like the swap, runs only when no other process has the root's runtime mapped; otherwise the host loads the pending release and decides at a later start, so a second server starting inside the first one's ten seconds cannot condemn the release.

**The crash marker.** The host's crash capture creates `update\crashed` with one raw `CreateFileW`, from a path prepared at attach, when `update\pending.json` exists at the moment of the crash (one `GetFileAttributesW`). `Capture` calls `MarkUpdateCrashed` before it writes the dump and logs one `crash_marker` record. A crash after `UpdateConfirm` finds no `pending.json` and leaves nothing.

**The rollback.** Under the lock and a `rollback` journal: each file of the pending release in the root moves to `update\failed\<to>\`; each file in `update\previous\<from>\` moves back. The restored runtime passes the same `VerifyPluginFile` check as any runtime before it loads. `state.json` records the failed release and its runtime sha256 in `quarantine`. The core is handed the quarantine list and does not stage a quarantined release; the channel naming another version ends the matter.

**No previous.** When `update\previous\<from>\` is missing or its runtime does not verify, the host loads nothing it cannot verify: it stops with the missing-runtime message of ADR 0012 (the installer is the recovery) and logs the cause.

**Order at a start:** recover a journal; decide what to do with a pending release; only when none is pending, swap a staged one. A staged release waits while one is pending (`update_swap outcome=deferred reason=release_pending`), because swapping would move the unconfirmed release over the last confirmed one. A staged release that `state.json` already quarantines (same version and runtime sha256) is dropped and not counted (`outcome=discarded reason=quarantined`).

**Decision when `pending.json` is there.** Roll back for `failed_reason`, else `crashed`, else `unconfirmed` (`boot_attempts` 2 or more); with none, the start is one more try (`boot_attempts` + 1) and the pending release loads. While another process has the root's runtime mapped nothing is rolled back (`update_rollback outcome=deferred reason=runtime_in_use`) and nothing is counted: a start beside a running one is not a try, so the first one's trial is the trial. The start that finishes an interrupted swap's cleanup is not a try either (that swap's start never got to load). A `pending.json` that names a runtime other than the one in the root is stale and dropped with its marker (`reason=pending_stale`), because the host moves no file it did not place.

**The rollback checks first and moves nothing until they pass:** `update\previous\<from>\nevr-runtime.dll` exists (`no_previous`) and verifies (`previous_unverified`); no link is on the way (`reparse_point`); no foreign file where a restored plugin goes (`foreign_file`). Then a `rollback` journal (`from` the failed release, `to` the restored one, `failed_sha256`, `reason`) with phases `out` (failed files to `update\failed\<failed>\`, one older failed generation deleted first), `in` (previous files back), `done` (`owned` = restored files with sha256, `current` = restored release, `quarantine` gains the failed release with version, runtime sha256, reason, time); only then `pending.json`, `crashed`, the emptied `previous\<to>\` and the journal go, so a failed release is never offered again. `no_previous` and `previous_unverified` stop the start (`update_blocked`) and leave the root as it was; the other checks leave the pending release loading.

**Records are built from what the host verified.** The swap's journal carries the sha256 of every file that moves in (`in_sha256`) and of the runtime that moves out (`from_sha256`); the rollback's carries the sha256 of every file that comes back, read before anything moves (`previous_unreadable` refuses the rollback when one cannot be read). The cleanup at `done` writes `owned`, `current` and `pending.json` from those, never from a re-read that can fail on a file another program holds: a gone file is skipped, a held one is still recorded. A journal without them (an older one) falls back to reading, and a file that cannot be read leaves the cleanup for the next start.

**A load the host refuses is not a try** (Quest, `src/quest/shim/update_start.cpp`). A runtime the shim does not call because a host input is missing (`runtime_load outcome=host_context_refused`) ran nothing and says nothing about the release. The try the start counted is given back under the lock (`UncountTryIn`: `update_trial outcome=not_counted reason=host_context_refused`), nothing is rolled back or marked, and the start tries the APK's baseline with the same inputs.

**When the previous release cannot be restored in the same start**, the failed release stays in the root and is marked (`failed_reason`; the first failure stays), so the next start tries again; the `update_rollback` record of a runtime in use says whether the mark was made (`marked`).

**Only a fault the game does not recover leaves the marker.** PC: the game recovers a recovered fault before its crash reporter, which is where `Capture` runs, so nothing is written. Quest: the marker runs after the game's handler (`crash_first_hook.cpp`, `OnSignal`, `Actions::unrecovered`); a handler that jumps out or returns with the faulting context changed has recovered the fault and nothing is written. A game handler that ends the process, hangs or faults inside itself writes none: that release reaches the R2 count (`boot_attempts`) instead. Not seen: a recovery that leaves the registers as they were writes the marker.

**Confirmation order.** `UpdateConfirm` writes `state.json` first, then removes `pending.json` and `crashed`: a kill between the two leaves a pending record that names the confirmed runtime, which the host drops as stale. The confirmation runs whether or not checks are enabled.

Limits stated, not solved: a client and a server share one confirmation, so a release that starts on a client but fails on a server after the mark is not rolled back (`update confirmed` carries the process's role; a server operator has `update.enabled: false`). A withdrawn release that the channel replaces with an older one is rolled back and quarantined when the older one fails, which leaves the player on the withdrawn release. The host's check has no denylist, so a rollback can restore a release denylisted after the player ran it (the accepted cost of ADR 0012's check of `nevr-runtime.dll` before the host loads it).

### 7. The installer's part
`install-nevr-runtime pc install` (and so `install.ps1`) writes `update\state.json` with the channel and the installed release, under the lock, and removes `swap.json`, `staged.json`, `staging\`, `previous\`, `failed\`, `pending.json` and `crashed`: after an install the installer's release is the baseline and nothing older competes with it. The quarantine list stays. `uninstall.ps1` does not touch `update\`. `state.json`'s `channel` is written here and is not read by the runtime's choice (section 3: `update.channel`, else `stable`). Every `update check` line carries `channel` and `channel_source` (`config` or `default`), so a player whose config disagrees with the installer shows it in the log.

Built in `installer/src/update_state.rs`, called from `Session::pc` after the files are installed and read back. It runs after every `pc install` that ends `installed` or `unchanged` (the release in the root is already the package's: it is the baseline as much as a fresh install, and a reinstall after a failed update must clear what the failure left). `pc plan` and `pc uninstall` never run it. The host's fetch of an absent runtime writes the same baseline (`channel`, `current`, `owned`; discards and quarantine kept) under the same lock, and no `pending.json` (`BuildBaselineState`, `core/update/fetch_start.h`; ADR 0012).

**Order.** Take the lock; read `state.json`; remove `swap.json`, `pending.json`, `crashed`, `staged.json`, `staging\`, `previous\`, `failed\` in that order (the journal goes first, so a start never undoes a half swap over the new baseline); then write `state.json` by temporary file and rename. `work\` and `manifest\` are the core's and stay.

**A failure** leaves the installed files installed and ends the run `0`: the install worked and the game runs, but the host would stop at its next start on what an earlier update left. It is never silent: an ERROR `update_state` line, and a WARNING in the end reason (the CLI prints it on standard error) saying self-update is off until the next install, with the reason.

### 8. Logging
A runtime line is `[NEVR.UPDATE] <event> key=value ...` through `Log()`. The host writes JSONL records to the run's main log (`nevr-<timestamp>.jsonl`) with tag `NEVR.HOST`. The core writes `[NEVR.INSTALL]` records to `logs\nevr-update.jsonl` (the core's own run log, which Rule 17 leaves out, docs/standards/logging.md:762). No record carries a token or a response body. The records and their fields are in `docs/reference/logs/nevr-update.md`.

Moved: `docs/reference/logs/nevr-update.md`.

### 9. `NEVR_ROOT`
`NEVR_ROOT` replaces the root in a dev build only, and only for the host (`ResolveRuntimePathFrom`); the runtime's state paths (`nevr_root::RootW`, `RootA`) read `%LOCALAPPDATA%` alone. The swap resolves the host's root through the same function, so in a dev build it would act on the override root while the runtime's state sits elsewhere. Self-update never runs in a PC dev build, so the two never disagree; a test pins that the worker refuses to start in a dev build. (A Quest dev build with `update.base` does update; Quest has no `NEVR_ROOT`, its root is the host's `update_root`.)

## Failure cases (acceptance)
Each case is a test ('Tests, failing first') and, where the game can show it, a live run on a game copy; each leaves the log line shown.

F5 a staged file fails Authenticode in the runtime: staging removed, discard counted, unchanged; `update verify ok=false`, `update check action=blocked`.
F6 a staged file changes between launches: the host's re-verification fails, the root's runtime loads, staged is discarded and counted, the third discard quarantines; `update_swap outcome=discarded reason=<size, sha256 or verifier text>`.
F7 the swap is interrupted (kill, power loss) at any step: the next start finds `swap.json`; a swap is undone to the last whole state and runs again, one at `done` finishes its cleanup; a whole release in the root, never a mix; `update_swap outcome=recovered`, then `outcome=swapped`.
F8 another process runs the root's runtime: the swap is left for a later start, `staged.json` stays; `update_swap outcome=deferred reason=runtime_in_use`.
F9 the new runtime is refused or will not load (the file never ran): the host rolls back and loads the previous one in the same process, the new one is quarantined; `update_rollback mode=in_process reason=runtime_refused`, then `runtime_load outcome=loaded`.
F10 the new runtime is mapped and then fails (ABI rejected, no entry, `initialize` fails): `failed_reason` recorded, this start stops (exit 78) with the notice, the next start rolls back and runs the old release; `update_rollback mode=next_start reason=abi_rejected` (or `init_failed`).
F11 the new runtime crashes during boot: `crashed` is left because `pending.json` exists, the next start rolls back; `crash_marker outcome=written`, then `update_rollback mode=next_start reason=crashed`.
F12 the new runtime starts but never reaches the mark in two starts: the third start rolls back to the old release; `update_rollback mode=next_start reason=unconfirmed boot_attempts=2`.
F13 the rollback has nothing to restore, or the restored file does not verify: the host loads nothing it cannot verify and stops, the installer is the recovery; `update_rollback outcome=failed reason=no_previous` (or `previous_unverified`), then `game_stop`.

## Why this shape
- **The runtime cannot replace itself**: a loaded DLL cannot be overwritten. The host runs before it, so the host swaps.
- **No updater process.** The game is started by the platform's launcher, not by a program of ours; only the host runs early.
- **The host does not download.** It must work when the network, the manifest and the runtime do not; it stays small and its trust anchor stays the pinned Authenticode policy. It links no network code: an absent runtime is fetched by the core's CLI in a child process, and the host verifies the result as it verifies a staged file (ADR 0012).
- **Renames and a journal, not a version folder and a pointer.** A folder per release with one pointer file flipped atomically would be simpler to make atomic, but the runtime would no longer sit at the top of the root, which ADR 0012, #855, the host's resolver and the Wine deployments fix. Renames inside one volume with a journal keep that layout.

## Tests, failing first
Each test is run once with the line it covers changed, and must fail (the mutant discipline of `AGENTS.md`). The cases are in `src/runtime/tests/test_host_update_swap.cpp` (host), `installer/tests/pc_stage.rs` (core `pc stage`) and `src/runtime/tests/test_update_worker.cpp` (runtime worker).

A source check that the swap and the check write nothing under the game folder: every path they build starts from the root.
Live, on a throwaway game copy, nested display, one client: a signed release staged, swapped and confirmed (`versions` record shows the new version, `update confirmed`); a corrupted staging (F6); a fixture runtime that fails its `initialize`, one that crashes, and one that is refused (F9 to F11).

## What is not known
- That a loaded `nevr-runtime.dll` refuses a write-open on native Windows (section 4, item 4). Under Wine (11.20) it does: `test_host_update_swap` maps the root's runtime in its own process, the write-open is refused with a sharing violation (32) and the swap is deferred (`F8_AMappedRuntimeDefersTheSwap`); a second process mapping it is not measured. Under the same Wine a directory symbolic link reads as a reparse point (`F22_AReparsePointInTheUpdateFoldersBlocksTheSwap`). Native Windows is not measured.

- Not measured: whether `MoveFileExW` renames of a runtime that another process has open for read are allowed, and what a rename of a mapped image does under Wine.

- Not measured on native Windows: the Rust core running from a worker thread. Under Wine 11.21 it links into a MinGW C++ binary and answers from a non-main thread (the version, a refused configuration, a manifest fetch from an empty folder and an https fetch to a closed port each come back as a status: `test_update_core_link`), and `nevr-runtime.dll` links it. The DLL gains the imports `bcrypt.dll`, `bcryptprimitives.dll`, `userenv.dll` and `api-ms-win-core-synch-l1-2-0.dll`; whether each resolves on the oldest Windows the game runs on is not measured.

- Not offered: pinning a player to one build. `update.enabled: false` stops all updates; a pin to one release does not exist.

- No in-game notice to the player (a release that needs the installer, a rollback that happened). Every case is in the log; the only message on screen is the stop notice of a failed start.

## Not built
1. A first release that carries a swapping host: players move to it with the installer once; from then on self-update runs.
2. Later: a periodic check for a long-running server, per-role confirmation, an in-game notice, signed plugins from the release pipeline, and the Quest counterpart (ADR 0023 section 7).

## Relation to other records
ADR 0010 is extended: the verifier has a third use, the host's check of a staged file before the swap.

## Consequences
- A runtime fix reaches players at their next launch after it is published to their channel; a bad release is taken back by pointing the channel at another.

- The host gains the swap and rollback code and is the file that changes least: every line of it needs the strictest review and the tests above; a defect in it ships by installer only.
- `nevr-runtime.dll` grows by the core and its TLS stack.

- The channel decides what every updating player runs; promotion to `stable` is the release gate.
