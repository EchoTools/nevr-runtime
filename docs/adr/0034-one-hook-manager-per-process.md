---
# atwd read contract
read: whole
read_via: cat docs/adr/0034-one-hook-manager-per-process.md
audience: all
areas: [hook-rules, quest-hooks, plugin-sdk]
summary: One hook manager per process is the rule; Quest slots chain; PC has unrecorded hooks; Quest service is dev-only.
---

# ADR 0034: one hook manager per process owns every hooked slot, and plugins hook through it

Status: accepted. Applies to the Quest build and the PC client. Decision 3's retirement of `NEVR_PLUGIN_CAP_HOOKS_ENGINE` is not due until a PC hook service exists in `sdk/include/nevr/plugin_interface.h`; at 8e9d87ed9 none does, so the flag stays in the SDK and in `src/runtime/ext/plugin_loader.h`, and it is declared debt until that service lands. Supersedes these parts of ADR 0019: decision 5's 'no chaining in v1', decision 9's refusal of a plugin claim on a registered slot, the 'Chaining' bullet of section 5, the first two rules of its "Slot registry", and 'Chaining of hooks on one slot' among its non-goals; from section 5, the statement that a plugin's handler is wrapped by `InstallThunk` (the plugin hook service installs the handler as a plain function, the exception `callback_thunk.h` rule 4 names); the refusal of a plugin importing `__gxx_personality_v0` (never implemented; the name appears only in comments under `src/quest`); and, from its predictions, P5 and P6: a second claim on a slot chains, and a plugin claim on a sentinel slot joins the chain. `DuplicateRefusedAndADifferentHandlerChains` and `ASentinelClaimAndAPluginClaimShareOneChain` in `src/quest/tests/got_hook_test.cpp` test those joins. Decision 1's PC slot write builds on ADR 0046 decision 2: it is the PC twin of the Quest manager's pinned ABS64 target. Amended in place for the PC byte write (#1774): decision 1's bullet 'The PC byte write', decision 6, and H1 and H2 carry it.

## Context

**Quest.** The sentinel's GOT backend (`src/quest/sentinel/got_hook.h`) keeps one registry of every slot it holds, writes each slot with a compare-and-swap under one lock, refuses a slot another handle owns, and has a budget (`src/quest/sentinel/hook_budget.h`). Internal calls are hooked through ADR 0021's build-time inline rows: a row's activation stores the detour into the row's slot (`src/quest/sentinel/libr15_attach.h`), the same manager's mechanism. ADR 0021's word-patch rows (`kWordPatch`, its section 11) hook nothing: they replace instruction words in place.

ADR 0019 section 5 gives plugins a host API instead of a hook engine ('Plugins never carry a hook engine. The host implements every write, under one lock, against one registry'), through `NevrQuestHostApi` (`sdk/include/nevr/plugin_interface.h`), versioned by its own `struct_size` (ADR 0019 section 4). Today it offers the input filter and the script redirect, not a general hook; claims on one slot, a sentinel slot included, form a chain (this ADR).

The combat plugin carries a second mechanism: its own page-protection calls and stores (got_swap.cpp, imported in #1591) and install helpers (`InstallImportHook`, `InstallChainedImportHook` in import_hook.h). Most of its modules install through them, outside the sentinel's registry; N151 names got_swap.cpp as an allowed page-protection site. ADR 0046 (`docs/adr/0046-combat-is-part-of-the-quest-runtime.md`) ends this: the modules move into the runtime, one unit at a time, and install through the manager.

The two mechanisms do not compose. The sentinel installs its render-configuration hooks from its constructor (`kInstallRenderConfig`, `src/quest/integration/ctor_sequence.cpp`); the combat plugin installs at the first call after load (`PluginsAction`, `src/quest/integration/production_steps.cpp`); so the sentinel takes `vrapi_SetDisplayRefreshRate` and `vrapi_SetClockLevels` first. `InstallImportHook` with no expected address looks the function up with `dlsym` and refuses a slot holding anything else, so it refuses both (#2000; those plugin modules no longer exist, ADR 0046); were the lookup to find nothing, it would accept any executable word outside libr15 and chain without a line. In the other order, a `GotHook` with no expected original takes the slot's current value as its original (`Prepare`, `src/quest/sentinel/got_hook.cpp`) and the sentinel's handlers call their original first (`src/quest/sentinel/render_config_hook.cpp`), so both would run, the sentinel's outermost, in an order set by which installed first, and no line would say so.

On the release base a third mechanism runs in the process: the reference build's runtime `libvrapi.so` (`tools/quest_release_base.py`) carries modules that hook libr15 GOT words with their own helper (imports `mprotect`, `dl_iterate_phdr`, `dlopen`, `dlsym`; log strings such as 'bvh: GOT slot for CBVHTree::%s doesn't hold the stub'; `readelf --dyn-syms` and `strings` on the reference APK's `lib/arm64-v8a/libvrapi.so`). #1737 row G6A-094 names their source: the `afkxr` modules of Ducky's reference combat build.

**PC.** The runtime (`nevr-runtime.dll`) installs most hooks through `PatchDetour`, which records each with HookGuard (N84). Others install directly and record themselves in HookGuard; some install directly and are recorded nowhere (inventory in the moved audit).

Moved: `docs/audits/2026-11-27-pc-hook-install-inventory.md`.

A plugin that installs its own detours declares `NEVR_PLUGIN_CAP_HOOKS_ENGINE`, whose comment says 'a second MinHook instance does not share the host's hook table' (`sdk/include/nevr/plugin_interface.h`); the SDK's `nevr/pc/hook_manager.h` is a scoped MinHook lifecycle the plugin supplies itself.

Prior art: ByteHook (ByteDance's Android PLT hook library, github.com/bytedance/bhook) manages every PLT hook in the process from one place, hooks newly loaded libraries automatically, and lets several hooks on one function run without conflict; a proxy calls the original through `BYTEHOOK_CALL_PREV()`.

## Decision

1. **One hook manager per process.** On Quest, the sentinel's GOT backend and its build-time inline rows. On PC, the runtime's hook table behind `PatchDetour` and HookGuard, and its slot write.

   Use ADR 0039 decision 5 to assign ownership of a game function's integration. This ADR governs how the platform binding installs it and how observation chains are managed.

- **The PC slot write.** A hook that replaces a function pointer held in a game module's data (a script DLL's slot, a vtable entry) installs through `PatchSlot` in `src/runtime/hook/patching.h`, beside `PatchDetour`, and is removed through `PatchSlotRetire`: `BOOL PatchSlot(void** slot, void* expected, void* replacement, const char* name)` and `BOOL PatchSlotRetire(void** slot, void* original, void* replacement, const char* name)`. `name` is required, as for `PatchDetour` (N84).

- **Checked.** `PatchSlot` writes the slot with one compare-and-swap of `expected` for `replacement`, so a slot that changed after the caller read it is never written. A slot on a non-writable page (a vtable in a read-only section) is made writable for the store and its protection restored, inside the manager. A slot that does not hold `expected` is refused: nothing is written, and one Warning names the hook, the slot's address, the expected and actual values (`docs/standards/logging.md`, Rule 6) and, when HookGuard holds a record at that slot, its name as owner (rule 5); `owner=none` says no hook of this runtime recorded the slot. A refused or failed write returns FALSE; the caller treats it as a hook that did not install.

- **Recorded.** A written slot is recorded with HookGuard (N84) as a slot record: the slot's address, the hook's name and the pointer-sized word it now holds (the replacement). A detour's record is the first 16 bytes of the function after the detour is in; a slot's record is the slot's own word and nothing past it, so a neighbouring slot or data beside it that the game changes is not reported. `VerifyAll` compares that word after each plugin loads, so a slot something else rewrote is reported like a detour something else overwrote; `FindOverlap` reports the slot's word as a range the runtime owns; `IsOurDetour` is false for a slot record.

- **Restored only over its own value.** `PatchSlotRetire` forgets the HookGuard record first (as `PatchRetire` does), then puts `original` back with one compare-and-swap that succeeds only while the slot holds `replacement`. A slot holding anything else keeps it, and one Warning names the hook, the slot, the value found and ours; that line is the only record (`PutBack` in `src/runtime/hook/script_hooks.cpp` writes none). It returns TRUE only when the slot was put back.

- **A second write is refused.** A second `PatchSlot` on a slot finds the first replacement, not its `expected`, and is refused with the owner named, as MinHook refuses a second `PatchDetour` at one address. A PC slot, held in HookGuard, has one handler and keeps no chain; on Quest a second handler joins rule 2's chain in the GOT backend, never through a second write. The script-hook tables refuse a second row for one slot at registration (ADR 0039).

- **The same rule on Quest.** The Quest twin is ADR 0046 decision 2's first operation: a vtable or factory word installed as a pinned ABS64 target of the GOT backend (`src/quest/sentinel/got_hook.h`), a code pointer the manager writes as a hook. The same on both platforms: the write is a compare-and-swap against the value the slot must hold, a mismatch is refused at Warning with the slot and both values, the slot is held in the manager's one record of what it owns, and removal stores the old value only over our own.

`PatchSlot` always takes the exact value; a caller whose check is a test (the script-hook tables' Slot rows: a non-null address inside the game executable's image) passes the value that test accepted, read in the same install. ADR 0046 decision 2's checked write of a data slot (`GotDataSlot`) refuses a code pointer and has no twin here: on PC a store of a data pointer is a store of game data (rule 6).

- **What it is not.** A slot write installs a hook, so the hot-path rule applies to it as to a detour (ADR 0038, and ADR 0051 rule 3; ADR 0051 is accepted). A byte write is not a slot write: it is the next bullet's `PatchBytes`.

- **The PC byte write (#1774).** Every byte write into game memory on PC goes through `PatchBytes` in `src/runtime/hook/patching.h`: a patch of game code, a checked byte patch, and a store of game data (a timestep, a score, a credits pointer). Its shape is `BOOL PatchBytes(void* site, const void* expected, const void* replacement, size_t size, const char* name)`, with an array form `PatchBytes(site, expected, replacement, name)` for a fixed array. Its checks are `PatchSlot`'s: it writes only while the site holds `expected` (a mismatch writes nothing and logs one Warning with both byte strings, Rule 6); it refuses a site another owner holds and names the owner; it records the written bytes in HookGuard as a `bytes` record, which `IsOurDetour` does not count as a detour; a refused or failed write returns FALSE. Protection is restored before the instruction cache is flushed. `expected` is a fixed argument of the call: the bytes the site already checks or documents or, where neither exists, the bytes read from the game image at that address and pinned in the source with a comment that says so. The checked patch (`nevr_checked_patch::Apply`, `src/runtime/patch/checked_patch.h`) keeps its compare; its `WriteFn` takes the site's expected bytes as a third argument (`write(dest, expected, src, n)`), so a production writer checks them, and its production writers are `PatchBytes` and `PatchBytesRewrite`. `PatchBytesRewrite` is the same write for an owner that writes its own site again (a module reload, a rollback to the stock bytes, a re-applied script patch): it retires the record that owner holds and writes again, and it refuses another owner as `PatchBytes` does. A score cell that a fill writes (`src/runtime/patch/render_config_hook.cpp`) takes the zero double as its expected bytes: a fill is written only when the game's own rating is exactly zero, so the write is refused if the game changed the cell in between. Reason: a raw write outside the manager is the one way to change game code that no owner, record or refusal sees.

2. **Several handlers per slot on Quest, in a defined order.** The Quest manager (the GOT backend's registry) keeps a chain for each slot and each handler reaches the next through the manager, so a second consumer of a slot never needs a second mechanism; a PC slot, held in HookGuard, keeps no chain (`src/runtime/hook/patching.h`, `src/runtime/hook/hook_guard.h`). The order and every insertion are logged (N17's per-hook outcome and aggregate line). The manager can also retire a hook whose target went away (a script DLL the game unloaded and loads again), so a module that hooks every load of a library has no reason to bypass it.

3. **Plugins hook through the host.** On Quest the hook service is new members of `NevrQuestHostApi`, gated by its `struct_size` as ADR 0019 section 4 designed it, so plugins built against the current header keep loading. PC gets a service of the same shape (the plugin API change it needs is stated in its own PR, with N114). Once the services exist, got_swap.cpp leaves N151's allowlist, so a page-protection call in a plugin under `src/quest` fails N151's scan, and `NEVR_PLUGIN_CAP_HOOKS_ENGINE` is retired.

4. **Code ported from another project is ported onto the service.** The module track's modules keep their logic and drop their own word-swap helpers.

5. **A refusal names the slot, the owner chain and the reason** at Warning (`docs/standards/logging.md`, Rule 6).

6. **Outside this ADR:** on Quest, ADR 0021's word-patch rows, of which the public table holds none today; and the one hook the PC host (`BugSplat64.dll`) puts on the game's main wrapper before the runtime exists, which HookGuard records (`docs/adr/0008-bugsplat-host-and-nevr-runtime.md`, N125). On PC the checked byte patch and the stores of game data are inside this ADR as `PatchBytes` (decision 1, #1774).

## Finding a violation

Scope: `src/quest`, `src/runtime`, `src/modules`, `src/core`, `sdk`, and, for H4, the documents under `docs/` other than `docs/audits/`, and the comments in those directories. Out of scope: tests, reconstructed game bodies (unproven bodies in nevr-giveyouup and proven bodies placed under ADR 0050 section 10), the manager's own files (`src/quest/sentinel/got_hook.cpp`, `src/quest/sentinel/libr15_attach.cpp`, `src/runtime/hook/patching.h`, `src/core/hooking.h`), and the write helper behind checked patches and data stores (`src/runtime/hook/process_memory.h`).

- **H1.** A page-protection call (`mprotect`, `mmap` or `mremap` on an image page, `VirtualProtect` on a game module's page) or a store into a slot that holds a code pointer (a GOT, RELRO or vtable entry, or a function-pointer data word) of a game library, outside the manager. A write made through `PatchBytes` (decision 1, the PC byte write) is not a hit. On PC, a store made through `PatchSlot` (rule 1) is the manager's and is not a hit; any other store into it, `InterlockedExchangePointer` or a plain assignment included, is. The script-hook tables' Slot rows (`src/runtime/hook/script_hooks.cpp`, the slot loop of `OnLoaded`) are its first users.

- **H2.** An install path that does not register with the manager: `InstallImportHook`, `InstallChainedImportHook`, `SwapWord`, `got_swap`, a direct `Hooking::Attach` or `MH_CreateHook` whose target HookGuard does not record, or a plugin's own `MH_CreateHook`. On PC, a write into game memory by `ProcessMemcpy`, `ApplyPatch` or `WriteProcessMemory` outside the manager's own files (`src/runtime/hook/patching.h`, `process_memory.h`, `write_ranges.h`, `hook_guard.cpp` and `hook_guard.h`, `src/core/hooking.h`) is H2 too: a raw byte write the manager does not own (decision 1, the PC byte write). `tools/internal/patchwiring` fails on one. Its allowance list is empty: the one call it named when this ADR was amended, in `src/runtime/combat/bindings/drone_observers.cpp` (#2977), is gone from `origin/main`.

- **H3.** Two installers in scope that name the same slot address or the same function, other than handlers in one manager chain (rule 2).

- **H4.** A capability flag, comment or document that accepts a second hook table. Search terms: `NEVR_PLUGIN_CAP_HOOKS_ENGINE`, `hook_manager.h`, `MH_Initialize`, `got_swap`, `second MinHook`.

## Consequences

- The combat plugin moves onto the manager before the module track adds modules, and the N151 allowlist loses got_swap.cpp.
- A probe, a fix and a feature can share one game function without knowing about each other.

## Not claimed

The cost of a chained call against a single hook on a hot path; the hot-path measurement #2017 specifies decides where a full replacement must be one function with no chain.
