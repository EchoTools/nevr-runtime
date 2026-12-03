---
# atwd read contract
read: whole
read_via: cat docs/adr/0045-cdn-texture-delivery.md
audience: all
areas: [quest-maps-cdn, pc-cdn-content, pc-game-server]
summary: Game textures are served from a CDN cache by calling the game's own resolver with a shadow manager.
---

# ADR 0045: Game textures are served from a CDN cache through the game's own resolver

Status: accepted. Applies to `src/core/resource_shadow.*`, `src/cdn/cdn_*`, `src/quest/cdn/`, the resolver hook in `src/quest/sentinel/resource_request_hook.cpp` and (PC) `src/runtime/patch/plugin_assets.cpp`. Supersedes `docs/adr/0005-cosmetics-cdn-format.md` (v1 `.evrp` tint packages, which write nothing to the game). Amends the cache path of `docs/reference/content-packs.md` and the in-place write of `NEVR_RegisterResourceOverride` for textures. Shares the shadow builder with the plugin-level ABI design.

## Context

The game reads every resource through one function, `CResourceManager::FillResourceFileRequest` (echovr.exe `0x140fa1fe0`, libr15.so `0x25439f0`): it binary-searches the package manifest for an (on-disk type, name) pair and fills a read request (file handle, chunk, offsets). The base loads, archive loader, streamed mips and forced full mip load all call it (4 functions on PC, 6 call sites on Quest). The runtime hooks it on both platforms. A texture is two entries under one name, each named by its on-disk type: buffer 0 is a descriptor, buffer 1 is the pixels (`src/runtime/patch/resource_buffer_key.h`). Sizes are properties of the stock game data and differ between PC and Quest.

Moved: `docs/audits/2026-11-26-quest-poster-resource-reads.md`.

## Decision

1. **The seam is the resolver.** Serve a CDN buffer by calling the game's own function with a **shadow manager** in place of the live one: a 16-byte manager and a manifest in the engine's layout (`src/core/resource_shadow.h`), built from the cache's records. The engine fills the request and its own reader reads our file into a buffer its own allocator makes. No new hook: the resolver hook exists on both platforms. The shadow builder is shared with the plugin-level package registry.

2. **Precedence: CDN, then stock, then plugin packages.** A CDN entry is a deliberate, published replacement of a stock name and is served before stock. A plugin package never replaces a stock name: one that collides with stock is refused, so a server and its clients resolve a name to the same bytes.

3. **One process-wide chunk-index counter, first value `0x01000000`.** Shadow chunk words start above the stock manifest's 10,304 chunks because the engine's block cache is keyed by chunk index alone: a cached block of one shadow would be served as another's. Every shadow in the process (CDN, plugin packages, a CDN republish) takes indices from one counter that never repeats a value; a build that finds fewer than it needs below `0x08000000` takes none and fails. Below that limit `index * 0x10` stays under 2^31, so the game's index multiply lands on the same entry in 32 or 64 bits, signed or unsigned.

4. **The manifest supersedes ADR 0005's.** One JSON document keyed `(platform, on-disk type, name)` (`src/cdn/cdn_manifest.h`), any on-disk type, published as one zstd frame (`manifest.json.zst`) whose header states the content size. The client decodes with the libzstd the runtime already links (not the game's `CSysCompression`, which needs the engine's allocator and function table before the engine runs) and holds the declared size to the device's memory before decoding. Records of 0 bytes go in `labels.<label>.empty`, each with its `platform`, and mount on the label's first chunk (`Mount`, `src/cdn/cdn_store.cpp`; rules in `ParseManifest`). The schema version stays 1: an older client reads the label-level list as an unknown key and mounts what it mounted before. The client decides how to read a manifest from its bytes, never its name: a body beginning with the zstd magic `28 B5 2F FD` is decoded as above, any other body is read as JSON text under the same text limit (`ParseManifestBody`); a path in `assets.manifest` is checked only as a path (relative, plain characters, no `..`). A blob is one stock-format chunk: one zstd frame whose decompressed bytes are the buffer.

The runtime never decompresses a blob; the SHA-256 of the stored frame proves it is the published one.

A label may list `scripts`: entries `{name, platform, stock_source, stock_sha256}`, each served from a copy of the player's own stock file made on the device under the new name; no script byte travels. An entry carrying anything else (edits, frame fields, a stock-hash name, a duplicate platform and name) refuses its label whole (`ParseManifest`, `cdn_refused`). A label whose CScriptResource records name a script that is neither on the device nor held from its own `scripts` list is not mounted (`script_undelivered`), at the boot mount and at a fetch alike, because the game has no existence check before a script load (`src/cdn/cdn_script_gate.h`).

5. **The host is `cargo.echo.taxi`, bucket `nevr-cargo`.** `blobs/sha256/<hex>` (immutable), `v2/manifests/<sha256>.json.zst` (kept by hash), `v2/manifest.json.zst` (current copy, short cache; the manifest every client of this schema reads by default). `v1/` stays for clients built before labels carried `scripts`. A client whose CDN answers HTTP 404 for `v2/manifest.json.zst` reads `v1/manifest.json.zst`, holds its labels (`lobby_posters`) as before and logs one Info `cdn_manifest result=fallback`; a 5xx or a timeout is a failed manifest fetch, never a fallback, and a config that names its own manifest never falls back.

6. **Objects are appended to a few store files and hashed once.** A blob streams into `store-<n>.pack` (at most 4 GiB: the engine's chunk offset is 32 bits) while it is hashed; its frame header is checked against the record (`cdn_validate.h`). Index, boot and mount details are in `src/cdn/cdn_store.cpp`.

7. **Never block a client's boot, except to fetch the boot-only labels its cache does not hold.** At boot the runtime mounts what the cache holds with no network, fetches in the background on a client only, and mounts what arrives. A first launch may show the stock texture; a second shows the CDN texture from its first load with no request. Every request of a CDN key reads the CDN file; there is no served-once latch. A boot-only label (client: `combat_content` and every label with `scripts`) is mounted only as the boot set had it: what arrives later is stored and mounted at the next start. Reason: a client on another combat set than its server's cannot play that server's combat sessions, because the records decide what a session simulates. A client fetches its boot-only labels before the game reads its first resource only when its cache does not hold them whole or an earlier run marked a newer set, only for a label it serves and the run does not refuse, and never on the last start of a self-update trial. The wait ends when an object delivers no byte for 15 s, at the manifest request's own transfer bounds, or at a ceiling of 120 s. A client whose cache holds them, a label off by config, a refused label and a run with no boot-only label make no request before boot. A dedicated server fetches its labels before its boot set (decision 10). Amended by ADR 0048 (the next-launch mount is changed for the maps a session fetched; see ADR 0048 decision 16).

8. **Limits come from the device and the manifest, never from a constant** (`src/cdn/cdn_limits.h`). The manifest text, entry count, one object's size, the storage a plan may add and the store files held open are each a share of the device's free memory, free space and free descriptors, read when the run starts; a missing fact stops the run with its name. Constants are only what a format defines (`src/cdn/cdn_format.h`). Every memory-based bound goes through one reader (`src/core/device_memory.h`).

A label is planned whole or skipped whole, with the reason named. A payload whose size differs from its stock buffer's still needs its descriptor (the per-binary pair table, `Platform::pairs`).

9. **Label states: defaults in code, config only changes them.** A client reads `kLabelDefaults` (`src/cdn/cdn_plan.h`): `lobby_posters` and `combat_content` are on, `game` (the whole-game label) is required, any other label is off (`kUnlistedLabelState`); `combat_content` is on because a client holds its boot-only labels (decision 7) to play a server's combat sessions (decision 10). A dedicated server reads its own defaults (`kServerLabelDefaults`, `src/cdn/cdn_plan.h`): `combat_content` and `game` on, others off; it fetches only what its session's map and mode need (decision 10). Config (`assets.labels.<label>: on|off|required`, `assets.required_only`) changes states; the manifest never does.

`required` never blocks a level load or a match, and a server cannot require labels of a client.

The one requirement a server makes of a client is the cargo pin of its pin labels (`combat_content`), only in a session on one of six combat levels: the four combat maps of `src/core/combat_level_class.h` and the two pebbles levels (`src/core/cargo_session_pin.h`). Those labels' records decide what a combat session simulates, and two sets split its players. A lobby is not compared: on PC the combat lobby is a sub-level every player loads, Arena players too, so comparing there would split the lobby's Arena players. A client on another set leaves that session with a notice naming the cause and the action; every other session is never blocked. Not guarded: a lobby whose players hold different combat sets, and a custom combat map (`docs/adr/0048-custom-maps-channel.md`), whose level is none of the six. Falsifier for the scope: a session on a level outside the six that reads `combat_content` records, played by a client on another set.

10. **Client textures; server game data on demand.** A dedicated server fetches no texture cargo. At boot it fetches only the boot-only labels (`combat_content`, `kBootOnlyLabels`, `src/cdn/cdn_run.h`) before its one boot set, stored then mounted once from the cache, bounded by `kServerBootFetchMs`; a fetch that ends at the bound or fails leaves the cache's set. A server with no whole set writes `kCargoPinNone` as its pin and states no EchoCombat (features line `reason=no_combat_set`; `nevr_cdn::StartServer`, `ServerBoot`, `nevr_cargo_pin::ServerHoldsSet`), so a client with a set leaves its combat sessions. It makes no background fetch, and its boot set does not change in the run.

When a server learns a session's game mode, and its map when the session names one, it takes the objects they need across every level the mode can load from the manifest, in every label its defaults turn on (`game` included), resolving each in this order: the nEVR cache, then the game's installed files when the manifest names the object's content hash, then the CDN. An object is accepted only when it is the manifest's, checked once when stored; only what the server lacks is fetched. The server holds the session's start until the set is mounted, with a bounded wait; a needed object that cannot be had, or a wait that runs out, ends that session and not the server, and a partial set is never run. When the session's manifest cannot be had (CDN unreachable or answering an error; not a refused manifest), the session resolves from the copy the store saved, held to the record of its hash that the fetch wrote beside it (decision 11, `SavedCopyMayServe`); that copy is not verified, as a fetched one is not (Not claimed). The other exception is custom maps (`docs/adr/0048-custom-maps-channel.md`, decision 13).

The installed-files source is true only after R6-c (7); until then the edge passes no installed source (tracker #2793).

11. **Whole-game mode.** On Quest, `assets.whole_game: true` (needs `assets.manifest`) says the manifest holds every asset of the game, so the first-run data step (`docs/adr/0011-quest-game-data-first-run.md`) does not fetch the data zip and never ends the process for missing `_data`, in any build. The engine reads each boot package set's manifest straight from disk with no resolver hook in the path and stops at init when one is absent; a manifest with package count 0 is accepted. So the step writes the two zero-package manifests (`src/quest/data/boot_stub.h`, sets `r14netclient` and `r14netclient_en_US`) where absent, keeps any that is there, then calls the launch's setup (`data_wiring::Options::all_assets_ready`: download and mount of the shadow manifest, which the first archive load needs) before the engine starts.

The worker answers ok only when the store is whole. When the manifest cannot be refreshed (failed request, or body over the size limit) and the set mounted from the saved manifest left no name out, it answers ok with one Warning (`cdn_first_run result=manifest_not_refreshed`), so an offline launch over a complete cache boots; a missing name, a refused manifest or an empty cache still ends the launch with the message.

## Alternatives

- **Serve at the read-finished callback**: reads the stock bytes first and writes ours over them, holds a resident copy, needs the payload to fit the stock buffer, cannot replace a streamed mip. Rejected for textures; stays for in-memory overrides.
- **Fill the request field by field**: copies ten stores and the thread-local pool step the game's function ends with; any drift is ours. Calling the game's function with a shadow manager gets the engine's own result.
- **Extend ADR 0005's `.evrp` packages**: one symbol per package, a header with reserved bytes, a payload the engine cannot read as it reads stock. Rejected.

- **Hand the cache to the game as a package (`CResourceManager::AddPackage`)**: a package is handed over whole and once, but what a client is served is chosen per load (by the guild of each lobby session, #2356 work item 6) and fetched in the background (decision 7). A package would have to be complete before handover, there would be one per guild a player can meet, and a load could not get the stock buffer for a name whose bytes have not arrived. The resolver hook answers each request with what the cache holds at that moment. Rejected.

Moved: `docs/audits/2026-11-26-cargo-echo-taxi-tls-chain.md`.

## Not claimed

- **Manifest authenticity in 6.18.** The CDN manifest is part of the signed chain; the client's check lands in 6.19 (`KNOWN-WRONG #2787`). Until it does, `ManifestVerified` answers false, so a signed-only run mounts no label with `scripts`.

- **That the engine builds a texture whose buffer 1 differs in size from stock.** The first test keeps buffer 1 at the stock size.
- **Raw disassembly of the Quest chunk-index arithmetic.** The shadow's base keeps both multiplies equal; the headset run decides.
- **The headset descriptor limit.** A mount holds one descriptor per store file; the budget is read from the device (decision 8); the headset value is not recorded.
