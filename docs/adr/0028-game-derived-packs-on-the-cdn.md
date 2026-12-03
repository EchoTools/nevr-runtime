---
# atwd read contract
read: whole
read_via: cat docs/adr/0028-game-derived-packs-on-the-cdn.md
audience: all
areas: [pc-cdn-content, release-packaging]
summary: Game-derived packs are proposed to live on the CDN and in the signed manifest only; the runtime serves an installed one.
---

# ADR 0028: game-derived content packs live on the CDN and in the signed manifest, never on a release page; the runtime serves one once it is installed

Status: proposed. Tracking issues: #1585 (the installer's fetch and placement) and #1424 (the runtime serves an installed pack). Builds on ADR 0012 (the nevr root), ADR 0019 decision 8 (a plugin carries no game-derived bytes) and ADR 0023 (the manifest chain and its artifact kinds). Decision 5 is built (`src/runtime/content/content_pack.h`); decisions 1 to 4 (the manifest kind, the release rules, the private build job, the plugin workflow) are not built by this repository's code.

## Requirement
A mod that changes the game's data (EchoCombat's gear is the first) reaches players and server hosts with nEVR, and:
1. No game-derived byte is published by this repository. A pack is built from a stock install's manifests and carries rewritten game assets; it is hosted on `evr.echo.taxi` and listed in the signed manifest, and nowhere else.
2. A player with a pack finds servers that match. A pack is served once installed, and every server runs nevr-runtime and carries the pack, so installing one does not split a player from the servers. Removing the pack's folder runs the game stock.
3. Nothing unverified is applied. The check is split by who holds what (decision 5). The installer places a pack only when the signed manifest names it (sha256, size), its path is `packs/<name>`, and the player's own stock manifests hash to `requires_stock_manifest_sha256` (`docs/reference/content-pack-hosting.md`, "Fetch and place", steps 3 and 4; not built, #1585). The runtime holds no signed manifest and serves what is in `content\<id>\` only when every file hashes to the pack's own `content.json` and each stock manifest the pack replaces hashes to its `stock_sha256`; otherwise it refuses the pack whole and the game runs stock (`Decide` in `src/runtime/content/content_pack.cpp`).

## Decision
1. Where a pack lives: the `content-pack` artifact kind (`docs/reference/verifying-a-release.md`, Step 8): platform `windows-x86_64`, name `<id>-<first 12 hex of sha256>.zip`, path `packs/<name>`, a `content_pack` object (`id`, `version`, `requires_stock_manifest_sha256` as a sorted list of one or two hashes, `stock_data_version`, `plugins`). The release-signer writes it (`put-content-pack`, carried forward per id on a publish). A consumer that does not handle the kind skips it.

2. Where a pack never lives: not on a GitHub release page, not in the Windows zip, not as a workflow artifact of a public repository (anyone with an account can download one). `tools/package_release.py seal` refuses any file outside its list and any directory in the tree; `tools/tests/test_release_assets.py` pins the upload globs of every release workflow; RELEASING.md, "Game-derived packages", states the rule.

3. How a pack is built: in a private job, from the PC stock data fetched by manifest, by the pack builder. The job hands the release-signer a file and its sha256. No third-party tool runs on a maintainer's machine.

4. Plugins: a plugin that carries no game bytes may be a public workflow artifact. EchoCombat's three plugins need MSVC (SEH `__try/__except`) and Microsoft Detours, which MinGW cannot build. This repository builds none of them: the PC runtime carries their code under `src/runtime/combat/`, so no workflow builds a plugin on a Windows runner.

5. Served when installed (#1424): the runtime serves the pack it finds at `<root>\content\<id>\`, on a client and on a server (`docs/reference/content-packs.md`); no `config.yaml` entry turns it on or off. Reason: every server runs nevr-runtime and carries the pack, so a client and a server that both have it agree on the game data. To run the game stock, remove `content\<id>\`. The installer fetches and places a pack (`docs/reference/content-pack-hosting.md`); placing it is what turns it on.

6. One pack at a time: a pack's manifest replaces a stock manifest whole (`docs/reference/content-packs.md`, "Not covered"); two packs that change one set need a merged manifest, which nothing makes.

## Consequences
- The zip, the release page and the public workflow artifacts contain no game bytes, so a takedown or a licence question touches the CDN object and the manifest line only.
- A consumer cannot learn from the manifest whether `requires_stock_manifest_sha256` is true; it compares the values with the player's own install before it applies anything. The release notes state it as a claim.

## What is not known
- The stock inputs of the private build job: the pack is pinned to the PC data (`_data/<data_version>/rad15/win10`: the two stock manifests and their packages). The signed manifest's `game-data` kind lists `android-arm64` data only (`_data/<data_version>/rad15/android`), which cannot stand in for it. The job fetches the PC data by manifest, so a PC `game-data` artifact (written by the release-signer) has to exist before a pack can be built.

- Whether the pack builder needs the stock package files as well as the manifests: the repack code links and stats them (EchoCombat's vendored EvrFile `manifest/repack.go`, `QuickRepack`); the first private run settles it.

- A two-client match with a pack active has not been run.
