---
# atwd read contract
read: whole
read_via: cat docs/adr/0009-quest-permission-wait.md
audience: all
areas: [quest-data-step, quest-hooks]
summary: A GOT hook makes the boot permission request and waits up to 30 s only if storage is needed; not yet seen on a headset.
---

# ADR 0009: the game waits for the storage permission it just asked for

Status: accepted, implemented (`src/quest/sentinel/permission_wait_hook.{h,cpp}`, #640). On in every Quest build, no feature flag. Not yet observed on a headset: the predicted logcat and falsifiers below are what the first fresh-install run must show.
Amended by ADR 0013 (see its Decision chain).

On a fresh install the game asks for `RECORD_AUDIO`, `READ_EXTERNAL_STORAGE` and `WRITE_EXTERNAL_STORAGE` and does not wait for the answer. `CR15Game::Initialize` (`0x11f9b40`) calls `CSysInfo::RequestPermissions` (`0xf873ec`), a fire and forget JNI `requestPermissions`, then goes straight into `CncaGame::Initialize`, whose package-manifest read (`ReadManifestFile`, `0x2541404`) needs the storage permissions. The read fails 260 ms later, before the grant dialog starts; `ShowInitializationError` shows "Unknown error while loading the game." and `android_main` finishes the activity. The process-end hook (#621, ADR 0020) makes the relaunch after the grant clean; this decision is the first launch itself. That the missing grant is what fails `FileExists` is not proven by code; it rests on the issue's second launch (grants in place, same path, runs).

One GOT hook on libr15 `RequestPermissions` (`JUMP_SLOT 0x36e4320`). The handler makes the request itself (below); on the first call only (the boot request; later callers are script nodes and must not block) it then waits on the same thread until each storage permission in the request is granted. The check is the game's `CSysInfo::CheckPermission` (`0xf87298`), called as libr15 base + that address after the build ID and the function's first four instructions match the pinned build; a mismatch logs `check_unavailable` and leaves the game's call alone. Poll 500 ms; the wait ends at the grant or after 30 s; a timeout leaves the game where it is without the hook. The wait does not pump the looper. A denial cannot be told from "not answered yet": `CheckPermission` returns the same "not granted" for both and the answer reaches only Java (`onRequestPermissionsResult`), so telling them apart needs a JNI call from the blocked thread. Hence the 30 s cap: a player who taps Deny sees a blank screen for the cap, then today's initialization error, with a `timeout` line carrying `waited_ms`.

The game's request is not made by the game's function. `CSysInfo::RequestPermissions` calls `CJavaObject::CallVoidMethod("requestPermissions", "([Ljava/lang/String;I)V", array)` (`0xf7d6e4`), which calls JNI variadic `CallVoidMethod` with one argument after the method id: `0xf7d84c-0xf7d858` load the activity into x1, the method id into x2 and the `String[]` into x3, and nothing sets x4. The `int` request code is therefore whatever x4 holds. `Activity.requestPermissions` throws `IllegalArgumentException` for a negative code, and the uncaught exception aborts the process (#947).

The handler makes the call itself (`permission_request.cpp`): activity and VM from the `android_app` that `android_main` was given (kept by the process-end hook), a `String[]` of the game's names, `requestPermissions(names, 1)`. Every JNI call is checked for a pending exception, which is described and cleared. When the call cannot be made (no `android_app`, no VM, a JNI step that throws) the game's own function runs, as before, and the log line says why.

The script-node requests take the same path. The names are the game's: the microphone is still asked for, since voice needs it.

Moved: `docs/reference/quest-permission-wait-boot-path.md`.

Moved: `docs/runbooks/quest-permission-wait-first-run.md`.

What proves it wrong: `permission_wait` `"state":"timeout"` (grant never visible to `checkSelfPermission` in this process while the thread waited), or grants logged and probes still `Result: -1`. `Initialization Error` / `Failed to find package manifest` after a `granted` line (the permission is not what blocks the manifest read). The process killed while waiting (a `Start proc` for the same package after the grant, no `granted` line): Android restarts a process granted a storage permission with a new group id, so the first launch cannot succeed in the same process and the fix is not this wait (the next launch is clean by #621). No GrantPermissionsActivity while the thread waits, with `waiting` lines to the 30 s timeout: the native-activity glue may complete onPause only when the app thread pumps its looper, which this thread does not. `permission_wait` lines for a second request (a script node): the one-shot did not hold.

Server change needed: none. Not established: that the grant is visible to `checkSelfPermission` while the app thread is blocked; whether the glue's onPause waits on this thread; whether `FileExists` fails for the permission rather than another reason; RECORD_AUDIO granted with storage not (no request is made; handled by the `CheckPermission` hook, ADR 0013). A headset run on a fresh install (uninstall, install, first launch) decides it.

Reference build (#1737 C2): the community patch (EchoTools/echoApkPatch, `configs/libr15.so.yaml`) replaces the first word of `CSysInfo::RequestPermissions` at `0xf873ec` with `ret` (`ff0301d1` becomes `c0035fd6`). Its stated reason: the request carries no request code and aborts the process, and game data needs no storage permission once the Datadir points at the app-owned media root.

One hook covers both cases; the engine root chooses (`data_wiring::StorageNeeded`, true when the engine root is the legacy shared-storage root). Storage needed: every name is asked with our code and the boot request waits for the storage grant. Storage not needed: storage names are dropped, `RECORD_AUDIO` is still asked when named (the reference build's `ret` drops it too; this hook deliberately keeps the microphone prompt), when no name is left nothing is asked, nothing waits. The write grant `/sdcard/r14logs` would need is not requested at media-root boot.

The first word of the game's own function decides the fallback (`ClassifyOriginalWord`, logged once at install as `permission_wait_original`): stock `ff0301d1` calls Java; `c0035fd6` is the reference build's `ret`, so when the requester cannot make the call nothing is asked and nothing is waited on. An unknown word is treated as stock, with a WARN carrying the address and both expected words.

| Case | Stock (`ff0301d1`) | Reference build (`c0035fd6`) |
| --- | --- | --- |
| Storage needed, requester makes the call | Our request with all names, then the wait (30 s cap) | Same |
| Storage needed, requester cannot make the call | The game's request, then the wait | Original is a return: no request, no wait; `path` `game_noop` |
| Storage not needed (media root) | Storage names dropped; microphone asked if named; no wait | Same |
| Storage not needed, nothing left to ask | No request; `path` `none`; one probe of the storage | Same |

The probe in the last two rows is the boot request's only check of the grant. It logs `permission_wait` with `state` `not_requested` and `reason` `storage_not_needed`, `nothing_to_ask` or `original_no_op`.

Headset expectations, first fresh-install run (not yet observed): `permission_wait_original` with `kind` `calls_java` on stock and `returns_at_once` on the reference build. `permission_request` with `path` `ours` on both, and `storage_needed` `no` on a media-root launch. No `permission_wait` `waiting` line on a media-root launch, no 30 s stall. On a legacy-root launch without the grant: the `waiting` line and the grant as in the predicted logcat.
