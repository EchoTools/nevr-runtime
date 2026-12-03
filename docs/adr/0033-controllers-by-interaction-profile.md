---
# atwd read contract
read: whole
read_via: cat docs/adr/0033-controllers-by-interaction-profile.md
audience: all
areas: [headset-profiles]
summary: Quest controller fixes are proposed for the VrApi layer by interaction profile; interim fixes above it are KNOWN-WRONG.
---

# ADR 0033: controllers are mapped by OpenXR interaction profile inside the VrApi layer, not by controller model above it

Status: proposed. Applies to the Quest build. The PC client reads its controllers through the Oculus SDK and is out of scope until it has an OpenXR path.

The game reads its controllers through VrApi: it enumerates input devices, reads their capabilities and polls their tracking state. `src/quest/sentinel/hand_pose_log_hook.cpp` hooks two of those imports to log each controller's type and raw pose (#1986). The release APK's VrApi is the reference build's runtime `libvrapi.so` (kept by `tools/quest_release_base.py`), which runs VrApi on OpenXR: it needs `libopenxr_loader.so` and imports `xrCreateInstance`, `xrCreateSession` and `xrSuggestInteractionProfileBindings` (`readelf -d` and `readelf --dyn-syms` on the reference APK's `lib/arm64-v8a/libvrapi.so`). EchoFrame's runtime of the same kind binds Steam Frame controllers (`XR_VALVE_frame_controller_interaction`), Valve Index, Khronos simple controller and Touch through OpenXR (EchoFrame README, 'Steam Frame', at `7beb80bb`).

#1986 reports a Quest 2 whose hands are flipped with Touch Pro controllers (Touch Plus is not tested there). `docs/design/2026-11-02-quest-hand-flip-toggle.md` places the fix in the VrApi layer, keyed on the interaction profile, with an interim roll in the sentinel's tracking hook behind a player's menu toggle, marked `KNOWN-WRONG #2043`.

OpenXR model: an application suggests bindings once per interaction profile it supports (`xrSuggestInteractionProfileBindings`), the runtime chooses among them for the device present, and `xrGetCurrentInteractionProfile` reports the profile in use for a top-level user path (Khronos OpenXR 1.0 and 1.1 specs). A runtime may run an application in compatibility mode for a profile it supports when the device present has no suggested bindings (Meta: OpenXR actions, action sets and bindings).

## Decision

1. **Controller differences are handled in the VrApi-on-OpenXR layer**: button layouts as suggested bindings per interaction profile, and pose corrections (grip or aim, an orientation offset) keyed by the path `xrGetCurrentInteractionProfile` reports.

2. **Code above the VrApi boundary does not branch on the controller to change input.** That covers the sentinel, plugins, and hooks on libr15. It may read and log the controller, as `hand_pose_log_hook.cpp` does. The one exception is a fix marked under rule 3: today the Controller Hand Flip roll (`RollOrientation` and `TrackingHandler` in `src/quest/sentinel/hand_pose_log_hook.cpp`, `src/quest/sentinel/hand_flip.h`), behind the player's menu toggle and marked `KNOWN-WRONG #2043` at each site. It ends when #2043 moves the roll into the VrApi layer under rule 3, and the marker and the exception go with it.

3. **Where the layer is in this repo's scope, it is ours, reconstructed in this repo** (ADR 0035), with EchoFrame and Ducky's reference combat build as cited references, never their sources taken whole (AGENTS.md 'Guardrails'); #1737 decides that scope (its section H15 keeps OpenXR runtime work out of scope today). A controller fix goes into that reconstruction. Until then, a fix made above the boundary for players who need it now is marked at its site with the literal `KNOWN-WRONG #<issue>`, naming the open issue that tracks moving it into the layer, so a search for the marker finds it.

4. **Each controller the layer binds is logged once per session**: the interaction profile path and the pose source used.

## Finding a violation

Scope: `src/quest` and its plugins, and the Python tools that patch the Quest APK; for C3, also `docs/design/`, `docs/adr/` and the open issues. Out of scope: tests, reconstructed game bodies (unproven bodies in nevr-giveyouup and proven bodies placed under ADR 0050 section 10), the logging-only reads in `hand_pose_log_hook.cpp`, and dev-only input drivers that replay inputs per hand and never ship to players (the autopilot, `docs/adr/0025-quest-autopilot-route.md`).

- **C1.** Outside the VrApi layer, a read of the controller's identity (its model: a Touch Pro or Touch Plus bit, a capability flag that tells one controller model from another, the headset model used as a stand-in for the controller) that changes a pose, a button or a binding. Neither the hand a controller is held in nor an input device type that separates controllers from tracked hands is a controller's identity: code that addresses the left or right controller, or skips hands, is not a hit.

- **C2.** A per-controller table (button map, pose offset, handedness flip) in the sentinel, a plugin or a tool.

- **C3.** A design, an ADR or an open issue that places a controller fix above the boundary without the marker of rule 3.

## Consequences

- Where #1737 brings the layer into scope (rule 3), #1986's fix lands in the layer's binding for the controllers it affects, every headset with those controllers gets it, and Steam Frame's and Index's layouts are reconstructed into the layer's bindings, citing EchoFrame.
- Until then, a controller fix above the boundary carries the rule 3 marker at its site, as #1986's interim does (`docs/design/2026-11-02-quest-hand-flip-toggle.md`).

## Not claimed

That Touch Pro and Touch Plus report a distinct interaction profile path on a Quest 2 under Meta's OpenXR runtime; the fix's key depends on that measurement.
