<!-- moved from ADR 0023, lines 389-403 (Q3): Feature-by-feature replacement table for the community installer; lookup for the PR -->
### 8. What replaces each of he_is_the_cat's features

The pull request to that installer removes the first two rows' mechanisms and keeps what players use.

| His feature | What replaces it | Notes |
| --- | --- | --- |
| Discord sign-in, a bot builds a patched APK per player | The `quest-apk` artifact: one APK we sign, the same for every player, whose signer certificate the manifest names | Retired only after #943, #944 and #945 land ("Retirement gate" below) |
| "I already have an APK link" (paste a URL) | Removed at the retirement gate below: an APK that is not the manifest's is not installed | A tester build is a local file, installed with the CLI's `--artifact-dir` (section 3a), never a URL |
| `update.manifest` `add`/`del` of asset files (Graphics Patch and the like) | `content` artifacts (section 4) | #943: our APK carries the Graphics Patch setting, so the first use of his patch list is covered without a patch file |
| `BASE_APK` hash and the two APK mirrors | `quest-apk` of the channel's release | |
| Game data download with resume | `game-data` artifact; resume with `Range`, only a `206` for exactly that range is accepted, then the whole file is hashed from disk | Crafter's installer already does this; the core takes the same rule |
| Installer self-update from GitHub releases | Stays his: the core does not update installers | |
| Maintenance (reinstall data, clear cache, uninstall) | The core's `repair` (re-run the plan with `force`) and the CLI's `uninstall` plan | |
| Enhanced-graphics APK (a second, patched APK) | Removed; the texture setting is in our APK (ADR 0015) | |
