---
# atwd read contract
read: whole
read_via: cat docs/adr/0049-release-load-check.md
audience: all
areas: [load-check, release-packaging]
summary: Load check rules D3, D4 and D7 are built in tools/internal/loadcheck; the command and its release gates are not.
---

# ADR 0049: before a release is signed or a manifest is published, every library and script the game will load resolves in what a player has

Status: accepted; rules D3, D4 and D7 are built in tools/internal/loadcheck (D3's literal is in src/quest/combat/script_redirect_literal.h; D7's runtime literal is in src/quest/shim/runtime_literal.h). Not built: tools/cmd/load-check, rules D1, D2, D5 and D6, and the release and cargo-publish calls (backlog B006 item 26). The cargo-publish gap (`tools/cmd/cargo-publish` runs no script gate) has no issue yet.

Two builds carried a load target the player could not resolve: PC 6.18.1 (through its CDN manifest) and a Quest hook-profile build of v6.17.0. The released v6.17.0 Quest APK registers nothing and is not affected.

PC 6.18.1: CDN manifest `v2/manifest.json.zst` (sha256 `16cac0305c4c…ab45a`) has label `combat_content` (188 entries, 6 records of 0 bytes, all `windows-x86_64`) with four CScriptResourceWin10 records (type `0x991421b41de58370`): `0x4b65d1b0088d2682`, `0x4e8af51fe7d6af8c`, `0x94ba7ca09dcf7b0b`, `0x94ba7ca39fc97e1a`. The label has no `scripts` list; a stock `bin/win10/scripts` holds 567 files and none of the four (2 of 2 copies). The game builds `/scripts/%016llx.dll` from the resource name and calls `LoadLibraryW` (echovr.exe `CScriptResource::Load` 0x1412ebb50). The player saw 'Failed to load multiplayer' (incident record, not checked here). The run-time gate `nevr_cdn::GateScripts` (`src/cdn/cdn_script_gate.cpp`, ADR 0045 decision 4) is in v6.19.0, not 6.18.1, and at run time it turns combat off, it does not deliver it. `tools/cmd/cargo-publish` runs no script gate; `tools/internal/scriptgate` runs only in `cargo-pack`, `cargo-merge` and `content-pack-build`, which a publish does not require.

Quest: the runtime (at v6.17.0 the combat plugin) registers nine stock script hashes (`src/quest/combat/script_redirect_list.h` `kHashes`) and requires `lib<hash16><tail>.so` beside its own library, all nine or none (`RegisterIn`, `src/quest/plugin/script_redirect.cpp`); one missing name logs `script_redirect op=register result=missing_library` and nothing is redirected. The tail is a property of the build: `_q15t.so` at v6.17.0, `_nevr.so` on main. Measured: the released v6.17.0 APK registers nothing and needs no redirect library; a hook-profile build of v6.17.0 registers nine and carries 0 of 9 `lib<h>_q15t.so`.

Moved: `docs/audits/2026-11-26-quest-apk-redirect-libraries.md`.

No existing check covers this: `quest-repack-libs verify-signed` checks that what was staged is in the signed APK, not that the build needs it; `stage-libs` asks for all nine redirect libraries only when one is present (`tools/internal/questrepack/scriptlibs.go`); `package_release.py seal` checks no dependency; `verify_pe_contract.py` runs in `just verify` only; RELEASING.md step 3 (Checks) and step 5 (signed manifest) have no recipe.

Decision: a load target the player cannot resolve refuses the set. tools/cmd/load-check (Go, ADR 0044; NOT YET BUILT) over pure package tools/internal/loadcheck takes a set (what one platform's player has when the set is live), derives every load target from the bytes of the set, resolves each against the set, and exits 0 only when all resolve. Otherwise exit 1 and one line per target: `UNRESOLVED <platform> <kind> <name> needed_by=<input>:<where> looked_in=<places>`, or `UNREADABLE <platform> <kind> <input>` when a target cannot be read from the bytes (D3, D7), then a count. No hand-typed name list: it would be a second home of a fact the build already holds.
The derivation rules D1-D7 (what the game will load, each read from bytes the build writes) and the resolution rules per target kind are in `docs/reference/load-check-rules.md`.

Inputs:
- PC: staged `nevr-runtime-vX.Y.Z-windows.zip` (RELEASING.md step 1).
- Quest: each APK the release lists (`quest-apk`, `quest-apk-arena`), staged, before signing.
- Both: the CDN cargo manifest `cargo-publish` is about to upload and its blobs; the unsigned release manifest (RELEASING.md step 5); stock game data per platform from the release's `game-data` entry (`android-arm64`; `windows-x86_64` once the signer publishes it, `docs/reference/verifying-a-release.md` step 8), checked against a pin like `tools/quest_stock_data.pin`.
- PC: names under `bin/win10/scripts` of the stock install of the pinned build, pinned as a sorted list with its sha256 (tools/pc_stock_scripts.pin, new, NOT YET BUILT).
A pinned input that does not match its pin stops the check with exit 2 before any verdict.

### 3. Derivation: what the game will load

| Rule | Target | Derived from | Source of the rule |
| --- | --- | --- | --- |
| D1 | `scripts\<name16>.dll` (PC), `lib<name16>.so` (Quest) | every script record in a label of the cargo manifest (entries and records of 0 bytes), type `0x991421b41de58370` on PC and `0x4fa8daee4329a4fc` on Quest, and every non-zero script of a CScriptCR row (table `0xd99f6bbd8009c92c`, row 720 bytes, script at +32) | `CScriptResource::Load` 0x1412ebb50 and `LoadPackage` 0x29cf8d0 (revault). D1 is `scriptgate.Check` (`tools/internal/scriptgate`), which already reads both places; it gains the Quest type and stays the one home of the rule |
| D2 | the same, for the script records of every package a content pack or a pack inside the APK serves | the pack's own manifest, read with `tools/internal/radpack` | ADR 0028 |
| D3 | `lib<hash16><tail>.so` in the directory of the image that registers, for each of the hashes it registers | a NUL-bounded literal the registering image carries, `NEVR-SCRIPT-REDIRECT <tail> <hash16>,...`, generated at build time from `kHashes` and `RedirectName`'s tail (new, Plan step 1; the repack's copy, `combatRedirectHashes` and `redirectSuffix` in `tools/internal/questrepack/consts.go`, checked by `tools/tests/test_combat_script_redirect.py`, is then read from the same literal and deleted, so the list has one home), the way the `NEVR-BUILD` literal carries the version; whether the registration runs is the variant stamp in `libnevr_build_variant.so` (`RunsFoldedCombat`, `src/quest/sentinel/build_variant.h`). A build without the literal (every release so far) cannot be read this way: the nine hashes also occur one by one elsewhere in the sentinel, so a table search needs the hashes it looks for. So the check refuses an APK whose stamp runs combat and whose registering image carries no literal (`UNREADABLE android-arm64 redirect`); every release so far that runs combat is refused this way until it is rebuilt with the literal. The v6.17.0 facts above were found by searching for the known nine and the tail `_q15t.so`; the unit fixtures that use them are written in the literal's form and labelled as made by hand from that measurement | `RegisterIn`, `src/quest/plugin/script_redirect.cpp` |
| D4 | each `DT_NEEDED` of every `lib/arm64-v8a/*.so` in the APK, closed over the libraries it finds | the ELF dynamic section; only entries that are ELF files are walked: a `.so` entry that is data (`libnevr_build_variant.so`, empty in the released v6.17.0 APK; `libnevr_plugin_manifest.so`) is read by D3 and D7 and is never a `DT_NEEDED` source, and a `DT_NEEDED` name that resolves to a data entry is unresolved | the Android linker |
| D5 | each import, delay-load import and forwarder of every PE in the Windows zip, closed over the zip | the PE directories | `VerifyPluginTree`, ADR 0010 section 1, as the rule; one walker shared with it is not possible (C++ under Wine against Go), so the Go walker is tested against the same fixtures |
| D6 | PC: `nevr-runtime.dll` for the host, the plugins `config.yaml` names | the zip's members | ADR 0008, ADR 0012 |
| D7 | Quest: each plugin `libnevr_plugin_manifest.so` names (`src/quest/plugin/plugin_platform.cpp` loads them from the native library directory), and the runtime library the shim loads (`src/quest/shim/runtime_load.cpp`, compiled into the sentinel), named by a `NEVR-RUNTIME-LIBRARY <name>` literal in the sentinel (new, as D3's) | the plugin manifest's bytes and the sentinel's literal. Whether the sentinel carries the shim is read from its dynamic symbols: the shim maps the runtime with `android_dlopen_ext`, and a sentinel that imports it must carry the literal or the APK is `UNREADABLE android-arm64 runtime` (ran `readelf --dyn-syms` on three sentinels: the v6.17.0 released and hook-profile ones import it 0 times, the v6.18.1 released one once; that no pre-shim sentinel imports it is 2 of 2 measured). Every release from v6.18.0 on is refused this way until it is rebuilt with the literal | the same rule as D6, for the other platform |

Not derived: string targets of `dlopen`/`LoadLibrary` in our own code (a string in a binary is not proof it is loaded). Our real fixed-name loads are system libraries, `RTLD_NOLOAD` probes, the D7 loads, and `libopenxr_loader.so` in `src/quest/diag/hwdump_android.cpp` (tolerates absence; not a load target), so D4 to D7 are the closure. Asset references inside resource bytes (an archive's dependent archives and their (type, name) list) are stage 2: neither incident is one, and the walk lives in `package main` code (`tools/cmd/levelpack/set.go`) that must move into `tools/internal` first.

Moved: `docs/reference/load-check-rules.md`.

A cargo manifest is checked against each platform's set it serves and against the oldest runtime a channel still offers: a manifest is live for every client and the 6.18.1 client had no gate.

Where it runs:
- Release, before signing (RELEASING.md step 3, Checks): `just load-check-release <staging dir>` over the staged Windows zip, each staged Quest APK, the live cargo manifest and the pinned stock data. A refusal stops the release before anything is signed or public. Step 3 has no recipe yet; this is its first.
- Cargo publish, before upload: `cargo-publish` calls `loadcheck` in its planning phase (already refuses before any upload; no network for a dry run) over the manifest it is about to put live and the APKs and stock data of every release a channel offers. No flag turns it off.
- Signer, before the manifest is published: the `sign-manifest` workflow runs the same command on the release manifest's artifacts before signing: a change in `release-signer`, outside this repository.

Unit tests run on fact fixtures, not the 200 MB APKs (an APK's entry list, its ELFs' `DT_NEEDED` lists, the registering library's table bytes, a zip's member list with each PE's import list, the cargo manifest (44,576 bytes as JSON)); the aim for each test is under a millisecond of work (not measured: nothing is built), and the package is held to the 30 s ceiling (`tools/test_shelf.json`). The full command reads every ELF and PE of the set and no game data beyond the manifests; no headset, no game run. Its time on a real release is not measured.

Tests, failing first (package tools/internal/loadcheck; D3, D4 and D7 have built tests, named where a D7 name below differs from what was built; the rest are NOT YET BUILT):
- `TestPC6181CombatContentRefused`: manifest `16cac030` as fixture, the pinned 567 stock names -> 4 `UNRESOLVED windows-x86_64 script` lines, the four names above, `needed_by=combat_content`.
- `TestPCScriptsListedResolve`: the same manifest with a `scripts` list for the four, each with a resolving `stock_source` -> exit 0.
- `TestQuestRedirectLibrariesMissingRefused`: hook-profile v6.17.0 APK facts, table and tail written as the literal (stamp `combat`, nine hashes, tail `_q15t.so`, no `_q15t.so` files) -> 9 `UNRESOLVED android-arm64 redirect lib<h>_q15t.so`.
- `TestQuestScriptRecordWithoutLibraryRefused`: a Quest label naming `0x94ba7ca39fc97e1a`, the 465-library APK's entries -> 1 `UNRESOLVED android-arm64 script lib94ba7ca39fc97e1a.so`.
- `TestV6170QuestPasses`: released v6.17.0 APK facts and its release manifest entry -> exit 0 (empty stamp, no table, every `DT_NEEDED` resolves).
- `TestTailIsReadFromTheLiteral`: two registering images with literals `_q15t.so` and `_nevr.so` -> expected names follow the literal, not a constant.
- `TestCombatStampWithoutLiteralRefused`: hook-profile v6.17.0 facts as measured (stamp `combat`, no literal) -> 1 `UNREADABLE android-arm64 redirect`.
- `TestQuestRuntimeAndPluginsResolve`: a shim literal naming a runtime library the APK lacks, and a plugin manifest naming an absent plugin -> one `UNRESOLVED` each. Built as TestRuntimeLibraryMissingRefused and TestManifestPluginMissingRefused.
- `TestShimWithoutLiteralRefused`: sentinel facts importing `android_dlopen_ext` with no `NEVR-RUNTIME-LIBRARY` literal (v6.18.1 released sentinel, as measured) -> 1 `UNREADABLE android-arm64 runtime`. Built as TestRuntimeShimWithoutLiteralRefused.
- `TestDataSoIsNotWalked`: released v6.17.0's empty `libnevr_build_variant.so` -> no `DT_NEEDED` read, no line.
- `TestPinnedInputMismatchStops`: stock list whose sha256 differs from the pin -> exit 2, no verdict.

Real-artifact acceptance: released `nevr-runtime-v6.17.0-quest.apk` (`25958945…`) passes (no registering table; every `DT_NEEDED` outside the APK is an Android system library: libaaudio libandroid libc libdl libEGL libGLESv3 liblog libm libOpenSLES libstdc++ libvulkan libz). Released `nevr-runtime-v6.18.1-quest.apk` (`a8327e07…`) is refused with 1 `UNREADABLE` runtime (its sentinel imports `android_dlopen_ext`, no literal).

Refuted if the released v6.17.0 APK refuses, or either incident's input passes: the derivation rule that misfires is wrong, and this record is revised before anything is built on it.

Build order: (1) the `NEVR-SCRIPT-REDIRECT` literal in the registering image, generated from `kHashes` and the tail; tools/internal/loadcheck with D1 (through `scriptgate`), D3, D4, D7 and the PC and Quest resolution and the eleven tests above, on fact fixtures extracted once from the named artifacts (`load-check facts <apk|zip>`, part of the tool). Red on the two incidents, green on v6.17.0.

(2) `cargo-publish` calls it; the planning test shows a publish of `16cac030` refused before any upload. (3) `just load-check-release`; RELEASING.md step 3's list ('only: signing, hashes, and the manifest entry') gains the load check; `tools/cmd/content-pack-build`, which imports `scriptgate` today, calls the same package.

(4) Later: D2, D5, D6, then asset references, after levelpack's archive walk moves to `tools/internal`.

Not known: whether every PC install of the pinned build has the same 567 scripts (2 of 2 copies on this host do).

Not known: what `release-signer` needs to call a Go tool (its code was not read).
