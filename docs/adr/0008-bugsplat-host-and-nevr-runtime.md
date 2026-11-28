---
# atwd read contract
read: whole
read_via: cat docs/adr/0008-bugsplat-host-and-nevr-runtime.md
audience: all
areas: [pc-host-runtime, crash-reports]
summary: BugSplat64.dll is the stable host and loads nevr-runtime.dll at the game's main wrapper over one versioned C ABI.
---

# ADR 0008: BugSplat64.dll is the stable host, nevr-runtime.dll is the runtime

Status: accepted. `BugSplat64.dll` is built from `src/runtime/host/` alone and `nevr-runtime.dll` from the rest of `src/runtime/`; the package is a matched pair. ADR 0024 amends the matched-pair consequence.
Amended by ADR 0012 (three places: `nevr-runtime.dll` loads from the nEVR root, a refused or missing `nevr-runtime.dll` stops the game, and the host's journal events gain `versions`).

## Context
The game statically imports `BugSplat64.dll`, so whatever carries that name loads before `WinMain` and is the file every install and every test deployment replaces. The runtime changes with every release; what the game needs from that name (nine `MiniDmpSender` methods, a place to write a minidump, a place to load the runtime from) does not. One DLL for both would replace the stable file on every runtime change, and a runtime that fails to load would take the crash reporter with it.

## Decision
`BugSplat64.dll` is the stable host. `nevr-runtime.dll`, in the nEVR root (`%LOCALAPPDATA%\nevr\echovr`, ADR 0012), is the changing runtime. The two speak one versioned C ABI and nothing else crosses between them.

Moved: `docs/reference/host-exports.md`.

### Early start without the runtime under the loader lock
Direct-import attach: `DllMain` validates the game image (`nevr_game_image_guard`), validates the pinned 13-byte prologue of `GameMainWrapper` (RVA `0xCD510`) and installs one MinHook detour on it. It loads nothing and does no file I/O. The runtime loads on the detour's first call, after attach has returned. Before calling anything the host validates the descriptor `NEVR_GetRuntimeApi` returns (`NevrRuntimeApi`: major version, minimum `struct_size`, every required entry) and hands the runtime a `NevrHostContext` (game module, trampoline of the original `GameMainWrapper`, the host's hook target and the first 16 bytes found there). The detour returns `game_main(command_line)`; a runtime that cannot be used stops the game ("Decision: the rendezvous is the game's main wrapper"). Every failure leaves the game unhooked or running the original and returns `TRUE`, because the game imports the DLL statically and `FALSE` aborts process start.

Measured by `src/runtime/tests/bootstrap_attach` (the proof gate for the attach path; runs under Wine in `just verify`, has not run on native Windows):
- a same-thread re-entry during runtime load must bypass to the original; `InitOnceExecuteOnce` recursion on the loading thread deadlocks;
- the trampoline and the host context must be published before `MH_EnableHook`, because a racing thread enters the detour before `MH_EnableHook` returns;
- the load waits for the hook install to be journalled before it reports the journal, because the install record is written after `MH_EnableHook` returns;
- an attach failure returns `TRUE` and leaves the game unhooked.

### The host's own files
The host writes under its own per-game folder, never the game's `EchoVR` folder: `%LOCALAPPDATA%\nevr\echovr\logs\nevr-<UTC process creation time>.jsonl` is the process's one main log (the runtime and the crash path append to it too; `docs/standards/logging.md`, Rule 17) (the core's own run log, which Rule 17 leaves out, docs/standards/logging.md:762), with no other place for it; `%LOCALAPPDATA%\nevr\echovr\crashes\nevr-<pid>-<n>.dmp` is the dump path, with no other place for a dump.

Moved: `docs/reference/host-log-records.md`.

The exit flush waits at most 250 ms for the log mutex and, when it does not get it, writes nothing, because an unlocked line could interleave with the holder's. A holder that keeps the lock past 250 ms therefore loses the record. Accepted: a holder normally keeps the lock for one write, so a longer hold is itself a fault, and the exit stays bounded.

Each append to the main log holds the named mutex `Local\nevr-host-bootstrap-log` for the write only, because under Wine a `FILE_APPEND_DATA` write is not atomic and concurrent appenders (within one process, and a client and a local server sharing a prefix) overwrote each other's lines. Each wait is bounded (500 ms); a wait that times out or fails marks the lock unreliable and later appends write without waiting. A record is never blocked: it is written, without the lock when the wait did not end owned. No per-process wait budget, on purpose: it would stop serializing appends after waits that succeeded, the ordinary contended case. The crash callback creates no mutex; `BootstrapDiagnostics::Prepare` creates it once at attach (that this is safe under the loader lock is an inference, not a measurement).

### The minidump path
`BugSplat_createReport` (the `MiniDmpSender::createReport` export) writes the minidump with `MiniDumpWriteDump` from the already-loaded `dbghelp.dll`, resolved with `GetModuleHandleW`; it never loads a library inside the crash callback. Nothing in the game loads dbghelp, so `OnProcessAttach` starts a thread that calls `CrashCapture::PreloadDbgHelp` (`LoadLibraryExW`, System32 search flag) once `DllMain` has released the loader lock; a crash before it has run reports `dbghelp_unavailable`. The callback writes to its one precomputed destination (the `crashes` folder of "The host's own files"), holds an atomic re-entry guard, and writes no text file: the crash text is its record in the main log (`docs/standards/logging.md`, Rule 17). Whether `CreateFileW`, `CreateMutexW` or `MiniDumpWriteDump` allocate has not been measured.

### Where the runtime loads from
`nevr_host::ResolveRuntimePath` (`src/runtime/host/runtime_load.cpp`) is the one function that decides which file is the runtime: `nevr-runtime.dll` in the nEVR root (`%LOCALAPPDATA%\nevr\echovr`, through `ResolveRuntimePathFrom`; only a development build honours `NEVR_ROOT`, a release build ignores it), loaded with `LoadLibraryExW` and the DLL-load-directory and System32 search flags. A failed runtime stays mapped: it may already have patched something, and unmapping live code is worse than a leaked module.

## Decision: the rendezvous is the game's main wrapper
The host installs one detour from its `DllMain` on the game's main wrapper at `echovr.exe` `0x1400CD510` (`GAME_MAIN_WRAPPER`, `src/runtime/hook/addresses.h`). The game calls it once, on the main thread, with the command-line pointer. It calls `0x1400CD550` (`GameMain`), which calls the run function in vtable slot `0x3F0` (`0x14050B6E0`), whose first call is vtable slot 0, `PreprocessCommandLine`.

At the wrapper's entry the detour loads the runtime, calls its `initialize` and returns `game_main(command_line)`. `game_main` runs `GameMain` under the runtime's `setjmp`, which the access-violation handler `longjmp`s back to (N125). Recovery arms because the `setjmp` frame is the one that calls `GameMain`: the host's detour calls `game_main` from the wrapper's entry, so that frame is live for the whole run. A detour installed later, by the runtime's `initialize` at the `PreprocessCommandLine` rendezvous, would never be entered, because the wrapper is already on the stack. The `setjmp` and the `longjmp` stay beside each other in `src/runtime/lifecycle/crash_recovery.cpp`. Every runtime hook installs at the wrapper's entry, before `GameMain` reaches `PreprocessCommandLine`; `BuildCmdLineSyntaxDefinitions` is called from inside it (`0x140503ADF`), so it is installed in time too.

Library-load rule, and nothing more: no runtime hook acts on a library load before the wrapper's entry. The runtime's load filters, post-load observers and DLL-load callbacks apply from the moment the runtime registers them.

Left outside the runtime by this rendezvous: game `CLog::PrintfImpl` calls made before the wrapper's entry reach the game's log without the runtime's filter; on native Windows a fault before the wrapper's entry (where the runtime's vectored and console handlers register) is handled by the game's filter and the host's minidump. The host registers no handler; N82 says only that no handler other than the one in `crash_recovery.cpp` acts on `EXCEPTION_BREAKPOINT`.

A runtime that cannot be used after attach stops the game: a missing or unloadable file, a descriptor that does not validate, an `initialize` that fails or throws. The host writes one `game_stop` record to the run's main log (`logs/nevr-<timestamp>.jsonl`) and ends the process with exit code 78 (`RuntimeRendezvous::StopGame`, `kRuntimeStopExitCode`), because a game that runs on without its runtime is a game without the fixes the runtime exists to make. Every reason the runtime did not load exits with code 78, and the `NEVR.STOP` line names the reason and the code.

A rejection at attach installs nothing; what follows depends on the entry point. Direct-import attach (`OnProcessAttach`, from `DllMain`): a bad image, a changed prologue or a failed hook install leave the game running unmodified; the host writes `host_not_attached` and a `NEVR.STOP` line with `stopped` false and no code. `NEVR_SetGameModule` (`SetGameModule`): a changed prologue or a failed hook install do the same; a bad image stops the game: `game_stop` and `NEVR.STOP` with reason `unsupported_image`, then the image guard ends the process with exit code `0xE0420003` (`RequireSupportedGameModule`, `nevr_game_image_guard::kUnsupportedImageExitCode`, `src/runtime/lifecycle/game_image_guard.h`). The line's code is therefore 78, `0xE0420003` or absent (`docs/standards/logging.md`, "The `NEVR.STOP` line", lists each reason).

Vocabulary: "host" in this record is `BugSplat64.dll`. In the plugin ABI (`sdk/include/nevr/plugin_interface.h`) "host" is the runtime.

## Consequences
- `BugSplat64.dll` and `nevr-runtime.dll` are released as a matched pair: a package, a fresh install or a test deployment carries both, from one release; one without the other is a defect, not a configuration. What runs together is a host and a runtime that agree on `abi_major` (`src/core/runtime_abi.h`), not always one release: self-update (ADR 0024) replaces the runtime in the nevr root under the host already installed, so an updated install holds a runtime later than its host, and a release whose runtime needs a newer host reaches players by installer only. (ADR 0024 amends this consequence.)

- Acceptance: `just verify` runs `tools/verify_pe_contract.py`, which pins the export table of `BugSplat64.dll` (28 names and ordinals, `DetoursExportPlaceholder` at ordinal 1, no import of `nevr-runtime.dll`) and, with the game binary present, that the nine `BugSplat64.dll` imports of `echovr.exe` are imported by name, are the pinned set and are exported. A PE export table carries no types, so signatures and calling conventions are not covered. A change to the export table is a change to that tool in the same commit.

- `src/runtime/host/` (entry points, rendezvous, diagnostics, crash capture, loader) is compiled into `BugSplat64.dll` and the test harnesses only (`src/runtime/CMakeLists.txt`); the runtime target does not compile it. The host links no runtime code: `tools/verify_pe_contract.py` pins its imports, size and image base, and `tools/verify_host_no_core_state.py` (run by `just verify` on the unstripped build) fails when the host defines writable data that `libnevr_core.a` or `libnevr_abi.a` also defines.

- No exception crosses between the two images. The runtime catches everything in its `initialize` and in its 16 export entries (`src/runtime/lifecycle/export_guard.h`); the host's `RuntimeLoader::CallInitialize` catches whatever a runtime throws. These are the only ellipsis catches the C++ addendum allows, at a DLL boundary, each saying why on its line.

- After the flip the runtime does not hook the main wrapper; the host's detour is the only hook on it. The host context carries that hook's target and the first 16 bytes found there after the host enabled it, with a flag (`wrapper_hook_bytes_valid`) saying whether they were read. A context whose bytes were not read is accepted, because refusing to start over a HookGuard registration would take every runtime fix with it. The runtime registers the hook only when `HookRecordUsable` says the record is usable (called only on a context `ValidateHostContext` accepted); otherwise it logs a Warning in its own log, registers nothing for the wrapper (HookGuard then cannot verify that hook, and the log says so), registers no zeros and keeps running. The host module is required.
