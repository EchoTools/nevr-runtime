---
# atwd read contract
read: whole
read_via: cat docs/adr/0040-every-build-names-its-variant.md
audience: all
areas: [quest-build-variant, release-packaging, logging]
summary: Every build is proposed to name its kind and variant in its first log line and its crash reports.
---

# ADR 0040: every build names its kind and its variant in its first log line and its crash reports

Status: proposed. Applies to every PC and Quest artifact. Builds on N112 (build identity in logins and registrations) and #1997 (release redesign).

## Context

A tester's log or crash report must name the build that produced it, or a probe build's numbers and a release's are indistinguishable.

- **Identity literal.** `NEVR-BUILD <version> <commit40>` binds version to commit; the release signer and `tools/package_release.py` read it with a fixed pattern, so it carries no other field (the plugin-trust literal is separate).

- **Build kind has two meanings.** Quest: `nevr_build::kIsDev ? "dev" : "release"` (`src/quest/sentinel/entry.cpp`), `dev` for all but a CI build of a release tag. PC: `NEVR-PLUGIN-TRUST dev|release` (`src/runtime/ext/plugin_trust.cpp`) and `NEVR-HOST-BUILD dev|release` (`src/runtime/host/host_identity.cpp`) name the plugin-trust build (`NEVR_ALLOW_UNSIGNED_PLUGINS`, `src/runtime/CMakeLists.txt`). So a `just package-dev` build says `release` on PC and `dev` on Quest, with a `-dev` version on both. The PC build also defines `nevr_build::kIsDev` by the same rule (`cmake/nevr_build_info.cmake`), and the PC client's device-flow line follows it.

- **versionCode** derives from the version alone (`tools/quest_apk_version.py`): release slot 999, dev build slot N, so a dev build of X.Y.Z sits between the release before it and X.Y.Z. #1997: a dev build stamped with a release's code. A release's variant APKs (q15t, combat) take the release's own version, since they carry its loader.

- **versionName** stays the store's: it names the game, the versionCode names our packaging (`tools/quest_apk_version.py`).

Missing: one meaning of the build kind on both platforms, a variant name (q15t or combat APK, measurement build, ADR 0037), and a first log line and crash report carrying them on every platform.

## Decision

1. **Every artifact carries a build kind and a variant name.**
   - Build kind: `release` for a release build (ADR 0037 rule 2: the release recipes' artifacts for a tag, and `build.yml`'s from a release tag), `dev` otherwise. Both platforms use the rule `cmake/nevr_build_info.cmake` gives `nevr_build::kIsDev`: a version with no `-dev.` part, or a CI build of a release tag (rc included) the CI ref names, is a release, even when `git describe` gave a `-dev.` version. The plugin-trust word keeps its meaning (N147) and is not the build kind.

   - Variant name: one word per variant or option the recipe adds (`q15t`, `combat`, `perf-probe`, `observe`, `arena`; PC only `script-hook-calls`), set by the recipe that makes the artifact. On PC the measurement option's word is the variant, written in the runtime's first log line; a PC measurement build is configured only on the plugin-developer build (`mingw-measure` inherits `mingw-plugin-dev`), so release packaging's refusal of `NEVR-PLUGIN-TRUST dev` refuses it. A release's variant APKs share its loader, so the packaging step stamps their name, where the sentinel reads it, not the loader build.

   - Quest: `just android-repack-apk` takes the word as its last parameter; every repacking recipe passes it (`arena` for the default release APK, `release-quest-apk`, as ADR 0047 decision 1 decides; empty for the reference release APK, `release-quest-reference-apk`, and for a plain dev build), refuses a word that is not one of the Quest words (the five above, without `script-hook-calls`), and writes `lib/arm64-v8a/libnevr_build_variant.so` holding the word as its exact bytes. The sentinel reads it beside its own library before its first line (`src/quest/sentinel/build_variant.h`); a missing, unreadable or wrong stamp is no variant, and a second line says so.

2. **The first log line says it.** The sentinel's first line carries version, build kind and variant name, and so does every Quest crash report (`docs/reference/crash-report.md`). The PC runtime is outside this rule until it has a build-kind line (Not claimed).

3. **versionCode stays.** Every Quest APK is stamped through `tools/quest_apk_version.py`; no recipe types a versionCode, and a dev build never gets a release's version (#1997).

4. **Unchanged:** the identity literal's format and the APK's versionName.

## Finding a violation

Scope: the `justfile`, `tools/`, `src/quest/CMakeLists.txt`, `src/runtime/CMakeLists.txt` and the build-information sources.

- **B1.** A recipe or tool that stamps a versionCode by hand, or stamps a dev build (rule 1) with a release's version.
- **B2.** A Quest artifact whose first log line or crash report lacks the version, the build kind or the variant name.

## Not claimed

The PC side of rule 2. The PC runtime's first lines carry the version and the identity literal (`InitializeAfterGameImageGuard` in `src/runtime/lifecycle/initialize.cpp`) and no build kind; only a measurement build adds its variant line there (`nevr_build_variant::VariantLine`, `src/runtime/hook/script_hook_calls.h`, under `NEVR_MEASURE_SCRIPT_HOOKS`). The PC crash report carries no build line (#2231).
