<!-- moved from ADR 0049, lines 119-128 (Q3): Resolution rules per target kind: spec looked up when building loadcheck -->
### 4. Resolution: in what the player has

| Target | Resolves when |
| --- | --- |
| PC script | the name is in the pinned stock folder list (the one definition of a stock script for this check: the game loads a file, not a manifest record, and the runtime gate asks the same question of the files on disk; `scriptgate.LoadStock`'s stock-manifest set is replaced by it for resolution, and the plan measures whether the two sets are equal), or the label's own `scripts` list names it and its `stock_source` resolves (ADR 0045 decision 4; the registrar's rules, `src/cdn/cdn_scripts.h`), or a content pack the release ships serves it |
| Quest script | `lib/arm64-v8a/lib<name16>.so` is an entry of the APK the release lists for that player. Every APK a release lists is checked on its own: a player installs one |
| Redirect library | `lib<hash16><tail>.so` is an entry of the same APK, and so is its stock twin `lib<hash16>.so` (the repack's own rule, `StageLibs` in `tools/internal/questrepack/scriptlibs.go`: a redirected library needs the store library it redirects) |
| ELF `DT_NEEDED` | an entry of the APK, or a name of the NDK's system library list for the game's API level (the NDK's own `stable APIs` list, pinned as `tools/game_ndk.pin` pins the NDK) |
| PE import | a member of the zip, an API set, or a system DLL of the Windows versions the game runs on (a pinned list; HYPOTHESIS: the System32 names of Windows 10 1809, the oldest the game is documented on, not checked) |
