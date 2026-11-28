---
# atwd read contract
read: whole
read_via: cat docs/adr/0037-measurement-instrumentation-is-gated-by-the-build.md
audience: all
areas: [hook-rules, quest-build-variant, release-packaging]
summary: Measurement instrumentation is proposed to compile in only for dev builds or an off-by-default option, never a release.
---

# ADR 0037: measurement instrumentation is gated by the build, and no release carries it

Status: proposed. Applies to the PC and Quest builds.

## Context

Some questions are answered only by instrumenting the running game: how often a hooked function is called, what size a read returns, how long an original takes. Such instrumentation adds work on a hot path, logs at a rate a release does not, and is left off once the question is answered; it is not meant for players.

Code that looks like measurement but is product, in every build on purpose (rule 3):

1. Records an ADR or the logging standard requires: ADR 0022's render configuration hooks (on Quest a development-free, always-on module), `docs/standards/logging.md` Rule 16's lobby records.
2. Installs whose cost is fixed and small and whose output stays off unless a config switch turns it on: the PC frame-time copy is installed on every client whatever the switch says and keeps what it reads only while `diagnostics.frame_stats` is on (`src/runtime/frame/frame_stats.cpp`).
3. Plain counters that a hook's existing report reads (`src/quest/sentinel/clock_levels_hook.cpp`).
4. A named setting, off by default, that changes behaviour so a headset A/B can compare: `diagnostics.clock_levels_override` stays off until a headset A/B shows a benefit (`src/quest/sentinel/quest_config.h`).
5. A diagnostic an accepted ADR designs, off by default, that installs nothing while off: ADR 0006's hardware dump (`diagnostics.hardware_dump`), whose 18 hooks install only when the switch is on.

## Decision

1. **Measurement instrumentation is code whose purpose is to answer a developer's question about the running game**: per-call timing, a hook installed only to count or time calls for a measurement, and per-call or per-request log lines added for one. It is compiled in or turned on only in a development build or behind a CMake option or preset that defaults to off: on Quest, `nevr_build::kIsDev` or such an option; on PC, such an option or preset, or `nevr_build::kIsDev` (the PC build defines it by the same rule). A release build carries none of it.

2. **A release build** is an artifact the release recipes build for a tag (`just release-quest-apk`, `release-quest-variant-apk` and `release-quest-combat-apk`, through their shared body `_release-quest-apk`) or that `build.yml` builds from a release tag, as `cmake/nevr_build_info.cmake` reads a release tag (an rc tag included). Every other build is a development build.

3. **Part of the product, allowed in every build:** the five kinds listed in Context. A comparison setting follows rule 6.

4. **A build that carries an option says so.** Its variant name (ADR 0040) names each measurement option it was built with, in its first log line.

5. **The release refuses it.** The release recipe refuses an artifact whose variant names a measurement option.

6. **Measuring changes nothing the game sees, except through a named setting.** Instrumentation calls the original and returns its result. A setting that changes behaviour for a comparison is named, off by default, read once at start, and logged either way with its consequence, in its own line or in the values it changes (for `diagnostics.clock_levels_override`, the render configuration line's `cpu_level` and `gpu_level`).

7. **Its log is bounded in a release build**: one install line per instrumented site, then summary lines per fixed window (`docs/standards/logging.md`, Rules 5 and 13). Per-call or per-request lines are allowed only where rule 1 allows the instrumentation itself, as ADR 0018's development-build request lines are.

## Finding a violation

Scope: `CMakeLists.txt` files, `CMakePresets.json`, the `justfile`, `tools/`, `src/`. The product kinds of rule 3 are not hits.

- **M1.** Measurement instrumentation (rule 1) that a release build compiles in and runs.
- **M2.** A release recipe that accepts an artifact whose variant names a measurement option.
- **M3.** Instrumentation that changes a value the game sees other than through a setting that follows rule 6.
- **M4.** A per-call measurement log line that a release build writes.

## Not claimed

That instrumentation costs nothing: a probe's own cost is part of what it measures, and its report says so.
