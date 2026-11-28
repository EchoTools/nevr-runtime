---
# atwd read contract
read: whole
read_via: cat docs/adr/0038-hot-path-rule.md
audience: all
areas: [hook-rules]
summary: A measured call rate per frame decides; a non-hot function is hooked; a hot one gets one full replacement, never a hook.
---

# ADR 0038: a measured cost per frame decides between a hook, a full replacement and a checked byte patch

Status: accepted; amended by ADR 0051 rule 3: for a hot function (decision 2's measurement records at least one call per frame) ADR 0051 supersedes decision 1's default and decision 3's wrapper hook and checked byte patch as hot-path forms; decisions 2 and 4 stand, and decisions 1 to 3 stand as written for a function that is not hot. Applies to every change this repo makes to a game function on a hot path, on PC and Quest. Amends AGENTS.md 'Guardrails' ('Prefer a hook to a byte patch') and builds on ADR 0021 and ADR 0034.
Amended by ADR 0052 (decision 6: the harness's own measurements only; ADR 0038 stays for every other measurement).

## Context

AGENTS.md 'Guardrails' prefers a hook and allows an exception where a hook would cost something measurable (a per-frame hot path, a call too frequent to detour). A rule of that shape needs a counter, a window and a number before anyone can apply it, and a list of the forms the exception may take: the checked patch (`nevr_checked_patch`) is one; a rewrite of the whole containing function leaves no trampoline on the hot path either.

A wrapper (a GOT thunk on Quest, a MinHook trampoline on PC) adds a fixed cost to every call plus its handler's work; whether that matters depends on calls per frame. On Quest, a function no import slot reaches is hooked through an ADR 0021 inline row: a build-time stub branches through the row's slot, so even a handler that never calls the original keeps the stub's indirect branch, and the row's trampoline is built whether or not it is called. ADR 0021 section 11 word-patch rows (`kWordPatch`) change instruction words with no hook, but the public table holds none (`src/quest/patch/libr15_patch_table.h`: 'the public table has no word patches'); they come only from a file outside the repository, a mechanism ADR 0035 retires under #1737.

ADR 0025's prediction P8 holds the autopilot's filter to under 0.2 ms of median frame time ('no frame-time cost visible in OVR Metrics'). No run has checked P8; it is the line this ADR uses until a measurement build gives a better one. Frame budget: 11.1 ms at 90 Hz, 13.9 ms at 72 Hz.

## Decision

1. **For a function that is not hot, the default is reconstruct, then hook**: read the function, write what it does, hook it, and say in readable code what changes. A hot function (decision 2's measurement records at least one call per frame) is rebuilt as our own source with tests and installed as its one full replacement, never hooked or byte-patched (ADR 0051 rule 3).

2. **The measurement.** For a function whose call rate is not plainly per event (a login, a level load), a measurement build (ADR 0037) counts its calls and the frames in the same window:
   - **Window:** 60 seconds. Gameplay code: a match with a full lobby. Menu or lobby code: 60 seconds with that menu open, or the lobby as full as the run can make it; the autopilot route (ADR 0025, a lobby with no other players) is a lower bound and is reported as one.
   - **Counter:** calls per frame = calls in the window / frames in the window. Frames: on Quest those the render configuration's `vrapi_SubmitFrame2` handler counts (`frames` in `src/quest/sentinel/render_config_hook.cpp`); on PC the frames of the frame-time probe.
   - **Wrapper cost:** the added time of one wrapped call including its handler's own work, measured by the measurement build against the direct call, recorded with the build that measured it.
   - **Added time per frame** = calls per frame x wrapper cost.

3. **The thresholds.** For a function that is not hot, as below. A hot function takes only the first form, the full replacement (ADR 0051 rule 3), held to these thresholds by decision 4; one whose recorded added time is over them ships as an ADR 0051 rule 5 debt row.
   - **A hook** when its added time per frame is at most 10 us, and the added time of every hook the build installs together stays at most 0.2 ms per frame (P8's line). 10 us per hook leaves room for twenty hot hooks under that line.
   - **Otherwise a hot-path form:** for a hook above 10 us, and, when the total is above 0.2 ms, for the hooks with the largest added time until the total is at most 0.2 ms. One of two forms:
     - **a full replacement of the containing function**: one handler that never calls the original. On Quest it is reached through the function's import slot or its ADR 0021 inline row (the stub's branch remains; the trampoline is never called); on PC it is a detour whose handler never calls the trampoline. It is the function's only handler: a module that needs to influence it gives it an input, and one that needs to observe it reads what it reports (ADR 0039), instead of a handler in a chain (ADR 0034). Chosen when the whole function can be reconstructed and tested in the PR.
     - **a checked byte patch**: `nevr_checked_patch` on PC. On Quest the public table holds no word-patch row, so the Quest form is a full replacement unless #1737 makes word-patch rows public (ADR 0021 section 11 changes with it). Chosen when the change is a few instruction words inside a function too large to reconstruct in the PR.

4. **The choice is recorded and measured again.** A PR that chooses a hot-path form states the calls per frame, the wrapper cost, the window and why it chose that form. A full replacement is measured again in the same window, and its added time per frame (the stub's or the detour's branch plus its handler, against the original) is recorded and held to the same thresholds.

5. **AGENTS.md amended.** The 'Guardrails' bullet sends a hot function to ADR 0051 rule 3 (one full replacement, never hooked or byte-patched), leaves the form of a site that is not hot to this ADR, and asks for decision 4's numbers where a hot-path form is chosen.

## Finding a violation

Scope: hooks and patches added from this ADR on, in `src/runtime` and `src/quest`, and their PRs.

- **T1.** A byte patch, or a full replacement chosen as a hot-path form, with no recorded measurement and reason. A full replacement made because the original's behaviour is wrong is not a hot-path choice and not a hit (`GetTimeMillisecondsHook` in `src/runtime/patch/binary_bug_fixes.cpp`, N22).
- **T2.** A wrapper whose recorded added time per frame is above 10 us, or a hook that takes a build's recorded total above 0.2 ms per frame.
- **T3.** A function shown to be per-frame, hooked with no measurement at all.
- **T4.** A full replacement chosen as a hot-path form with no second measurement recorded (rule 4), or one whose recorded added time per frame is above the thresholds.

## Not claimed

The wrapper cost on either platform: the first measurement build records it. Whether 0.2 ms is the right line: P8 has not been run, and a measurement build may move it.
