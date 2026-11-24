# ADR 0049: before a release is signed or a manifest is published, every library and script the game will load resolves in what a player has

Status: accepted. Nothing of it is built. The plan is the section "Plan" below. No issue tracks it yet, and the
cargo-publish gap below is not filed yet.

## Read for this record

| Path | Lines (`wc -l`) | Read |
| --- | --- | --- |
| `AGENTS.md` | 1374 | 1-EOF |
| `docs/standards/logging.md` | whole | 1-EOF |
| `RELEASING.md` | 506 | 1-EOF |
| `docs/reference/verifying-a-release.md` | 1538 | 1-520 and 1138-1538; 521-1137 (the Rust and C# listings of steps 1 to 8) by `grep` for `kind`, `contents`, `member` |
| `0004`, `0005`, `0007`, `0008`, `0010`, `0011`, `0012`, `0013`, `0018`, `0019`, `0021`, `0023`, `0024`, `0026`, `0028`, `0029`, `0032`, `0035`, `0036`, `0039`, `0040`, `0041`, `0042`, `0044`, `0045`, `0046`, `0047`, `0048` | each its own | each 1-EOF |
| `src/quest/plugin/script_redirect.cpp` | 486 | 1-120, 175-290 |
| `src/quest/combat/script_redirect_list.h` | 17 | 1-EOF |
| `tools/internal/scriptgate/scriptgate.go` | 251 | 1-40 |

The other ADRs were judged unrelated by title and not read. The `release-signer` repository has no clone on this host and
was not read; what this record says of it comes from `RELEASING.md` and `docs/reference/verifying-a-release.md`.

## Context

Two builds carried a load target the player could not resolve: the PC 6.18.1 release (through its CDN manifest), and a
Quest combat build (a hook-profile build of v6.17.0, measured below; that a released Quest APK did is not shown: the
released v6.17.0 APK registers nothing).

**PC, 6.18.1.** The CDN cargo manifest the incident record names as live for it (`v2/manifest.json.zst`, sha256
`16cac0305c4c…ab45a`; the incident record is a card outside this repository, not checked here) has a label
`combat_content` with 188 entries and 6 records of 0 bytes, all `windows-x86_64`. Four of them have the type
`0x991421b41de58370` (CScriptResourceWin10): `0x4b65d1b0088d2682`, `0x4e8af51fe7d6af8c`, `0x94ba7ca09dcf7b0b`,
`0x94ba7ca39fc97e1a`. The label has no `scripts` list. A stock PC install's `bin/win10/scripts` holds 567 files and none
of the four (ran `ls … | wc -l`: 567; `test -e <name>.dll` on each: `MISSING` four times, on a game copy; a second copy's
list is equal, line for line). The game builds `/scripts/%016llx.dll` from the resource's name and calls `LoadLibraryW`
(echovr.exe `CScriptResource::Load`, 0x1412ebb50, read in revault by a research seat; not re-read here). The incident record says the load failed
and the player saw "Failed to load multiplayer" (not checked here: no client log of that run was read). The runtime's script gate (`nevr_cdn::GateScripts`,
`src/cdn/cdn_script_gate.cpp`, ADR 0045 decision 4) would have turned the label off; it is in v6.19.0 and not in 6.18.1
(`git tag --contains` on the commit that added it: v6.19.0 and v6.19.0-rc.1, run by a research seat). A gate at run time turns combat off; it does
not deliver combat. The manifest that broke it was published by `tools/cmd/cargo-publish`, which runs no script gate; the
gate (`tools/internal/scriptgate`) runs in `cargo-pack`, `cargo-merge` and `content-pack-build`, which a publish does not
require.

**Quest.** A combat build's APK lacked the script libraries its own code registers. The Quest runtime (or, at v6.17.0, the
combat plugin it has since replaced) registers nine stock script hashes with the script redirect (`src/quest/combat/script_redirect_list.h`,
`kHashes`) and requires `lib<hash16><tail>.so` beside its own library, all nine or none (`RegisterIn`,
`src/quest/plugin/script_redirect.cpp`); one missing name logs `script_redirect op=register result=missing_library` with the
names, and nothing is redirected. The tail is a property of the build, not a constant of the design: `_q15t.so` at v6.17.0
(`git show v6.17.0:src/quest/plugin/script_redirect.cpp`, `RedirectName`), `_nevr.so` on main. Measured on two APKs of
6.17.0's tree:

| APK | sha256 | variant stamp | holds the 9-hash table | `lib<h>_q15t.so` present | `lib<16hex>.so` |
| --- | --- | --- | --- | --- | --- |
| released `nevr-runtime-v6.17.0-quest.apk` | `25958945b8ab…a7d3db` | empty | no file (only the sentinel names the tail) | 0 of 9 | 572 |
| a hook-profile build of v6.17.0 (`r15_nevr-hook-profile-v6.17.0.apk`) | `aaa06d188992…7c9e41` | `combat` | `libq15t.so` at file offset 0x12fd0 | 0 of 9 | 465 |

(ran: `unzip -Z1` per APK; a byte search for the nine little-endian u64s in every non-script `.so`; `strings` of
`libnevr_build_variant.so`.) The released APK registers nothing, so it needs no redirect library; the hook-profile APK
registers nine and carries none. The released one also carries 107 script libraries that the 465-library one lacks, among
them `lib94ba7ca39fc97e1a.so`, the NEUTRON script of the PC case.

The Quest log of the incident (one run, 1249 lines, read whole by `grep` and a parse of every record) holds no
`script_redirect` record. INFERENCE, not shown by a failing load line: it is the other half of the same failure. Record 1175 is a request for
`0x94ba7ca39fc97e1a` of type `0x4fa8daee4329a4fc` (CScriptResourceAndroid), record 1176 is `script_load
lib94ba7ca39fc97e1a.so`, record 1177 moves the net game from `loading_global` to an unnamed state (-91), and 19 ms after it (38 ms
after record 1176) the game enters `error_display_page`. The game builds `lib%016llx.so` from the resource's name and loads it by bare name
from the app's native library directory (libr15 `CScriptResource::LoadPackage`, 0x29cf8d0; the format string is in one
binary of 1,041 searched, by a research seat; not re-read here). Which APK that run used is not established.

What checks there are: `quest-repack-libs verify-signed` checks that what was staged is in the signed APK, not that what
the build needs was staged; `stage-libs` asks for all nine redirect libraries only when one is present
(`tools/internal/questrepack/scriptlibs.go`, read by a research seat). `package_release.py seal` refuses a file outside its
list and checks no dependency. `verify_pe_contract.py` pins the host's exports and imports and runs in `just verify` only.
RELEASING.md step 3 ("Checks": signing, hashes and the manifest entry) and step 5 (the signed manifest) have no recipe.

## Decision

### 1. One tool, one rule: a load target the player cannot resolve refuses the set

The tool is tools/cmd/load-check (NOT YET BUILT; backlog B006 item 26, Build the release load check that ADR 0049 designs), a Go command under ADR 0044, over a pure package tools/internal/loadcheck (NOT YET BUILT; the same item). It takes a **set**: what one
platform's player will have when the set is live. It derives every load target from the bytes of the set, resolves each
against the set, and exits 0 only when every target resolves. Otherwise it exits 1 and prints one line per unresolved
target, `UNRESOLVED <platform> <kind> <name> needed_by=<input>:<where> looked_in=<places>`, or `UNREADABLE <platform> <kind> <input>` when a load target cannot be read from the bytes (D3, D7), then a count. Nothing it reads
is a list typed by hand: a name list in the tool would be the second home of a fact the build already holds.

### 2. Inputs

| Input | Platform | Where it comes from |
| --- | --- | --- |
| The Windows zip | PC | the staged `nevr-runtime-vX.Y.Z-windows.zip` (RELEASING.md step 1) |
| The Quest APK (each one the release lists: `quest-apk`, `quest-apk-arena`) | Quest | the staged APK, before it is signed |
| The CDN cargo manifest and its blobs | both | the file `cargo-publish` is about to upload, and the blobs it names |
| The release manifest | both | the unsigned manifest the signer is about to sign (RELEASING.md step 5) |
| Stock game data, per platform | both | the data the release's `game-data` entry names (`android-arm64`; `windows-x86_64` once the signer publishes it, `docs/reference/verifying-a-release.md`, step 8), checked against a pin like `tools/quest_stock_data.pin` |
| The stock PC script folder's names | PC | the names under `bin/win10/scripts` of the stock install of the pinned build, pinned as a sorted list with its sha256 (tools/pc_stock_scripts.pin, new; NOT YET BUILT; backlog B006 item 26, Build the release load check that ADR 0049 designs) |

A pinned input that does not match its pin stops the check with exit 2 before any verdict: a verdict over the wrong
stock data is not a verdict.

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

A string target of `dlopen` or `LoadLibrary` in our own code is not derived from bytes: a string in a binary is not proof
it is loaded. Our own real loads of fixed names are system libraries, `RTLD_NOLOAD` probes, the D7 loads, and
`libopenxr_loader.so` in a diagnostic that tolerates its absence (`src/quest/diag/hwdump_android.cpp`), which is not a
load target (`git grep -nE '\bdlopen\s*\(|android_dlopen_ext\s*\('` of `src/quest`, non-test, by a research seat and the
review), so D4 to D7 are the closure, each read from a byte the build writes, never from a list typed here. Asset references inside resource bytes (an archive's dependent
archives and their (type, name) list) are stage 2 (Plan step 6): neither incident is one, and the walk exists only in
`package main` code (`tools/cmd/levelpack/set.go`) that must move into `tools/internal` first.

### 4. Resolution: in what the player has

| Target | Resolves when |
| --- | --- |
| PC script | the name is in the pinned stock folder list (the one definition of a stock script for this check: the game loads a file, not a manifest record, and the runtime gate asks the same question of the files on disk; `scriptgate.LoadStock`'s stock-manifest set is replaced by it for resolution, and the plan measures whether the two sets are equal), or the label's own `scripts` list names it and its `stock_source` resolves (ADR 0045 decision 4; the registrar's rules, `src/cdn/cdn_scripts.h`), or a content pack the release ships serves it |
| Quest script | `lib/arm64-v8a/lib<name16>.so` is an entry of the APK the release lists for that player. Every APK a release lists is checked on its own: a player installs one |
| Redirect library | `lib<hash16><tail>.so` is an entry of the same APK, and so is its stock twin `lib<hash16>.so` (the repack's own rule, `StageLibs` in `tools/internal/questrepack/scriptlibs.go`: a redirected library needs the store library it redirects) |
| ELF `DT_NEEDED` | an entry of the APK, or a name of the NDK's system library list for the game's API level (the NDK's own `stable APIs` list, pinned as `tools/game_ndk.pin` pins the NDK) |
| PE import | a member of the zip, an API set, or a system DLL of the Windows versions the game runs on (a pinned list; HYPOTHESIS: the System32 names of Windows 10 1809, the oldest the game is documented on, not checked) |

A cargo manifest is checked against each platform's set it serves, and against the *oldest* runtime a channel still
offers: a manifest is live for every client, and the 6.18.1 client had no gate.

### 5. Where it runs, and what it stops

- **Release, before signing** (RELEASING.md step 3, "Checks"): `just load-check-release <staging dir>` over the staged
  Windows zip, each staged Quest APK, the live cargo manifest and the pinned stock data. A refusal stops the release
  before anything is signed or public. Step 3 has no recipe yet; this is its first.
- **Cargo publish, before upload**: `cargo-publish` calls `loadcheck` in its planning phase, which already refuses before
  any upload and needs no network for a dry run, over the manifest it is about to put live and the APKs and stock data of
  every release a channel offers. A publish cannot skip it; there is no flag that turns it off.
- **Signer, before the manifest is published**: the signer's `sign-manifest` workflow runs the same command on the release
  manifest's artifacts before it signs. That is a change in `release-signer`, outside this repository (Plan step 5).

### 6. Runtime

The unit tests of `loadcheck` run on fixtures of facts, not on the 200 MB APKs: an APK's entry list, its ELFs' `DT_NEEDED`
lists and the bytes of the registering library's table, a zip's member list and each PE's import list, and the cargo
manifest (44,576 bytes as JSON). The aim for each test is under a millisecond of work (not measured: nothing is built) and the package is held to the 30 s ceiling
(`tools/test_shelf.json`). The full command over real inputs reads every ELF and PE of the set and no game data beyond the
manifests; it needs no headset and no game run. Its time on a real release is not measured.

## Tests, failing first

| Test (package tools/internal/loadcheck; NOT YET BUILT; backlog B006 item 26, Build the release load check that ADR 0049 designs) | Input | Must show |
| --- | --- | --- |
| `TestPC6181CombatContentRefused` | manifest `16cac030` as fixture, the pinned 567 stock names | 4 `UNRESOLVED windows-x86_64 script` lines, the four names above, `needed_by=combat_content` |
| `TestPCScriptsListedResolve` | the same manifest with a `scripts` list for the four, each with a resolving `stock_source` | exit 0 |
| `TestQuestRedirectLibrariesMissingRefused` | the hook-profile v6.17.0 APK's facts, with its table and tail written as the literal (stamp `combat`, nine hashes, tail `_q15t.so`, no `_q15t.so` files) | 9 `UNRESOLVED android-arm64 redirect lib<h>_q15t.so` lines |
| `TestQuestScriptRecordWithoutLibraryRefused` | a Quest label naming `0x94ba7ca39fc97e1a`, the 465-library APK's entries | 1 `UNRESOLVED android-arm64 script lib94ba7ca39fc97e1a.so` |
| `TestV6170QuestPasses` | the released v6.17.0 APK's facts and its release manifest entry | exit 0: no registration (empty stamp, no table), every `DT_NEEDED` resolves |
| `TestTailIsReadFromTheLiteral` | two registering images whose literals carry `_q15t.so` and `_nevr.so` | the expected names follow the literal, not a constant |
| `TestCombatStampWithoutLiteralRefused` | the hook-profile v6.17.0 APK's facts as measured (stamp `combat`, no literal) | 1 `UNREADABLE android-arm64 redirect` line |
| `TestQuestRuntimeAndPluginsResolve` | an APK whose shim literal names a runtime library it does not carry, and one whose plugin manifest names an absent plugin | one `UNRESOLVED` line each |
| `TestShimWithoutLiteralRefused` | a sentinel's facts that import `android_dlopen_ext` and carry no `NEVR-RUNTIME-LIBRARY` literal (the v6.18.1 released sentinel, as measured) | 1 `UNREADABLE android-arm64 runtime` line |
| `TestDataSoIsNotWalked` | the released v6.17.0 APK's empty `libnevr_build_variant.so` | no `DT_NEEDED` read from it, no line |
| `TestPinnedInputMismatchStops` | stock list whose sha256 differs from the pin | exit 2, no verdict |

Each is run once with the line it covers mutated (AGENTS.md, "A mutant for every changed line of behaviour").

## Prediction

| Input | Expected verdict | Basis |
| --- | --- | --- |
| cargo manifest `16cac030` against PC stock (567 names) | refuse, 4 scripts | measured above |
| cargo manifest `16cac030` against the 6.17.0 Quest APK | pass for `combat_content` (no Android record in it); `lobby_posters`' 5 Android records: not checked | `combat_content` is all `windows-x86_64` (ran a count by platform) |
| `r15_nevr-hook-profile-v6.17.0.apk` (`aaa06d18…`), its real bytes | refuse, 1 `UNREADABLE` redirect (no literal under a `combat` stamp) | measured above: stamp `combat`, no file carries the literal (it is new) |
| the same APK's facts in the literal's form | refuse, 9 redirect libraries | measured above |
| released `nevr-runtime-v6.17.0-quest.apk` (`25958945…`) | pass | no registering table, all `DT_NEEDED` outside the APK are Android system libraries (ran `readelf -d` on every `.so`: `libaaudio libandroid libc libdl libEGL libGLESv3 liblog libm libOpenSLES libstdc++ libvulkan libz`) |
| released `nevr-runtime-v6.18.1-quest.apk` (`a8327e07…`), its real bytes | refuse, 1 `UNREADABLE` runtime (the sentinel imports `android_dlopen_ext`, no literal) | measured above |
| released v6.17.0 Windows zip | pass (HYPOTHESIS: its PEs import only system DLLs, measured by a research seat on a 6.18.0-dev build, not on v6.17.0) | not checked |
| a v6.19.0 variant APK built by a research seat (its stamp is the deleted plugin's name; 0 `_nevr.so`; not read here) | refuse, 9 redirect libraries | not checked |
| cargo manifest `645431ff` (the one after the fix) | not predicted: not read | not checked |

Refuted if: the released v6.17.0 APK refuses, or either incident's input passes. Then the derivation rule that misfires
is wrong, and the record is revised before anything is built on it.

## Plan

1. The `NEVR-SCRIPT-REDIRECT` literal in the registering image, generated from `kHashes` and the tail. tools/internal/loadcheck (NOT YET BUILT; backlog B006 item 26, Build the release load check that ADR 0049 designs) with D1 (through `scriptgate`), D3, D4, D7 and the PC and Quest resolution, and the eleven tests above, on fact fixtures
   extracted once from the named artifacts (the extractor is part of the tool: `load-check facts <apk|zip>`). Red on the
   two incidents, green on v6.17.0.
2. tools/pc_stock_scripts.pin (NOT YET BUILT; backlog B006 item 26, Build the release load check that ADR 0049 designs) from a stock install, by the seat that holds a copy, with the pinned build.
3. `cargo-publish` calls it; the planning test shows a publish of `16cac030` refused before any upload.
4. `just load-check-release`, and RELEASING.md step 3's list ("only: signing, hashes, and the manifest entry") gains the load check. `tools/cmd/content-pack-build`, which imports `scriptgate` today, calls the same package.
5. The signer's `sign-manifest` runs it (a change in `release-signer`, filed there).
6. D2, D5, D6, then asset references, after levelpack's archive walk moves to `tools/internal`.

## What is not known

- Whether every PC install of the pinned build has the same 567 scripts (2 of 2 copies on this host do).
- Which APK produced the Quest log. It holds no `script_redirect` record, and 35 `hook_profile` records, so it is a
  hook-profile build.
- Whether the Quest executable directory adds anything to the bare name (a research seat's HYPOTHESIS: it is `/`, which the
  normaliser strips).
- What `release-signer` needs to call a Go tool; its code was not read.
