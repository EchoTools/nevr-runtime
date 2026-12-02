---
# atwd read contract
read: whole
read_via: cat docs/adr/0007-quest-obb-mount-skip.md
audience: all
areas: [quest-data-step, quest-hooks]
summary: GOT hooks answer the refused OBB mount at once on each launch with an OBB file, no flag; not yet seen on a headset.
---

# ADR 0007: Quest OBB mount skip

Status: accepted, implemented (`src/quest/sentinel/obb_skip_hook.{h,cpp}`, #319). On in every Quest build, with no feature flag (#572). Not yet observed on a headset: the Prediction section is what the first run must show.
Amended by ADR 0013 (see its Decision chain).

Every Quest launch shows 'Echo VR is not responding'. `CSysFile::Init` (`libr15.so` `0xf85260`) runs on the `android_main` thread before that thread services the looper; it checks for the OBB file, then calls `AStorageManager_mountObb` with the key string `"37c70a1635a1ad7a"` and polls a completion flag.

Moved: `docs/reference/quest-obb-mount-flow.md`.

Horizon OS refuses keyed OBB mounts (`NStorage: mounting encrypted OBBs is no longer supported`) and never calls the callback, so every launch waits the whole time (100 ms sleeps for 20 s, then up to 51 retries 200 ms apart; measured request to engine initialization 30.225 s). After the wait `CSysInfo::GetDataRootDir` (`0xf87250`) returns its fallback `/storage/emulated/0/readyatdawn` (`0x2b2f5c3`) because `gOBBPath` (`0x3762470`) is still empty; the game reads its assets from there.

The callback (`CSysFile_OnObbStateChange`, `0xf86c28`) reads only its `state` argument. For state `1` it calls `AStorageManager_getMountedObbPath` with the manager and the path buffer it recorded (`0xf86c6c`), copies a non-null result into `gOBBPath`, logs `OBB mounted at '%s'` and sets the flag byte. `CSysFile::Init` then logs `OBB loading complete (took %llu ms)`.

Decision: no feature flag. The skip runs on every launch; nothing in the configuration turns it off and it needs no other feature. A fix has no reason to be switched off, and a flag is a second code path to support.

Ctor steps, both on every launch, also when the configuration cannot be resolved: `register_obb_skip_counters` (with the other counters, before the single reporter start) and `install_obb_skip` (after the clock hook and the frame dispatcher's `install_frame_dispatch` (#966 S7, 00965b4ec), so it is in place before libr15 runs `CSysFile::Init`). `install_obb_skip` is skipped with `counters_refused` when a counter was refused.

Three hooks (`pinned_targets.h`; each checks the live libr15's build ID against `LibR15PatchedBuildId()`, the ID of the build-time-patched file, ADR 0021 and 6a0574b00; the stock file's ID is `b243509c08ce677aeb95fa348016949b3fc45230`, and the slots below are those of the stock file): `LibR15MountObb` JUMP_SLOT `0x36c39d0` and `LibR15GetMountedObbPath` JUMP_SLOT `0x36f5b48` (both imports have value 0), `LibR15GetDataRootDir` JUMP_SLOT `0x36f1df8` (defined in libr15 itself).

`AStorageManager_mountObb`: with a callback, set the 'skipped' state and call `cb(filename, AOBB_STATE_MOUNTED, data)` synchronously on the calling thread; the original is not called. A call without a callback goes to the original.

`AStorageManager_getMountedObbPath`: after the skip, return the root `ResolveRoot` chose (the same answer as the `GetDataRootDir` hook below); before it, the original.

`CSysInfo::GetDataRootDir` (#866): once `ResolveRoot` has run, return the root it chose (the media root unless the legacy root alone holds the game's data, #932, #965); the file's own body is not consulted; before it, the original answers. It exists for the launch with no OBB file, where neither hook above runs. By code reading (ADR 0013, Premise C; not observed on a headset) libr15 calls it from two sites only, both through this slot, and both read the pointer. It is installed whether or not the other two took; `Install()` returns true only when all three did. `obb_skip::DataRootRedirect()` is non-null whenever the slot took and `ResolveRoot` has run; the data step takes the engine's root from it (ADR 0013, Decision chain 3).

The path hook is installed first and the mount hook only when it took: a skipped mount with no path served would record an empty path and the game would retry for the same time.

The hooks run on the caller's thread (`android_main` inside `CSysOS::Init`): no thread is created, no looper involved, nothing logs on the game's call path. Counters: `obb_mount_skipped`, `obb_path_served`, `data_root_served` (calls) and `obb_mount_thunk_faults`, `obb_path_thunk_faults`, `data_root_thunk_faults` (faults).

Left alone: `libpnsovr.so`, `libpnsrad.so` and `libpnsradmatchmaking.so` each carry a static copy of `CSysFile::Init`, the callback and `GetDataRootDir`, and each defines and exports its own `gOBBPath` (`readelf -rW`: GLOB_DAT slots `0x6e4c98`, `0x735c18`, `0x6bdc90`; symbol values `0x70c670`, `0x75d760`, `0x6ef1b8`). Their slots are not hooked; only one `Loading OBB from` sequence ran in the measured launch.

Known gap, static initializers: each of the three libraries clears its `gOBBPath` through that GLOB_DAT slot with `CMemory::Fill(gOBBPath, 0, 0x200)` in an unnamed function, probably a static initializer (`libpnsrad.so` `0x1b8db0`, the call is the function's tail; `libpnsovr.so` `0x1b6710`; `libpnsradmatchmaking.so` `0x1ae95c`). Which of two outcomes holds was not measured: (a) the slot binds to libr15's `gOBBPath`: loading the library wipes the recorded path, and a later `Init` of that library loses its early-out and does the real, refused mount (the same ~30 s, elsewhere); (b) it binds to the library's own copy: that library's `Init`, if ever called, runs the refused mount regardless of this hook. Sentinel counters show neither; only logcat deviation lines do (a second `Loading OBB from`, any `mounting encrypted OBBs is no longer supported`, a ~30 s gap).

The community reference libr15 (EchoTools/echoApkPatch, `configs/libr15.so.yaml`) patches this area: `CSysFile::Init` (`0xf85260`) becomes `ret`, so the mount and path hooks are never called; `CSysInfo::GetDataRootDir` (`0xf87250`) becomes `return <media literal>` (`adrp x0`, `add x0`, `ret`), so its body never reads `gOBBPath`. Our answer does not depend on the body: once `ResolveRoot` has run, the hook answers the same root on either file. Engine answer with the legacy root holding no data alone: stock, media root (Init runs, the hook answers the mount); reference with the package renamed to `r15`, media root (Init returns at its first word, body returns the media literal); reference as shipped (`afk`), media root `r15` (`kMediaRoot`), the body's `afk` path is not returned.

Prediction (logcat, every launch that has an OBB file): one `Loading OBB from '<path>'`, then `OBB mounted at '<the root ResolveRoot chose>'`, then `OBB loading complete (took 0 ms)`; no `mounting encrypted OBBs is no longer supported`, no `Error loading OBB`, no second `Loading OBB from`; engine initialization follows immediately instead of at +30 s.

Not claimed: that the not-responding dialog is gone (`android_main` still runs the rest of `CSysOS::Init` before it services the looper; that time is not measured). A missing extracted tree under `/storage/emulated/0/readyatdawn` fails as it does after the timeout today, sooner.

Acceptance (tests): `obb_skip_hook_test` (`just test-quest-hooks`): no wait when armed; the callback gets state 1 and its own arguments; the root is served; a call without a callback and a path request before the skip go to the original; a thunk without an original is a fault; the `GetDataRootDir` hook, once installed and once `ResolveRoot` has run, answers the root it chose without calling the original: the media root, also for an unmarked media directory and for no root at all, and the legacy root when only the legacy root holds the data; `InstallWith` marks the hook live only when the slot took.

`got_pinned_test` (`just test-quest-hooks-pinned`): the three slots resolve in the pinned `libr15.so`.
