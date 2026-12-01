# content-set — the combat set rebuilt from a commit

`just combat-content-set` runs this tool over six external inputs and writes the merged manifest and the set's
`echocombat-set.tar.zst`. One command, the same manifest sha256 every run.

## Inputs (each an environment variable; no machine default)

| variable | what it is |
| --- | --- |
| `NEVR_CONTENT_PACK` | the EchoCombat content pack folder (`content.json` and its files) |
| `NEVR_CONTENT_SET` | the prepared set (`manifest.json.zst`, `blobs/sha256/`) |
| `NEVR_CONTENT_BASE` | the live v2 manifest (`v2-manifest.json.zst`) |
| `NEVR_CONTENT_GAME_DATA` | a stock PC data folder (`manifests/` and `packages/`) for the entry map |
| `NEVR_CONTENT_STOCK_DATA` | the stock data the merge's script gate reads (`manifests/`) |
| `NEVR_CONTENT_OUT` | the output folder (git-ignored under `dist/` when pointed there) |

## The pack's derivation (external input; recorded, not rebuilt here)

- Producer: EchoCombat's own pack tooling (outside this repo), from EchoCombat content pack v2.0.0. The pack's
  `content.json` records the two stock manifests it was built from by their `stock_sha256`.
- Pack: EchoCombat content pack v2.0.0 (`content.json` format 1, id `echocombat`); every file it lists is re-hashed against
  `content.json` by the tool before anything else.
- Game data it was built against: the stock manifests `48037dc70b0ecab2` = `e2ae781d32a7fdea…` and
  `2b47aab238f60515` = `8490bb1d6e15178d…`, byte-identical to the install whose data version is `5932408047` (hash equality,
  not inference).
- Build context: the tree's supported PC build is `b6d08277…a52043` (`src/cdn/combat_script_bundle.h:14`); the pack README
  names "PC build 631547.rad15_live".
- Not established, and stated as missing: the pack tool's exact invocation and version; the pack's own build records name
  neither. The fix for next time: log the argv and tool version beside the output.

## What the recipe needs

`bash`, GNU `tar` and `zstd` on PATH (the tar's flags are GNU tar's), plus the repo's own `cargo-merge` (the `go-tools`
dependency builds it); the tool writes its staging tree under `$NEVR_CONTENT_OUT` and removes it.
