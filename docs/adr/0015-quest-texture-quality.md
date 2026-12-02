---
# atwd read contract
read: whole
read_via: cat docs/adr/0015-quest-texture-quality.md
audience: all
areas: [render, quest-hooks]
summary: Quest texture quality is a config key and in-game control applied by GOT hooks, default stock; unseen on a headset.
---

# ADR 0015: Quest texture quality is a config key and an in-game control, applied by GOT hooks

Status: accepted, implemented (`src/quest/sentinel/texture_quality.h`, `texture_quality_hook.{h,cpp}`, `sysprop_int_share.h`, #943; control and live apply: `texture_menu.{h,cpp}`, `texture_menu_hook.{h,cpp}`, #1012, #1186). On in every Quest build; default level `stock`, the runtime's own size. Not yet observed on a headset: the Prediction section is what the first run must show; procedure and the thresholds that decide the default: `docs/runbooks/quest-texture-quality-headset-sheet.md`.

## Context

The community installer's Graphics Patch (EchoTools/echoApkPatch, by marshmallow-mia) changes the size of the per-eye render buffer. This repository's Quest build repacks the APK with a shim and a `libr15.so` patched on the host (ADR 0021), not by that patch, so the setting comes from the runtime. Only facts about the game are taken from the patch repository (setting name, levels, absolute per-eye sizes); no code or bytes.

Game facts (pinned `libr15.so`, build id `b243509c08ce677aeb95fa348016949b3fc45230`; pins in `src/quest/sentinel/pinned_targets.h`):

- `CVR::RefreshRTSize` (ELF `0x1a709a0`) asks the runtime for the suggested eye-buffer size with `vrapi_GetSystemPropertyInt` property id 5 (width, call `0x1a709f4`) and id 6 (height, `0x1a70a04`), multiplies each by `CustomViewportScale` (1.0 unless a script sets it) and stores the pair.
- `CVR::Resize` (`0x1a70d0c`) creates the swap chain from the pair, once per process, and logs `Creating OVR swap chain with size %i x %i (2 slices, %u sample[s])`.
- `vrapi_GetSystemPropertyInt` is a `JUMP_SLOT` in libr15 at ELF `0x36fa728`; libr15 is `BIND_NOW`.

## Decision

Config key `graphics.texture_quality` in the Quest `config.yaml` (`src/quest/sentinel/quest_config.cpp`). Values, lower case: `stock`, `very_low`, `low`, `medium`, `high`, `very_high`, `ultra`. Default (key absent): `stock`, the runtime's own size. `texture_quality.h` holds the default (`kDefaultLevel`) and, separately, the level every mistake gives (`kFallbackLevel`, always `stock`).

One GOT hook on the `vrapi_GetSystemPropertyInt` slot, installed at every level. The handler calls the original with the game's own arguments every time and returns its answer, except for property ids 5 and 6 when the applied level is not `stock`: those return the level's width or height from the headset profile set at start by the identity step (`src/quest/headset_profile.h`, which also holds the size table). The profile is chosen by `ro.product.device`: `hollywood` is a Quest 2, `eureka` a Quest 3 (not measured yet: no headset log in the tree names it, `headset_profile.h`), any other device the generic row (the Quest 2 eye table). The native size does not pick the row (ADR 0031, R3). Every other id returns exactly what the runtime answered.

The sizes are the absolute per-eye sizes of EchoTools/echoApkPatch's Texture Resolution setting (graphics v9, `native/texres/texres.c` at `8aa27ecdc`, by marshmallow-mia); the Quest 3 column is what #943 shipped. Nothing here measured any headset's native size. Samples stay at 2. Sizes are per headset because a Quest 2 at the Quest 3 table renders about 4.5 times its stock pixels at `high` (#943, #1012).

The configuration's level is latched by the first install in the process (a second install with another level is refused and logged). It is the start level; from then on the applied level changes only through the live apply. A request is either the player's (the menu, the development property) or, on a Quest 2 whose player chose no level, the opt-in combat step-down's (`combat.texture_quest2_step_down`, default false: Very Low in a settled combat level; ADR 0039, `df63f6514`, `docs/quest/combat/texture_quest2.md`); the step-down goes through the same apply and never writes the key. The key is also where the player's choice is kept, so the key at the next launch is the player's last choice. A hand edit of the key takes effect at the next launch; the key is read once.

### The control and the live apply (#1012, #1186)

Every hook is a GOT slot libr15 calls the function by, so no code byte is written (ADR 0021); hooks, slots and evidence: `texture_menu_hook.h`, pins `pinned_targets.h`. The game's settings menu has a NEVR page with one control, 'Texture Resolution', six entries in order: Very Low, Low, Medium, High, Very High, Ultra; the default entry is Low (the headset's stock size) or the level the key names. The control rides on the game setting `graphics|msaa` (`SR15GfxSettings+0x1c`): `ApplyRuntimeGfxSettings` reads that field only for a log line, so it can carry the level. A change applies at the next rendered frame with no restart: the `CEngine::CheckForResize` hook runs `CVR::RefreshRTSize` (the eye-size hook answers with the new level) and then `CEngine::Resize` through the engine's resize slot. The game logs a new `Creating OVR swap chain with size W x H` line.

The choice is remembered only as the key `graphics.texture_quality` (the level word), written after the player changes the control, through `NevrConfig::Set` (`src/core/nevr_config.h`: in-place edit, atomic replace; a file it cannot edit safely, such as a flow-style `graphics` block, is refused with the reason logged and left as it was), and read at the next launch before the swap chain is made. The game's own saved slot (`msaa` in `settings_mp_v2_quest.json`) is not read: a settings file that never held the setting reads 0, which is Very Low, and cannot tell a choice from a default. A player who never chose starts at the default, Low (or the level the key names).

The game's msaa log line indexes a three-entry name table (`kMsaaNames`, ELF `0x3690278`) followed by `R_AARCH64_ABS64` relocations to valid pointers (`0x3690290`, `0x3690298`, `0x36902a0`), so an index 3 to 5 prints a wrong word and cannot fault. It is left alone: clamping around the call would show the settings component a wrong index while it refreshes the control.

The applied level is the level the buffers are built for; the eye-size hook answers it. A request (the menu, or the development property `debug.nevr.texture_level`: a level word or an index 0..5, set from adb) changes no answer; only the apply commits a level, on the render thread, right before it rebuilds.

The apply waits for the engine's ready flag and for the VR layer initialised and not display-lost. It refuses for good, with the reason logged, when the engine's resize slot is not `CEngine::Resize`, when a game function does not match its pin, or when `RefreshRTSize` did not ask the runtime (a stored size override, below): the level then applies at the next launch. A rebuild the engine reports as failed is undone (previous level, engine rebuilt at it) and the failed level is not asked for again. Two levels with the same eye size (`stock` and Low on one headset) are committed without a rebuild.

Any mistake in the key gives `stock`, never the default and never `high`, with one Warning that names the key (`quest_config.cpp`, `config file key=graphics.texture_quality rejected reason=<why> (falls back to stock; ...)`). Reasons: `unknown_level` (not one of the seven words: wrong case, a number, empty), `not_a_word` (mapping, list, key with no value), `graphics_not_a_mapping` (`graphics: ultra`, `graphics: [ultra]`), `unset_variable` (a bare `${VAR}` not set), `file_rejected` (the file is unusable as a whole). The fallback is separate from the default so that raising the default cannot turn a typo into the costliest level. A key under `graphics` other than `texture_quality` and `hand_flip` is one Warning naming it (`reason=unknown_key name=<key>`; first eight, then one line counting the rest) and changes nothing else: the level is the default.

### Known path: a stored size skips the query

`CVR::RefreshRTSize` queries ids 5 and 6 only when the stored override pair at ELF `0x37a33e8` is zero. `CVR::SetRTSizeOverride` is the only writer found; its one caller is `ConfigureEngine` (`bl` at ELF `0x11f3db8`), behind a flag test, passing 1920x1080. Whether a Quest run sets it is not known. Where the game stores a size it never asks the runtime and the key has no effect. Static reading of the pinned library, not observed on a headset; the first Quest run shows the swap-chain line either way.

The handler never logs on the game's call path. The install logs one line whatever the level and outcome (`texture_quality`, fields `result`, `quality`, `source`, `w`, `h`; `quality` and not `level`, because the line's own `level` is its severity). Counters `gfx_native_eye_width` and `gfx_native_eye_height` carry the runtime's last answer to ids 5 and 6 (the headset's native size); `gfx_eye_size_served` counts the answers replaced.

### Why the PC loader accepts the section

The Quest reads the same `config.yaml` through the PC's `nevr_config` (`src/core/nevr_config.cpp`), which rejects a file with an unknown top-level key as a whole. A key under an existing section (`diagnostics`, `social`) would put render quality under a name that means something else, so a new section `graphics` holds it; the PC accepts `graphics` and reads nothing from it, as for `diagnostics`.

### The shared slot

`GotHook` chains handlers on one slot (ADR 0034, #2001; `4cd6df575`, 2026-11-03), and the hardware dump (ADR 0006) already records every `vrapi_GetSystemPropertyInt` query. The dump takes the observer below instead of putting a second handler on the slot. The texture-quality hook installs first (`src/quest/integration/ctor_sequence.cpp`) and marks the slot owned (`sysprop_int_share.h`); the dump registers an observer instead of installing, and the handler tells it each query's id and the runtime's own answer (before any override). The dump keeps recording what the runtime said, not what the game was told, and reports the slot as `shared`. When the texture-quality hook installs nothing (a refusal), the dump installs its own hook as before.

### Reference build input (#1737 C4)

The live libr15 is one of two builds. Stock: `CVR::RefreshRTSize` (ELF `0x1a709a0`, 43 words) calls `vrapi_GetSystemPropertyInt` at words 21 (`0x1a709f4`, id 5) and 25 (`0x1a70a04`, id 6) through the PLT stub. Reference (the community's libr15 with a cave): both words are `bl 0x1a84890`, a cave that never calls the runtime and reads its own level from `settings_mp_v2_quest.json`. The vrapi hook never sees those queries there, so the eye size would not follow the applied level.

The second GOT hook, on the `RefreshRTSize` slot (`JUMP_SLOT 0x36dbd10`), installs only when `src/quest/sentinel/refresh_eye_size.h` classifies the live body, from its bytes, as the reference body; any other body is `unknown` and nothing installs. Its handler reconstructs the stock body (taking the stored override pair at `0x37a33e8` when non-zero, else asking the runtime for ids 5 and 6 so the vrapi hook answers with the applied level) and never calls the original on the normal path. On the reference input the start level is derived from the cave's `msaa` index (`kLow + V`, only when the configuration is `stock`) and is never written to `config.yaml`; a settings file that names no `msaa` (missing, unreadable, no key) starts the platform default, the configuration's level (`stock`, shown as Low), not High, and nothing the rule derives is written to `config.yaml` (#1988, `f533d76dd`).

Moved: `docs/runbooks/quest-texture-quality-headset-sheet.md`.

What would prove it wrong: no `texture_menu_json` line (the documents do not arrive through the two reads); `shape_mismatch`; a swap-chain line that does not follow a choice (the apply was refused: `texture_quality_apply_refused` names why); an old-size corner or a black picture after a change; a crash on a change or a blank frame at `ultra` (GPU memory); a player who never chose starting anywhere but the default (`texture_quality_start source=default`); a choice reading back as another entry; a `texture_quality_saved result=refused` line; a settings menu that still shows the stock graphics rows; a swap-chain size other than the level's (the game reads the size elsewhere than ids 5 and 6, or creates the swap chain before the hook installs); no `texture_quality` line.

## Not claimed

The Quest 2 sizes are the patch repository's values, measured there on a Quest 3 only (its `UPDATE.md`, Graphics v10); `high` and `ultra` cost frame time and GPU memory on either headset, which is why the default is `stock`. The default becomes `high` (one line, `kDefaultLevel`, and the test that pins it) after a Quest 2 has run at `high` with frame time and memory measured. Not measured here: the native sizes of both headsets (the counters measure them on the first run; a level as a scale of the native size is #953); that `low` is the installer's own number, not derived from the other levels; GPU memory at `ultra` (a rebuild at a lower level keeps the allocator's high-water mark: the patch repository measured 480 MB fresh at Low, 1190 MB fresh at Ultra and about 1190 MB after Ultra back to Low, on a Quest 3); that the live apply is safe on a Quest 2, in a match, or while a second thread calls `RefreshRTSize`; that the compositor has released the swap chain the rebuild destroys; that `CGAutoExposureCS` and the particle and decal buffers follow the rebuild. The control reads back the value the store build saved under `msaa` as a level. The PC key is not added: the PC game's own graphics settings already carry a render scale (`resolutionscale`), `msaa` and `qualitylevel` (read by `ApplyRuntimeGfxSettings` at `0x140c31870` in `echovr.exe`, written by `fcn.140c2e8c0` and `fcn.140c2e610`); it is a scale, not a level table (#956).
