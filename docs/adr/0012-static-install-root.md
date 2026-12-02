---
# atwd read contract
read: whole
read_via: cat docs/adr/0012-static-install-root.md
audience: all
areas: [pc-host-runtime, pc-plugin-trust]
summary: The install folder is proposed to hold only static files; runtime, plugins and state go in %LOCALAPPDATA%\nevr\echovr.
---

# ADR 0012: the install folder is static; nEVR's runtime, plugins and state live in `%LOCALAPPDATA%\nevr\echovr`

Status: proposed (#575, tracking issue #799). Built: the target split, the host verifying the runtime and stopping the game without it, the runtime and plugins loading from the root, the installer and `NEVR_ROOT`, and the root with the one-time move (sign-in cache, nEVR logs, cosmetic packages, plugins) and resolution of the sign-in cache, `logs\`, `crashes\` and caches (`core/nevr_root.h`, `lifecycle/nevr_root_move.cpp`). Nothing else decided here is built.
Amends ADR 0008 in three places: `nevr-runtime.dll` loads from the root, not the directory of `BugSplat64.dll` (replaces the `ResolveRuntimePath` rule; code: `nevr_host::ResolveRuntimePath`, `src/runtime/host/runtime_load.cpp`); a refused or missing `nevr-runtime.dll` stops the game (replaces "the detour returns the original wrapper's result"); the host's journal events (`host_attach`, `runtime_load`, `crash_dump`) gain `versions`. Kept from ADR 0008: host and runtime are a matched pair behind one versioned C ABI, the rendezvous is the game's main wrapper, `DllMain` does no file I/O, the export table. Extends ADR 0010 (its verifier gains a second use, its refusal policy a second subject); supersedes neither. The runtime DLL is named `nevr-runtime.dll` everywhere (`src/runtime/host/`, `tools/verify_pe_contract.py`).
Amended by ADR 0024 (the last-known-good copy is in scope; see ADR 0024 Status).

The install folder holds only files that never change; things that change or are secret stay out of it.

Reasons: a shared zip of an install would carry the owner's secrets (#574); two roles on one install collided, a dedicated server picked up a player's token (#512); updating the runtime or a plugin needs write access to the install folder, which is `Program Files` or a Steam library for many players.

One root per game: `%LOCALAPPDATA%\nevr\echovr\`. The install folder keeps the game's files and `BugSplat64.dll`, the stable host (ADR 0008), and nothing else of ours. Updating `nevr-runtime.dll` or a plugin writes only the root, so it needs no administrator rights. A clean install is the game's files plus `BugSplat64.dll`; the installer puts `nevr-runtime.dll` in the root. The root holds:

| In the root | What it is |
| --- | --- |
| `nevr-runtime.dll` | the changing runtime, signed by the release signer |
| `plugins\` | plugin DLLs and their dependencies |
| `content\<id>\` | one content pack, read and served by the runtime (ADR 0028) |
| `config.yaml` | the nEVR configuration, unless `-config-file <file>` names another |
| `.credentials.json` | the sign-in cache, one per machine, clients and servers alike |
| `logs\`, `crashes\` | each process's one main log `nevr-<timestamp>.jsonl` (host, boot phase, runtime and crash path all write it); minidumps and crash reports |
| `cache\`, `cosmetics\v1\packages\` | the asset cache; the downloaded cosmetic packages |
| `update\` | what self-update stages, swaps and rolls back (ADR 0024) |
| `installer\` | the installer's record `nevr-install.txt` and, in `installer\aside\`, files it sets aside; nothing in the install folder but `BugSplat64.dll` is written (ADR 0023) |

`%LOCALAPPDATA%\EchoVR` stays the original game's folder; nothing of ours is written there. These names and this layout are fixed by this record; a file not in the table (the caches) is named by the pull request that moves it, and this record is amended.

What a launcher or installer does to match this layout, and what it can read afterwards: `docs/reference/launcher-install-root.md`.

`BugSplat64.dll` holds only what must keep working when `nevr-runtime.dll` does not and that rarely changes, because it sits in the install folder.
1. Crash capture stays in the host: a crash in `nevr-runtime.dll` is recorded (`createReport`, ADR 0008).
2. As soon as the verdict on `nevr-runtime.dll` is known, the host's detour on the game's main wrapper writes the `versions` record, the first record of that process after the verdict (every record carries `pid`), to the run's main log: `tag` `NEVR.HOST`, `event` `versions`, fields `host_version`, `host_build` (`release` or `dev`), `host_sha256`, `runtime_version`, `runtime_sha256` (the last two `unavailable` when `nevr-runtime.dll` is missing or refused, with the path searched in `runtime_path`).
3. A refused or missing `nevr-runtime.dll` stops the game after one refusal dialog and its log line; there is no fallback to a single-DLL install. Load, check, dialog and stop run in the detour on the game's main wrapper, never in `DllMain` (no file I/O, returns `TRUE`; the dialog is shown without the loader lock).
4. The host's export table does not change (names and ordinals pinned by `tools/verify_pe_contract.py`); logging stays in the host as ADR 0008 describes.
The last-known-good `nevr-runtime.dll` is the copy self-update keeps in `update\previous\` (ADR 0024). The plugin loader stays in `nevr-runtime.dll`.

The host verifies `nevr-runtime.dll` before it maps it, with ADR 0010's verifier: `src/runtime/ext/plugin_signature.cpp` and `src/runtime/ext/plugin_pins.cpp` compile into the host and into `nevr-runtime.dll`, so there is one implementation and one set of pins. The pins are in `plugin_pins.cpp`, not `plugin_trust.cpp`, because `plugin_trust.cpp` carries the `NEVR-PLUGIN-TRUST` literal the host must not carry (`tools/package_release.py`). The file is opened `FILE_SHARE_READ` and held open across the load. `RuntimeLoader::Load` (`src/runtime/host/runtime_load.cpp`) calls `LoadLibraryExW` only on an accepted file, or an unsigned one in a dev build; a refused, unreadable or missing file stops the game with exit 78. The move to `%LOCALAPPDATA%` does not ship before `release-signer` signs `nevr-runtime.dll` (added to the signer's file list; #575).

The host's policy is ADR 0010's production policy without the denylist: the pinned Microsoft root, the profile EKU and the code-signing EKU, the same constants as the runtime through `nevr_plugin_pins::PinnedPolicy()`; the runtime adds the denylist in `ProductionPolicy`. The denylist stays in `nevr-runtime.dll` and covers plugins, so a denylist change needs no new `BugSplat64.dll` (it changes rarely). Accepted cost: a genuinely signed `nevr-runtime.dll` on the denylist is stopped only by a new host release.

A dev build (the `NEVR_ALLOW_UNSIGNED_PLUGINS` build of ADR 0010) loads an unsigned `nevr-runtime.dll` with ADR 0010's trust-mode log line and carries the `NEVR-PLUGIN-TRUST` literal; a signed-only build refuses it. Presets `mingw-plugin-dev` and `mingw-scenario` are dev builds; any other preset's host refuses their unsigned runtime. The host carries no `NEVR-PLUGIN-TRUST` literal, so it carries `NEVR-HOST-BUILD <release|dev>` (`host/host_identity.cpp`); `tools/package_release.py` refuses a host that does not say `release`, as it refuses a runtime whose literal does not.

Where state resolves: `nevr-runtime.dll` and `plugins\` resolve under the root, and ADR 0010's plugin directory filter follows the plugin directory. With no `%LOCALAPPDATA%` there is no plugin directory: every configured plugin fails with that reason (an `[NEVR.PLUGIN]` Error line and the entry's `error` in the login's plugin report) and the game folder is never searched.

`config.yaml` is the file `-config-file <file>` names, otherwise the root's; nothing else is searched. A `-config-file` naming no readable file ends the run with exit code 64. A `_local\config.yaml` beside the game module is never read: the first one found is copied into the root when the root has none, ignored with a warning when it has one; the old file is left as it is and nothing is written in the game folder.

One `.credentials.json` at the root (#574), the sign-in cache of the account on that machine, also for a client or server launched with `-config` elsewhere. A dedicated server signs in by token from the same cache (`SelectCredentialCacheLocation` takes the root, `DefaultCredentialRoot()`); there is no server-only cache. A server and a player on one machine share the cache, so the location does not prevent the collision of #512; whether something else must is not decided here.

A development build (every build but a CI build of a release tag: `nevr_build::kIsDev`, ADR 0040 decision 1; not the plugin-trust word) honours one environment variable, `NEVR_ROOT`, replacing `%LOCALAPPDATA%\nevr\echovr` for harnesses and native test machines; a CI build of a release tag ignores it and logs that it did (`runtime_load` `root_override: ignored`; c4d1253e9, #2942). A local release-preset build (trust `release`, kind `dev`) honours it; a plugin developer's build of a release version (trust `dev`, kind `release`) does not. The host reads it only to find `nevr-runtime.dll`; it must be an absolute path, and the `runtime_load` record names the root's source and says when an override was ignored. The runtime's own state paths (`core/nevr_root.h`) read `%LOCALAPPDATA%` only. Wine test deployments put `nevr-runtime.dll` and the plugins into the prefix's own root, so a run on a game copy never touches the user's.

The one-time move (`lifecycle/nevr_root_move.cpp`; what moves is in Status) runs on the first run that finds the old layout and logs every file it moves or leaves, one `[NEVR.ROOT]` line each. Credentials move first, so an updating player keeps their login, through the protected write `core/credential_write.h`, read back before the old file is removed. It never overwrites a file in the root, is safe to run twice, leaves a file in place with a log line when it cannot move it, deletes nothing it did not move, and writes nothing in the folders it takes from (no note in `_local`, `%LOCALAPPDATA%\EchoVR` or the game folder). The uninstaller leaves the root as it is and puts nothing back; going back to a release that loads plugins from beside `echovr.exe` means copying the root's `plugins\` files there by hand, because the uninstaller writing in the game folder is forbidden by the standing rule.

A pre-split `BugSplat64.dll` is the whole runtime in one DLL (ADR 0008, Context): it never looks for `nevr-runtime.dll`, so it never shows the refusal dialog. Dropped over a migrated install it runs the old runtime against `_local` paths the move emptied: no config and no login; the uninstaller puts nothing back ("The one-time move").

Exit code 78 (`EX_CONFIG` in sysexits; free in `src/`) after the refusal dialog on a client, and on a server or headless run. The host ends the process with `TerminateProcess(GetCurrentProcess(), 78)`, by the same call the image guard uses for an unsupported game image in launcher mode (`RequireSupportedGameModule`, exit `0xE0420003`, `NEVR_SetGameModule` only), never through the runtime's `ForceFatalExit`, which belongs to a runtime that is not there. This stop is for a runtime the host refused or could not load. When the host never attaches in direct-import mode (unsupported image, changed prologue, failed hook), no detour exists, the game runs unmodified and the host logs `host_not_attached` with `stopped` false (ADR 0008, "Direct-import attach"). A server logs the refusal line first.

The shipped `BugSplat64.dll` carries the verifier, so a change to the pinned root or the profile EKU is a change to the host, deliberately: those pins are the trust anchor. A refused or missing `nevr-runtime.dll` is a stopped game, not a degraded one: the host does not run unmodified code against a service that expects nEVR.

Packaging, the installer and uninstaller, the launch and verify scripts and the Wine and native test deployments install `nevr-runtime.dll` and the plugins into the root; a package that carries the host without the runtime is a defect.
