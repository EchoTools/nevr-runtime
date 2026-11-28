<!-- moved from ADR 0049, lines 119-128 (Q3): Resolution rules per target kind: spec looked up when building loadcheck -->
### 4. Resolution: in what the player has

| Target | Resolves when |
| --- | --- |
| PC script | the name is in the pinned stock folder list (the one definition of a stock script for this check: the game loads a file, not a manifest record, and the runtime gate asks the same question of the files on disk; `scriptgate.LoadStock`'s stock-manifest set is replaced by it for resolution, and the plan measures whether the two sets are equal), or the label's own `scripts` list names it and its `stock_source` resolves (ADR 0045 decision 4; the registrar's rules, `src/cdn/cdn_scripts.h`), or a content pack the release ships serves it |
| Quest script | `lib/arm64-v8a/lib<name16>.so` is an entry of the APK the release lists for that player. Every APK a release lists is checked on its own: a player installs one |
| Redirect library | `lib<hash16><tail>.so` is an entry of the same APK, and so is its stock twin `lib<hash16>.so` (the repack's own rule, `StageLibs` in `tools/internal/questrepack/scriptlibs.go`: a redirected library needs the store library it redirects) |
| ELF `DT_NEEDED` | an entry of the APK, or a name of the NDK's system library list for the game's API level (the NDK's own `stable APIs` list, pinned as `tools/game_ndk.pin` pins the NDK) |
| PE import | a member of the zip, an API set, or a system DLL of the Windows versions the game runs on (a pinned list; HYPOTHESIS: the System32 names of Windows 10 1809, the oldest the game is documented on, not checked) |
| Quest runtime library | `lib/arm64-v8a/<name>` is an entry of the APK, where `<name>` is the `NEVR-RUNTIME-LIBRARY` literal the sentinel carries, when the sentinel imports the shim's `android_dlopen_ext` (ADR 0049, rule D7). A sentinel that imports it and carries no readable literal is `UNREADABLE`; one that does not import it loads no runtime and has no target |
| Quest packaged plugin | `lib/arm64-v8a/<file>` is an entry of the APK, for each plugin `file` that `lib/arm64-v8a/libnevr_plugin_manifest.so` names, enabled or not (ADR 0049, rule D7). A manifest the loader's parser refuses (`src/quest/plugin/packaged_plugins.cpp`, `ParseManifest`) is `UNREADABLE` |

### 5. Inputs the release packager cannot write

The release packager writes the Quest plugin manifest in writePluginManifest and manifestBytes
(tools/internal/questrepack/checks.go lines 96 to 150). It cannot write the four inputs below, so they do not block rule D7 (ADR 0049).
Each one is pinned by TestManifestUnreachableInputsPinTheAnswer (tools/internal/loadcheck/plugin_manifest_test.go), which records
what this check answers. The test does not say the check agrees with the loader.

| Input | Why the packager cannot write it | This check's answer |
| --- | --- | --- |
| a number too large to be finite, in an unknown key | the only number the packager writes is Schema, the constant 1 (checks.go lines 79 to 89; tools/internal/questrepack/consts.go line 10) | accepted (no line) |
| a number too large to be finite, in schema | the same | UNREADABLE |
| a byte-order mark first | the first byte is the encoder's opening brace (tools/internal/questrepack/helpers.go lines 188 to 196; checks.go line 150) | UNREADABLE |
| a NUL byte and more bytes after the document | the encoder writes one value and one newline (Go's encoding/json, stream.go line 235), and the file is those bytes (checks.go lines 146 to 150) | UNREADABLE |
| nesting deeper than 10000 levels | the depth is three: an object holding an array of objects of strings and bools (checks.go lines 79 to 89) | UNREADABLE |

Debt, not unreachable, with no issue filed yet: the packager can write a plugin name that is not valid UTF-8. Go's encoding/json
replaces the invalid bytes with an escaped U+FFFD (encode.go lines 1039 to 1041, through helpers.go lines 188 to 196), and the
name check at checks.go lines 107 to 108 does not look at UTF-8. The manifest then names a file the staged copy does not have.
This check's answer, read from the code and not tested: UNRESOLVED for the escaped name, because the APK holds the raw name.
