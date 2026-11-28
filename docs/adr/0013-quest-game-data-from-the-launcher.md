---
# atwd read contract
read: whole
read_via: cat docs/adr/0013-quest-game-data-from-the-launcher.md
audience: all
areas: [quest-data-step]
summary: Game data comes from Echo Launcher; only dev builds fetch it; a release requests a message no known presenter draws.
---

# ADR 0013: Quest game data comes from Echo Launcher; the runtime fetches it in development builds only

Status: accepted 2026-10-23, implemented (#758; the data step it changes is #807). Supersedes the decision of ADR 0011 (who fetches the game data, from where, for whom). ADR 0011's fetch design, toast fallback plan and measurement list stay as the description of the development-build step and the open measurements; where they disagree, this record holds. Not yet observed on a headset: 'What the first headset run must show' decides. Decision chain 2, 4 and 7 (a release build never fetches) are to be superseded by ADR 0023 section 7 once ADR 0023 is accepted and built; until then they stand. Amends ADR 0007 and ADR 0009 (see the two amendments below).

Requirement: a player with the production build ends with a game that starts, or a headset message saying what to do; the game never returns to Home with nothing shown. A release build never writes, replaces or deletes player data.

The release build does not yet meet 'never return to Home with nothing shown': it requests the message and ends the process at once, and no presenter is known to draw there (see Not established). #829 (milestone v5.5.1) closes it: find a presenter the headset draws, then restore the hold for it. The player-data requirement is met.

The game reads its data from `<root>/_data/<version>/rad15/android/manifests/<id>`; which root depends on whether an OBB file exists. With one, the sentinel's OBB skip answers the mount with the first root holding the game's `_data` (`obb_skip::ResolveRoot`: the installer app's `Android/media` directory, then `/storage/emulated/0/readyatdawn`; `src/quest/sentinel/obb_skip_hook.h`, candidate order in `src/quest/sentinel/data_root.h`).

With no OBB file `CSysFile::Init` returns at `OBB not found` (`access()` at `0xf853b8`, ADR 0007) before `AStorageManager_mountObb`; the OBB-skip hooks on `mountObb` and `getMountedObbPath` never run, `gOBBPath` stays empty, and `CSysInfo::GetDataRootDir` (`0xf87250`) answers its fallback `/storage/emulated/0/readyatdawn`. A third OBB-skip hook on `GetDataRootDir` (`DataRootHandler`, `src/quest/sentinel/obb_skip_hook.cpp`) answers the root `ResolveRoot` chose: the `Android/media` directory, unless the legacy root alone holds the game's data. The manifest (`data::kManifestPath`) is the file the data step takes as 'this version of the data is there', so a media `_data` without it (partial copy, older installer) does not take the engine away from complete legacy data. Reading the legacy root needs the storage permission (ADR 0009); the media root needs none.

Premise B (with no OBB and no data-root hook the engine never reads `Android/media`): code reading (ADR 0007 and `docs/reference/quest-obb-mount-flow.md`: `OBB not found` at `0xf853b8`, `GetDataRootDir` fallback at `0xf87250`) plus one headset observation: the Quest 2 run on #758 with `_data` hidden, where the game's failure line named the manifest path under `/storage/emulated/0/readyatdawn`.

Premise C (the data-root hook makes the engine read the media root): code reading only, not observed on a headset. `GetDataRootDir` has two call sites, both through libr15's PLT stub `0xf34e20` and its one `JUMP_SLOT 0x36f1df8` (`CFileTypes::InitializeDirectories`, `bl` at `0x11eb144`; `CEngine::Initialize`, `bl` at `0x2abfe7c`); no `R_AARCH64_RELATIVE` or `R_AARCH64_ABS64` relocation names the function, so no call bypasses the slot (scan of the pinned `.text` and relocation table; `tools/tests/test_quest_data_root_wiring.py` and `got_pinned_test` pin the slot). Both callers copy the string. Not observed: a launch with data only under `Android/media`; the first headset run decides.

Decision chain. 1. Premise A (the release requirement; not measured here, and no Echo Launcher source or run was read): a player installs the production build once through Echo Launcher, and that puts `_data` on the headset.

2. So the runtime does not fetch data for players: no player-facing data downloader; the release stays small and has no second installer inside the first.

3. The root the engine reads with no OBB is the media root, unless the legacy root alone holds the game's data. The data step looks at, and a development build fetches into, the one root the engine reads this launch (`EngineRoot()`, `src/quest/sentinel/data_wiring.cpp`: the root the OBB skip served when a mount was skipped, otherwise `obb_skip::DataRootRedirect()`, non-null when `ResolveRoot` has run and the data-root slot holds our thunk). `data_step_start` logs `engine_root` and `engine_root_source` (`obb_skip`, `data_root_hook` or `engine_default`). A media directory with `_data` but no manifest does not displace complete legacy data. Data anywhere else is never read, so never a success.

4. The runtime owes a player a visible message when data is missing, not a silent exit. A release build with the data absent fetches, writes, recovers and cleans nothing, shows `kGameDataMissing` ('Echo VR game data is missing. Install Echo VR with Echo Launcher first, then start the game again.') and ends the process nonzero with reason `game_data_missing` (`src/quest/data/data_step.cpp`, `src/quest/sentinel/data_wiring.cpp`). Its hold is 0 (`Options::hold_ms`, `src/quest/sentinel/entry.cpp`): the one headset run found no presenter that draws at this point, and a hold on a message nobody sees only delays the exit. The hold (two periods of five seconds, message shown again between) stays in development builds and returns in release builds with a presenter a headset shows.

5. Without the storage grant and with the legacy root as engine root, nothing is looked at or written: the player is shown `kNeedsStoragePermission` and the process ends nonzero with reason `no_storage_grant`.

6. The data step runs on the game's thread, once, before the manifest read: from the `RequestPermissions` hook after the boot request's wait (ADR 0009), and, when the microphone permission is already granted so no request follows, from a hook on `CheckPermission` (`JUMP_SLOT 0x36c37c8`; `CheckHandler`, `src/quest/sentinel/permission_wait_hook.cpp`). `CR15Game::Initialize` calls `CheckPermission(RECORD_AUDIO)` and `RequestPermissions` only when that is denied.

7. Only `nevr_build::kIsDev` builds fetch (`cmake/nevr_build_info.cmake`): false for a version with no `-dev.`, or for a GitHub Actions build of a `vX.Y.Z` or `vX.Y.Z-rc.N` tag ref whose tag points at HEAD; a local build of a tagged commit stays development, so a release build comes from CI. `entry.cpp` sets `Options::allow_fetch` and `Options::probe_enabled` from it; `allow_fetch` defaults false, so a path that does not set it cannot fetch. `tools/tests/test_quest_build_is_dev.py` pins both results on a tag and a non-tag.

ADR 0011's sha256 pin stays the trust for the development fetch; a release build has no download to trust. ADR 0011 measurements 4 and 5 (media root) are parked with the media-root fetch.

Amendment to ADR 0007: its Prediction (the `OBB mounted at` line, 'every launch') holds only on a launch where an OBB file exists; with none the first line is `OBB not found` and no skip line appears, so it reads 'every launch that has an OBB file'. The path that line logs is the root the path hook serves: the media root unless the legacy root alone holds the game's data. Its 'No feature flag' stands: the skip is unconditional and `kIsDev` gates the data step, not the skip.

Amendment to ADR 0007 (this ADR's decision, which ADR 0007 now states): after the skip, the `AStorageManager_getMountedObbPath` hook returns the root `ResolveRoot` chose, the media root unless the legacy root alone holds the game's data (`src/quest/sentinel/obb_skip_hook.h`). With no OBB file the engine is answered through the data-root hook (Decision chain 3).

Amendment to ADR 0009 (this ADR's decision, which ADR 0009 now states): RECORD_AUDIO granted and storage not, so no request is made, is handled by the `CheckPermission` hook (Decision chain 6). ADR 0009's decision (one hook on the `RequestPermissions` slot, first call only, 500 ms poll, 30 s cap) is unchanged; the new hook is added beside it.

What the first headset run must show (written before the run):
- Release build, sideloaded, no `_data` in the legacy root, Storage granted: `data_step_start`, `data_check` with `action=fetch` or `replace`, a `data_step` Error line `outcome=missing`, no `data_fetch` line, one `data_present` line for the message, then `android_main_returned` and an immediate nonzero exit; no file written under either data root.
- Same build with `_data` in the legacy root: `data_check action=use` and the game starts.
- `_data` only under the media root, no OBB file, Storage not granted (#866): `obb_skip_install` with `data_root=ok`, a `data_root` line with `source=android_media`, `data_step_start` with `engine_root=/sdcard/Android/media/com.readyatdawn.r15/files` and `engine_root_source=data_root_hook`, `data_check action=use` with that root, no `no_storage_grant` line, and the game reaches its menu.
- Development build with `_data` missing: the `data_fetch` lines of ADR 0011.
Unknown: whether Horizon OS draws the toast this early (ADR 0011, measurement 1); a `data_present` line with `result=requested` says `Toast.show()` returned, not that anything drew.

Not established: which presenter a player sees at the microphone check (the one headset run showed no `Toast` from the `android_main` thread, whose Looper is prepared and never run; a `Toast` posted to the main looper, a dialog and an own-frames display are untried); whether the toast is drawn and how long it is readable; whether `/sdcard/readyatdawn` and `/storage/emulated/0/readyatdawn` are the same folder for every player; that a launch with data only under `Android/media` reaches the menu (Premise C); where `gOBBPath` is assigned; whether `-dataroot` or `-datadir` exists; whether `Android/media/<package>` survives an uninstall.
