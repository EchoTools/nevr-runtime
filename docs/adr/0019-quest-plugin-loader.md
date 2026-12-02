---
# atwd read contract
read: whole
read_via: cat docs/adr/0019-quest-plugin-loader.md
audience: all
areas: [quest-plugins, plugin-sdk]
summary: Quest plugins are proposed as shared objects in the APK, pinned to libr15 build IDs, hooking only through the host.
---

# ADR 0019: a plugin loader for the Quest build

Status: Proposed. Parts superseded by ADR 0034 (see its Status).

Not yet observed on a headset: every behaviour below that depends on the Android loader, the headset or the game's call order is a prediction, and the "Predictions" table is what the first headset run must check. Tracking issue: #959. Amended by ADR 0034: hook claims on one slot chain (decision 5's 'no chaining', the `InstallThunk` statement of section 5 and the `__gxx_personality_v0` refusal are superseded; decision 9, "Slot registry", slice 2, "Non-goals (v1)" and the predictions follow it; see ADR 0034 Status).

## Context

The only in-process hook backend on Quest is the GOT import hook (`src/quest/sentinel/got_hook.h:4-13`); it cannot reach a direct, inlined or vtable call. An inline backend is deferred until an ADR proves it (ADR 0003, "Binary and hook discovery gate"). Every Quest behaviour change is compiled into the sentinel with its own pinned addresses (`src/quest/sentinel/pinned_targets.h`); a change that must ship separately, or be built by someone else, has no route.

Question: how a separately built artifact loads into the Quest process and hooks the game under the sentinel's rules (build-ID pins, checked writes, one owner per slot, loud failure) without each plugin carrying its own hook engine. A second hook engine does not share the host's table (`NEVR_PLUGIN_CAP_HOOKS_ENGINE`, `sdk/include/nevr/plugin_interface.h:505-506`).

## Decision

1. Artifact: an AArch64 shared object `lib<name>.so`, built with the `android-arm64` preset and packaged at the APK's `lib/arm64-v8a` by the `zip -0` route the sentinel and the original loader use. Trusted through the APK signature; nothing outside the APK loads in v1. The repack runs `tools/check_quest_static_init.sh --plugin` on each plugin, refuses a file name that collides with a store-APK or staged `lib/` entry, and checks the signed APK holds every library's bytes (`tools/cmd/quest-repack-libs`).

2. Manifest: the repack writes `lib/arm64-v8a/libnevr_plugin_manifest.so` (JSON, `schema` 1; its `lib*.so` name makes the installer extract it beside the plugins) listing the plugins it packages; the loader loads each with no config entry. The ordered `plugins:` list in config.yaml overrides a packaged plugin (`enabled`, `required`, `args`, `target`; `early` can be set, not cleared) and names the rest; config changes how a packaged plugin runs, never which bytes run (the manifest sha-256 stays). On Quest `file` is a basename inside the native library directory only. Load order: manifest order, then config-only entries in config order.

3. Install moments, two: (a) in the sentinel constructor after the reporter starts, `early` entries only, and only if the constructor-time `dlopen` prediction (P10) holds; (b) at the first call of the post-load hook (the hook on the game's own `dlopen` slot), every other entry. The plan (config read; one record for each entry the list alone settles) runs earlier, before the counters; each other entry's file checks and record come at its moment.

4. ABI: the existing C ABI, unchanged in every signature and struct layout. Quest adds one `flags` bit (`NEVR_HOST_PLATFORM_QUEST = 0x20`) and ctx-tail fields gated by `ctx_size` (`game_build_id`, `data_dir`, `quest`). No version bump in v1.

5. Hook API: the host, not the plugin, owns the hook machinery. Operations: (i) GOT import hook (exists), (ii) data-word swap for vtable and RELRO function-pointer slots, (iii) checked data write (data only, never code), (iv) inline backend, not in v1. Claims on one slot form a chain (ADR 0034), under one process-wide lock.

6. Helpers: the host offers what needs host state: a fault-tolerant read, a game-thread tick (multiplexed over the one `CR15NetGame::Update` hook the sentinel holds) and a module-base resolver. Pure helpers live in the header-only plugin SDK (`sdk/`).

7. Version pinning: a plugin declares the libr15 build IDs it supports as an ELF note in its own file (section 7); the loader refuses every other build with one line, before init. No address is used without a pin: the host API refuses a plugin hook target with a null or empty build ID (`src/quest/plugin/slot_hook.cpp:142`, 8f1382996; ADR 0003 identity gate; ADR 0004 step 0), and will refuse the same for `SwapWord` and `CheckedWrite` when slice 3 builds them (neither exists yet). The sentinel's own `GotTarget` may carry no build ID where the module has none and the slot is pinned by module file name, symbol and link-time address (`pinned_targets.h:41-45`, #1137).

8. Content: plugins carry no game-derived bytes. Game-derived data is generated on the device from the owner's own installed copy; a plugin reaches the owner's data directory and a named generate step through the host and never fetches game data.

9. Registry: one process-wide slot registry (the single copy of the GOT backend), holding one entry per handle that has installed, keyed by slot address (`g_links`, `src/quest/sentinel/got_hook.cpp`). It is not seeded from `pinned_targets.h`: a claim on a slot joins that slot's chain whether or not another owner has installed yet (8f1382996, #2001), and a duplicate of the same handler is refused (ADR 0034; `src/quest/sentinel/got_hook.h:49`, `src/quest/tests/got_hook_test.cpp:652`).

10. Logging: plugin lines keep the Rule 15 shape `[NEVR.PLUGIN] plugin=<id> ...` and reach the sentinel logger (logcat and `nevr/logs/nevr-<timestamp>.jsonl`). The loader writes one `plugin_load` record per plan entry, including refusals and disabled entries, except for the entries still pending when the process ends during a plugin pass (section 3).

11. Verification: the ADR 0004 regime: pin binaries, host tests with fixture shared objects, an explicit blocker list for every Bionic-only claim; predictions and falsifiers (under "Headset acceptance") are written before any code.

## 1. Artifact and trust
Rejected for v1: loading plugins from the app's private files directory. It needs its own trust pin and is the riskiest load path: Android 10 and later restrict loading native code from app-private storage; the rule's reach at this build's `targetSdk` 29 is UNVERIFIED. Reconsidered only if P3 shows it loads.

Trust: a shipped plugin is trusted because the APK signature covers every entry and the repack signs last. A player cannot add a plugin without re-signing, and a re-signed APK cannot update an installed app signed with another key (platform behaviour, to be confirmed in P12). A plugin the player puts elsewhere is not loaded in v1. The repack writes each packaged plugin's sha-256 into the manifest; the loader refuses a file whose bytes differ (`manifest_hash_mismatch`) before mapping it, for every config entry that loads that file.

Rejected: the trust hash in `config.yaml`. The config is player-writable data, the reason ADR 0010 keeps the signature mode out of config (`docs/adr/0010-signed-plugins-only.md`, section 3, "The mode of a run").

## 2. Config and login
A config file that is absent or rejected as a whole leaves every packaged plugin on with its manifest values. When the file existed and was rejected as a whole, every `plugin_load` record of that launch carries `config_rejected=1` (`ResolvedConfig::fileRejected`, #1579); an absent file is not a rejection and the records carry `config_rejected=0`. Load-and-say-so, not hold: holding all packaged plugins would disable all of them for one bad key.

On Quest `file` defaults to `lib<name>.so` and is a basename (else `file_outside_directory`); `required` logs and continues, so a failed required plugin never stops the game.

Rejected: a separate Quest operator manifest, a second source of truth for operator configuration; the packaging manifest is build output no operator edits.

Adopted: the Quest login carries the plugin list as `nevr_plugins`, from the same builder as PC. One object per plan entry, the reason token as `error`, `pending` while waiting for its moment. Members are written as indexed paths (`nevr_plugins[0]|name`, the form libpnsovr `ToJson` uses); that the live CJson builds the array from them is not seen on a headset. A refusal never costs the identity: the login goes out without `nevr_plugins` and the `quest_login` record says `plugins_written=0`.

`early` on Quest means init at moment (a), so one config file works on every platform. If P10 fails, `early` entries are refused with `early_unsupported`, logged, and nothing else changes.

## 3. Install moments

Plan runs after the configuration step: read `plugins:` and settle every entry the list alone decides (`disabled`, or `refused` as `file_outside_directory`, `duplicate_file` or `early_unsupported`), writing its `plugin_load` record; every other entry stays pending and no file is read (`src/quest/plugin/plugin_plan.cpp`, `Loader::Plan`; 9e5d097d5). The file checks (SHA-256 against the manifest hash, GNU build ID, machine type, build-ID list) run in `Loader::Load` at the entry's own moment, before `dlopen`, and write its one record (c2eabdc2f, #1117); no plugin code runs before them. Early init runs after the reporter starts and before the clock hook, for `early` entries only (gated by P10). Normal init runs from the post-load hook's `AfterDlopen` (`src/quest/integration/post_load.cpp:151`) on the same thread after its own work, so no sentinel frame is live while a plugin runs. A normal plugin that never gets init is reported `not_started` with the reason (`Loader::Finish`). The one exception is a process that ends while a plugin pass holds the loader mutex: `FinishPlugins` takes it with `try_to_lock`, does not wait for a plugin and logs `plugin_runtime step=finish status=busy`, so the entries still pending then have no `plugin_load` record (`src/quest/plugin/plugin_runtime.cpp`, `TheFinishNeverWaitsForARunningPass`; 9e5d097d5).

Moment (a), constructor time, runs before the game's own code; whether the game library is relocated and `dlopen` is safe there is UNVERIFIED (P10). Init at (a) may use only host services that touch no game slot, and a GOT install at (a) is refused until the slot's expected original is the relocated value. Moment (b) allows GOT installs and checked writes; its init runs on the thread that called the game's `dlopen`, inside its load path, and P8 measures the added time.

Rejected for v1: a dedicated loader thread with a readiness signal; no readiness signal in the tree is measured safe. Moment (b) is accepted with P8's bound (under 50 ms); the thread is a later change if P8 fails.

## 4. ABI
`NevrPluginShutdown` is not relied on: Quest processes end by `_exit` at the end of `android_main` (ADR 0020). `NevrPluginGetInfo` is the only required export.

Moved: `docs/reference/quest-plugin-abi.md`.

Every pointer in the context and in `NevrQuestHostApi` is process-lifetime. Quest meanings of fields that differ from PC (`base_addr` is the libr15 load base; `net_game` null; `game_state` 0; `IS_CLIENT` only; no asset exports): `docs/reference/quest-plugin-abi.md`.

The API version (10: `NEVR_PLUGIN_API_VERSION`, `sdk/include/nevr/plugin_interface.h`; the bump history is the AGENTS.md plugin SDK table) is bumped for Quest only when an existing field or signature changes meaning or layout. A PC DLL cannot load on Quest (wrong machine type), so PC meanings never reach a Quest plugin.

Rejected: a separate `NevrQuestGameContext` with its own export and version: two lifecycles mean two entry points, two loaders and two sets of tests. Cost of the chosen design: `base_addr` changes meaning by platform flag.

## 5. Hook API
The host implements every write under one lock against one registry ("Slot registry"). The host's own hooks go through its thunk installer (`InstallThunk`, `src/quest/sentinel/got_hook.h`); the plugin hook service installs a plugin's handler as a plain function, the one exception `callback_thunk.h` rule 4 names (ADR 0034).

A plugin handler is `noexcept` and built without exception support. The loader cannot check a plugin's frames and does not refuse a plugin that imports the C++ personality routine (`__gxx_personality_v0`; ADR 0034). `SwapWord` and `CheckedWrite` specs: `docs/reference/quest-plugin-host-api.md`.

Moved: `docs/reference/quest-plugin-host-api.md`.

## 6. Helper services

`SafeRead(addr, len, buf)` returns a status and never faults on an unmapped address. The address is validated against the loaded image's mapped segments before the read; no signal handler is installed, and a plugin may not install one, because the crash reporter owns the fault path. P11 tests it.

`TickRegister(callback)` is multiplexed over the `CR15NetGame::Update` hook the login prompt installs (`src/quest/sentinel/login_prompt_hook.cpp:937`), with no second hook on that slot. The login prompt hook moves behind this tick, so the host owns the Update slot and dispatches.

Plugin-side library, header-only in `sdk/include/nevr/`: bounded byte comparison, fixed-width pointer read on a checked copy, string and key builders. No byte-signature scanner in v1: it would be a second way to find an address, which the build-ID pin exists to prevent.

Rejected: tick and module base in the plugin-side library: they need the sentinel's state (the Update slot, the image list), and a copy per plugin would be a second owner of the same slot.

## 7. Version pinning
A plugin declares the libr15 build IDs it supports as an ELF note in its own file: `NEVR_DECLARE_SUPPORTED_BUILD_IDS("<id> <id>")` (`sdk/include/nevr/plugin_interface.h`), owner `NEVR`, type 1, lowercase hex IDs separated by spaces. It is data, not a function, because the loader must know the list before it maps the object (mapping runs constructors; a plugin runs no code for a build it does not support). The loader compares the note, read from the file bytes it already hashed, with the running libr15 build ID; the pinned value is `kLibR15StockBuildId` (`src/quest/sentinel/pinned_targets.h`). When libr15 is patched at build time it compares with the plugin identity, not the live note (ADR 0021 section 12). The same pre-`dlopen` pass refuses an unreadable file (`file_unreadable`) and a non-AArch64 object (`machine_type`). A plugin mapped and then failing (`no_plugin_info`, `init_failed`, an exception) is `dlclose`d.

No note: refused with `build_ids_undeclared`, stricter than PC (where an UNDECLARED capability still loads) because a plugin's addresses are valid only for the build it names. Mismatch: refused before init with `plugin_load outcome=refused reason=build_id_unsupported`, the game build ID and the plugin's list; the game still starts.

A plugin whose list names the running build is refused with `libr15_not_verified` unless the load saw our patched libr15 (the file `Attach` verified, ADR 0021 section 12): a matching note on the stock file is not enough, because the plugin's addresses are properties of the patched file's stock identity. The check runs after the build-ID verdict, in the early and the normal pass.

Rejected: the build list in `config.yaml`: the operator's config would decide which builds a plugin may touch, and the plugin's author is the party who knows which builds the addresses hold for.

## Content policy
A shipped plugin carries no game-derived bytes (assets, manifests, packages, textures, extracted OBB content, copies of game files). The loader cannot enforce it: review and the APK signature are the controls. Game-derived data is made on the device from the owner's own installed copy at first run, as the data step does (ADR 0013: a release build never writes, replaces or deletes the player's data and never fetches it). A plugin reaches it through two host calls: `data_dir` and `RequestGenerate(name)`; the host runs a named generator that writes only into the owner's data directory and logs (generators are not designed here). A plugin never fetches game data from any host. The loader provides no network API but cannot stop a native plugin opening its own socket: a stated limit, not a control.

## Slot registry
One process-wide registry, owned by the single GOT backend, which the build links once because a second copy would carry its own lock and registry (`src/quest/CMakeLists.txt:285-286`). Plugins reach it only through `NevrQuestHostApi`. Key: the resolved slot address; the module's build ID is checked when the slot is resolved (`Resolve`, `got_hook.cpp:970-977`). An entry exists for each installed handle only; the registry is not seeded from `pinned_targets.h`. How a claim on a registered slot is handled: ADR 0034.

`args` values are interpolated config values and may hold secrets: the loader logs the argument keys only, never the values.

Bionic-only claims are blockers until a headset run shows them (ADR 0004): the `dladdr` path form, constructor-time `dlopen`, the `SafeRead` mechanism, the install moments and the P8 timing. Cross-compiling proves none of them.

Mutants: for each rule in the hook API, version-pin and registry decisions, a mutant that drops the rule must make a named test fail: drop the expected-word check, the read-back, the protection restore, the build-ID check, the registry check.

Headset acceptance. Each prediction names its falsifier and what changes if it fails:

P1: the constructor-time `dladdr` names a path whose directory holds the shipped `lib<name>.so` after install from the repacked APK. If the path names a file outside the native library directory, or the plugin object is absent from it, rewrite the directory rule (section 1).

Moved: `docs/runbooks/quest-plugin-loader-headset-run.md`.

P3: `dlopen` of a plugin from the app's private files directory fails with a permission error on this build. If it succeeds, reconsider the private files directory instead of the APK library directory (section 1).

P8: a no-op normal plugin adds less than 50 ms to the game's first `dlopen` call. Normal plugin init runs at moment (b), on the game's load path, accepted on this bound. At 50 ms or more, the next change is a deferred thread with a readiness signal.

P10: a `dlopen` from the sentinel constructor completes and the early plugin's init runs before the game's first `RAD:` log line. If `dlopen` hangs more than 2 s, returns an error, or init runs after the first game line, `early` entries are refused on Quest with reason `early_unsupported`, logged, and nothing else changes. Until then constructor-time `dlopen` may be impossible.

P14: on a headset, a repacked APK with a packaged plugin installs `libnevr_plugin_manifest.so` beside the plugins, `plugin_manifest status=read packaged=1` is logged, and the plugin loads with no `plugins:` entry in config.yaml. If `plugin_manifest status=absent` on that APK, the manifest is not extracted beside the plugins and the loader needs another way to find the packaged names.

## Staged plan
Each slice lands in one step (AGENTS.md, Landing) with its own exit test. No slice starts before the earlier slice's exit test passes, on the device where it is a device test.

Slice 1: the loader reads `plugins:` and loads a no-op plugin that logs (sections 1 and 2, section 3's plan and moments (a) and (b), section 7's build-ID note, the loader record). Exit: host tests for the plan, refusals and records; a device run whose logs show one `plugin_load outcome=loaded` line and one `[NEVR.PLUGIN] plugin=<id>` line from the no-op plugin; P1, P2, P4, P8, P9, P10, P12, P13 decided.

Slice 2: GOT hooks for plugins (i), with the registry and the build-ID rule on targets. Exit: a no-op plugin hooks one libr15 import that the registry does not hold (chosen from `readelf -rW`), the hook's counter moves on the device, and `Remove` restores the original.

Slice 3: data-word swap (ii) and checked write (iii). Exit: host tests with fake memory, each mutant above failing; a device run that performs one `SwapWord` on a RELRO word of the pinned build and reads it back (P7).

Slice 4: helpers: `SafeRead`, `TickRegister` (multiplexed over the existing Update slot), `ModuleBase`, `data_dir`, `RequestGenerate` (interface only). Exit: P11 on the device; a tick count that moves once per frame on the device, stated with the measured count.

Slice 5: plugins outside the APK (trusted by a project key checked inside the sentinel) starts only after a separate ADR picks the trust model and its denylist. Exit: a plugin signed outside the project is refused with one `plugin_load` line naming the reason.

## Non-goals (v1)
PC plugins on Quest (refused by machine type); third-party plugins ahead of the first-party slices; inline hooks (iv); plugin-carried assets on Quest (follow-up, `docs/reference/plugin-assets.md:93`); a plugin-side hook engine; byte-signature scanning; any change to the PC loader or the ADR 0010 gate; the design of any game-data generator.

Third-party Quest plugins are a goal, after the first-party slices; slice 5 stays last.

## Consequences
- A plugin can ship without a new sentinel release and is trusted through the same APK signature as the sentinel.
- A plugin cannot add a hook the registry does not see.
- A normal plugin whose moment never comes is `not_started`: logged, but an operator must read the log to see it.
