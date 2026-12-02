---
# atwd read contract
read: whole
read_via: cat docs/adr/0006-quest-hardware-dump.md
audience: all
areas: [logging, quest-hooks]
summary: An off-by-default flag dumps the headset's hardware and libr15's own system queries to one local JSON file.
---

# ADR 0006: Quest hardware and environment dump

Status: accepted, implemented (`src/quest/diag/`, #335). Off by default.

Reason: diagnosing Quest-specific behaviour needs (1) everything the game process can read about the headset and its environment and (2) what libr15 itself asks the system for. The sentinel already runs in that process (`src/quest/sentinel/entry.cpp`) and can install GOT hooks on libr15's imports (`sentinel/callback_thunk.h`).

Decision: feature flag `diagnostics.hardware_dump` in `config.yaml` (row `hwdump` of `kFeatures` in `sentinel/quest_config.cpp`): default off, needs no other feature, only the Quest reads it. Ctor step `install_hwdump` (`integration/ctor_sequence.cpp`) runs after the dlopen hook and before the dev-only `install_pns_provider` (b2c2f0d51, #1220), which is last; with the flag off it is skipped with `hwdump_off`. Otherwise `hwdump::StartHwDump` (1) installs GOT hooks on libr15's own system queries (part B): 18 slots, of which a slot another hook owns is left alone (below) and still counts in `hwdump hooks installed=N/18` and (2) starts one detached thread `nevr-hwdump` that writes the dump (part A). It registers no reporter counters; each thunk's `Calls()`/`Faults()` go into the file.

Part B handlers (`diag/hwdump_handlers.cpp`, built `-fno-exceptions`, personality-free) each: call the original with the arguments received; record `(function, id or name)` with a call count and the first and last answers in a fixed lock-free table (`diag/hwdump_records.cpp`, 128 entries; overflow counted); return the original's result unchanged.

All hooked slots are JUMP_SLOTs in the pinned libr15 build `b243509c…` (BIND_NOW).

The `vrapi_GetSystemPropertyInt` slot is shared: when the texture-quality hook owns it (ADR 0015) the dump installs nothing there and records the runtime's own answers through the observer in `src/quest/sentinel/sysprop_int_share.h` (hook state `shared`). Four more slots (`vrapi_GetSystemPropertyFloat`, `vrapi_SetPropertyInt`, `vrapi_SetDisplayRefreshRate`, `vrapi_SetClockLevels`) are owned by the render-configuration log when it hooks them: the dump installs nothing there and reports hook state `owned_by_render_config` (`src/quest/sentinel/render_config_share.h`; ADR 0022; 0098af8a1, #1326). The `CVR::RefreshRTSize` slot, also owned by ADR 0015 on the reference libr15 input, is not touched.

Moved: `docs/reference/quest-hwdump-hooks.md`.

The hooks keep only `Vm` and `ActivityObject` of `ovrJava`; `Env` belongs to the calling thread.

Not hooked: `fopen` of `/proc/cpuinfo` (libr15's file I/O path; part A reads the same file); the JNI `Build.SERIAL` read in `CSysInfo::SerialNumber` (not an import; part A reads every `Build` field); `getifaddrs` in `CSysNet` (the answer is a linked list the game frees).

The thread writes the file three times, each stage after a complete file is already on disk: `os` (jni, os, ndk, Vulkan, VrApi, libr15 queries), then `gl` (own GLES 3 context on a 1x1 pbuffer, current only on this thread; teardown `eglMakeCurrent(NO_CONTEXT)`, destroy, `eglReleaseThread`, never `eglTerminate`), then `openxr`. `gl` and `openxr` load runtimes the game itself does not use, hence the order. Each stage logs a `begin` line first.

VrApi reads use this thread's own `ovrJava` (the game's `Vm` and activity, this thread's `Env`), only the IDs libr15 uses through the getter libr15 uses for each, and only after `vrapi_Initialize` returned 0.

The file is `/sdcard/Android/data/com.readyatdawn.r15/files/nevr-hwdump.json`, written atomically with `quest/auth/atomic_write`, pulled with `adb pull`, never sent anywhere. It contains device identifiers and says so in its `notice` field: `ro.serialno` when readable, `android_id`, the Wi-Fi MAC, IP addresses, Bluetooth audio device addresses. The app targets API 29, so Android 11's MAC hiding for API 30+ apps does not apply to it.

Moved: `docs/reference/quest-hwdump-file.md`.

A failed read is never an omitted field: it is a leaf `{"ok":false,"source":"<api>","error":"…"}`. `FixedOsFieldPaths` lists the paths the `os` section always writes.

The log carries one line per write, with counts and the path, never a value.

With the flag on: the game's per-frame `GetSystemPropertyFloat(4)` and `GetSystemStatusInt(1)` calls each pay one table lookup (linear scan of at most 128 entries, atomic loads, no lock); one extra Vulkan instance and one GLES context (stage `gl`) exist briefly in the game process; the file holds device identifiers, so it is not committed and not attached to public issues.

Acceptance (tests): `quest_config_test`: flag defaults off; only `diagnostics.hardware_dump` set to a true spelling (`true`, `yes`, `on`, `1` in any case, or `y`/`Y`) turns it on; `false`, `no`, `off`, `0`, `n`, an unknown word and an unset `${VAR}` leave it off. `integration_sequence_test`: skipped by default with `hwdump_off`; a failing or throwing dump step leaves the other steps unchanged. `hwdump_core_test` (also under ThreadSanitizer): schema, readers, fixed os fields, record dedupe/overflow/concurrency, trigger timing, log line without values. `hwdump_handlers_test` (`-fno-exceptions`): every handler passes its arguments bit-exactly (including `s0` floats), returns the original's result, stays inside the game's buffers. Also `TestSentinelNeededList`, `check-android-static-init` (both hwdump targets), `TestHookFramesCarryNoPersonality` (the 18 hook records).
