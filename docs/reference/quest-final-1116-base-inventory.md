# The pure final-1116 APK: what it is made of, and what we hold

Read-only inventory (nothing built, nothing installed). Ducky's tree: <final-1116 tree>. Every count below was measured with the command named; "not checked" marks what was not read.

## 1. The answer in one line

The final-1116 APK's entry list (final-tree/OUTPUTS_final_apk_entries.md5, 717 entries, no META-INF) equals the pinned base wave2-plus-final1116.apk (sha256 6e37968d…, 717 entries) on 716 entries by md5. The one entry that differs is lib/arm64-v8a/libvrapi.so: the final's copy is md5 98a1fde8001e9736048ec8e327b1f337, the pinned base's is md5 8b7eab3382f2... (10,249,136 bytes). We do not hold the final's copy.

So the pinned base is the final APK except for libvrapi.so. The comment in tools/quest_release_base.py that calls it "wave 2 plus the delta" is correct about where the bytes come from, and it is also the final APK's entry list.

## 2. Every entry of the final APK, and where each comes from

Source of truth for the list: final-tree/OUTPUTS_final_apk_entries.md5 (717 lines: md5, name). Our files for each entry:

| group | count | where the bytes are | check |
| --- | --- | --- | --- |
| 188 delta entries (151 added, 37 changed relative to the store APK) | 188 | base/stage/ (Ducky's tree), one file per entry | sha256 of every file equals dl/apk_delta_04a11e82d8.manifest.tsv (188 of 188) |
| the reference list base/ref.lst (674 names) not replaced by the delta | 529 | base/base-combat.apk (wave-2 base, 719 entries) and base/wave2-plus-final1116.apk (717) | md5 equal to the final list (716 of 717 overall) |
| libvrapi.so | 1 | not held in the final's version | see section 3 |

Totals: 188 + 529 = 717. The pinned base file base/wave2-plus-final1116.apk (sha256 6e37968da6c17023…, 108,014,758 bytes) holds all 717 names; its md5s match the final list on 716.

The three SIGNING entries (META-INF/ANDROIDD.RSA, ANDROIDD.SF, MANIFEST.MF) are not in the final list: OUTPUTS.md line 20 says "every entry but META-INF/ (your signature)". The repack re-signs.

## 3. What we do not hold, and what would produce it

Only libvrapi.so. The final's md5 98a1fde8001e9736048ec8e327b1f337 (OUTPUTS.md line 7, "runtime libvrapi.so (step 3)"; OUTPUTS_final_apk_entries.md5 line 715). Every copy in the tree is a different file:

| copy | path | bytes | md5 |
| --- | --- | --- | --- |
| store APK's | final-tree/artifacts/quest/apk/lib/arm64-v8a/libvrapi.so | 265,856 | 71ed8e3633004ebd3e385c1b576e0233 |
| pinned base's | base/wave2-plus-final1116.apk (lib/arm64-v8a/libvrapi.so) | 10,249,136 | 8b7eab3382f2... (wave 2, 13-module runtime) |
| EchoFrame's raw build | EchoFrame/build/libvrapi.so (sha256 7b6a5f144b6c…) | 940,208 | b751b778c090ff201f5f4229eda2d60a |
| the step-3 output directory | final-tree/artifacts/SRC/runtime/runtime/ | empty (no file) | - |

The producer, as the tree documents it (final-tree/BUILD.md section 3, lines 41-52; final-tree/tools/build_runtime.py lines 1-9): build EchoFrame's runtime once (python EchoFrame/runtime/build.py --lib-only), then final tree's build_runtime.py wraps EchoFrame's VrApi exports with the AFK_WRAP sources in final-tree/native/afkxr, and writes artifacts/runtime/libvrapi.so (artifacts/SRC/runtime/runtime/ in BUILD.md). OUTPUTS.md says that output's md5 is 98a1fde8. BUILD.md line 78-79 says a fresh run can differ from that md5 when a generated input differs (--v8, tools/fxstreak4/mk_v8_velcols.py).

So the final's libvrapi.so is a build product of: EchoFrame (f250b2902817f228e67e84bd3f0daacfd9a05789, final-tree/INPUTS.md line 11; the tree we hold is not checked against that commit), final-tree/native/afkxr, and the three headers BUILD.md names. The toolchain used is not stated in the tree (not checked). We have not run it: that is a build, and this report is read-only.

What we know about the other three runtime files of the final:
- libopenxr_loader.so: final md5 2bd17b601d1927ef52da6fca9f147784 (OUTPUTS line 8; OUTPUTS_final_apk_entries.md5 line 709). Held: tools-x/oxr/jni/arm64-v8a/libopenxr_loader.so (sha256 5a6853378430b2cb…, 1,590,568 bytes, md5 equal) and the pinned base's copy (equal). Not the EchoFrame build (EchoFrame/build/libopenxr_loader.so, md5 244cfcaf2cf0…, 803,216 bytes): a different file.
- libovrplatformloader.so: final md5 fd6cc3b2320c9… (OUTPUTS line 10, the user.txt stand-in the online APK ships; list line 710). Held: the pinned base's copy (md5 equal). Not the EchoFrame stock stand-in (OUTPUTS line 9, md5 225cbca2…, not held) and not EchoFrame/build/libovrplatformloader.so (md5 72ace919…, 253,536 bytes).
- AndroidManifest.xml: final list line 1 md5 f6fe670c44c4… = the pinned base's manifest (5,724 bytes). Held. Not the store APK's (4,996 bytes, md5 7f56a9a5…) and not tools-x/oxr/AndroidManifest.xml (1,115 bytes).

## 4. Pinned base against the store APK and the composed base (what A and B used)

- Pinned base vs final list: 716 of 717 equal (section 1).
- Store APK (r15-4987566.apk, sha256 0a7fa5f9cfc17301…, 568 entries) vs final: the store is the un-patched 4987566 build; it is not the final APK. Its libovrplatformloader.so (831,384 bytes, md5 f518b39b…) and libvrapi.so (265,856 bytes) differ from the final's list.
- The composed base composed-base-r15.apk (used by builds A and B) differs from the pinned base in five entries, which the pinned base holds at the final's own bytes: assets/afk_default_on.txt; lib/arm64-v8a/lib0f9dd162ba384513.so; lib/arm64-v8a/lib29fdd140b76233bb.so; lib/arm64-v8a/lib34235a9e4a85a350.so; lib/arm64-v8a/libafkseason.so. For each of the five, the pinned base's sha256 equals the delta's sha256 in dl/apk_delta_04a11e82d8.manifest.tsv; the composed base's does not. So builds A and B were not on the final's bytes for these five entries.
- The rename to com.readyatdawn.r15 (quest-reference-base) changes AndroidManifest.xml, libr15.so (five 3-byte substitutions, 15 bytes), libassetpatch.so and libvrapi.so. The final list is in the afk package (its manifest is the pinned base's, package com.readyatdawn.afk, label as the manifest says): a pure final APK in the r15 package is the final APK with the rename applied, not the final bytes. This is a decision for the owner, not a finding.

## 5. Open items (not established)

- The final libvrapi.so (98a1fde8): its build inputs (EchoFrame commit, the three headers, the toolchain) are not all in the tree; the step-3 output directory is empty.
- Whether EchoFrame/build/ (the copy in the tree) is the EchoFrame build at f250b290 used by the final: not checked.
- The manifest of the final is taken from the pinned base's copy, which equals the final list's md5; the tree does not contain a generator for it: not checked.
