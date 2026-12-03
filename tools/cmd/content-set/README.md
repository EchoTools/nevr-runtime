# content-set — the combat set rebuilt from a commit

`just combat-content-set` runs this tool over six external inputs and writes the merged manifest and the set's
`echocombat-set.tar.zst`. One command, the same manifest sha256 every run.

## Inputs (each an environment variable; no machine default)

| variable | what it is |
| --- | --- |
| `NEVR_CONTENT_PACK` | the EchoCombat content pack folder (`content.json` and its files) |
| `NEVR_CONTENT_SET` | the pack's cargo set (`manifest.json.zst`, `blobs/sha256/`, as `cargo-pack` writes it) |
| `NEVR_CONTENT_BASE` | the live v2 manifest (`v2-manifest.json.zst`), in a folder whose `blobs/sha256/<hex>` holds the `combat_content` objects its records name |
| `NEVR_CONTENT_GAME_DATA` | a stock PC data folder (`manifests/` and `packages/`) for the entry map |
| `NEVR_CONTENT_STOCK_DATA` | the stock data the merge's script gate reads (`manifests/`) |
| `NEVR_CONTENT_OUT` | the output folder (git-ignored under `dist/` when pointed there) |

## The merge

- The base is the live v2 manifest without what the set brings. Every `combat_content` entry and label empty whose
  (platform, type, name) the set builds is dropped, and so is every record named by a base script the set does not list.
  The base's `combat_content` scripts are dropped, because the set lists the label's scripts and cargo-merge refuses a
  script both inputs list. The other labels stay whole, and the top-level empties go (cargo-merge refuses them in a base).
- The set must list its scripts; the tool refuses a set that lists none.
- The output tar holds the merged manifest and the objects the merged `combat_content` entries name, under
  `blobs/sha256/`, each taken from the set's blobs first and then from the base manifest's folder (`blobs/sha256/`
  beside `NEVR_CONTENT_BASE`). An object in neither is an error that names it. The other labels' objects are not copied.
  The five android-arm64 `lobby_posters` objects the live base names are not in its blob folder either.
- `provenance.tsv` names each merged entry's source: a `base install` (the stock set lists it), a `pack blob` or a
  `base blob`, or a `GAP` (which fails the run).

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
