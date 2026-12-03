---
# atwd read contract
read: whole
read_via: cat docs/adr/0032-workarounds-test-the-condition.md
audience: all
areas: [headset-profiles]
summary: A workaround is proposed to turn on when the condition it fixes is observed, never because the headset's name matches.
---

# ADR 0032: a workaround turns on when the condition it fixes is present, never because a headset's name matches

Status: proposed. Applies to every fix this repo makes for something that breaks: a crash, a missing feature, a driver's behaviour. Settings chosen per headset are ADR 0031.

Precedent: `vk_ext_window` (ADR 0014, `src/quest/sentinel/vk_ext_window.cpp`) rewrites the game's extension list only when a name the game requires lies past the 128 entries the game reads (measured on a Quest 3, ADR 0014). A Quest 2's list fits, and the same build passes its call through untouched.

EchoFrame's Steam Frame build changes libr15's `CGS::Initialize` for the Mesa driver (`FRAME_CODE_PATCHES` in its `patcher/patch.py`): ask for Vulkan 1.0 instead of version 1, enable every device extension the runtime asks for, and fall back to the render queue for the uploader. It is selected by a build flag (`patch.py --frame`), which rule 5 rules out; the uploader fallback tests its condition. Each change has a condition the running process can observe: the API version the instance accepts, the extension list, the number of queues in the graphics family. The libr15 facts (the API version the game asks for, the two graphics queues it reserves) are the README's (EchoFrame README, 'Steam Frame', at `7beb80bb`), not read in the disassembly.

Standard: test the feature, not the identity. MDN: parsing the user agent 'is very hard to do reliably, and is often a cause of bugs' (MDN, browser detection using the user agent). Mesa's per-application entries name the application but set driver options named for the condition, e.g. `glsl_correct_derivatives_after_discard` (`00-mesa-defaults.conf`).

## Decision

1. **A workaround tests its condition at the point it matters**: a driver's answer, a count, a capability bit, an error return. The headset profile (ADR 0031) never turns a workaround on, except through a flag named for the condition (rule 2).

2. **When the condition cannot be observed before the failure**, the workaround says why in its code comment and is turned on by a profile flag named for the condition (for example `single_graphics_queue`), never for the headset. The row that sets the flag cites the measurement.

3. **Each workaround logs its decision** the first time it decides a case it targets, whether it acted or passed through, with the condition it observed; if it logs later decisions too, it stops at a stated cap (`vk_ext_window` logs its first 16 buffer calls, ADR 0014). A call the workaround does not target (an unrelated permission, a path outside its table, a signal it does not guard) passing through is not a decision. `vk_ext_window`'s `action=reordered` and `action=passthrough` lines are the model (`docs/standards/logging.md`, Rule 3: silence is not success).

4. **A workaround costs nothing measurable where its condition is absent**: the check, then the original path.

5. **No build variant selects a fix by target device.** One APK carries every workaround; the condition decides at run time.

## Finding a violation

Scope: `src/quest`, `src/runtime`, `src/core`, `sdk`, the `justfile` recipes and the Python tools that build or patch the Quest APK. Out of scope: tests, documents, and reconstructed game bodies (unproven bodies in nevr-giveyouup and proven bodies placed under ADR 0050 section 10).

- **W1.** A fix for a failure (a crash guard, a Vulkan or audio change, a skipped or redirected call) gated on headset identity: any shape of ADR 0031 R1 to R3, or a profile field named for a headset. Found by ADR 0031's searches for R1 and R2 and its reading for R3, then by reading whether the identity value gates a fix. A value chosen per headset because it suits that headset, with no failure it prevents, is a setting (ADR 0031 decision 3), not a W1 hit: the Quest 2 texture step-down (`Decide` in `src/quest/sentinel/texture_menu_hook.cpp`, `docs/quest/combat/texture_quest2.md`) is one; it lowers the eye buffer of a Quest 2 whose player chose no level while a combat level is settled, its design record names no failure it prevents, and ADR 0031 R4 governs where it reads its value.

- **W2.** A build flag, preset, recipe parameter or variant that selects a fix by target device.

- **W3.** A workaround that writes no line when it first decides a case it targets, on either branch: it acted, or it declined (for example, a replacement it could not make).

## Consequences

- The Steam Frame fixes in EchoFrame's `FRAME_CODE_PATCHES` are rebuilt as hooks that each test their condition, and a Quest gets the same APK.
- A headset nobody has measured still gets every fix whose condition it shows.

## Not claimed

That the three Mesa conditions above can each be observed before the failure they cause: the queue count and the extension list are queried before device creation, but whether a rejected API version can be retried without ending the process is not measured here.
