---
# atwd read contract
read: whole
read_via: cat docs/adr/0029-quest-bundled-content-pack.md
audience: all
areas: [quest-data-step, quest-build-variant]
summary: A Quest variant APK is proposed to carry a game-data pack that the first-run data step places, manifest last.
---

# ADR 0029: a Quest APK can carry a game-data pack, and the first-run data step places it

Status: proposed. Tracking issue: #1608; a newer pack over an older one is #1614. Builds on ADR 0011 and ADR 0013 (first-run data step, its roots and leftovers), ADR 0019 (what the repack stages and `verify-signed` checks) and ADR 0021 (the repack patches `libr15.so` on the host). Nothing here has run on a headset.

A variant Quest build (the unlisted APK `release-quest-variant-apk` writes) needs two game-derived files under the stock data tree: a replacement manifest and one new package. They travel in the variant APK and nowhere in this repository. Required: (1) a build with no pack changes nothing: the release APK and every `package-dev` APK carry none, and the data step and repack recipe do what they did before; (2) the game never sees a manifest without the package it names, whatever kills the process and whenever; (3) nothing is written that the pack does not name, and nothing is replaced that is not the stock file the pack was built over; (4) a failure is visible and ends the process, like a failed data step, never a game that starts on half a pack.

Carry format: an APK that carries a pack holds, as STORED (uncompressed) entries, `assets/nevr-pack/pack.json` (schema 1; names the stock manifests it may replace as `requires_stock_manifest_sha256`, one or two sha-256 digests, and 1 to 8 files `{path, sha256, size}`) and `assets/nevr-pack/files/<path>` for each file, bytes exactly as `pack.json` hashes them. A file's `path` is relative to `_data/<stock_data_version>/rad15/android/`: `manifests/<id>` for the game's one manifest or `packages/<name>` for any other file.

The pack describes itself: the pack step holds no hash of any pack and takes every digest it checks from `pack.json`. The one table of pack digests in the runtime is the data step's package check (`src/quest/data/package_pins.h`, below), which checks the pack's placed packages in place and writes no pack file (only its once-per-build hash marker, `src/quest/data/data_step.cpp`). The rules are `ParsePackJson` (`src/quest/data/pack.cpp`) and, for the repack, `packProblems` behind the `pack-problems` subcommand (`tools/cmd/quest-repack-libs`); the two are the same rules.

The APK stays under 4 GiB (a zip without zip64 addresses; the sentinel's zip reader refuses zip64) less 8 MiB for the central directory, the signing block and alignment.

Repack: `just android-repack-apk ... pack=<zip> pack_meta=<file>`; both are empty for every release and `package-dev` APK, and then the recipe runs no line of this. `pack_meta` is a JSON file with `id`, `version`, `requires_stock_manifest_sha256` and `zip_prefix` (`_data/<version>/rad15/android/`, where the zip's entries sit). `tools/cmd/quest-repack-libs stage-pack` reads the pack zip and checks every entry before it writes one byte.

`stage-pack` stages `assets/nevr-pack/` under the recipe's stage directory; the recipe adds those entries with `zip -0` and `pack-problems` checks the staged tree as the runtime reads it. `verify-signed` then reads the SIGNED APK: every staged pack file is there with the staged bytes and STORED, no `assets/nevr-pack/` entry is there that was not staged (a build with no pack carries none), and the file is under 4 GiB. `release-quest-variant-apk` takes `pack` and `pack_meta` and passes them through; the release APK recipe takes none.

Runtime step: after `RunDataStep` ends `kUsed` or `kFetched` (`AfterStorage`, `src/quest/sentinel/data_wiring.cpp`), on the same thread, `RunPackStep` (`src/quest/data/pack.cpp`) runs in the root the data step used (`engine_root`). It runs in a release build too: the variant APK that carries a pack is a release build, and an APK without a pack makes the step one log line. A data step that failed or found no data (`kFailed`, `kMissing`) or ended on the Storage message never reaches it.

No `pack.json` (or no readable APK path): one Info `pack_check outcome=none`, nothing else, behaviour unchanged. An unusable `pack.json` (a rule broken, a named file missing from the APK, a size that differs): Error `pack_check outcome=invalid` with the reason, nothing touched, the game starts on the data that is there. The repack refuses such a pack, so this is a build defect, and ending the process on it would strand every launch of that APK.

Gate: the stock manifest in the root is hashed (never through a link). It must equal one of `requires_stock_manifest_sha256`, or already equal the pack's manifest digest. Any other manifest, or none: nothing is touched, Warning `pack_check outcome=stock_mismatch` naming the digest found, the digests required and the pack's, and the game starts.

Idempotence: a file already in place with its recorded size and sha-256 is `current` and not written (the manifest is current when its digest is the pack's). All files current: `pack_check outcome=current`, nothing written, no `data_version` event. A pack manifest in place with its package missing or wrong has the package written again and the manifest left alone.

Space: `statvfs` before the first write: the bytes still to write plus 64 MiB. Short: nothing is written, the floor message names the free and needed MiB.

Writing: each file in turn, the packages first and the manifest last, so the game never sees a manifest without its package. Per file: a marker `<tmp>.nevr-owned` first (`MarkOwned`, the data step's convention), then `<file>.nevr-pack.tmp` written from the APK entry with its size and sha-256 taken from the bytes, fsync'd, checked against `pack.json`; for the manifest, the stock manifest is kept as `<manifest>.stock` (a verified copy, its marker beside it) unless that name exists, and a backup is never overwritten; then one `rename`, an fsync of the directory, and the temporary's marker removed. A temporary whose name is taken by a file with no marker is not ours, and the step fails rather than remove it.

A failure (no space, a digest that does not match, an entry that does not read, a write error) removes the temporary it made, shows the floor message through the data step's presenter, holds it as a data-step failure is held, and ends the process nonzero with reason `pack_failed` (`EndFailed`). The data in place is the stock data plus whatever whole files were renamed; a verified package without its manifest is harmless.

The data step also checks the package files of a pinned data set (`src/quest/data/package_pins.h`, which holds the pack's manifest digest and the length and sha-256 of its packages; ADR 0011's package check; the check is `src/quest/data/data_step.cpp`) before the pack step. A missing or wrong package is a `data_packages` Warning and does not change the decision; the repair under Idempotence follows when the APK carries the pack.

Platform parity: PC serves an installed content pack from the nevr root itself (`src/runtime/content/content_pack.h`, ADR 0028, `docs/reference/content-packs.md`): it cannot write the game install, so it hands the game the pack's files at the game's own file open and script load instead of placing them. The two share the pack's naming rules (`src/runtime/content/pack_rules.h`: the id, a plain file name, a lowercase digest), which `ParsePackJson` applies. This record is the Quest data-store overlay.

Not handled: a newer pack over an installed older pack of the same id is `stock_mismatch` (#1614). `requires_stock_manifest_sha256` holds one or two digests; a third stock build needs a new pack.

Not established on a headset: that the sentinel gets a readable APK path (`dladdr` form `<apk>!/lib/...` or an extracted library directory; the `pack_check` line carries `apk`, and `reason=apk_path_unknown` is the answer when neither form applied); that the game starts on the overlaid data and ignores an extra `manifests/<id>.stock` beside its manifest; that `rename` over an existing file and `fsync` of the directory behave on app media storage as on the host; how long the sha-256 of a package of hundreds of MB takes (a launch over a placed pack hashes each file once to say `current`; `duration_ms` on `pack_step`).

Acceptance: host `just test-quest-data` (`src/quest/tests/pack_test.cpp`, `src/quest/tests/data_test.cpp`); host `just test-quest-data-net` (`src/quest/tests/data_wiring_test.cpp`, the real `AfterStorage` over a scratch root with a synthetic APK, including a failure that ends the process with `pack_failed` and a kill between writes finished by the next launch); Go `just test-tools` (`tools/internal/questrepack/pack_test.go`, `tools/cmd/quest-repack-libs/e2e_test.go`, the recipe end to end with and without a pack).
