---
# atwd read contract
read: whole
read_via: cat docs/adr/0042-quest-store-variant-built-from-store-apk-and-obb.md
audience: all
areas: [quest-build-variant, quest-data-step, build-system]
summary: The Quest store variant is proposed to be built from the store APK and OBB in cached steps checked against pins.
---

# ADR 0042: the Quest store variant is built from the store APK and the store OBB

Status: proposed. Tracked by #2081. Built: the recipes `quest-stock-data`, `quest-store-build` and `quest-store-install` (`justfile`), the extractor `nevr_quest_obb_extract` (`src/quest/host/CMakeLists.txt`, `src/quest/obb/`), the pins `tools/quest_stock_data.pin` and the tools `tools/quest_store_build.py` and `tools/quest_store_install.py`. Builds on ADR 0007 (the game mounts an OBB), ADR 0021 (`libr15.so` is patched on the host) and ADR 0041 (native code is built by CMake).

## Context
The Quest store variant is the stock game plus the sentinel this repository builds. Its inputs are two files the store ships: the store APK `r15_goldmaster_store-4987566.apk` and the store OBB `main.4987566.com.readyatdawn.r15.obb`, the game's stock data.

Horizon OS no longer mounts the OBB (ADR 0007), so the data reaches the headset another way: `/sdcard/Android/media/com.readyatdawn.r15/files/_data`, which the first-run data step (ADR 0011) reads.

## Decision
1. **Two game inputs, both per-machine.** The store variant is built from the store APK and the store OBB, and from nothing else of the game's. Each is an environment variable, and no recipe puts a path in its place: `NEVR_STORE_APK` and `NEVR_STORE_OBB`. A recipe that needs one and finds it unset stops with a line that names the variable: `just` itself for a parameter read with `env("<name>")`; `build-quest-combat-libs` and `test-quest-obb-pinned` (read with `env("<name>", "")`, where an unset variable reads as the empty string) and `tools/quest_store_build.py require` refuse it empty too, naming it. A recipe read with `env("<name>")` and given an empty value stops at its not-a-file check. A recipe that finds a path that is not a file stops with a line that names the path; `test-quest-obb-pinned` and `tools/quest_store_build.py require` name the variable too. Neither path, nor any other per-machine path, appears in the tree.

2. **Every step is a cached step.** A step's output is stored under `build/`, in a directory or a manifest keyed by the SHA-256 of its inputs. A second run with the same inputs finds the output, logs `cache_hit` with the key and does nothing else; a different input makes a different key. An incomplete or stale output is never trusted: the stock-data directory is made under another name and renamed into place only when finished, and a store-build manifest is removed before a rebuild starts. What a hit reads: stock-data finds the pinned files by path and size, finds nothing else in the tree, and takes the digests the extraction recorded (`--rehash` hashes every file again); store-build reads every output file again and compares it with the manifest.

| Step | Recipe | Inputs (the key) | Output |
| --- | --- | --- | --- |
| Stock data | `just quest-stock-data` | SHA-256 of the OBB | `build/quest-stock-data/<obb sha256>/` |
| Sentinel | `just build-android` | the tree (ninja) | `build/android-arm64/sentinel/` |
| Repack | `just quest-store-build` | the store APK, the OBB key, the sentinel library, the libr15 patcher, the repack recipe and every `tools/` file it names, the signing key's fingerprint | `build/quest-store/` |
| Install | `just quest-store-install` | the repack's output | the headset |

3. **The extractor is a host tool.** `nevr_quest_obb_extract` is a C++17 target of the host-tools project (`src/quest/host`, preset `quest-obb-extract`). Its cryptography is nettle, installed from `tools/quest-host-deps/vcpkg.json` (never a system library). It:

   - derives the key from the game's key string `37c70a1635a1ad7a`, a named constant that cites `libr15.so` `0xf85434` (`AStorageManager_mountObb`);
   - reads the image through a decrypting sector source (Twofish-128 CBC, one IV per sector), so the 946 MB image is never written to disk decrypted;

   - writes the tree to a staging directory and renames it into place only when every file matches its pin.

4. **Pins say what the build accepts.** `tools/quest_stock_data.pin` lists the OBB's SHA-256 and size, and for every file of the extracted tree its SHA-256, size and relative path. A tree with a file the pins do not list, a file missing, or a digest that differs is refused, and the refusal names the file, the pinned value and the measured value. The pins are the falsifier of #2081.

5. **Every step logs structured JSON.** The extractor and the store-build and install tools write one JSON object per line on standard output, tag `NEVR.QUESTBUILD`, with `event`, the identifiers of the step (paths relative to the repository or the build tree, digests, byte counts) and the outcome. A failure is one line with `event` `refused` or `failed`, a `code` that names the cause and a `detail`, and the tool exits non-zero. Keys, signing passphrases and the contents of the data are never logged.

6. **The store build** (`just quest-store-build`) chains the stock-data step, `build-android` and `android-repack-apk` on `$NEVR_STORE_APK`, and collects `build/quest-store/`: the signed APK, the `_data` tree (hard links to the cache, else copies) and `store-build.json`, the manifest of every input and output digest. A second run whose input key equals the manifest's finds both outputs in place and the manifest's output digests still true, and runs nothing.

7. **The headset step** (`just quest-store-install`) is `adb install -r` of the APK, then the stock `_data` is pushed to a staging folder beside the game's data folder, every pushed file is hashed on the device and compared with the manifest, and only then does it replace `/sdcard/Android/media/com.readyatdawn.r15/files/_data`. It logs each `adb` call, refuses without exactly one attached device (or the `--serial` named), refuses a store build that no longer matches its manifest before it calls `adb`, and uninstalls nothing. It is never part of `quest-store-build`.

8. **Other projects' build outputs are not inputs.** The combat script libraries' generated sources and the combat pack come from other projects and are inputs of the store variant only where a recipe marks them `KNOWN-WRONG` with their open issue (#1737 for the pack). The store variant as this ADR defines it uses none.

## Consequences
- The extractor's units (footer, key, cipher, FAT) are host tests with synthetic images; the real OBB is checked by an opt-in pinned test, as the other pinned tests are.
- nettle joins the host dependency manifest. The sentinel and the PC build do not link it.

## Not claimed
- That every store OBB the game was published with uses the key string `37c70a1635a1ad7a`. The pins accept one OBB (by its digest); another OBB is refused before any decryption.

- That the extracted data has been run on a headset by this tool. The prototype's push was measured; the first install by `quest-store-install` is the headset test.

- That the image digest is checked: only the files the pins list are.

## References
- `src/quest/sentinel/obb_skip_hook.cpp` and ADR 0007 for `AStorageManager_mountObb` and the key string.
- Android `ObbFile` class (`frameworks/base/libs/androidfw/ObbFile.cpp`) for the OBB footer layout and salted flag; the layout was measured on the store OBB and does not depend on that source.
- dm-crypt IV mode `plain` (Linux kernel `dm-crypt` documentation): the 32-bit little-endian sector number.
- Microsoft's FAT specification: the FAT type is decided by the count of data clusters (fewer than 4085 is FAT12, fewer than 65525 is FAT16); long names are chained entries with the 8.3 entry's checksum.
- nettle: `pbkdf2_hmac_sha1`, `twofish_set_key`, `twofish_decrypt`, `cbc_decrypt`.
