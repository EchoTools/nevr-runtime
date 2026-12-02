---
# atwd read contract
read: whole
read_via: cat docs/adr/0021-quest-libr15-patched-at-build-time.md
audience: all
areas: [quest-libr15-patch]
summary: libr15.so is proposed to be patched once on the host at build time; at run time the sentinel would write only data.
---

# ADR 0021: libr15.so is patched at build time; no code page is written at run time

Status: proposed (#1132). Built and host-tested in the tree: patcher `quest_patch_libr15`, patch table, patched build ID, stub codec, `just android-repack-apk`, the sentinel's `Attach` and activation (`libr15_attach.cpp`), the credits slot, the plugin identity of section 12 and the extra-rows variant build of section 11. The source rule of test 6 is N151 in `AGENTS.md`. No headset run of the patched build has been made; the Prediction section is what the first runs must show.
Amended by ADR 0035 (the extra-rows mechanism is to be retired under #1737; see ADR 0035).

## Context
The sentinel (`libovrplatformloader.so`, our shim) changes libr15 in two ways GOT hooks cannot reach, and both write libr15 code at run time: inline hooks (lobby-full join, failure and success handlers, `CGTextureResource::Attach`, the splash-skip widget update, the irradiance image upload helper `0x19daf90`, #2091) overwrite the first 16 bytes of a function (`LDR x16,#8; BR x16; .quad detour`) between `mprotect(page, RW)` and `mprotect(page, RX)`; the credits page (`src/quest/sentinel/credits_text.cpp`) has two `ADRP`+`ADD` pairs rewritten the same way.

The menu version label (#747) is not a table row: it hooks `CCanvasUICS::SetText` through one GOT slot (`R_AARCH64_JUMP_SLOT` 0x36ff908, in `.got` inside `PT_GNU_RELRO`), like the other libr15 GOT hooks (`src/quest/social/menu_version_label.cpp`). A data page is written and no `PROT_EXEC` is involved, so the `execmod` rule does not meet it.

Quest 3 (NEVR 5.10.0, libr15 build ID `b243509c08ce677aeb95fa348016949b3fc45230`, #1127): the second `mprotect` is denied by policy, `avc: denied { execmod } ... path=".../libr15.so" scontext=u:r:untrusted_app_29:s0 tcontext=u:object_r:apk_data_file:s0 tclass=file permissive=0`. `execmod` is `PROT_EXEC` on a private file mapping that has been written. The page stays writable, not executable, and copy-on-written even if the original bytes are restored, and the first call into it faults (`SIGSEGV`) in every launch. Trampoline pages (anonymous memory, `mmap` then `mprotect(RX)`) are made without a denial in the same capture: `execmod` concerns written file-backed pages, not executable anonymous ones.

Quest 2 (Horizon v207, build 52242990035800150, NEVR 5.16.1) fails the same way: six launches each `fatal signal 11` about a second in, 14 `avc: denied { execmod }` lines for `libr15.so`. The denial is the current Horizon policy on both headsets, so every player on the current OS is affected. A design that writes a code page at run time depends on that policy; one that never writes one does not.

Mistakes this prevents: two addresses were wrong on a headset because each was a disassembly address with 0x100000 subtracted by hand (`kSetTextVaddr` #1125, `kWidgetUpdateVaddr` #1128); a refused hook shows up on a headset, not at build time.

## Decision
`libr15.so` is patched once, at build time, on the host, and the patched file is what the APK carries. At run time the sentinel writes only data. One path for every headset, no flag.

### 1. One table, one typed address per site
`src/quest/patch/libr15_patch_table.h` is the only place a patch site is written down. A row holds: `id` (`lobby_full.join`), the game function's name, the disassembly address (the only address typed by hand; the pinned vaddr is derived, `disasmVa - kDisasmBias`, `kDisasmBias = 0x100000`, so the subtraction that went wrong twice is code), the stock words at the site (3 for an inline hook; the ADRP and ADD words for a credits pair), the kind (`kInlineHook`, `kCreditsPair` or `kWordPatch`, section 11) and the handler's name. The sentinel's hook files keep their handlers, drop their per-file `kXxxVaddr` and prologue constants, and name a table row. There are seven rows.

### 2. The patcher: a host tool that reads the stock file and refuses on any doubt
`quest_patch_libr15 --stock <libr15.so> --out <file> --report <json> [--extra-rows <file>]` (a host CMake target, `cmake --build --preset quest-patcher --target nevr_quest_patch_libr15` in `justfile`; it includes the table header and `arm64_reloc.h`, so there is no second encoding of anything). It refuses unless the stock file's GNU build ID is `kLibR15StockBuildId` (the current `kLibR15BuildId`) and its sha-256 is the pinned one; and unless, for each row, the words at `vaddr` are the row's stock words (a wrong disassembly address or a typo is a build failure naming the row's `id`, not a refused hook on a headset). It writes the stubs, the slot area, the credits pairs and the new build ID, and accounts for every changed byte in the report. The output is a pure function of the stock file and the table.

It validates its own output as an ELF (PT_LOAD sorted and non-overlapping, `p_filesz <= p_memsz`, build-ID note intact, section table consistent) and refuses to write a file that fails.

### 3. The stub: three words, no write at run time
Each inline site's first 12 bytes become `adrp x16, <page of this site's slot>`; `ldr x16, [x16, #<slot offset in its page, scaled by 8>]`; `br x16`. For `lobby_full.join` (vaddr 0x1240ba8, slot 0): `0xd0012c90`, `0xf9432210`, `0xd61f0200`. `x16` (IP0) is already used by the 16-byte patch; AAPCS64 lets a call site treat it as clobbered. The stub is position independent, so a load bias changes nothing. The window shrinks from 16 to 12 bytes: no caller may branch to site+4..site+11. `arm64_reloc.h`'s `kRelocWindowBytes` (16 today) becomes a parameter, 3 words for these sites.

### 4. Slots: the tail of `.bss`, one 8-byte slot per row, filled at run time
libr15's writable `PT_LOAD` (vaddr 0x35f9eb0, `p_memsz` 0x1d8688 in the pinned file) ends at 0x37d2538, inside a page the linker already maps (it ends at 0x37d3000); nothing follows it. Other patches of this libr15 keep state words in the slack after the image end (0x37d2540, 0x37d2560, 0x37d2570), so the patcher leaves `kSlotAreaGap` (0x100) free and puts the slot area at `roundup(0x37d2538 + 0x100, 64) = 0x37d2640`. It raises that segment's `p_memsz` (and `.bss`'s `sh_size`) to end at `0x37d2640 + 8 * rows = 0x37d2678` (`p_memsz` 0x1d87c8; `p_filesz` and file offsets unchanged). The area is zero-initialised memory outside `GNU_RELRO` (ends 0x372c000), so a store to a slot needs no `mprotect`. Slot i is at `0x37d2640 + 8 * i`; a row's stub names its own slot; the credits pairs share one slot.

The patcher refuses an input whose own code reaches the slot area (`slot_area_referenced`, naming the site and address); on the pinned stock file and both accepted reference files it finds none. The scan is a guard for other inputs, not the proof that the known reference words are clear.

The known reference words (0x37d2540, 0x37d2560) stay clear because of `kSlotAreaGap`, independent of the scan; test `ReferenceLibr15sArePatchedWithTheirStateWordsClearOfTheSlots` checks them.

At run time, for each row, the sentinel computes `slot = base + row.slotVaddr` and checks before it stores anything: (a) the three words at the site are exactly the stub the table implies; (b) the live `ADRP` and `LDR` decode to the same slot address; (c) the slot lies inside the live writable `PT_LOAD`, at or after `p_vaddr + p_filesz` (bss). Any failure is a refusal naming the row and the check.

The six linker-defined end symbols in libr15's `.dynsym` are left unchanged: `__end__`, `__bss_end__`, `_bss_end__` and `_end` (0x37d2538, the old end of `.bss`), `_edata` and `__bss_start` (0x3761178). Nothing reads them: no relocation or undefined reference names one in the four libraries of the store APK, no literal `dlsym` argument names one, and no file under `src/` or `tools/` does (measurement: docs/audits/2026-10-libr15-end-symbols-unread.md). The patcher's report lists the six values unchanged, so a future reader is a visible change; test 5 pins the patched file's six values equal to the stock file's.

Moved: `docs/audits/2026-10-libr15-end-symbols-unread.md`.

### 5. Trampolines: from the table's stock words, in anonymous memory
The original prologue is no longer at the site, so the trampoline is built from the table's stock words, never from live bytes: `mmap(RW)` an anonymous page, write the relocated stock words (`BuildTrampoline`) and `LDR x16,#8; BR x16; .quad base+vaddr+12`, `mprotect(RX)`. An anonymous page has no file label and is never written after it becomes executable, so `execmod` does not apply. The trampoline's address is `*originalOut` of the row's `CallbackThunk`.

### 6. Pass-through by default; activation is one atomic store
`Attach(image)` is the sentinel's first libr15 step: it verifies the image (section 7), builds every row's trampoline and stores each address in its slot, so every patched function behaves as stock. A hook's install (`InstallInlineThunk`) is `__atomic_store_n(slot, detour, __ATOMIC_RELEASE)`: no `mprotect`, no page write. A refused or unwanted hook stays pass-through. If a trampoline cannot be made the slot stays null and the first call would fault, so the sentinel logs the `mmap`/`mprotect` errno and ends the process with `libr15_patch_trampoline_failed` through `EndWithExitCode` (ADR 0020): a loud exit is acceptable, a crash at the first call is not.

### 7. Identity: the patched file has its own build ID, and the sentinel refuses anything else
The patcher replaces the 20-byte descriptor of the GNU build-ID note with the first 20 bytes of `SHA-256("NEVR-LIBR15-PATCH-1" || stock build-ID bytes || canonical serialisation of the table, extra rows included)`. The sentinel computes the same value from its compiled-in table (`src/quest/data/sha256.h`) and compares it with the live note, so no generated constant can drift from the patcher's. `kLibR15BuildId` splits into `kLibR15StockBuildId` (patcher, tests) and `PatchedBuildId()` (everything checked at run time). The serialisation is `src/quest/patch/libr15_patch_identity.h`.

Each refusal is one `libr15_patch` line at error level naming the reason: live libr15 is the stock build ID -> `libr15_not_patched` (no libr15 hook installed, the game runs unmodified), except the one file whose sha-256 is in `kLibR15ServiceOnlySha256` (the reference build's byte-patched libr15, #1737, 0c3caae5f): it is accepted in service-only mode (`libr15_pinned_accept`, `mode=service_only`, `Verified()` stays false), where no row or credits slot installs, and the sign-in, matchmaking and server-redirect GOT hooks do, and so do the data-path rewrite GOT hooks (`path_rewrite_hook.h`, `InstallForServiceOnly`, `f07a4432c`, #1754) and, in a measurement build, its service-side probe hooks; any other build ID -> `build_id_mismatch`; the patched ID but a row fails check (a), (b) or (c) of section 4 -> `libr15_patch_row_<check>` and the process ends (`EndWithExitCode`), because the file is ours, so a mismatch is a build defect and a stub with an unfilled slot would crash later.

### 8. credits_text: a data slot, no code write
For the two credits pairs the patcher rewrites `adrp xN, <blob page>; add xN, xN, #<blob lo12>` to `adrp xN, <slot page>; ldr xN, [xN, #<slot lo12 / 8>]` (`xN` is x8 and x12). `Attach` stores `base + kBlobVaddr` (the game's own text) in the credits slot; `credits_text::Install` validates the build's rendered block, builds `block + the game's own bytes + NUL` in anonymous memory, makes it read-only and stores its address in the slot; a refused install leaves the game's text. `AllocateInReach` and `WriteWord` are deleted (a pointer in a slot has no ADRP reach limit). The instructions between each `ADRP` and its `ADD` must not use the page register for anything else, as today (#970).

### 9. The repack writes the patched file; the signed APK is checked against the patcher
`android-repack-apk` (justfile) extracts `lib/arm64-v8a/libr15.so` from the store APK, runs the patcher and stages the result with the shim in place of the store's entry. `tools/cmd/quest-repack-libs verify-signed` requires libr15 to equal the patcher's output for that store APK (it reruns the patcher, compares sha-256 and prints both digests) instead of the store's bytes; every other library is still compared with the store's. `package-dev` and the release recipe take the same path. A build with extra rows (section 11) passes the same file to the patcher, `verify-signed` and the sentinel's compile; public recipes pass none.

### 10. Logging
The patcher's per-row JSON goes to the build log and `--report`. The sentinel logs to logcat and its on-disk log one `{"event":"libr15_patch","status":"verified","build_id":"<patched>","stock_build_id":"b243509c...","rows":7,"slot_area":"0x...."}`, then per row an `inline_hook` event with `status`, `id`, `target`, `slot`, `trampoline` and `page_perms` (read from `/proc/self/maps` after activation: the evidence that no protection changed), and `credits_text` with the slot. The `mmap`/`mprotect` errno logging of the trampoline step (#1131) stays.

### 11. Word patches, and rows that are not in the public table
`kWordPatch` replaces words inside a function and nowhere else: no slot, no trampoline, no handler, no relocator window; the sentinel installs nothing for it. A row is an `id`, a disassembly address and `{offset, stock word, replacement word}` entries (offset a multiple of 4, replacement one 32-bit word). The patcher refuses unless every stock word is what the stock file holds at that vaddr, and refuses a word in another row's bytes or outside the text; it reports each as `libr15_patch_word`. A replacement is only what one word can do: a PC-relative word is encoded for its own address, and no word reaches code the file does not already hold (libr15 has no spare executable space). The site+4..+11 obligation of section 3 does not apply. At run time `Attach` checks the live words equal the replacements; a difference is `libr15_patch_row_words` and ends the process.

**Extra rows.** ADR 0035 rule 5 retires this under #1737. `--extra-rows <file>` is a JSON list of `kWordPatch` rows, and only that kind (no slot, so section 4's slot area and `p_memsz` do not depend on them). The public table, release APK and recipes carry none, and the repo holds no address or word of a row that came this way. The rows are merged into the table before the serialisation of section 7, so such a build has its own patched build ID. Its sentinel is compiled with the same file (`-DNEVR_LIBR15_EXTRA_ROWS=<file>`, empty by default; configure fails on a malformed file); a public sentinel meeting such a libr15, or the reverse, reports `build_id_mismatch`. The patcher's summary and the sentinel's `libr15_patch` line carry `extra_rows` (count) and `extra_rows_sha256` (the file's digest), never the rows. The APK is repacked with `just android-repack-apk ... extra_rows=<file>`, and `tools/cmd/quest-repack-libs check-shim-rows` refuses a mismatched pair before staging, because the sentinel would install nothing while the library's stubs branch through slots only an attached sentinel fills.

Moved: `docs/reference/libr15-extra-rows-format.md`.

### 12. Plugins keep the stock identity
ADR 0019 compares a plugin's declared build-ID list (`NEVR_DECLARE_SUPPORTED_BUILD_IDS`) with the running libr15's live note (`DecideBuildId`, `plugin_loader.cpp`), and the GOT backend compares a target's `buildId` with the live note (`Prepare` in `got_hook.cpp`; its slot registry `g_slots` is keyed by slot address). After section 7 the live note is the derived ID, which no plugin lists, so every plugin would be refused `build_id_unsupported` and every stock-ID target `kBuildIdMismatch`. The patched file differs from the stock one only in the bytes the patcher reports, so a plugin's addresses, properties of the stock file, hold.
**Decision.** The loader hands plugins the plugin identity: `kLibR15StockBuildId` when the running libr15 is our patched file, the live note otherwise. "Our patched file" needs both: (a) `Attach` recorded `libr15_patch status=verified` in this process (live note equalled `PatchedBuildId()` and every row passed checks (a) to (c) of section 4), and (b) the live note, read again by the loader, still equals `PatchedBuildId()`. With either missing the identity is the live note. The identity is used in three places: `DecideBuildId` accepts a plugin whose list names it (a list naming the live note is accepted only on the verified patched file; any other libr15 is refused `libr15_not_verified`, ADR 0019 section 7); `ctx.game_build_id` is the plugin identity; the GOT backend accepts a target whose `buildId` equals the live note or the alias `sentinel::SetBuildIdAlias` gives it (the alias answers the stock ID when the plugin identity is the stock ID, nothing otherwise). The registry is keyed by slot address, so the sentinel's claim on a slot (derived ID) and a plugin's claim on it (stock ID) are one key and the second is refused as already owned.

The `plugin_load` record keeps `game_build_id` as the live note and gains `plugin_view_build_id` (the ID compared) and `libr15_patched`. A stock libr15 under a patched sentinel (`libr15_not_patched`) has the live note as its identity. On the patched file the bytes at the table's sites are the stubs, the credits pairs' `LDR` and the word patches: `CheckedWrite` (ADR 0019) refuses a plugin write over a patched site, and a plugin reading a patched entry reads the stub, not the stock prologue; the site list is the patcher's report.

## Acceptance: tests, failing first
Each test is run once with the line it covers changed and must fail (mutant discipline, `AGENTS.md`).

2. Patcher on a synthetic stock ELF (two `PT_LOAD`, a note, `.bss`): the output differs from the input only in the stub words, the build-ID descriptor, `p_memsz` and `.bss`'s `sh_size` (a byte-diff test lists every differing range); two runs give identical output; a wrong stock word, wrong build ID, already-patched input, site outside the text, or growth overlapping the next segment is refused with the row's `id`; an input whose own code forms an address in the slot area is refused with the site.

4. Sentinel `Attach` on a synthetic patched image in memory: every refusal of the section 7 table and every check of section 4; a trampoline-creation failure ends the process with its reason; after `Attach` every slot holds its trampoline; activation stores the detour; a counting seam on `mprotect` sees no call on any page of the image (this test fails if a code write comes back).

5. Pinned, on the real files (`just test-quest-patcher-pinned`, given the store APK's libr15 and the signed APK's libr15 as `signed_libr15`; `SignedApkLibr15IsThePatchersOutput`, 6a0574b00): the patcher run on the store APK's libr15 equals the signed APK's byte for byte; the build ID in the signed APK equals `PatchedBuildId()`; the live stubs decode to the slots the table names; every row's stock words are at its vaddr in the store file (this replaces the per-pin checks of `got_pinned_test.cpp`).

10. Plugin identity (section 12), with the fake platform in `plugin_loader_test.cpp` and in `got_hook_test.cpp`: a plugin declaring only the stock ID is `loaded` when the live note is `PatchedBuildId()` and `libr15_patch` is verified, with `ctx.game_build_id` = stock ID, `game_build_id` (record) = derived ID, `plugin_view_build_id` = stock ID, `libr15_patched` true. It is refused `build_id_unsupported` when `Attach` did not record `verified`, when the note re-read now is another ID, and under a third ID. A plugin declaring only the derived ID loads on the patched file and is refused on a stock one. On stock libr15 the stock-ID plugin is refused `libr15_not_verified` before `dlopen`, with `libr15_patched` false (#1587, 4ad9755d6). A plugin target with the stock ID resolves on the verified patched image and is refused (`kBuildIdMismatch`) when the patch is not verified; a target with the derived ID resolves on the patched image. The sentinel's claim on a slot (derived ID) then a plugin's claim (stock ID) is refused as already owned (one key: the slot address). Pinned on the real files (test 5): the `plugin_load` decision for a stock-ID fixture, given the patcher output's note for the store APK's libr15, is `loaded`.

## Acceptance on a headset (prediction, written before any run)
Lines are from the sentinel's log. "No execmod": the logcat capture of the same process holds no `avc: denied { execmod }` for `libr15.so`.

**Quest 3** (OS build 52641960030600520), in the constructor's log in this order: (1) `libr15_patch` `status=verified`, `build_id` = the patched ID, `stock_build_id` = `b243509c...`, `rows=7`; (2) six `inline_hook` lines `status=ok`, each `"page_perms":"r-xp"` (one per inline row), and one `credits_text` line `status=applied` (the credits slot).

(3) the constructor's summary reads `steps_failed=0`, and `steps_ok + steps_failed + steps_skipped` equals the number of constructor steps (`StepId` values before `kCount` in `ctor_sequence.h`, including `attach_libr15`). The earlier capture's one failed step, `credits_text`, is now `ok`.

(4) the process stays up past the first minute and reaches the login (`to logged in`); no `SIGSEGV` and no `execmod` anywhere in the capture; the menu's version label shows the build's version (its GOT hook installs without the patch) and the splash skip runs. (5) with the no-op plugin of ADR 0019 slice 1 (declares the stock ID only) in `plugins:`: one `plugin_load outcome=loaded` record with `game_build_id` = the patched ID, `plugin_view_build_id` = `b243509c...`, `libr15_patched` true.

Falsifiers: any `avc: denied { execmod }` for `libr15.so`; a `SIGSEGV` at a libr15 page; a `libr15_patch` line with a reason; the process dying inside `dlopen` (the linker refused the patched ELF); the plugin record with `build_id_unsupported`.

**Quest 2** (Horizon v207, build 52242990035800150): the same five points and falsifiers. Both headsets deny `execmod` today, so this is a second device on the same policy and the evidence that the patched ELF loads on the Quest 2's linker: a `dlopen` failure here that the Quest 3 does not show is a defect of the patched file for that OS.

## Not known
- Whether Bionic's linker (either OS) loads a libr15 whose writable `PT_LOAD` has a larger `p_memsz` and whose build-ID note descriptor is rewritten. Both edits keep every offset and the segment order; neither is measured.

- Whether anonymous executable pages stay allowed and code runs from them. The captures show creation only (`mmap` RW, copy the displaced words, `mprotect` RX; the `trampoline` field of `restore_protect_failed` is logged only when both succeeded; Quest 3: `0x0000007b8d527000`). Neither device has shown a call through a trampoline, because the first call into the patched page faulted before reaching it. The first Quest 2 run of this design is the first execution from an anonymous executable page on that OS.

Moved: `docs/audits/2026-10-28-quest2-execmod-capture.md`.

- Whether the instructions between each credits `ADRP` and `ADD` leave the page register unused (the same assumption as the run-time patch it replaces).

- Whether shipping a modified copy of the game's library changes anything about distributing the APK, which already carries the unmodified copy. Not an engineering question; flagged for the owner.

- The sentinel's constructor runs before libr15's initialisers (a dependency's constructors run first), so `Attach` fills the slots before the game can call a patched function. Not measured.

## Alternatives rejected
- Per-device ladder (probe for `execmod` on a scratch page, else write through `/proc/self/mem`, else skip): two code paths chosen at run time, an unmeasured `/proc/self/mem` permission on this OS, and a skip-everything tier that drops features.

- Trampolines in a new executable segment of the patched file (no executable page made at run time): needs a position-independent relocator mode (a displaced `CBZ` cannot reach a cave 40 MB away) and two new `PT_LOAD`s (code, and data with static defaults); the file has one spare `PT_NOTE`. Not needed while anonymous executable pages are allowed; the table and stub keep it open (a row's trampoline address becomes a file offset instead of an `mmap`).

- Patching at run time through `/proc/self/mem` only: keeps a code write on every headset.

Consequences: this lands as one change, because a patched libr15 with the old sentinel crashes and the old libr15 with the new sentinel runs unhooked. A Quest 2 run and a Quest 3 run precede any release that carries it.
