<!-- moved from ADR 0022, lines 18-36 (Q3): Quest source table: where the game holds each value, addresses, evidence -->
## What the Quest game does (pinned libr15, build `b243509c08ce677aeb95fa348016949b3fc45230`)

Addresses are pinned link-time addresses (the disassembly shows each 0x100000 higher; `docs/adr/0021-quest-libr15-patched-at-build-time.md`).

| Fact | Where the game holds it | Evidence (the disassembly, libr15.so) |
| --- | --- | --- |
| Refresh rate the game asks for | `vrapi_SetDisplayRefreshRate(ovr, rate)`, JUMP_SLOT `0x36ec5f0`, one call site in `CVR::UpdateTracking` (`0x1b71de8` in the disassembly), after the game picks the highest supported rate not above 90 from `vrapi_GetSystemPropertyFloatArray` id `0x41`; logs `Device type '%s' is setting refresh rate to %2.1f` on success, `vrapi_SetDisplayRefreshRate failed: %i - current refresh rate is %2.2f` otherwise | `UpdateTracking @ 0x1b71b60` decompilation, strings at `0x327aae7`..`0x327ab9b` |
| Refresh rate the runtime reports | `vrapi_GetSystemPropertyFloat(java, 4)`, JUMP_SLOT `0x36c06f8`; the game's own failure log prints it as "current refresh rate" | same function; ADR 0006 (id 4, per frame) |
| CPU and GPU level | `vrapi_SetClockLevels(ovr, cpu, gpu)`, JUMP_SLOT `0x36c75f0`: `(2,2)` when `CGRenderConfig::StablePowerState()` is 0, `(5,5)` otherwise, once per VR-mode entry | `UpdateTracking`: `uVar16 = 2` / `5` before the call at `0x1b71cc8` |
| Headset type | `vrapi_GetSystemPropertyInt(java, 0)`, JUMP_SLOT `0x36fa728`; the game labels `0x140` "Quest 2" and anything else "quest" | `UpdateTracking`, `pcVar4 = "Quest 2"` |
| Foveation level | `CVR::SetFoveationLevel(n)` stores `n` at `0x37a3398` and calls `vrapi_SetPropertyInt(java, 0xf, n)` (JUMP_SLOT `0x36ffcf0`). Callers set 0 on pause and on net-game state 9, 4 on unpause | `SetFoveationLevel @ 0x1b71294`; search "Foveation" over libr15 |
| Dynamic foveation | `CVR::SetEnableDynamicFoveation(b)` stores `b` at `0x37a339c` and calls `vrapi_SetPropertyInt(java, 0x1e, b != 0)`; `ApplyRuntimeGfxSettings` always passes 1 | `SetEnableDynamicFoveation @ 0x1b72edc`, `ApplyRuntimeGfxSettings @ 0x21e8e0c` |
| Eye buffer size | `CVR::RefreshRTSize` stores the per-eye pair `{int32 w, int32 h}` at `0x37a33e0` = `vrapi_GetSystemPropertyInt` ids 5 and 6 times `CustomViewportScale`, or the override pair at `0x37a33e8` when it is non-zero; `CVR::Resize` creates the swap chain from it once | `RefreshRTSize @ 0x1b709a0` (reconstructed); ADR 0015 |
| Render scale | `CustomViewportScale(0)` = `kR15Quest1ResolutionScale` / `kR15Quest2ResolutionScale`, both measured 1.0 in the store build, chosen by `CVR::QuestHeadsetType()` (`0x37a3374`) | `ApplyRuntimeGfxSettings` |
| MSAA | `CGRenderConfig::MSAAMode()` is the global at `0x379c080`; `ApplyRuntimeGfxSettings` sets mode 1 (2 samples) from `kR15Quest*MSAALevel` = 2. The settings struct's own `msaa` field is only logged | `MSAAMode @ 0x198c894`, `ApplyRuntimeGfxSettings` comment |
| The game's graphics settings | `ApplyRuntimeGfxSettings(SR15GfxSettings&, ...)` is called from `CR15Game::InitEngine` (boot) and the settings translator (menu). On a Quest it sets eye size, MSAA and dynamic foveation from constants, not from the struct; the struct feeds shadows, TAA, bloom, mesh quality and the like | `ApplyRuntimeGfxSettings` |
| Frames | `vrapi_SubmitFrame2`, JUMP_SLOT `0x36e7010`: one call per rendered frame | libr15 imports |
| Device model, OS build | Android system properties `ro.product.model`, `ro.build.display.id`; libr15 reads the same properties through `__system_property_get` | ADR 0006 table |
