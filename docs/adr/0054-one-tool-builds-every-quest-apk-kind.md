---
# atwd read contract
read: whole
read_via: cat docs/adr/0054-one-tool-builds-every-quest-apk-kind.md
audience: all
areas: [quest-build-variant, release-packaging]
summary: One tool, quest-apk, is accepted for every Quest APK kind; built are its compose and store subcommands and unused specs.
---

# ADR 0054: one tool builds every Quest APK kind from pinned inputs, with one spec per kind and no bypass

Status: accepted; partly built. Built: `tools/cmd/quest-apk` with two subcommands, `compose` (its inputs and output checked
against `cmake/pins.cmake` by `tools/internal/questpins`) and `store` (only its OBB checked, against
`tools/quest_stock_data.pin`, `tools/internal/questkind/store`). The kind specs for combat, observe, profiling, reference and release are in tools/internal/questapk/spec/ (decision 2), and no subcommand uses them yet. Accepted; not built: everything else here, tracked by
#2943, including the removal of `compose` (decision 1). Builds on ADR 0040 (variant words), ADR 0047 (arena is the default,
combat only by name), ADR 0053 (the signing passphrase) and ADR 0035 rule 4 (an outside input is pinned by sha256). ADR
0049's load check is the second check of decision 5 and is not built here. The PC zip is outside this ADR.

## Facts the decision rests on

- `android-repack-apk` (`justfile`) takes any APK as its first argument and checks only that it is a file
  (`[ -f "$apk" ]`); its kind is the fourteenth positional parameter, `variant`, followed by `runtime` and `default_on`.
  Four recipes call it with positional lists: `_quest-apk` (eleven empty strings after the shim and the work directory),
  `quest-autopilot-apk`, `_release-quest-apk` and `quest-store-build`; the `store` kind does the same (`RecipeArgs`, eleven
  empty strings), and AGENTS.md documents the observe build the same way.
- Only the reference kind checks its base: `tools/quest_release_base.py prepare` refuses any file whose sha256 is not
  `REFERENCE_APK_SHA256`. Every other release kind (`release-quest-apk`, `release-quest-arena-apk`, the variant and combat
  recipes) repacks the store APK it is given unchecked (`_release-quest-apk`: `base="{{ store_apk }}"`, `prepare` only for
  an empty variant).
- After the repack, `check-release` runs only for the reference kind and `check-arena` only for `arena`; a variant or
  `combat` APK gets neither, and `check-release` passes any APK other than the base itself that holds every entry of its
  base (`check_release`, `tools/quest_release_base.py`), so it cannot see a library the base never had (#2943).
- The `store` kind checks one input against a pin: the OBB, against `tools/quest_stock_data.pin` (`CheckInputs`,
  `tools/internal/questkind/store/store.go`, the pin home ADR 0042 decision 4 names). The store APK is checked to be a zip
  and recorded; it has no pin.
- The release build refuses an absent reference base itself, before `prepare` runs: `_release-quest-apk` (`justfile`)
  tests the file and prints `<label>: reference APK not found: '<path>' (set NEVR_QUEST_REFERENCE_APK to the reference
  build, #1994)`, which names the path and the variable, no pin and no sha256. That test comes after the recipe's
  `tools/release_preflight.py --tag` run and its tag checks, so it is the refusal of a clone that passes those, at the
  tag's commit, with `NEVR_QUEST_REFERENCE_APK` set to a path that holds no file. `prepare`'s own refusal of an absent
  base, a JSON line with `event` `reference_apk_missing`, tag `NEVR.QUEST.BASE` and the path only, is reached only when
  `tools/quest_release_base.py prepare` is run directly.
- The pins reader (`Verify`, `tools/internal/questpins/pins.go`) names the path, the pin, the expected sha256 and the
  file's sha256 on a mismatch, and the path, the pin, the expected sha256 and the open error for an absent file
  (`<path>: pin <name> expects sha256 <want>: <error>`). The `store` kind's refusal of an absent OBB names the OBB's path,
  the stock pin file and the sha256 it pins (`CheckInputs`, `tools/internal/questkind/store/store.go`).
- `compose` does not make the reference base. Its output's pin, `REFERENCE_CONSTRUCTION`
  (`e4bb91559ec447f2b29e0d0e87a9bec1ed6bff20074844893badb903efeea9fd`), is not the reference base's sha256
  (`6e37968da6c170231a05f19714fe19606715c375d7cce4a28680011187e4516c`), so the composition does not reproduce the base byte
  for byte. `REFERENCE_10_30_APK` and `LIBVRAPI_WAVE2` are read by no non-test code: only their lines in
  `cmake/pins.cmake` (each pin's comment and its `set` line) and `TestRepositoryPinsFileHoldsTheReferenceInputs`
  (`tools/internal/questpins/pins_test.go`) name them.

## Standards

- SLSA v1.0 build track (slsa.dev/spec/v1.0/requirements; the page marks v1.0 retired and names v1.2 as the current
  version): provenance
  "unambiguously identifies the output package by cryptographic digest", and at Build L3 "External parameters MUST be fully
  enumerated". [STANDARD: SLSA]
- Reproducible Builds definition (reproducible-builds.org/docs/definition/): "given the same source code, build environment
  and build instructions, any party can recreate bit-by-bit identical copies of all specified artifacts". Pinned inputs are
  the half of that definition a build host can enforce alone. [STANDARD: reproducible-builds.org]
- Android `apkanalyzer` (developer.android.com/tools/apkanalyzer): `files list` "Lists all files in the APK"; it is the
  model for the entry check of decision 5. The `bundletool` manual (developer.android.com/tools/bundletool) gives its
  commands an app bundle (`--bundle`) or an APK set (`--apks`), not a single APK. [STANDARD: Android SDK tool manuals]

## Decision

1. **One tool builds every installable Quest APK kind** from pinned inputs: `tools/cmd/quest-apk`, one subcommand per kind
   (release/arena, reference, combat, variant (the unlisted variant APK), observe, perf-probe, store, autopilot, dev). Every
   game or outside input is a path argument, checked against its pin in `cmake/pins.cmake`, the one home of the pins; an
   environment variable may supply a per-machine path to a recipe (AGENTS.md "Nothing that only one machine has", ADR 0042
   decision 1) but never decides what is built: the pin does. The sentinel and the loader are built from this tree (ADR
   0035 class 2) and the keystore is signing material (ADR 0053); none of them is a pinned input.
   The reference has exactly one pin, `REFERENCE_APK` = `6e37968da6c170231a05f19714fe19606715c375d7cce4a28680011187e4516c`,
   the final-1116 combat base, read from a read-only reference tree on the build host and never modified; it moves from
   `tools/quest_release_base.py` into `cmake/pins.cmake`. The `compose` subcommand and its output pin `REFERENCE_CONSTRUCTION`
   are removed, because the composition's sha256 is not the base's (Facts); its inputs' pins `WAVE2_BASE` and
   `RELEASE_DELTA_C32EC08C5D`, read by no other non-test code, go with it, and `REFERENCE_10_30_APK` and `LIBVRAPI_WAVE2`,
   read by no non-test code, are removed in the same change. Status: built only as the Status line says; the removal and
   every other kind accepted; not built (#2943). `cmake/pins.cmake` has no `REFERENCE_APK` line: the reference's sha256
   is `REFERENCE_APK_SHA256` in `tools/quest_release_base.py`, and the specs carry it under the pin's name
   (`combatBasePin`, `combatBaseSHA256`, `tools/internal/questapk/spec/combat.go`). Depends on ADR 0035 rule 4.
   [STANDARD: SLSA, external parameters
   enumerated]

2. **One spec per kind**, `tools/internal/questapk/spec/<kind>.go`: the base pin, the stamp word (ADR 0040 rule 1), the
   libraries it stages, the switch list, the entries the kind MUST hold and the entries it MUST NOT hold (for arena, ADR 0047
   decision 1's list). A kind with no spec does not exist. Status: accepted; partly built: the specs of five kinds,
   combat, observe, profiling, reference and release, are in `tools/internal/questapk/spec/` (`Spec`, `Check` and
   `CheckBase` in `spec.go`), and no code outside the package and its tests uses them; the specs of decision 1's other
   kinds, and their use by the tool, are not built (#2943). Depends on ADR 0040 and ADR 0047.

3. **The tool refuses before it writes any output** when an input is unpinned, an input does not match its pin, or a spec
   entry is absent, and the refusal names what is missing: the path given, the pin and the pin's sha256. Status: built for
   an input that does not match its pin and for an absent input, in the tool's two subcommands: the pins reader names the
   path, the pin and the expected sha256 for an absent file and adds the file's sha256 on a mismatch (`Verify`,
   `tools/internal/questpins/pins.go`), and the `store` kind names the OBB's path, the stock pin file and its sha256 for an
   absent OBB and both digests for a mismatch (`CheckInputs`, `tools/internal/questkind/store/store.go`).
   Not built (#2943): the refusal of an unpinned input (the `store` kind accepts its store APK unpinned, debt row 2) and of
   an absent spec entry (no subcommand checks a spec, decision 2). The tool has no reference kind yet, so a clone at the
   tag that passes the release recipe's preflight and tag checks, with no reference base at the path
   `NEVR_QUEST_REFERENCE_APK` names, is refused by the release recipe, naming the path and the variable but no pin and no
   sha256 (Facts).

4. **`android-repack-apk` refuses an unpinned source and takes its kind from the tool**, as one named argument the tool
   passes, not from a positional list of empty strings. Status: accepted; not built (#2943). Departs from ADR 0040
   decision 1's "takes the word as its last parameter" (debt row 4); the stamp is still written by the repack.

5. **The check runs on the signed APK after the repack**, for every kind: the signed APK's entry list (as `apkanalyzer files
   list` gives it) holds every MUST entry of the kind's spec and none of its MUST NOT entries, and its stamp is the spec's
   word. Signing is ADR 0053's. ADR 0049's load check is the second check on the same signed file, which ADR 0049's "before
   signing" reads as before the release manifest is signed; the change that builds this decision adds that reading to ADR
   0049. Status: accepted; not built (#2943) beyond today's
   `check-release` and `check-arena`. [STANDARD: apkanalyzer files list]

6. **The dev recipes become calls of the tool or are removed**: `_quest-apk` (`package-dev`), `quest-autopilot-apk`, the
   observe repack and `quest-store-build` call the tool's kind; none calls `android-repack-apk` directly. Status: accepted;
   not built (#2943).

7. **A departure from any decision here is a debt row** (ADR 0051 rule 5: the debt, the rule, why, the owner, what ends
   it) in the commit that departs. Status: in force.

**The four release recipe names are kept:** `release-quest-reference-apk`, `release-quest-arena-apk`,
`release-quest-variant-apk` and `release-quest-combat-apk` (`justfile`), because RELEASING.md names all four and the release
timer runs three of them by name (`REFERENCE_RECIPE` and the `arena_build` and `variant_build` steps,
`tools/quest_release_timer.py`). Each of the four recipes MUST call the one tool, `tools/cmd/quest-apk`, for its kind. The
tool's tests MUST assert that each of the four recipes exists in the `justfile` and calls the tool; that test belongs to the
tool's unit, not to this document. Status: accepted; not built (#2943): today each of the four calls `_release-quest-apk`
(`justfile`), not the tool, and no test of the tool names a recipe.

When decisions 1 and 5 are built, the sentences of ADR 0035 and ADR 0047 that name `tools/quest_release_base.py` and
`REFERENCE_APK_SHA256` as the pin's home, and `check-arena` as the arena check, are amended in that change.

## Departures from the standards

- **SLSA Build L3 isolation and authentic provenance: not met.** The Quest APK is built and signed on a build host with the
  persistent keystore (ADR 0053), not on an isolated build platform, and the tool's JSON record of each input's sha256 is
  unsigned provenance. Reason: Quest APKs are published outside GitHub (RELEASING.md, "The Quest APK"), so no CI platform
  holds the key.
- **Bit-for-bit reproduction across hosts: not claimed.** The inputs are pinned; no second host rebuilds the signed APK and
  compares. Reason: one keystore on one host.
- **`bundletool validate` is not used.** There is no app bundle: the artifact is a repack of a store APK. The tool reads the
  entry list with Go's `archive/zip` rather than calling `apkanalyzer`, which is not among the repack's required tools and
  would add an SDK dependency to a Go tool (ADR 0044).

## Debt rows (ADR 0051 rule 5)

1. Debt: the reference base is not in a clean clone; a release build there that passes the preflight and tag checks is
   refused by `_release-quest-apk` (`justfile`), which names the path and `NEVR_QUEST_REFERENCE_APK` but no pin and no
   sha256 (`prepare`'s `reference_apk_missing` line is reached only when `prepare` is run directly); once the reference
   kind uses the pins reader its refusal names the path, the pin, the pin's sha256 and the open error (Facts). Rule:
   decision 1 (every input checked against its pin) and decision 3. Why: the base is an outside build's output (ADR 0035
   class 4) and no reference kind exists in the tool. Owner: #2943. Ends when: the reference kind refuses an absent base
   naming the path, `REFERENCE_APK` and its sha256, and the base's contents are class 1 to 3 under ADR 0035.
2. Debt: every builder that repacks a store APK repacks it unpinned: `release-quest-apk`, `release-quest-arena-apk`,
   `release-quest-variant-apk`, `release-quest-combat-apk`, the `store` kind, `quest-autopilot-apk`, `_quest-apk` and
   `quest-store-build`. Rule: decision 1. Why: no store APK pin exists in `cmake/pins.cmake`, and the recipes take the path
   from `$NEVR_STORE_APK` (ADR 0042 decision 1) with no sha256 check. Owner: #2943. Ends when: each of them refuses a store
   APK whose sha256 is not its `cmake/pins.cmake` pin, with a test per builder.
3. Debt: the store build's OBB pin lives in `tools/quest_stock_data.pin` (ADR 0042 decision 4), a second pin home beside
   `cmake/pins.cmake`. Rule: decision 1 (one home). Why: ADR 0042 made that file the home of the stock data's pins (the
   OBB and every extracted file) before this ADR. Owner: #2943. Ends when: the OBB's pin is read from `cmake/pins.cmake` and
   ADR 0042 decision 4 is amended in that change, or this ADR is amended to name the stock-data file as the per-file pin
   list ADR 0042 keeps.
4. Debt: ADR 0040 decision 1 says `android-repack-apk` takes the variant word as its last parameter; the recipe has
   `runtime` and `default_on` after `variant`, and decision 4 here makes the word a named argument the tool passes. Rule:
   ADR 0040 decision 1 (Quest bullet). Why: the parameters after `variant` were added without amending ADR 0040, and decision
   4 is not built. Owner: #2943. Ends when: decision 4 is built and ADR 0040 decision 1 is amended in that change; that
   change departs from ADR 0040 in code and carries this row in its commit's `## Decisions` section.
5. Debt: the recipes, the `store` kind and the observe command in AGENTS.md call `android-repack-apk` with positional empty
   arguments. Rule: decisions 4 and 6. Why: decisions 2 to 6 are not built. Owner: #2943. Ends when: `git grep -nE 'just
   android-repack-apk .*""' -- justfile '*.sh' AGENTS.md` prints nothing (it prints the four recipe calls and the AGENTS.md
   observe command today) and `RecipeArgs` in `tools/internal/questkind/store/store.go` appends no empty argument.
6. Debt: the combat and variant kinds take outside inputs besides the store APK with no pin in the tree: the combat
   kind's `libs`, script libraries built from the directory `NEVR_COMBAT_LIBSRC` names (ADR 0035 P4) and checked only
   against their own `SHA256SUMS`, and both kinds' `pack` with `pack_meta`, a game-data pack that describes itself (ADR
   0029). Rule: decision 1. Why: no pin for either exists in `cmake/pins.cmake`, and decisions 1 and 2 are not built.
   Owner: #2943. Ends when: the combat and variant specs name each such input with its `cmake/pins.cmake` pin, and each
   kind refuses an unpinned one, with a test.

## Mistakes this prevents

- An installable build made on a base other than the pinned one, or stamped with a word whose libraries it lacks, reached a
  headset unrefused (#2943).

## Acceptance

- Every kind has a spec, and a test per kind refuses, each with the name and before any output exists: a wrong or absent
  base (class A); an absent MUST entry, such as a combat stamp without its libraries (class B); a present MUST NOT entry;
  and a stamp that does not match its kind (class D).
- The grep and the `RecipeArgs` condition of debt row 5 hold.
- `cmake/pins.cmake` holds `REFERENCE_APK` as the reference's only pin; `tools/quest_release_base.py` holds no second copy;
  `compose`, `REFERENCE_CONSTRUCTION`, `WAVE2_BASE`, `RELEASE_DELTA_C32EC08C5D`, `REFERENCE_10_30_APK` and `LIBVRAPI_WAVE2`
  are gone.
- Later, not built (#2943): a regression test per past incident, the past build as facts refused with the right name; and
  the owner's check on a headset that a combat build on the pinned base shows its effects, its weapons and its tacmods.
