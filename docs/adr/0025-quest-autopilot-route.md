---
# atwd read contract
read: whole
read_via: cat docs/adr/0025-quest-autopilot-route.md
audience: all
areas: [quest-plugins, plugin-sdk, harness]
summary: A dev-only host input filter on vrapi_GetCurrentInputState is proposed to let the autopilot plugin drive a route.
---

# ADR 0025: a Quest autopilot that drives the local player through a scripted route

Status: Proposed. Tracking issue: #1202.

Measured: on a Quest 2 (Horizon OS, Android 14) with no controller connected, the system refuses to start the game (`RequiresControllersLaunchInterceptor`). The launch without the route is measured (docs/reference/quest-unattended-run.md). The route has not run on a headset; every other headset, controller, proximity-sensor or OVR Metrics claim is a prediction checked by "Predictions".

## Context

Quest performance is profiled by a person wearing the headset, so no two runs get the same input and builds cannot be compared like for like. Goal: an unattended run started through adb, same route and duration every time, logging route start and end with timestamps so the OVR Metrics CSV can be cut to that window.

Pinned `libr15.so`, build ID `b243509c08ce677aeb95fa348016949b3fc45230` (`src/quest/sentinel/pinned_targets.h`, `kLibR15StockBuildId`).

The game reads controller input through one import: `vrapi_GetCurrentInputState`, `R_AARCH64_JUMP_SLOT` at 0x36ec0f0 (`readelf -rW`); PLT stub 0xf29410 has one caller (`disasm_callers 0x1029410`, disassembly address = pinned VA + 0x100000), `NRadEngine::CVR::PollTracking(unsigned int)` (0x1a7142c). Per frame it enumerates devices (`vrapi_EnumerateInputDevices`, 0x1a71840), keeps type 4 (`cmp w8, #0x4` at 0x1a718e4, `ovrControllerType_TrackedRemote`), reads capabilities (`vrapi_GetInputDeviceCapabilities`, 0x1a718fc), takes the hand from the left-hand bit (0x1a71914: left 0, otherwise 1), and calls `vrapi_GetCurrentInputState(ovr, deviceId, cvr + 0x300 + hand * 0x48)` (0x1a7191c-0x1a71928).

The game's own input playback is inert: `CVR::PlaybackInput` (0x1a6f2a0) stores mode 2 and a buffer pointer at 0x37a3378 and 0x37a33d8; in the whole disassembly (`llvm-objdump -d`) only the four setters/getters at 0x1a6f274-0x1a6f2c8 reference 0x37a3378 and nothing reads the buffer; `CR15NetDebugInputRecorderCS::StartInputPlaybackCB` (0x21409c8) calls the setter and nothing consumes it.

The Quest plugin loader (ADR 0019 slice 1, #1112) gives a plugin `base_addr` and `game_build_id` and no general hook service (`sdk/include/nevr/plugin_interface.h`); ADR 0019 section 5 keeps hook machinery in the host; its slice 2, a general GOT install for plugins, is not built.

No code page is written at run time (#1127, #1132: `avc: denied { execmod }` on current Horizon OS). A GOT slot is data: `.got` (0x36bf480) lies inside `PT_GNU_RELRO` (0x35f9eb0, size 0x132150); the sentinel already writes such slots through `GotHook` (e.g. `vrapi_GetSystemPropertyInt` at 0x36fa728).

## Decision

1. The seam is libr15's `vrapi_GetCurrentInputState` GOT slot (0x36ec0f0), owned by the host: a recorded `CallbackThunk` (`src/quest/sentinel/callback_thunk.h`) installed through `InstallThunk`, pinned by build ID and link-time slot. The handler calls the original, then gives the state to a registered filter. Nothing else is hooked: no pose, no head tracking, no code page.

2. Plugins reach it through one host call, not a general hook API. `NevrGameContext` gains a Quest tail field `const NevrQuestHostApi* quest`, gated by `ctx_size`, additive, no version bump (ADR 0019 section 4). `NevrQuestHostApi` has its own `struct_size` and in v1 one function, `register_input_filter(plugin_id, filter, user)`. A filter gets one neutral `NevrQuestControllerState` (hand, buttons, touches, index trigger, grip trigger, stick), so a plugin never sees the VrApi layout. A general GOT install stays ADR 0019 slice 2; the host's hook joins the slot's chain (ADR 0034) while leaving the filter open to any plugin, one at a time.

3. Development builds only: `nevr_build::kIsDev`, false only in a CI build of a release tag (`cmake/nevr_build_info.cmake`); a release build refuses with `not_dev_build`. One filter per process: a second registration is refused with `owned_by=plugin:<first>`. The hook is installed at the first accepted registration, never before, so a run whose config names no such plugin has no hook on the slot.

4. The host copies the six fields out of the VrApi state, calls the filter, writes them back. A changed stick writes `Joystick` and `JoystickNoDeadZone` together; an unchanged one leaves both as VrApi wrote them; a filter that changes nothing leaves the 72 bytes untouched. The hand comes from the device's capabilities, read with the game's resolved `vrapi_GetInputDeviceCapabilities` (libr15 slot 0x36fc9c8, read, never written), cached per device ID; a device reporting neither hand bit is passed as `NEVR_QUEST_HAND_UNKNOWN`.

5. The plugin is `nevr_autopilot` (`libnevr_autopilot.so`), Quest only, carried only in an APK built for it. A packaged plugin loads by default (ADR 0019 section 2), so the recipe packages it off (`android-repack-apk`'s `plugin_off`): it loads only when `config.yaml` names it in `plugins:`, since its init refuses a run with no `args.route`. No release or `package-dev` APK recipe carries it (`android-repack-apk`'s `plugin`); `just quest-autopilot-apk` is the one that does, and refuses a plugin whose build-ID note does not list the store APK's `libr15.so` build ID (`tools/cmd/quest-repack-libs check-plugin-build-ids`), so an APK whose plugin the loader would refuse is never signed.

6. The filter never logs, allocates, locks or calls into the game: it reads the clocks (`CLOCK_MONOTONIC` times the route; `CLOCK_REALTIME` and `CLOCK_BOOTTIME` only stamp the records: `realtime_ms` on the route and start-file records, `boottime_ns` on `route_start` and `route_end`, which P5 reads), sets the state, puts timestamped events into a fixed ring, and wakes the reporter with one non-blocking eventfd write. A reporter thread started in init waits on the eventfd and logs through `ctx->log`; it ends after `route_end` or at `NevrPluginShutdown`, which wakes and joins it. Events the ring cannot hold are counted and reported in `route_end`. The host cannot remove a filter, so its run is never freed: `NevrPluginShutdown` ends it and the filter then changes nothing.

### The route file

The format, its limits and the derived bits: docs/reference/quest-autopilot-route.md (constants in `src/quest/plugins/autopilot/route.h`).

Moved: `docs/reference/quest-autopilot-route.md`.

Any error (unknown directive, missing or misplaced `autopilot-route 1`, a value out of range, a malformed number) refuses the whole file: init returns non-zero, the loader records `init_failed`, the error line names the file line and reason. A route never runs half parsed.

### Starting and stopping a run

No person is involved after a one-time `config.yaml` setup, with both controllers on and connected (not held). Horizon OS starts the app only with a controller connected; otherwise `am start` shows the controller-required dialog (logcat: `ActivityLaunchInterceptorController: RequiresControllersLaunchInterceptor: com.readyatdawn.r15/...`) and the game process never starts.

Moved: `docs/runbooks/quest-autopilot-run.md`.

Start point: without `start_file`, the first frame the filter sees; with it, the first frame after the reporter thread sees the file exist (checked every 100 ms; no event source on that storage is measured). `start_after` counts from the start point. The trigger lets the runner start at a game event seen in logcat (e.g. a lobby load) instead of a fixed time after boot. A timed `poll()` on the reporter's wake eventfd (`plugin.cpp:149-157`), not a `Sleep()` and not a spin (AGENTS.md:1410-1414); the file check itself is a poll because no event source is measured.

Clock: `CLOCK_MONOTONIC`, read in the filter, times the route; `CLOCK_REALTIME` and `CLOCK_BOOTTIME` are read there too and only stamp the events (`realtime_ms`, `boottime_ns`). A step boundary takes effect at the first input frame at or after it (late by less than one frame); the route ends at the first frame at or after its planned end, after which the filter changes nothing.

### Logging

Through `ctx->log`: `[NEVR.PLUGIN] plugin=nevr_autopilot <message> key=value ...` in logcat (tag `NEVR-Sentinel`) and the run's log (ADR 0019 decision 10). Records: docs/reference/logs/nevr-plugin.md.

Moved: `docs/reference/logs/nevr-plugin.md`.

Moved: `docs/reference/quest-input-seam-log.md`.

### Predictions (written before any headset run)

| ID | Prediction | Falsifier |
| --- | --- | --- |
| P1 | Dev APK with the plugin and config logs `plugin_load name=nevr_autopilot outcome=loaded`, `route_loaded`, `input_filter result=registered`, host `input_seam result=installed status=ok`; the only check of the production install and the capabilities-slot read (the host test injects both). | Any of the four missing, or status not `ok`. |
| P2 | Proximity overridden, nobody in the headset: `route_end` `frames_left` and `frames_right` > 0, `max_frame_gap_ms` < 100. | A hand with 0 frames, or a gap >= 100 ms. |
| P3 | 0 <= `measured_s - planned_s` < `max_frame_gap_ms / 1000` + 0.02. | Outside that bound. |
| P4 | Two runs, same route and build: same `planned_s`, `measured_s` differs by < 0.05 s. | A larger difference. |
| P5 | `route_start.realtime_ms` and `route_end.realtime_ms` fall inside the OVR Metrics CSV's time range and its rows between them can be selected by its timestamp column. | No wall-clock column, or its clock differs from `CLOCK_REALTIME` by more than one sample interval. |
| P6 | In the social lobby the left stick moves, the right stick turns, triggers and grips do what a player sees; each recorded on the headset sheet. | A control does nothing or something else; then the route file is rewritten, not the plugin. |
| P7 | A release build (kIsDev false) refuses with `not_dev_build` and installs nothing. Host-tested. | The hook installs on a release build. |
| P8 | The filter adds no frame-time cost visible in OVR Metrics: disabled vs enabled changes median frame time by < 0.2 ms. | A larger difference. |

## Alternatives

- The game's own playback (`CVR::PlaybackInput`): rejected, inert in this build (Context).

- A general GOT install for plugins (ADR 0019 slice 2) with the hook in the plugin: deferred, not rejected. It needs the personality check on plugin frames and the registry seeding of ADR 0019 "Slot registry"; a plugin-side handler would be live across the call into VrApi, outside any sensor. The host thunk keeps every live frame inside the sentinel, where `TestHookFramesCarryNoPersonality` walks it; the filter runs after the call returns.

- Driving the game's input layer (`CInputCS::DeviceInputState`, the per-device `InputState` functions): rejected; internal calls with no import slot need an inline hook or code write, which #1132 forbids.

- Controller and head poses (`vrapi_GetInputTrackingState`, `vrapi_GetPredictedTracking2`): not in v1. Poses are those of a headset and controllers lying still, so a grab reaches only what a resting hand can. Adding poses is another slot and another row here.

- Start by a fixed delay after launch only: kept as the default; boot time includes login and network, so a route that must start in the lobby uses the start file.

## Consequences

- The plugin ABI gains `NevrQuestHostApi` and `NevrQuestControllerState`, additive. A PC host zeroes the context before filling it, so `quest` is null there.

- A development build carries one more hook, installed only when a plugin registers; a release build cannot install it.

- The route drives sticks, triggers and buttons, not poses; a reach or a throw needs P6's findings and possibly the pose slot.

- Runs are repeatable only as far as the game is: matchmaking, other players and the network still differ. A lobby with no other players is the like-for-like case.
