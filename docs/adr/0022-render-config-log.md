---
# atwd read contract
read: whole
read_via: cat docs/adr/0022-render-config-log.md
audience: all
areas: [render, logging]
summary: One render_config line is proposed for the first frame and for each change, recording what PC and Quest render.
---

# ADR 0022: the nevr log records the render configuration

Status: proposed (#1139). The Prediction sections are what the first runs must show.

## Context
A stutter or low-frame-rate report arrives with a log that does not say what the game was rendering, so the player's setup cannot be reproduced from the log alone. On a Quest 2 the Meta OVR Metrics CSV showed 120 Hz, 1440x1584 eye buffers, render scale 101 and foveation level 0; nothing in the nevr log said so, and nobody knew which game setting picked those values.

Wanted: one `render_config` line at the first rendered frame and again on every change, on both platforms, built only from data the game or its runtime already holds (an import the game calls, an exported function, a game global at a pinned address). No Quest code page is written (ADR 0021).

Moved: `docs/reference/quest-render-config-sources.md`.

No player-facing graphics setting picks the Quest eye size: it is what the headset runtime suggests, times a constant 1.0, unless nevr's `graphics.texture_quality` (ADR 0015) or the game's RT-size override replaces it.

## Decision (Quest)
An always-on module `render_config` in the sentinel (`src/quest/sentinel/render_config*.{h,cpp}`):
- Five GOT hooks, each a `CallbackThunk` handler that calls the original, stores the arguments it sent and the result in atomics and returns the original's result: `vrapi_SetDisplayRefreshRate`, `vrapi_SetClockLevels`, `vrapi_SetPropertyInt`, `vrapi_GetSystemPropertyFloat`, `vrapi_SubmitFrame2`. Three pass the game's own arguments (the submit handler first stamps the frozen-frame exit, `46328a117`); two may change what they send by asking the one owner of that value (ADR 0039): the refresh rate (`combat::refresh_rate`, `42ed6b9d7`, #2172) and the clock levels (`clock_levels::Choose`, `2c7c82620`, #928), and the stored value is the one the original was called with. The poller thread is the only logger of the `render_config` line; outside a combat build the hooks do not log, allocate or throw on the game's call path; in a combat build the refresh-rate owner writes `combat_refresh_rate_request` through the sentinel log after the original returned (the log path allocates).
- A poller thread (`nevr-renderconfig`, created once, ends with the process) wakes once a second on a condition variable, reads the atomics and three game globals (the eye-size pair, the RT-size override pair, the MSAA mode; reads only, `base + pinned vaddr`, after proving libr15's build id and that each address lies inside a PT_LOAD of the image), builds a snapshot and logs `render_config` through the sentinel log: once when the first frame has been submitted and a size exists (a size still unreadable after five polls, `kSizeWaitPolls`, is written without it, so a broken read still leaves a record, and it arrives later as a `change`), then once per poll whose snapshot differs from the last logged one, with `changed` naming the fields.
- The hardware dump (ADR 0006) hooks four of the same slots. A slot owned by `render_config` is skipped by the dump and reported with status `owned_by_render_config`; the dump's other 14 hooks and its file are unchanged. The shared-slot state is header-only, like `sysprop_int_share.h`.
- Device model and OS build come from `__system_property_get`, called by the poller.

Moved: `docs/reference/render-config-log-line.md`.

## Prediction (Quest)
First `render_config` line within a second of the first submitted frame. Default config: `eye_source=runtime_suggested`, `texture_quality=stock`, `texture_quality_source=default`, `eye_w`/`eye_h` equal to the game's `Creating OVR swap chain with size W x H` line, `foveation_dynamic=1`, `msaa_mode=1`, `cpu_level=gpu_level=2`, `refresh_requested_hz` the highest supported rate not above 90, `refresh_reported_hz` the rate the runtime reports (above the request is the 120 Hz case). Pausing produces a second line with `changed=foveation_level` and `foveation_level=0`; unpausing a third with 4. With `graphics.texture_quality: high`, `eye_source=nevr_texture_quality` and the size is the level's.

Falsifiers: no line (hooks refused; the install lines name the status); `eye_w`/`eye_h` different from the swap-chain line (the game creates the swap chain from a path other than `g_rtSize`); `foveation_level` never changing across a pause (foveation set through a path other than `CVR::SetFoveationLevel`); `refresh_reported_hz` of 0 (id 4 is not the refresh rate in this runtime).

## Not available yet (Quest)
- Spacewarp on or off: a flag on the layers libr15 passes to `vrapi_SubmitFrame2` (`ovrSubmitFrameDescription2`), whose layout is the SDK's and is not in this tree or the disassembly's types. The line carries `spacewarp=unknown`; reading the layer flags is tracked in #1318 (a headset read of the layer header in one `vrapi_SubmitFrame2` call settles it).

Moved: `docs/audits/2026-11-spacewarp-string-search.md`.

- The game's `SR15GfxSettings` values (quality name, shadows, TAA) and what set them: the struct's address is not pinned; on a Quest they do not drive eye size, MSAA or foveation, so the fields that explain a frame-rate report are covered without them.
- The native eye size when `texture_quality` is `stock`: the final size and `eye_source` are logged; the runtime's untouched answer is counted only when the texture-quality hook is installed (ADR 0015).
- Actual GPU clock, thermal state and achieved FPS are not render configuration; the runtime's once-a-second stats line carries them.

Moved: `docs/reference/pcvr-render-config-sources.md`.

## Decision (PCVR)
Hook, not poll: the `CR15Game` singleton that owns `game+0x8dd0` has no known global, so the settings cannot be read by address. `Apply` is the one place every change passes through, and it runs at boot and on a setting change, never per frame.

Two detours, installed with `PatchDetour` with a name on a client only, both prologue-validated (`nevr::ValidatePrologue`). `ApplyRuntimeGfxSettings` (`0x140c31870`) is an observer: it calls the original first, returns its result, copies the `SR15GfxSettings` fields into a mutex-guarded snapshot and records whether the caller was the boot site (return address `0x14010920e`). The auto-selector `FUN_140c31e00` detour sets a flag that it ran and, only when the game's GPU score is zero, fills the score before the original runs (#1419): for NVIDIA from NVAPI's cores and current shader clock (`patch/gpu_score.h`, `patch/render_config_hook.cpp`: `QueryNvidia`, `FillGpuScore`), writing the one global the getter reads (`0x14209d000`), not the game's setter. Settings source: boot call after the selector ran, `auto_selected`; boot call without it, `saved_or_default`; any other caller, `menu_or_json`; no call seen, `unknown`.

No thread: the check runs inside `DispatchPerFrameWork` (N86) on the game thread, throttled to once a second by the monotonic clock. Everything else is a read of game memory at the pinned addresses after the function-address bytes validated; on any other game build the unreadable fields are logged `unavailable`.

First frame: the first dispatcher pass on a client at which the render-target size at `0x1420bb568` is non-zero; if still zero after 5 seconds, the line is written with `render_target=unavailable`, so a broken read still leaves a record. Change: any snapshot field (refresh rate and render target included) differing from the last logged one, logged with `changed=<field,field>`.

The line is about 640 bytes, so `ApplyTruncation` in the built-in filter returns a `[NEVR.` line whole: its 500-byte cap is for game lines, and a live run showed the cap cutting the line inside `adaptive_min`.

One `[NEVR.RENDER] render_config settings_trace apply_calls=<n> read_failures=<n> last_apply_return=0x<va> boot_return=0x<va>` line follows the first line, once. It tells `settings_source` `unknown` from `menu_or_json`: no `Apply` call seen (`apply_calls=0`, observers installed late), or calls from an address other than `boot_return`.

A server (`-server`, headless) installs nothing and logs `render_config skipped reason=server_mode` once.

## Prediction (PCVR)
On a PC client with a Rift S or Quest over Link: one `render_config reason=first_frame` line within a second of the first dispatcher pass after the swap chain exists; `headset` the HMD's product name; `refresh_hz` the headset's rate (80 Rift S; 72/90/120 Quest over Link); `render_w`/`render_h` equal to `ovr_GetFovTextureSize` for `resolution_scale`; `settings_source=auto_selected` on a first run with no saved graphics settings, `saved_or_default` later; `gpu` equal to the `Creating D3D12 device on adapter` line. `gpu_score` is the score the selector read: the game's own rating where the driver answers NVAPI or AGS. Under Proton on NVIDIA dxvk-nvapi refuses the base-clock query, the game's score stays 0 and the selector would pick `quality_level=1`; the selector hook then fills the score (#1419) and the one `gpu_score` log line says whether it was kept, filled or left unrated and why. Changing MSAA in the in-game graphics menu produces a second line with `changed=msaa,settings_source` and `settings_source=menu_or_json`.

Falsifiers: `render_w=0` after the first frame (the packed store at `0x1420bb568` is not what `UpdateDisplay` publishes); `headset` empty or garbage (`ovrHmdDesc` layout is not the SDK's); `refresh_hz=0` (the getter's global is not filled on this path); no line after a menu graphics change (the menu does not reach `Apply`); `settings_source` never `auto_selected` on a fresh profile (the selector is not on the boot path). `unknown` with every settings field `unavailable` is a different failure: the observers were installed after the game's boot call to `Apply` (`FUN_1401090c0` is reached through a pointer table; its time against the deferred bootstrap is not settled statically), and is not evidence about the selector.

## Not available yet (PCVR)
- Frame limiter and achieved FPS: the target frame period double at `0x1420c60a0` is a guess from constants and not traced to the limiter; no frame-rate field is logged.
- The NVIDIA driver string is the DXGI user-mode driver version as DXGI reports it, which can differ from the vendor's marketing number.
- What is behind LibOVR (Oculus app, Link, SteamVR): the game cannot tell and neither can the line.
