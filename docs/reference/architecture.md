# nEVR Runtime Architecture Reference

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

This file is extracted from and contractually part of `AGENTS.md`. Where the two disagree, `AGENTS.md` wins.

## Startup timing

The game has a ~15-20 second splash-screen delay at startup before any nEVR code runs. The first nEVR log lines appear well after `echovr.exe` process creation. When judging server liveness:

- **Minimum patience window: 45 seconds from process start** before concluding the server is hung.
- The splash screen runs BEFORE `DllMain` / `WinMain` — nEVR has no control over this phase.
- Startup timeout checks must account for this delay. A server that hasn't logged anything at t=10s is normal; a server with no output at t=60s is dead.
- The `-no-console` flag suppresses the splash UI but NOT the delay — the game still runs its startup sequence.

## Architecture

### DLL Components

| Component          | Output DLL       | Deploy As              | Purpose                                                                  |
| ------------------ | ---------------- | ---------------------- | ------------------------------------------------------------------------ |
| `src/runtime/host/` | `BugSplat64.dll` | `BugSplat64.dll`       | The thin host the game loads: the 28 pinned exports, the rendezvous, crash capture |
| `src/runtime/` (the rest) | `nevr-runtime.dll` | `nevr-runtime.dll`, in the nEVR root (`%LOCALAPPDATA%\nevr\echovr`), not beside the host | Runtime hooks, CLI flags, game modifications                 |
| `src/runtime/server/` | *(in `nevr-runtime.dll`)* | *(in-process)* | Multiplayer networking, session management |

The runtime replaces the original BugSplat64 crash reporter DLL — the game statically imports it, so it loads at process startup before WinMain. The host loads `nevr-runtime.dll` from the nEVR root, `%LOCALAPPDATA%\nevr\echovr` (`nevr_host::ResolveRuntimePath` in `src/runtime/host/runtime_load.cpp`; only a development build honours `NEVR_ROOT`, a release build ignores it), never from beside itself. `tools/verify_pe_contract.py` pins the host's export table (28 names and ordinals, `DetoursExportPlaceholder` at ordinal 1, no import of `nevr-runtime.dll`, no runtime code) and the runtime's (the rendezvous entry `NEVR_GetRuntimeApi` and the module entry points, plus the build-identity literal) and, with the game binary present, the nine imports of `echovr.exe`. A host whose runtime did not load after attach stops the game with exit code 78 and a `game_stop` record in the run's main log (`logs/nevr-<timestamp>.jsonl`). `docs/adr/0008-bugsplat-host-and-nevr-runtime.md` records the stable-host/`nevr-runtime.dll` design, what exists of it and the rendezvous decision (the game's main wrapper). Several features are built in rather than loaded as plugins: server-timing, token-auth, pnsrad-enabler.

`src/runtime/` is split by responsibility. Each subdirectory has a membership test:

| Directory | Holds | Membership test |
| --- | --- | --- |
| `src/runtime/lifecycle/` | dllmain, initialize, boot, cli, config, state_machine, crash_recovery | the process's life from `DllMain` to exit |
| `src/runtime/hook/` | patching.h, addresses.h, process_memory.h, hook_guard, hook_liveness, dll_load_hook, symbol_corpus | *how* we attach to the binary at all |
| `src/runtime/patch/` | mode_patches, headless_graphics, xpid_patch, pnsrad_enabler, resource_override, binary_bug_fixes, broadcaster_guard | behaviour we change *in the game* |
| `src/runtime/frame/` | tick, frame_stats, window_watch | the runtime's own per-frame work: one dispatcher for plugin and module `OnFrame` callbacks and the periodic health work, the PC frame-time probe, and the Wine window-destroy watch |
| `src/runtime/combat/` | combat.cpp, veilnet, gear_controller and wall_script (pure rules, not installed), bindings/, fault_contain.h, write_gate.h, combat_wiring.h | he_is_the_cat's EchoCombat built into `nevr-runtime.dll` for PC: the `combat.*` groups and their PC bindings, and the game-code edits (detours, byte patches, code caves, `.data` cells) that go through `write_gate.h`; runtime-state writes go direct |
| `src/runtime/server/` | gameserver, server_context, websocket_client, telemetry_*, upnp, messages | the ServerDB / IServerLib subsystem |
| `src/runtime/compat/` | ws_bridge | making the game's ageing network stack work against modern services |
| `src/runtime/host/` | host_entry, runtime_rendezvous, game_targets, loader_lock, bootstrap_diagnostics, crash_capture, runtime_load, host_json, host_paths, path_buffer | what the stable `BugSplat64.dll` host runs behind its `DllMain` and exports; compiled into `BugSplat64.dll` only (and the test harnesses); `DllMain` and `NEVR_SetGameModule` call `nevr_host::OnProcessAttach` / `SetGameModule` (ADR 0008, ADR 0012) |
| `src/runtime/ext/` | plugin_loader, module_loader | loading other people's DLLs |
| `src/runtime/content/` | pack_rules, content_json, content_pack | serving an installed content pack's files to the game (the rules header is shared with `src/quest/data/pack.cpp`) |
| `src/runtime/cargo/` | stock_source | the PC's stock source for the map channel's recipe rebuild (`src/core/stock_source.h` is the shared half). The PC's file seams are not here: the Env is `src/cdn/env_windows.cpp` (`nevr_cdn::WindowsEnv`) and the map file system is `src/cdn/windows_map_fs.cpp` (`nevr_maps::MapFs`); the Quest's are `src/cdn/posix_map_fs.*` and `src/quest/cdn/` |
| `src/runtime/log/` | boot_log_tee, builtin_filter | log capture and filtering |
| `src/runtime/link/` | dbghelp_stubs.cpp, bcrypt_minimal.def | not code we run — code the *linker* needs |
| `src/runtime/scenario/` | scenario_control (test builds only), scenario_protocol | lets a test drive the running game; compiled in only by the `mingw-scenario` preset, never shipped |
| `src/runtime/probe/` | probe_logic, probe_module, probe_rules, probe_skew, probe_sublevel, probe_level_events | measures what only the running game can answer (the custom-map channel); compiled in only by the `mingw-map-probes` preset (`NEVR_MAP_PROBES`), never shipped |
| `src/runtime/tests/` | the GTests and fixtures that cover the runtime and the frame, and `targets/` (one fragment per test target) | a test source, wired into the test targets and never into `nevr-runtime.dll` |

**Includes are path-qualified from `src/`** (`#include "runtime/hook/addresses.h"`).
`src/runtime/CMakeLists.txt` deliberately does NOT put its own directory on the
include path — that flattening is what let 44 files pile into one directory and
include each other by bare basename. Re-adding it silently undoes this.

GameServer communicates with ServerDB via WebSocket (ixwebsocket) and uses protobuf (Envelope) for message serialization.

### Plugins

Optional DLLs loaded by the runtime from `<nevr root>\plugins\` (`%LOCALAPPDATA%\nevr\echovr\plugins\`; `LoadPlugins` in `src/runtime/ext/plugin_loader.cpp`, `nevr_root::PluginsDir`), never from the game folder, and only those the ordered `plugins:` list of `config.yaml` names. Each plugin implements the `NevrPluginInterface` lifecycle (see `sdk/include/nevr/plugin_interface.h`). This repository builds no PC plugin; it publishes the SDK plugins build against.

**The plugin SDK** is `sdk/`: a header-only CMake target `nevr::plugin_sdk` (`sdk/CMakeLists.txt`). Configured on its own it installs the headers and a `NevrPluginSdk` package (`find_package(NevrPluginSdk <api> CONFIG)`; the package's major version is `NEVR_PLUGIN_API_VERSION`, `SameMajorVersion`); added as a subdirectory (this build, `src/quest`, or FetchContent with `SOURCE_SUBDIR sdk`) it defines the same target. It names nothing under `src/` and no vcpkg package. The runtime, the Quest loader and the test plugins build against it. Headers are included as `"nevr/<file>"`:

| Header | Platform | Provides |
| --- | --- | --- |
| `nevr/plugin_interface.h` | PC and Quest | the plugin C ABI, `NEVR_PLUGIN_API_VERSION` |
| `nevr/plugin_logger.h` | PC and Quest | `NEVR_DEFINE_PLUGIN_LOG`, logging through the host (N135) |
| `nevr/printf_format.h` | PC and Quest | `NEVR_PRINTF_LOG`, `NEVR_PRINTF_FMT`, `NEVR_PRINTF_CHANNEL`: the compiler checks a printf wrapper's conversions against its arguments (logging standard, Rule 18) |
| `nevr/level_gate.h` | PC and Quest | `LevelGate`, act only on the levels a plugin's config names |
| `nevr/symbol_hash.h` | PC and Quest | `EchoVR::CSymbol64Hash` |
| `nevr/resource_set.h` | PC and Quest | the resource-set format and its parser (API v9, `docs/reference/plugin-resources.md`) |
| `nevr/broadcast.h` | PC and Quest | typed messages on the game's broadcaster: `BroadcastListen`, `BroadcastSend`, `BroadcastAuthorityPeer` and `kBroadcastMaxBody` (API v10, `docs/reference/plugin-broadcast.md`) |
| `nevr/yaml_config.h` | PC and Quest | `ParseYamlConfig`, a YAML subset parser |
| `nevr/pc/nevr_common.h` | PC (`<windows.h>`) | `ResolveVA_Checked`, `ResolveVA_Unchecked`, `ValidatePrologue` (N96, N97), `LoadConfigFile` |
| `nevr/pc/address_registry.h` | PC (echovr.exe addresses) | verified virtual addresses for plugin hooks |
| `nevr/pc/plugin_assets.h` | PC (`<windows.h>`, the host's exports) | `NEVR_RegisterAsset` and `NEVR_DeregisterAssets` wrappers |
| `nevr/pc/resource_registry.h` | PC (`<windows.h>`, the host's exports) | the resource-override export wrappers |
| `nevr/pc/plugin_resources.h` | PC (GCC or Clang: `#embed` and the section attribute) | embed a resource set in the plugin's file and register it and its overrides |
| `nevr/pc/safe_memory.h` | PC (`<windows.h>`) | VEH-guarded memory reads |
| `nevr/pc/hook_manager.h` | PC (`<MinHook.h>`, which the plugin supplies) | `nevr::HookManager`, scoped MinHook lifecycle |

Plugins live in `nevr-runtime-plugins`, not here: `broadcaster-bridge` because this repo is public and it is a
broadcaster injection tool; `anim-debugger` for the same reason: it is RE instrumentation that hooks three engine
animation entry points and publishes a map of animation internals, and it does nothing on a dedicated server; and
audio-intercom, game-rules-override, session-unlocker, combat-mod, combat-2d. `log_filter.dll` is superseded by the
built-in filter and the loader refuses to load it (N89).

A plugin logs through the host's structured `Log()` (N135): `NEVR_DEFINE_PLUGIN_LOG` in `plugin_logger.h` generates `PluginLogBind(ctx)`, `PluginLog`/`PluginLogWarning`/`PluginLogError`/`PluginLogDebug` and `PluginLogFields(level, message, {{key, value}})`. Call `PluginLogBind(ctx)` first thing in `NevrPluginInit` or `NevrPluginInitEx`; the host log exists from the init callback on (not in `DllMain`, not before init). Lines land in the host's log as `[NEVR.PLUGIN] plugin=<name> ...` (rules: `docs/standards/logging.md`, Rule 15). Per-plugin log files and rate limiting are not provided.

### Runtime-loaded modules

`platform_compat` and `token_auth` are **statically linked** into `nevr-runtime.dll`. There are no separate module DLLs. The `module_loader` infrastructure (`RegisterStaticModule`, `TickModules`, `NotifyModulesStateChange`) remains for any future modules.

| Module | Output | Purpose |
| ------ | ------ | ------- |
| `src/modules/platform_compat/` | *(in `nevr-runtime.dll`)* | Schannel TLS modernisation, MSXML6 pass-through hook, Wine `_temp` fix |
| `src/modules/token_auth/` | *(in `nevr-runtime.dll`)* | Device-code auth, token cache, `TokenAuth_GetToken`/`GetDiscordId` |

### Shared Libraries (static)

Split by **what the knowledge is**, not by who uses it. A single directory named
"common" holding all three is the classic junk drawer.

- **`src/abi/`** → `libnevr_abi.a` — the echovr.exe ABI surface: game types
  (`echovr.h`), the function pointers we call through (`echovr_functions.cpp`),
  symbol IDs (`symbols.h`). Membership test: *the binary told us this*. If a fact
  here is wrong, the reconstruction is wrong. CSymbol64 hashing is in the plugin SDK
  (`sdk/include/nevr/symbol_hash.h`), which plugins need too; `nevr_abi` links
  `nevr::plugin_sdk` PUBLIC.
- **`src/core/`** → `libnevr_core.a` — nEVR's own primitives: logging, CLI-flag
  globals, base64, the hooking abstraction, the auth-token model, `pch.h`.
  Membership test: *we wrote this*. Links `nevr_abi` PUBLIC.
- **`src/extension/`** — header-only published C ABI for the static modules
  (`module_interface.h`) and the scripting host (`host_api.h`). Membership test:
  *someone else compiles against this*, so changing it is a breaking change. The
  plugin ABI is in `sdk/` (see "Plugins").
- **`src/nevr_api/`** → protobuf target, generated into `gen/cpp/` (see `just proto`)

**The dependency runs `core` → `abi`, never the reverse** (`EchoVR::LogLevel` is a
game enum, so logging genuinely sits on the ABI layer). `just verify` enforces it.

Headers are included **path-qualified** — `#include "abi/echovr.h"`, not
`#include "echovr.h"`. `src/` is on the global include path (root
`CMakeLists.txt`), so the spelling states which layer a dependency crosses.

### Key Source Files

- `src/runtime/lifecycle/dllmain.cpp` — DLL entry point
- `src/runtime/lifecycle/initialize.cpp` — Initialization sequence after DLL load
- `src/runtime/lifecycle/cli.cpp` — CLI flag parsing and processing
- `src/runtime/lifecycle/boot.cpp` — Game boot sequence hooks
- `src/runtime/patch/mode_patches.cpp` — Server/headless/client mode patches
- `src/runtime/ext/plugin_loader.h` — Plugin discovery and lifecycle management
- `src/runtime/hook/addresses.h` — Virtual addresses for game function hooks
- `src/runtime/server/gameserver.cpp` — IServerLib vtable implementation
- `src/runtime/server/messages.h` — Protocol message symbol IDs (uint64)
- `src/core/globals.h` — Cross-DLL globals (`isServer`, `isHeadless`, `exitOnError`, etc.)
- `src/core/logging.h` — `Log(level, format, ...)` and `FatalError()`
- `sdk/include/nevr/pc/address_registry.h` — Verified virtual addresses for all plugin hooks

### Other Components

- **`src/launcher/`** — `echovr_server.exe`, a thin `CreateProcess` wrapper that
  spawns `echovr.exe -server -headless -no-console` (built; root
  `CMakeLists.txt`, `just launcher`).
  The older PE-conversion launcher is gone — Wine could not load the game DLL at
  the required base address.
- Android/Quest standalone target lives in `src/quest/` (separate CMake project).
