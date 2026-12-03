---
# atwd read contract
read: whole
read_via: cat docs/adr/0031-headset-identity-and-settings-profiles.md
audience: all
areas: [headset-profiles]
summary: One identity step and one headset table are proposed; a partial Quest table exists, and PC has no table.
---

# ADR 0031: one step names the headset, and one table holds the settings each headset gets

Status: proposed. Applies to the Quest build (`src/quest` and its plugins) and the PC client (`src/runtime`). Built on Quest: the identity step (`src/quest/integration/headset_identity_step.cpp`), the table (`src/quest/headset_profile.h`) and the holder consumers read (`src/quest/headset_active.h`). Not built on PC: no identity step and no table (`git grep headset_profile -- src/runtime src/core` finds nothing), so decisions 1 and 4 have no PC consumer yet. Works with ADR 0032 (fixes test the condition, not the headset) and ADR 0033 (controllers).

The game knows two Quest answers: libr15 labels VrApi system property 0 value `0x140` as 'Quest 2' and any other value 'quest' (ADR 0022; the table in `docs/reference/quest-render-config-sources.md`), and its script gates compare `CVR::HeadsetType()` with 3, the Quest kind (`src/quest/combat/headset_gates.h`).

The tree picks per-headset values in several places, each from its own signal: the identity step picks the profile by `ro.product.device` (`kRules` in `src/quest/headset_profile.h`: `hollywood` a Quest 2, `eureka` a Quest 3, a value not measured yet), and `src/quest/sentinel/texture_quality.h` takes its eye sizes from that profile (`SizeFor`); the heap sizes (`src/quest/combat/heaps.cpp`) and refresh-rate rule (`src/quest/combat/refresh_rate.cpp`) give a Quest 2 (`ro.product.device == "hollywood"`) a 512 MiB system heap and 72 Hz and every other headset the Quest 3 case, taking the headset from the identity step's profile (`src/quest/headset_active.h`); `src/quest/sentinel/render_config_hook.cpp`, `src/quest/sentinel/hand_pose_log_hook.cpp` and `src/quest/integration/crash_send_step.cpp` read `ro.product.model` for their log lines.

Players already run our builds outside the Quest 2/3 pair: #1765 is four crash reports from a Lepton container ('Quest (Lepton)') on 6.12.0, the Android container Steam Frame runs Android apps in, and EchoFrame runs the Quest APK on Steam Frame through an OpenXR runtime (EchoFrame README, 'Steam Frame', at `7beb80bb`).

Prior art: Unreal Engine picks an Android device profile with match rules on device model and GPU family (equality or regex), checked in order, first match wins, with generic `Android_Low`, `Android_Mid`, `Android_High` as fallback (Epic: device profiles and scalability for Android). Mesa keeps per-application and per-device settings as driconf entries in a shared defaults file and per-driver files (`00-mesa-defaults.conf`, radv's `00-radv-defaults.conf`). OpenXR names the system the app runs on: `xrGetSystemProperties` fills `XrSystemProperties`, whose `vendorId` and `systemName` identify the vendor and the system (Khronos: XrSystemProperties).

Decision. (1) One identity step per platform, run once, as soon as its inputs exist and before any consumer reads a setting: on Quest at start; on PC at the first rendered frame, where the render configuration first has the headset (ADR 0022). Quest inputs: `ro.product.manufacturer`, `ro.product.model`, `ro.product.device` and, where the game runs on an OpenXR runtime and the step runs after that runtime has a system (`xrGetSystem`), `XrSystemProperties.systemName` and `vendorId`. PC inputs: the headset the render configuration already reads (`src/runtime/patch/render_config.h`). It writes one Info `headset_profile` line: every input, the rule that matched and the profile chosen.

(2) Ordered match rules, first match wins. A rule names its inputs and their exact values; it never infers a headset from another quantity. The last rule of each platform is a generic profile, and the `headset_profile` line says when the generic profile was taken.

(3) A profile holds settings only: values that any headset could run, chosen per headset because they suit it. Per-eye size for each texture-quality level, lobby and match refresh rates, heap sizes, the order of the data-root candidates. A fix for something that breaks is not a setting (ADR 0032), with one exception: a flag named for a condition a workaround cannot observe before the failure (ADR 0032 rule 2). Controller handling is not a setting (ADR 0033).

(4) Consumers read the profile. Outside the identity step no code reads the identity inputs to choose behaviour. Reading them only to write them into a log line is allowed.

(5) The rules and the table are plain code with no platform header, as `texture_quality.h` is today, so one host test covers every rule and every row, and a row that applies to both builds is written once.

(6) A new headset is one new rule and one new row. Each value in a row either cites the measurement behind it in the row's comment or is the generic profile's value.

Finding a violation: the sweep that follows this ADR, and the sensor that replaces it, cover `src/quest`, `src/runtime`, `src/core`, `sdk` and the Python tools that build or patch the Quest APK. Out of scope: tests, documents, and reconstructed game bodies (unproven bodies in nevr-giveyouup and proven bodies placed under ADR 0050 section 10).

R1: a read of `ro.product.device`, `ro.product.model`, `ro.product.name` or `ro.product.manufacturer`, or of VrApi system property 0 (`vrapi_GetSystemPropertyInt` with id 0), whose value decides a branch outside the identity step (a read that only feeds a log line is not a violation). R2: a device codename or model name (`hollywood`, `eureka`, `seacliff`, `panther`, `Quest 2`, `Quest 3`, `Quest Pro`, `Steam Frame`, `Lepton`) compared in a condition. R3: a headset inferred from another quantity: an eye size, a refresh rate, a memory size, a count of driver extensions. R4: a per-headset value (a size, a rate, a heap size) chosen at its consumer instead of read from the table. R1 and R2 are found by a search; R3 and R4 by reading the consumers a search for the identity inputs and the per-headset values lists, since a search alone cannot tell an inference or a hard-coded per-headset value from a constant.

Consequences: Steam Frame, Quest 3S and Quest Pro each become one rule and one row, not a new branch in every consumer. `texture_quality.h` has no width split; its sizes are the rows' per-level sizes (`SizeFor`).

The two `hollywood` checks (the heaps' and the refresh-rate rule's) are the Quest 2 row's `systemHeapMiB` and the profile the rule reads: both modules are in the runtime (`src/quest/combat/`) and read the identity step's profile from `src/quest/headset_active.h`. Two consumers depart from R4, each a debt under ADR 0051 rule 5. The refresh-rate rule picks its rate from the profile's id (Quest 2 or not) rather than from the row's `levelHz` (`Decide` in `src/quest/combat/refresh_rate.cpp`); the two agree by a `static_assert` in that file, so no headset gets a rate its row does not hold; the commit that moved the rule onto the profile (a7fe18fa1) left the read of `levelHz` for a later change. The Quest 2 texture step-down picks Very Low by the profile's id (`Decide` in `src/quest/sentinel/texture_menu_hook.cpp`), not from a row field; it is a setting under decision 3, not a fix (ADR 0032). Each ends when its consumer reads a row field instead of the id.

Not claimed: the identity values of any headset other than a Quest 2 (`hollywood`, `kRules` in `src/quest/headset_profile.h`). Whether the Quest step can wait for the OpenXR system and still run before the first setting is read; until a run shows it can, Quest rules match on the Android properties. Which property or file tells a Lepton container apart from a headset's own Android is not measured here; the first Steam Frame rule needs that measurement.
