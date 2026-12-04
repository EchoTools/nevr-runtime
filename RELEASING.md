# Releasing nEVR runtime

A release exists on GitHub only when all its binaries do. One action stages every binary for a commit, the owner's go
publishes them together, and nothing public exists before that go: no tag, no release, no asset. A failed check deletes the
staging directory, so no half-built release is ever visible. Nothing about a published release is edited afterwards: a wrong
release is fixed by the next version.

**When to release.** A person cuts a release when it is ready. Nothing cuts one on a schedule or by itself: no workflow, timer
or switch starts a release, and a release the person has not decided on does not exist.

**Owner.** The release owner is accountable for a release from staging until it is live and watched, or until it is
withdrawn and cleaned up. The publish (step 4) happens on the owner's go.

**Landing.** Release work in this repository lands like every change (AGENTS.md, "Review, verification and landing"):
on a local branch, after the quick check and a fresh-context review's MERGE, with `just land`; the branch and the worktree
are deleted the same turn. Work in the signer repository follows that repository's rules.

## The flow

| # | Step | What happens | Recipe |
|---|---|---|---|
| 0 | Preflight | This clone is exactly `origin/main`: no local-only tag, nothing unpushed, no uncommitted change. | `just release-preflight` (exists) |
| 1 | Stage | One build action makes every binary for one commit (the Windows zip, the Quest loader, the Quest APK, and the combat APK when there is one) into a staging directory. Nothing is public. The Quest APK is repacked from the locally built loader, not from a loader downloaded from a published release, so it can be staged before the publish. No recipe does this yet: `just release-quest-apk` downloads the loader from the release asset. | (no recipe yet) |
| 2 | Coming | A webhook message "vX.Y.Z coming" with the contents. The webhook URL is the input `NEVR_RELEASE_WEBHOOK`, an environment variable the recipe reads. It is never a path into a machine's files or `.env`. Prior art, by name only: the echovrce-ops nakama-release runbook, whose webhooks are a hard gate before deploy. | (no recipe yet) |
| 3 | Checks | On the staged set, only: signing, hashes, and the manifest entry. No device or gameplay test runs before the publish: release tests run after the release is cut, signed and published, on the distributed bytes. | (no recipe yet) |
| 3f | Failure branch | A check fails: delete the staging directory, and send a short "not this time" on the same webhook. | (no recipe yet) |
| 4 | Publish | On the owner's go: `gh release create vX.Y.Z --prerelease <files…>` creates the tag, the release and all its assets in one step. A release is published as a pre-release and is never left as a draft; there is no "assets later". Promoting it to stable is a separate act ("Names"). | (no recipe yet) |
| 5 | Manifest | The signed manifest lists the release. | (no recipe yet) |
| 6 | Quest APK | After the release is published: the APK goes to the release host. | `just publish-quest-apk vX.Y.Z` (exists) |
| 7 | Test the release | Starts by proving the bytes: download exactly the files the published, signed manifest names, check each file's sha256 against the manifest, and refuse to test on a mismatch. Then install from the published release through the normal install path (the path a player takes) and run the checks below on the installed bytes. Tests run only after the signed pre-release is posted. | (no recipe yet) |
| 8 | Announce and watch | The announcement goes out, reports are watched, and every transition is logged. | (no recipe yet) |
| 8w | Withdraw | If the release goes bad: withdraw it and clean up. A failure found by step 7 goes to a patch release, not a re-cut of this one. | (no recipe yet; by hand: `gh release delete vX.Y.Z --yes`) |

Steps 1 to 3 touch nothing public. Step 4 is the only point at which a tag or a release is created, and it is never run
before the staged set has passed step 3.

KNOWN-WRONG #1865: the signer ("Sign", below) replaces the assets of a GitHub draft and nothing else, so a release signed after
it exists has to be a draft first. The rule above is the end state: a draft is published as a pre-release or deleted in the same
run, and none is left standing.

**Test the release (step 7), for a combat release:**

- Windows: enter the combat area and confirm it looks right; open the combat terminal, pick a new weapon (one past the last
  four), and confirm its particle effects show.
- Quest: enter the combat area and confirm it looks right; open the terminal, pick a new weapon, fire it, and confirm it looks
  right.
- Other system tests as the owner lists them.

A run whose hashes do not match the manifest is not a release test. A failure found here goes to a patch release (the next
version through the same flow). The published release is not edited.

The recipes for steps 1, 2, 3, 3f, 4, 5, 7 and 7w do not exist yet. Until they do, the release is run by hand, one step at a
time, under the owner's go.

## Names

- **Version:** plain semver, `X.Y.Z` (no leading zeros, `tools/release_asset_names.sh` `release_tag_regex`). It is computed,
  not chosen: `python3 tools/next_release_version.py` prints it from the feat, fix and perf commits (a breaking change counts
  only on those types) since the newest `vX.Y.Z` tag reachable from `origin/main` (`docs/standards/planning.md`, "Release
  versions"). Every other build stamps `<next>-dev.<N>+<sha>`, where `<next>` is the release the commits since the highest reachable tag lead to (`tools/next_release_version.py`), which sorts after that tag and before `<next>`; it is never
  released.
- **Tag:** `vX.Y.Z`, annotated (`git tag -a vX.Y.Z -m "X.Y.Z"`), on `origin/main`. Created by step 4, never before it.
  **A patch release of an older version** is the one exception: when `main` has moved on and the fix has to reach players
  without the changes since, the release is cut from a branch `release/X.Y`, made at the line's newest tag, that holds only the
  fix, and the tag sits on that branch's tip, so it is not an ancestor of `main`. v6.16.5 is the v6.16.4 commit plus
  one fix, cut from `release/6.16`; its version is the next patch of the 6.16 line. The same fix also reaches `main` through its
  own landed commit. `next_release_version.py` counts from the newest tag reachable from `origin/main`, so a patch-branch tag
  is not its base.
- **GitHub release title:** the tag, `vX.Y.Z`, and nothing else.
- **Pre-release or release:** the flag is the only difference. Promoting a pre-release
  (`gh release edit vX.Y.Z --prerelease=false`) changes no byte and fires no workflow. Nothing in a file depends on the flag.
- **No `-rc` tag.** `release_tag_regex` accepts only `vX.Y.Z`, and a published tag is never reused.

## Assets

Three files for the GitHub release. The list is `release_asset_names` in `tools/release_asset_names.sh`; the guard, the draft
attach, the workflow and `tools/tests/test_release_assets.py` all read or check that one list, so the names below cannot
drift from the build.

| file | audience | holds |
|---|---|---|
| `nevr-runtime-vX.Y.Z-windows.zip` | players on Windows and people running a dedicated server | `BugSplat64.dll` (the host), `nevr-runtime.dll` (the runtime), `echovr_server.exe`, `install-nevr-runtime.exe` (the core installer; all stripped, debug info split off), `install.ps1`, `uninstall.ps1`, `quest-diagnose.ps1`, `README.txt` (the install steps and the dedicated-server steps), `SIGNING.txt`, `SHA256SUMS` (the files inside the zip: `install.ps1` checks `install-nevr-runtime.exe` against it, and the core checks both DLLs against the signed manifest). The zip holds one more copy of the installer under an older name ("The installer's old name"). The zip has no `plugins/` entry: a zip holds no empty directory. |
| `nevr-runtime-vX.Y.Z-quest-libovrplatformloader.so` | Quest packagers | the Quest sentinel library, a loose ELF (attested; not Authenticode) |
| `nevr-runtime-vX.Y.Z-quest-runtime.so` | the Quest's own update (the core installer, kind `quest-runtime`) | the Quest runtime library `libnevr-runtime.so` under the release's name, a loose ELF, not stripped (attested; not Authenticode) |

There is no top-level `SHA256SUMS` and no `RELEASE-NOTES.md` asset. The **release body** is short: a header, one line on what
is new for players, and one line per file. `python3 tools/package_release.py notes` renders it from
`tools/package-release/RELEASE-BODY.template.md` ("Write the release body"). It holds no hash: the zip's own `SHA256SUMS`,
the signature and the attestation carry integrity.

Not release assets: the `.tar.zst` archives and the `.dbg` symbol files (workflow artifacts, 7 and 90 days), and any Quest APK.

**A draft built before the runtime asset (two files, no `nevr-runtime-vX.Y.Z-quest-runtime.so`).** Such a draft is "not
built" to the guard (`tools/release_already_built.sh` lists the three names and reports the missing one as `false`), so a
run started on its `published` event rebuilds and re-uploads over the files already signed. Do not publish a draft built
before this change. Delete the draft (`gh release delete vX.Y.Z --yes`, while it is still a draft) and dispatch the build
again on the tag, so the draft carries all three names before the signer runs.

**The signed Windows zip lives on the GitHub release.** Quest APKs are published outside GitHub.

## Sign

Signing is a separate pipeline in `thesprockee/release-signer` (the nEVR Signer GitHub App and the signing service). The build
signs nothing. The signer reads a release's files, signs the PE files and scripts in them, and puts the files back under the
same names. The signer's workflow `sign-release.yml` is dispatched with the tag, and it replaces the assets of a **GitHub
draft** only; it never writes a published release and never flips the pre-release flag. It needs the signer's GitHub App
installed on this repository, and the signing credentials; both are the owner's. It also takes `dry_run=true`, which writes
nothing.

Step 3 (Checks) needs signing of the **staged** set before step 4 publishes it. The current signer does not sign a staged
directory: that is (no recipe yet), and it is the open item for this flow.

Check a signed file as `SIGNING.txt` in the Windows zip says: `Get-AuthenticodeSignature` status `Valid`, or
`osslsigncode verify` with both `-CAfile` and `-TSA-CAfile` set to the Microsoft Identity Verification Root 2020
certificate. The attestation covers the bytes CI built; for a file the signer replaced, the Authenticode signature and the
signer's decision record are the evidence for the new bytes.

Local signing: `just sign` signs a local `dist/` with the private CA in `certs/`, for development builds only. It is never a
release signature.

The checks that the signed zip must pass, which step 3 applies to the staged set:

- `sha256sum -c SHA256SUMS` inside the unzipped signed zip, in a new, empty directory.
- `python3 tools/pe_version_info.py check --dll <BugSplat64.dll> --runtime-dll <nevr-runtime.dll> --exe <echovr_server.exe>`
  exits 0 on the signed files: signing must leave the VERSIONINFO as the build wrote it.
- Each `NEVR-BUILD` literal (one per DLL) is exactly `NEVR-BUILD X.Y.Z <the tag's commit, 40 hex>`
  (`git rev-parse vX.Y.Z^{commit}`), read with `strings -a <dll> | grep -a '^NEVR-BUILD'`.
- The manifest entry for the release: (no recipe yet).

## Attestation

Today the `publish` job in `.github/workflows/build.yml` attests every release asset, and the symbol files, to the commit it
built (Sigstore, keyless). Its permissions are `id-token: write`, `attestations: write` and `contents: write` (the upload);
the job installs nothing and runs no repository code. To check one asset:

```sh
gh attestation verify <file> -R EchoTools/nevr-runtime
```

The attestation covers the unsigned build output CI attested, not a file the signer replaced. For a replaced file the
evidence is the Authenticode check and the signer's decision record. So `gh attestation verify` exits non-zero for the signed
zip (`HTTP 404: Not Found` from the attestations API) and still exits 0 for the Quest library, which the signer does not
replace; that failure is the signer's work, not a bad release, and the checks on a signed set do not run it.

## Immutable releases

With the repository setting on, once a release is published its tag cannot be moved or deleted and its assets cannot be
changed, added or deleted; the title, the notes and the pre-release flag can still be edited. GitHub then attaches a release
attestation (tag, commit and assets) that `gh release verify` checks. This is why **a bad asset is never swapped**: the fix is
the next version, and the tag name of a published release is never reused.

**The setting is on** (the owner enabled it for this repository; it applies to every release published from now on). To check
or change it, which is the owner's to do, the steps (GitHub Docs, "Preventing changes to your releases") are: repository
**Settings**, then the **Releases** section, then **Enable release immutability**. It applies to releases published after it
is turned on; it does not touch earlier ones.

## Publish

Only from the staged set that has passed step 3. The tag and the publish cannot be undone.

```sh
gh release create vX.Y.Z --prerelease <staged files…>     # step 4: the tag, the release and all its assets, in one step (no recipe yet)
```

Step 4 is the only creation of a tag or a release. The release body is written from the signed files (see "Write the release
body"), and the release is checked with:

```sh
gh release verify vX.Y.Z -R EchoTools/nevr-runtime                       # needs immutable releases on; GitHub CLI 2.81.0 or newer
gh release verify-asset vX.Y.Z <file> -R EchoTools/nevr-runtime          # a local file against the release's asset
```

The Quest APK is not a release asset. Its host publish, `just publish-quest-apk vX.Y.Z`, puts the APK on the release host, and
the signer refuses it unless the release is already published, so it follows step 4 (step 6). See "The Quest APK" for the
build, which needs the tag on origin before it runs.

## Write the release body

The release body is a header (`# nEVR X.Y.Z`), one line for players, and one line per file in the release. By hand, after the
last signing pass:

```sh
S="$(mktemp -d)" && gh release download vX.Y.Z -D "$S"                # a new, empty directory
N="$(mktemp -d)/RELEASE-BODY.md"                                      # a new file outside $S
python3 tools/package_release.py notes --assets "$S" --out "$N" --base <previous tag> --rev vX.Y.Z
gh release edit vX.Y.Z --notes-file "$N"
gh release view vX.Y.Z --json body --jq .body
```

`notes` refuses unless `$S` holds exactly the release's assets (the three names in the table above). It takes the version and the commit from the `BugSplat64.dll` and
`nevr-runtime.dll` inside the zip (they must agree), so the body cannot describe another build.

The player line is the authors' `release-headlines/` files, or the fixed "Fixes and internal changes." The commits never write
it: a line guessed from `feat` subjects read as a player-facing change twice when the change was behind a setting that is off
or internal (#1444). Read the line against the landed commits' messages before publishing. The body of a published release stays
editable ("Immutable releases"); the assets do not.

**Headline files.** A commit that changes what players see adds `release-headlines/<issue-or-topic>.txt`: one line, 1
to 200 characters, one plain sentence a player would understand about that change only, written with the change, with a
full stop added if it has none (or `!` or `?`). `notes` builds the player line from the files that exist at `--rev` and not at
`--base`, joined with one space in file-name order (at most 600 characters). A path present at the base tag is old by
construction, whatever its content, so no earlier release's sentence rides along. A file with another name (a letter or digit,
then letters, digits, `.`, `_`, `-`, then `.txt`; `release-headlines/README.md` is the one exception), an empty file, a file
with more than one line or a line over 200 characters, or `release-headline.txt` at the rev fails `notes` and names the file;
a joined line over 600 fails it and names the files joined; none falls back silently. A path that already exists at the base
tag is never read, so a new change uses a new file name (a reused name is dropped, not refused). A test
(`tools/tests/test_release_headlines.py`) fails a tree that holds `release-headline.txt`, and `notes` refuses it at the cut
as the backstop. A successful `notes` writes one JSON line to stderr (`"event":"headlines"`, with `used`, `line`, `base` and
`rev`). The commit that adds a fragment also deletes the fragments present at the newest `vX.Y.Z` tag
(`git ls-tree -r --name-only <newest tag> -- release-headlines/`). A fragment left behind is harmless, since a path present at
the base is never read.

## The installer's old name

The core installer is `install-nevr-runtime.exe`; that is the only name this repository's scripts, README and docs use. The
zip also carries `nevr-install.exe`, the same bytes under the name outside callers (the launcher, and any other program that
runs the installer) used before. It is a copy, not a second build: `.github/workflows/build.yml` builds the installer once and
copies it once in the packaging step, `tools/package_release.py` refuses a tree where the two are not the same bytes (the
signer signs each entry separately, so they differ after signing), `tools/verify_symbols.py` checks the copy through the new
name's symbol file, and release-signer lists `install-nevr-runtime.exe` as an optional entry, so the signer must have that
change before a build that carries the new name is signed. The old name is removed in the first release after the launcher and
every other outside caller have confirmed they use the new one. The removal is a commit that deletes the copy in the packaging step,
its gate in `package_release.py` and `verify_symbols.py`, the signer's optional entry and this paragraph.

## The Quest APK

The APK the manifest lists as `quest-apk` is a repack of the reference combat build, so no workflow builds it. Its recipe is
`just release-quest-reference-apk`, asked for by that name: the default `just release-quest-apk` builds the arena APK (below,
docs/adr/0047). Its input is the pinned combat base (the final-1116 base: the wave-2 base with the release's APK delta in place, `REFERENCE_APK_SHA256`), the recipe's argument, which defaults to `NEVR_QUEST_REFERENCE_APK`: `tools/quest_release_base.py` refuses any other file
(its sha256 is pinned there) and renames it to this package first. The store APK carries none of the reference build's
combat entries (script libraries, `libassetpatch.so`, the reference `libvrapi.so`, `assets/afk_default_on.txt`), and an
APK repacked from it has no combat (#1994). From a clone whose HEAD is the release tag's commit, after the tag is on origin
(`tools/release_preflight.py --tag vX.Y.Z` refuses otherwise):

```sh
just release-quest-reference-apk vX.Y.Z   # build/quest-release/vX.Y.Z/nevr-runtime-vX.Y.Z-quest.apk and its .sha256
```

The repack keeps the reference build's own `assets/afk_default_on.txt` (`android-repack-apk`'s `default_on`, default
`source`): on kotovr's final-1116 base that is his complete list, TEST switches included, which the bullets need. With
`default_on=repository` it writes this repository's `tools/quest-afk-default-on.txt` instead, which leaves out every switch
the reference source marks TEST ONLY (`tools/internal/afkdefaulton`, each name with the source line). Either way the signed
APK is checked to carry exactly the chosen list (`build/go-tools/quest-default-on`), and the build's identity is written
beside it as `<apk>.identity.json`: the APK's and the source's sha256, which list it carries and that list's sha256, the
variant stamp and the commit. Whether `pfxwarm.on` alone hangs the GPU in the social lobby is untested on this base.
The runtime writes the list into `files/afk` only when no switch file is there yet, so an install that already took the reference
build's list keeps those files after an update; clearing them is a step on the device, not in the APK.

It compiles nothing: the loader in the APK is the release's own asset, so the asset and the APK carry one file. The recipe
downloads the asset (the draft is enough; `gh` is `$GH_BIN`, default `gh`), checks its size and sha256 against what GitHub
recorded for it and `gh attestation verify`, checks that it carries the tag's version and commit, repacks the reference base with
it, and refuses unless the signed APK's loader has the asset's sha256 and the APK holds every entry of the base
(`tools/quest_release_base.py check-release`, which names each missing entry). The APK is signed with the key the maintainer holds
(`tools/quest_keystore.sh`; `just quest-keystore-fingerprint` prints the signer's SHA-256). It uploads nothing. Check the file
(size, `sha256sum`, `unzip -tq`), then publish it from the same clone:

```sh
just publish-quest-apk vX.Y.Z   # puts the APK and its .sha256 on the release host, then fetches both back from the public host
```

The recipe takes the bucket, the public host, the release-signer executable and checkout and a GitHub read token from the
environment and nothing else (`just` loads `.env` into it, and `just release-check` checks every one up front, #1997): `R2_ENDPOINT`, `R2_BUCKET`, `R2_ACCESS_KEY_ID`, `R2_SECRET_ACCESS_KEY`, `RELEASE_PUBLIC_BASE`,
`RELEASE_SIGNER_BIN`, `RELEASE_SIGNER_DIR`, `GH_TOKEN` and `NEVR_RCLONE_REMOTE`. A missing one is a refusal that names it. The
APK goes up through the signer's `put-quest-apk`, which checks that the release is published, that the APK was built from the
tag's commit and that it carries the pinned signer certificate, and writes the object only if absent. The recipe then fetches
both files back and exits non-zero unless each equals the local one in size and sha256. It logs each step to
`$XDG_STATE_HOME/nevr-runtime/publish-quest-apk.jsonl` and never prints or logs a value from the environment.

Where the files land, and which host answers for them, is in `docs/reference/verifying-a-release.md`, "Quest APKs". The
recipe never overwrites a name. Never request the published address before the file is installed: the CDN caches the 200 HTML
answer for that exact address.

The release notes for a build signed with a new key carry one line for Quest players: uninstall the old version first; this
build is signed with the new key (Android refuses an update from a different signer). `put-quest-apk` pins the signer
certificate in the release-signer's `config/`; a new key needs that pin changed there before the publish.

The variant APK (`nevr-runtime-vX.Y.Z-q15t-quest.apk`) is built by `just release-quest-variant-apk vX.Y.Z` from the
same loader asset, stamped with the variant word `q15t`. No release APK carries a plugin library: every combat module is the sentinel's own
(`src/quest/combat/`), and the heap sizes and the render-target pool are set in its early combat step (`src/quest/combat/heaps.h`), before
`android_main` reads them. The combat APK, `just release-quest-combat-apk vX.Y.Z`, is the same repack stamped `combat`.
Each APK names its variant to the sentinel: the repack stamps `lib/arm64-v8a/libnevr_build_variant.so` with the word (`q15t` for the variant APK,
`combat` for the combat APK, `arena` for the arena APK, empty for the release APK and every development APK), refuses any other word, and the sentinel's first log line
(`sentinel_ctor`, field `variant`) reads it back. The folded combat modules run in the `q15t` and `combat` APKs only (`new_unlocks_clear`, a profile fix, runs in every APK).
No library is an argument to either recipe; a path in the place of the store APK is refused. The repack needs the store APK
(`NEVR_STORE_APK`, a file). The timer's `variant_configure` step also needs the Android NDK r30 (`ANDROID_NDK_HOME`, tools/ndk.pin), a vcpkg checkout
(`VCPKG_ROOT`, or the pinned checkout this run fetches before the main release when it is unset; the configure installs the arm64-android ports of `src/quest/vcpkg.json`, which hold the headers the repack's libr15
patcher is built with) and `config/public-defaults.env`, as `just build-android` does. The variant is published with
`tools/publish_quest_apk.py vX.Y.Z --variant q15t`, with no signer call and no manifest entry. Neither APK is in the manifest through this document's flow.

**The arena APK.** Each release also gets `nevr-runtime-vX.Y.Z-arena-quest.apk` (with its `.sha256`): the store APK repacked with
the release's own loader and nothing else, so it has no combat (#2298). It is the default Quest build (docs/adr/0047):
`just release-quest-apk vX.Y.Z` and `just release-quest-arena-apk vX.Y.Z` both build it into
`build/quest-release/vX.Y.Z/arena/`: no plugin library and no plugin manifest are built or packaged, and the repack stamps the word
`arena`. `tools/quest_release_base.py check-arena` refuses the APK, before it is copied out, if it holds any entry of the reference
build (`assets/afk_default_on.txt`, `libassetpatch.so`, a `libvrapi.so` that carries the reference runtime's libr15 checksum
table), `libq15t.so`, the plugin manifest, or a stamp other than `arena`. Unlike
the q15t variant, it is **listed in the manifest**, as the kind `quest-apk-arena` beside the combat `quest-apk` (the reference
build's repack, whose stamp is empty and which installers still take by default, #2662). `tools/publish_quest_apk.py vX.Y.Z --listed-variant arena`
puts it up through the signer's `put-quest-apk --kind quest-apk-arena` and keeps the claim with `--extra-out`. The build needs the
store APK (`NEVR_STORE_APK`) and `just configure`, not the NDK.

## The Quest half of a release

`tools/quest_release_timer.py` finishes the Quest half of a release, by hand, once the release is published: the person who
holds the Quest signing key runs it with `--tag vX.Y.Z`. Nothing runs it on a schedule.

The Quest APK is built from the store game and signed with the Quest signing key, and the R2 credential is the publisher's, so no
workflow can build or upload it. The tool needs the release published, because the signer's `put-quest-apk` accepts only a
published release.

It runs from a clone of the repository that the publisher keeps for it, named by `QUEST_RELEASE_REPO` (default: the clone the script sits in). It fetches `origin/main` itself, and the `checkout` step refuses, as a `refused` record, unless the clone is clean and HEAD is the freshly fetched `origin/main`, or an ancestor of it: a clean clone behind `origin/main` is advanced by a fast-forward-only merge, logged as `checkout_fast_forward` with the old and new sha (#1945). The `tags` step then refuses, the same way, while any tag in that clone is not on origin or points at another commit there (the rule of `tools/release_preflight.py`, which `just release-quest-reference-apk` runs later); the refusal names up to ten of them with their short ids, counts the rest, and prints the shell-quoted remove and restore commands, with the full object id, for each tag it lists.

1. Takes the tag given with `--tag`. A tag that has a `done` record in the log is left alone. A tag that has
   failed three times is not retried: the run writes `skipped_after_failures`, with the step and the part of the last failure, and exits 0.
   `python3 tools/quest_release_timer.py --tag vX.Y.Z --reset-failures` (the tag is required) records `failures_reset` for that
   tag and does nothing else; only the failures after the newest reset count toward the three. Use it after fixing what made a tag fail three times (a build that needed a fix on `main`, say), then run the tag again.
   A dirty or stale checkout, a local tag origin does not have, or a missing credential, is a refusal that is logged and never counts toward the three failures.
2. Builds the release-signer from a snapshot of its `main` (`QUEST_RELEASE_SIGNER_REPO`, a local clone of the signer repository), and reads `verify-manifest --live`. A tag that beta already
   lists needs no release build: the run goes on to the variant (below). Otherwise the beta release must list a `game-data` artifact (the zip the new release carries), whose
   name and size are noted; without one the run fails before it builds.
3. Makes a clean worktree at the tag and waits while two or more `ninja` processes run. Then, in `nevr-builds.slice` (8G), the
   `configure` step runs `just configure` (the vcpkg install that the new worktree lacks), and `just release-quest-reference-apk`
   runs after it.
4. Runs `tools/publish_quest_apk.py` with `--extra-out`: the APK and its sidecar go to R2 and are fetched back from the
   public host, and the signer's claim is kept for the manifest.
5. Builds and puts up the arena APK (below), then dispatches `sign-manifest.yml` in the release-signer repository with `action=publish`, `channel=beta`, that claim as
   `extra_artifacts` and `dry_run=false` (a live publish with no dry run, on the owner's standing word), and watches it.
   A run is accepted only when the jobs that publish (`Commit the manifest record`, `Publish to R2`, `A run that
   published nothing is red`) all concluded `success`; a green run with a skipped one is a failure.
6. Requires `verify-manifest --live` to list the tag on beta, and requires the manifest the public host serves (held to the
   sha256 the signer verified) to list, in the new release, the same `game-data` artifact by name and size. A missing or
   changed entry is a failure, never `done`.
7. Builds and publishes the variant APK (below).
8. Removes the worktree and the signer snapshot by exact path.

Stable stays an owner step (`approve-stable`); the timer only publishes beta. A rollback refuses while a timer run holds its lock; see "Emergency: roll beta back". **Credentials go only where they are used:**
the R2 credential to `publish_apk` and `variant_publish`, and the GitHub token to `publish_apk` and the dispatch. Every other command, the
build included, gets an environment without them. Every step appends a JSON line to
`$XDG_STATE_HOME/nevr-runtime/quest-release-timer.jsonl`, with each credential value replaced by `<redacted>`; a log that
cannot be written fails the run. A failing step exits 1 naming itself, with the redacted tail of the failing command's stderr and stdout (the stdout of `curl`, `gh` and the signer is remote content and is left out), the inputs come from the environment of the run: the R2 credential (`R2_ENDPOINT`, `R2_BUCKET`, `R2_ACCESS_KEY_ID`, `R2_SECRET_ACCESS_KEY`), `RELEASE_PUBLIC_BASE`, `QUEST_RELEASE_SIGNER_REPO`, a local clone of the release-signer repository (`build_signer` builds from its `main`; there is no default), `NEVR_QUEST_REFERENCE_APK` (the reference build the main APK is repacked from), `NEVR_STORE_APK` (a file: the store APK the variant is repacked from), and the Quest build's inputs: `ANDROID_NDK_HOME` (an NDK r30 directory, the one that holds `toolchains/llvm`; its `source.properties` must say `Pkg.Revision` 30.0.16248370, the `NDK_REVISION` of `tools/ndk.pin`), `VCPKG_ROOT` (a vcpkg checkout; optional: when unset the run fetches the pinned one before the main release, and refuses if it cannot) and `config/public-defaults.env` in the clone the timer runs from. A missing one, a `NEVR_STORE_APK` that is not a file, a directory that is no r30 NDK, a set `VCPKG_ROOT` that is no vcpkg checkout, an unset `VCPKG_ROOT` whose pinned fetch fails, or a clone without the defaults file is a `refused` record that names it, before any step runs (the main release cannot be taken back, so the variant's inputs are checked before it is published), and the run exits 1. The R2 credential is never written into the log or into a command.

**The arena APK in the run.** A tag's manifest is published once, so the arena claim goes into the same `extra_artifacts` as the
main one. After `publish_apk` and before the dispatch the timer runs, in the tag's worktree and the build slice:

- `arena_gate` runs `put-quest-apk -h` of the signer it built and looks for a `--kind` flag (the signer takes `--kind
  quest-apk-arena`). A signer without it records `arena_skipped` with the reason `signer_lacks_kind`, no claim is added, and
  the run is the run without an arena APK;
- `arena_build` runs `just release-quest-arena-apk vX.Y.Z`; `arena_publish` runs `tools/publish_quest_apk.py vX.Y.Z
  --listed-variant arena --extra-out <claim>`. The dispatch then carries both claims, the main one first;
- `verify_live` also requires the live manifest to list the arena artifact with the kind `quest-apk-arena` and the claimed
  size and sha256.

From the gate on, a failure of an arena step blocks the dispatch: nothing is published to the manifest, and the `failed` record
carries `part` `arena` and `reason` `arena_blocks_dispatch`. The reason is that a tag can be published only once, so
publishing without the arena APK would lose it for that tag for good, while a blocked run can be fixed and run again (it counts
toward the three tries). A tag the manifest already lists, or whose history has `main_complete`, cannot gain an entry, so those
runs build no arena APK.

**The variant APK.** Each release also gets an unlisted second APK, `nevr-runtime-vX.Y.Z-q15t-quest.apk` with its `.sha256`,
published under the same `nevr-runtime/vX.Y.Z/` prefix and never listed in the manifest. It is the same repack as the main APK
(step 3) from the release's own loader asset, signed with the same key, stamped with the variant word `q15t` (which turns the combat
area on) and carrying no plugin library, so the two APKs of one version can always be compared. The timer builds it
in the same run as the main APK, after the main release is complete (published, listed and verified live):

- `variant_configure` runs `just configure-android` in the tag's worktree, in the same slice as the main build: the Quest build
  tree and its vcpkg ports. For a tag that was already listed the run makes the worktree and the PC configure first;
- `variant_build` runs `just release-quest-variant-apk vX.Y.Z` in the same worktree (it writes `build/quest-release/vX.Y.Z/variant/`).
  Its whole output
  goes to `variant-vX.Y.Z-build.log` in the timer's work directory, a file that is 0600 from the moment it is opened, kept when
  the step fails and removed when the variant is done;
- `variant_publish` runs `tools/publish_quest_apk.py vX.Y.Z --variant q15t`: `rclone copyto --ignore-existing` for the APK and
  its `.sha256`, then the same fetch-back by size and sha256 from the public host. There is no signer call and no manifest
  claim, an object already on the host is never replaced, and only the R2 credential is in its environment.

The variant is always built; there is no setting that turns it off.

A failing variant step never blocks or undoes the main release, which is complete by then. It is recorded as `failed` with the
step (`variant_configure`, `variant_build`, `variant_publish`, or `variant_exists` and the shared `worktree`, `build_slot` and
`configure` when the tag was already listed), the run exits 1, and it counts toward the same three
tries. A failure of a variant step carries the step, the program and its exit code, never a tail of the program's output (the
plugin check prints the plugin's own symbol names): the output of `variant_build` is in the 0600 file the failure names, and
the publish tool's own log (`publish-quest-apk.jsonl`) has the reasons of `variant_publish`. Every `failed` and `refused`
record carries `part`: `main` until the main release is complete (published, listed and verified live), `variant` after it. The timer writes `main_complete` for the tag, once, at that point, and a later run whose tag has it starts as `variant`, so a failure of `build_signer` or `check_listed` on a variant-only retry is the variant's. In the already-listed path `main_complete` is written at once; a tag whose history has no `main_complete` (older records) is `main` until `check_listed` says it is listed, as before. The `skipped_after_failures` record names the step and the part of the last failure, so it says whether the variant or the main release gave up.
`done` is written only when the variant is done, so the next run finds the tag listed and checks the host for the variant pair
(`variant_exists`, below). An exception that no step expected (a broken answer from the host is one of the expected ones) is
recorded as `failed` with the step `unexpected`, naming its class and where it happened and never its text, with `part` as above;
the worktree is removed, the run exits 1, and it counts toward the three tries like any other failure.

`variant_exists` GETs the APK, following no redirect. 404 means it is absent: the variant is built and published alone, in a
worktree of its own that the run removes, with no second manifest publish. An APK that is there (200, not HTML) is listed
only when its `.sha256` is there too, is the one line `<sha256>  <variant name>`, and states the sha256 of the APK as the host
serves it (hashed as it streams in); that logs `variant_listed`, builds nothing and finishes the tag. Any other answer for
either file is a failure.

**One run at a time.** A run that does work takes a non-blocking lock on `timer.lock` in the timer's work directory and holds it
until it ends. A run that finds it held (a second hand `--tag` run while the first is working, say) records `busy`, prints one line
to stderr and exits 0 having done nothing, so it cannot publish twice. `--reset-failures` does no work and takes no lock.

**A completed main release is never run again.** A tag whose history has `main_complete` takes the variant-only path
whatever beta lists: no signer is built, and `check_listed` and the dispatch are not run; the run records
`variant_only` and goes straight to the variant pair check. The variant does not depend on beta, so a rollback, a hand
publish or a hand `--tag` of an older release cannot make the timer publish the main release to beta again. A tag without
`main_complete` and a beta that lists another release takes the full path, as before.

**A half-published or mismatched pair.** When the APK is there and the sidecar is missing, malformed, names another file or
states another digest, `variant_exists` fails naming the two files and which check failed, and it rebuilds nothing. It
says so only when the APK's read was provably complete (its declared `Content-Length` equals the bytes received, and the host
sent them unencoded) and the sidecar's too; a digest that disagrees with a body that ends with the connection, arrives
chunked or encoded, or has no declared length is `could not confirm the answer was complete`, without the pointer to this
repair, and the next run asks again (the request asks for `Accept-Encoding: identity`). The pair is not rebuilt: the
publisher's upload never replaces an object (`rclone copyto --ignore-existing`), so a rebuild could not repair it, and a
different APK at that name is not the timer's to overwrite. A body that came in short of its `Content-Length`, a connection
that broke off or an answer that is not HTTP is not a mismatch: it fails as `the answer broke off` or `no answer`, without the
pointer to this repair, and the next run asks again. The repair is by hand with the publisher's credential (the R2 credential in the run's environment), outside the timer, and it needs a digest that comes from the build that was published, never from the
host: **never copy the digest from the error message into the sidecar**, because that would certify whatever is on the host.
Take the digest from the `local_files` record of the run that built and put up the pair (in `publish-quest-apk.jsonl`; the
run's other records are `start`, `put_variant_apk`, `put_sidecar`, `fetch` and `published`). It gives the sha256 and size of
the build that run published, is written before the upload and is local to this machine; the build's own directory is gone,
because the timer always removes its worktree when a run ends. After confirming that the object on the host has that size,
replace the sidecar with the single line
`<that sha256>  nevr-runtime-vX.Y.Z-q15t-quest.apk`, as `sha256sum` writes it. If there is no such record, or the size
differs, delete BOTH objects from the release prefix instead. Either way, run
`python3 tools/quest_release_timer.py --tag vX.Y.Z --reset-failures` and let the next run check the pair again (an absent APK
is built and published as above).

Run one tag by hand, from a clone of the repository, with the environment above set:

```sh
python3 tools/quest_release_timer.py --tag vX.Y.Z
```

## Game-derived packages

A package derived from the game's own files (a content pack, the EchoCombat combat pack included) follows these rules:

- It is hosted only on the CDN and listed in the signed manifest (`docs/reference/verifying-a-release.md`).
- It is never a GitHub release asset and never a workflow artifact of a public repository.
- It is never in the Windows zip. `tools/package_release.py` seal refuses any file outside its list.
- It is built in a private job, never in a public workflow.

Plugins that carry no game bytes may be a workflow artifact.

## Windows runners

Every build runs on `ubuntu-latest`, except one hand-started workflow that uses a Windows runner:

- `.github/workflows/defender-scan.yml` measures the release zip with Microsoft Defender. It signs nothing and is not part of
  the release.

No other workflow may use a Windows runner. `tools/tests/test_workflow_action_runtimes.py` checks that set.

## The manifest and the beta channel

Installers read `channels.beta` from the signed manifest. The release-signer's `sign-manifest.yml` publishes the manifest
(`action=publish`, `channel=beta`). Publishing a staged release's manifest entry is step 5 of the flow and has no recipe yet;
until it does, the publish is dispatched by hand with that workflow.

A publish to another channel names it in the workflow's `channel` input. `tools/rollback_beta.py` sends `channel=beta` only, so any
other name is dispatched by hand: `gh workflow run sign-manifest.yml -R thesprockee/release-signer --ref main -f action=publish
-f tag=<vX.Y.Z> -f channel=<name> -f extra_artifacts=<the listed claims as JSON, from `release-signer listed-claims --tag vX.Y.Z
--live`> -f override=false -f dry_run=true`, then the same with `dry_run=false` once the dry run is read. Whether the release signer
accepts a name other than `beta` is decided in `thesprockee/release-signer` and is not checked from this repository.

## Emergency: roll beta back

When the release beta points at is bad, `tools/rollback_beta.py` publishes the manifest again with beta on an earlier release
the manifest already lists. It uses the same `sign-manifest.yml` publish (`action=publish`, `channel=beta`, in the
release-signer repository), and `override=true` goes into the dispatch only when the target is lower than beta. A bad
published release is never edited or deleted ("When a published release is wrong"); the rollback only changes which release
new installs get.

**Before you run it.** The target must be the last build known good, and it must list what its players need. The plan the tool
prints names every artifact of the target with its size: read it for the Windows zip, the Quest APK (`kind` `quest-apk`), the
game data and any content pack. The tool refuses before it changes anything unless the claims it hands the publish equal the
target's non-GitHub artifacts by name, and each entry is what the manifest lists. Check too that the fault is in the build: a
fault in the manifest, a service or a player's own files is not cured by moving beta.

**Where, and as whom.** Run it from a clean checkout of nevr-runtime `main`, on the machine that runs the Quest release timer,
because it reads that timer's lock (`timer.lock`, in the timer's work directory) and refuses while a run holds it. The account
`GH_BIN` runs as must be able to dispatch workflows on the release-signer repository. When `GH_BIN` is unset the tool uses
`gh`, which must be signed in as that account. The manifest host's public base is `RELEASE_PUBLIC_BASE`, which the tool
requires (the host is named in `docs/reference/verifying-a-release.md`, "Quest APKs"); the tool refuses loudly if it is empty. The release signer is `RELEASE_SIGNER_BIN` with `RELEASE_SIGNER_DIR`, or
else `QUEST_RELEASE_SIGNER_REPO`, a local clone of the signer repository.

```sh
export RELEASE_PUBLIC_BASE=...   # the manifest host's public base, see docs/reference/verifying-a-release.md
python3 tools/rollback_beta.py vX.Y.Z --dry-run
python3 tools/rollback_beta.py vX.Y.Z --live --yes
```

Always run the dry run first. The live run refuses while a run of `tools/quest_release_timer.py` holds its lock or a
`sign-manifest.yml` run is in progress, reads beta again, dispatches the publish and verifies it. Do not start the timer while
a rollback is under way: the tool checks the lock once and does not hold it. Each step appends a record to
`$XDG_STATE_HOME/nevr-runtime/rollback-beta.jsonl`; no token, credential or host is printed or logged.

**Ship the fix.** The fix reaches beta through a new release cut through the same flow as any release. The bad release's tag is
never reused.

**False alarm.** If the rollback was a mistake, `python3 tools/rollback_beta.py vX.Y.Z --live --forward --yes` with the release
you rolled back from puts beta back on it. Run the dry run first.

## When a published release is wrong

Do not edit its assets and do not delete its tag. Say so in the notes (editable), cut the next patch version through the same
flow, and promote that one.

## Sources read for this file

- GitHub Docs, "Immutable releases": https://docs.github.com/en/code-security/supply-chain-security/understanding-your-software-supply-chain/immutable-releases
- GitHub Docs, "Preventing changes to your releases": https://docs.github.com/en/code-security/how-tos/secure-your-supply-chain/establish-provenance-and-integrity/prevent-release-changes
- GitHub Docs, "Verifying the integrity of a release": https://docs.github.com/en/code-security/how-tos/secure-your-supply-chain/secure-your-dependencies/verify-release-integrity
- GitHub Docs, "Using artifact attestations to establish provenance for builds": https://docs.github.com/en/actions/how-tos/secure-your-work/use-artifact-attestations/use-artifact-attestations
- GitHub CLI manual, `gh release verify-asset`: https://cli.github.com/manual/gh_release_verify-asset
