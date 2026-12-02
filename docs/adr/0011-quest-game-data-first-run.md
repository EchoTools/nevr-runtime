---
# atwd read contract
read: whole
read_via: cat docs/adr/0011-quest-game-data-first-run.md
audience: all
areas: [quest-data-step]
summary: Superseded by ADR 0013 for who fetches; describes the development build's _data fetch and its floor message.
---

# ADR 0011: Quest game data: how a headset-only install gets `_data`, and what the player sees when it is missing

Status: superseded by ADR 0013 (#758) for who fetches the game data and for whom. The fetch design, the toast fallback plan and the measurement list still describe the development-build step and the open measurements.

Goal: zero jank. A player who sideloads the APK on the headset alone (no PC, no installer) must end with a game that starts, or with a message they can read in the headset that says what to do. Before this record the game returned to Home with nothing shown.

The game reads its data from `<root>/_data/<version>/rad15/android/manifests/<id>`.

The store OBB under `/sdcard/Android/obb/com.readyatdawn.r15/` is not a source: Horizon OS refuses keyed OBB mounts (ADR 0007, its opening paragraphs), so `/sdcard/readyatdawn/_data` has had to exist since the platform removed encrypted OBB mounting. Reading the OBB's bytes without mounting it is not planned. Whether the OBB survives uninstalling the store app was not measured and does not matter to this design.

Moved: `docs/audits/2026-10-22-quest-game-data-missing-launch.md`.

The sentinel has a point on the game's own thread before the first manifest read (the permission wait in `CSysInfo::RequestPermissions`, ADR 0009, not yet observed on a headset) where it can check, fetch and block. The OBB skip runs earlier in `CSysFile::Init`, where the stock mount wait measured 30.225 s on the same thread (ADR 0007, its opening paragraphs), so a wait of that length is survivable. A wait much longer than 30 s (Android's not-responding handling for a native activity) is not measured; measurement 2 decides it.

The check is one file: the manifest path the game will ask for. Its two values (`5932408047`, `48037dc70b0ecab2`) come from one log; whether they are constants of the pinned `libr15.so` (build ID `b243509c08ce677aeb95fa348016949b3fc45230`) or derived at run time is not established. The check takes them from the game's own path construction or from a pin proved against `libr15.so`, never from that log.

Pick: A, fetch `_data.zip` on first launch (2026-10-22), with the visible message below as the floor. Superseded by ADR 0013 for who fetches and for whom. A is the only option that serves a headset-only install with no second artifact and no PC. Rejected: B (`just quest-install`, adb from a PC: stays for testers with a PC only); C (data inside the APK: grows it by about 937 MB, every release re-uploads it, data and runtime versions tied); D (a companion app: a second install and a second signing identity, and the player must run it first); E (OBB as a source: see above). The pick stands only if measurement 1 finds a way to show the player progress; without that, A is a long blank screen, which the goal rules out.

Order of fallbacks:
1. The manifest path exists under the resolved root: start the game; nothing else happens.
2. `_data` exists but the manifest does not (version mismatch): never delete or overwrite the player's `_data`. Extract the matching data into a staging directory beside it; when it verifies, rename the old `_data` to `_data.replaced-<utc stamp>`, then the staging directory to `_data`. Keeping both needs space for both.
3. No `_data`: fetch, same staging, one rename into place. This includes `data_root::Resolve` reporting found with a warning (`android_media_unmarked`); `found` alone is not the test for case 1.
4. The fetch failed (no network, no space, digest mismatch): show the visible message (the floor), then end the process cleanly (ADR 0020) instead of letting the game fail its own load.

The floor message names the missing file or the build mismatch and what to do (which path, which build, what to do are not optional; the wording is for the owner to approve).

Fetch invariants: `statvfs` on the target volume before the first byte (the zip (about 937 MB), the extracted tree and headroom, the 2.2 GiB figure of `tools/quest-install.sh`, doubled in the mismatch case); not enough space means no download and the floor message names the free and needed MiB. Download into `<root>/_data.zip.part` with HTTP `Range` from the part's size, a bounded number of attempts with backoff (2, 4, 8, 16 s, then 30 s between attempts, slept in 250 ms slices that a cancel ends), then give up to the floor. The whole-file sha256 is verified at the end only; a mismatch deletes that `.part` and counts as a failed attempt, never a retry on the same bytes.

Extract into `<root>/_data.staging-<sha prefix>/`; every entry path must stay inside it (an entry with `..` or an absolute path fails the whole fetch); then one `rename` to `<root>/_data`, which exists only when complete, and the root is synced after each rename. Every item the step creates in the root (the `.part`, the staging directory, a kept `_data.replaced-<utc stamp>`) has a marker file `<item>.nevr-owned`, created before the item and listing its members (`src/quest/data/staging.h`). The next launch recovers first: when `_data` is missing and a marked `_data.replaced-*` exists, the newest is renamed back to `_data`; it then deletes the marked staging directory and extracts again from the verified zip. Recovery never deletes a name that only carries our prefix, the `.part` (kept so the download resumes), or a `_data.replaced-*`. After success it deletes the downloaded zip, nothing else. Another removal is a marked `_data.zip.part` lying beside data that is already in use in a build that may fetch: nothing will resume it, so `RemoveUsedPart` deletes it (an unmarked one is left; 2a1b99b0e, `src/quest/data/data_step.cpp:369-376`).

A failed package check (missing, short, oversize, unreadable, wrong digest) writes no marker, logs one `data_packages` Warning and the decision stays use: a stock re-fetch would give a player of the pack the stock data and not bring the pack back, so the game starts on the data that is there. The player is shown no message.

Moved: `docs/design/quest-data-presenter.md`.

Open: how the player sees the message and progress. The sign-in message path (`game_error_text`) is unavailable because the game returns from `Run` before its net game runs when data is missing (inferred, not tested). Measurement 1 chooses a mechanism in this order, cheapest first: 2 (Toast or AlertDialog), 1 (system-panel Intent), 4 (separate Java activity), 3 (our own VrApi frames: the only one with live progress, the largest work). None is measured and none is settled. The floor message needs one that renders; the progress display needs one that updates.

Measurement 1: on the dev APK, from the sentinel on a headset, show a fixed string through each cheap mechanism of 1 to 4 at the pre-game point with a debug-only trigger. Falsifier: none renders, then the floor requires mechanism 3. Measurement 2: block the `android_main` thread at the pre-game point for 120 s, then 10 minutes, then continue. Falsifier: the process is killed or the not-responding dialog ends the game; then the fetch must not run on that thread and the game must be held some other way.

Measurement 6: start the download on a headset, quit the game mid-download (Home), relaunch. Falsifier: the log shows no ranged request from the `.part`'s size, or the `.part` is gone; then a quit costs the whole download.

Acceptance:
- The pure decision (`data present` / `version mismatch` / `no data` from a set of existing paths and a pinned name): host test beside `obb_skip_hook_test`, run in `just test-quest-hooks`; the same function the sentinel calls, with `ExistsFn` injected as `data_root.h` does.
- The fetch state machine against a loopback HTTP server that serves ranges, drops the connection mid-body, serves a wrong digest and serves a zip with a `..` entry: resume continues from the part's size; a wrong digest leaves no `_data`; a traversal entry leaves no `_data`; no free space downloads nothing.
- Crash safety: kill the process between extract and rename (a test hook that stops there); the next run deletes only the staging and `.part` names and `_data` is either absent or complete.
- A source-shape sensor in `tools/tests` next to `test_quest_data_root_wiring.py`: the pre-game check is called from the install path before the hooks are armed.
- The visible message: a test that the text builder names the path, the build and the action; one headset measurement per mechanism (measurement 1), recorded in the PR that builds it.

The sha256 pin baked into the signed runtime is enough; the zip needs no signature of its own. (Trust-on-first-use is the `justfile`'s own description of the digest; the runtime that carries it is signed, ADR 0010.)
