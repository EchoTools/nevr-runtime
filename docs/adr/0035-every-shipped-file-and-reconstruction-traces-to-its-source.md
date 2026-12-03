---
# atwd read contract
read: whole
read_via: cat docs/adr/0035-every-shipped-file-and-reconstruction-traces-to-its-source.md
audience: all
areas: [release-packaging, quest-libr15-patch]
summary: Shipped files are to get a source class in a tracked manifest (#2011), reconstructions an index row; neither is built.
---

# ADR 0035: every file we ship and every reconstruction we make traces to its source

Status: accepted; partly built. Built: rule 4 for the reference base (`tools/quest_release_base.py` `prepare` refuses any base whose sha256 is not `REFERENCE_APK_SHA256`). Not built: rules 1 to 3 (no class manifest, no release refusal of an unclassed file, no reconstruction index; #2011), and rule 5 has two departures in the tree; each is a row under "Debt rows". Applies to every artifact a release or dev build ships (Quest APK, Windows zip) and every reconstruction in the tree (a hook, a build-time row, a replaced function). Amends ADR 0021: its mechanism for rows kept outside the repository is forbidden by rule 5 and is debt row 3 until #1737 removes it.

## Context

The release Quest APK is repacked from the pinned reference APK (`tools/quest_release_base.py` refuses any input whose sha256 is not `REFERENCE_APK_SHA256`). The base contributes about a hundred script libraries, `libassetpatch.so`, the reference runtime's `libvrapi.so` and `assets/afk_default_on.txt`. The script libraries reach players byte for byte as another build made them; the others pass through a recipe here first.

The sources for these files are outside this repo: EchoFrame (heisthecat31/EchoFrame, MIT) for the VrApi-on-OpenXR runtime; Ducky's reference combat build, whose source repository is not public, for the modules built into the same `libvrapi.so` and for the script library sources `just build-quest-combat-libs` reads through `NEVR_COMBAT_LIBSRC`. The asset patch loader's source repository is not one this repo names. Nothing here rebuilds those files and compares hashes.

Reconstructions: the sentinel pins addresses in `src/quest/sentinel/pinned_targets.h`; the combat plugin's modules pin every word they were derived from (`kWords` in `src/quest/combat/meshstep_targets.h`). `tools/quest_apk_patch_map.tsv` maps each community-patch change to the code of ours that replaces it (#1187), checked by `tools/quest_apk_patch_map.py`. No single index ties every pinned address to its function, the origin of the change, the people to credit and the test that pins it. ADR 0021 section 11 carries a mechanism for patch rows kept outside the repository.

Prior art: Reproducible Builds (a build is reproducible if, given the same source, build environment and build instructions, any party can recreate bit-by-bit identical copies of all specified artifacts; reproducible-builds.org/docs/definition/); SLSA build provenance (what was built from which inputs and how the build ran; slsa.dev/spec/draft/build-provenance).

## Decision

1. **Every file in a shipped artifact is in exactly one class**, recorded in a tracked manifest beside the recipe that builds the artifact:
   1. a game file, by its sha256 in the store input;
   2. built from this tree;
   3. built or transformed by a recipe in this repo from game files, this tree and outside sources, each source pinned by repository and commit and published under a licence that lets this repo build from it, where a second machine running the recipe gets the same output;
   4. carried from an outside file the tree pins by sha256 but whose sources are not all published and pinned (class 3), byte for byte or through a recipe here: unaudited, with the open issue that moves it into one of the first three.

2. **The release recipe refuses a file in no class.** Class 4 shrinks to empty under its issues, and the release then refuses class 4 as well.

3. **Every reconstruction has a row in one tracked index**: the binary, its build ID, the function and its RVA; the bytes or hash it was derived from; its origin (our RE, or another project's file and line at a commit); the people credited; the source file in this repo and the test that pins it. A tools test checks the index against the pinned addresses in the source in both directions: every pinned address has a row, and every row's address is pinned in the source (stronger than the patch map's check today).

   Use ADR 0039 decision 5 to determine the source file's subsystem. ADR 0050 section 10 specifies the combat paths and the equivalence evidence required for a proven body.

4. **Outside inputs whose bytes reach a shipped file are environment variables or recipe parameters** (AGENTS.md). The tree pins each by commit or sha256 and the recipe refuses any other, as `tools/quest_release_base.py` refuses any base but `REFERENCE_APK_SHA256`; the manifest records the pin each build used.

5. **No patch row and no shipped library is built from an input the tree does not pin**: a file kept outside the repository with no commit or sha256 here (an extra-rows file, a build directory an environment variable names). ADR 0021's mechanism for rows outside the repository is not allowed by this rule; it is still in the tree (debt row 3) and goes under #1737.

6. **Credit follows the work.** A port or reconstruction commit credits each person whose work it draws on: a `Co-Authored-By` trailer (`<id>+<login>@users.noreply.github.com`) for a person with a GitHub account, and their name in the commit body and the README thanks for one without (AGENTS.md).

## Finding a violation

Scope: `justfile` recipes, `tools/`, `src/quest`, `src/runtime`, `config/`, and the git log of `main`. Out of scope: tests and `docs/audits/`.

- **P1.** A file a recipe puts into a shipped artifact with no class of rule 1 (e.g. an entry copied from a base APK the tree does not pin by sha256).
- **P2.** A pinned address or instruction word in `src/quest` or `src/runtime` whose site cites no origin (no function name, no disassembly address, no source project). A search for address-sized constants lists the sites; reading them tells cited from uncited.
- **P3.** A manifest row whose evidence does not fit its class: a class 3 file without its recipe and its sources' repository, commit and licence, or a class 4 file without its sha256 pin and open issue. A file taken byte for byte from another build, with only a matching hash, is class 4.
- **P4.** A patch row of a game library, or a library a release artifact carries, built from an input the tree does not pin (rule 5). Search terms: `extra_rows`, `extra-rows`, `never committed`, `private build`, `NEVR_COMBAT_LIBSRC`.
- **P5.** From this ADR on, a commit on `main` that draws on another person's work without the credit of rule 6. Past commits are not rewritten; the remedy is a later commit that carries the credit and a credits entry.

## Consequences

- Every file the reference base contributes is class 4 today: the reference APK is pinned (`REFERENCE_APK_SHA256`) and none of its files has every source published and pinned here (`libvrapi.so` carries Ducky's modules, whose source is not public). The manifest (#2011) lists each with its issue; the base stays in releases only while those issues are open. For `libvrapi.so`, the pin relation `verify-signed` checks holds the shipped file in place; a hash of the shipped file cannot, because its checksum lists change with every libr15 this repo patches.
- `libr15.so` becomes class 3 when #1737 has ported the reference build's byte patches: the store file through this repo's patcher.
- If #1737 brings the VrApi-on-OpenXR layer into scope (its section H15 keeps OpenXR runtime work out of scope), the layer becomes class 2: reconstructed here with EchoFrame and Ducky's reference combat build as cited references, not built from their sources.
- Reconstruction lists kept outside the repository are replaced by the index.

## Debt rows (ADR 0051 rule 5)

1. Debt: no shipped artifact has the tracked class manifest of rule 1, so no release recipe refuses a file in no class (rule 2); `git grep -n -E 'artifact class|provenance class|class manifest' -- justfile tools config cmake` finds none. KNOWN-WRONG #2011. Rule: rules 1 and 2. Why: the manifest is not built. Owner: #2011. Ends when: each release recipe reads its artifact's manifest and refuses a file in no class, with a test.
2. Debt: no reconstruction index exists (rule 3). The pinned addresses are cited at their sites (`src/quest/sentinel/pinned_targets.h`, `kWords` in `src/quest/combat/meshstep_targets.h`), and `tools/quest_apk_patch_map.tsv` covers only the community-patch changes. KNOWN-WRONG #2011. Rule: rule 3. Why: the index is not built. Owner: #2011. Ends when: the index exists and its tools test checks it against the pinned addresses in both directions.
3. Debt: ADR 0021's extra-rows mechanism is in the tree: the `extra_rows` parameter of `android-repack-apk` (`justfile`) and the cache variable `NEVR_LIBR15_EXTRA_ROWS` (`src/quest/CMakeLists.txt`, `src/quest/cmake/libr15_extra_rows.cmake`) build libr15 word-patch rows from a file the tree does not pin. Every release recipe passes `extra_rows` empty (`_release-quest-apk` in `justfile`). KNOWN-WRONG #1737. Rule: rule 5. Why: the mechanism goes with #1737's port of the reference build's byte patches, which is open. Owner: #1737. Ends when: the parameter and the cache variable are removed, or the rows file is pinned by sha256 in the tree and refused otherwise.
4. Debt: `build-quest-combat-libs` (`justfile`) builds the combat script libraries that `release-quest-combat-apk` ships through `libs` from the directory `NEVR_COMBAT_LIBSRC` names, with no commit or sha256 of that directory in the tree. Rule: rules 4 and 5. ADR 0054 debt row 6 is this departure's row (owner #2943), and says what ends it.

## Not claimed

That a reconstructed layer would match the shipped `libvrapi.so` byte for byte; it would be checked by its own tests and headset runs.
