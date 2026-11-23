# ADR 0045: Game textures are served from a CDN cache through the game's own resolver

Status: proposed. Applies to `src/core/resource_shadow.*`, `src/cdn/cdn_*`, `src/quest/cdn/`, the resolver hook in
`src/quest/sentinel/resource_request_hook.cpp` and, for the PC half, `src/runtime/patch/plugin_assets.cpp`. Supersedes
`docs/adr/0005-cosmetics-cdn-format.md` (the v1 `.evrp` tint packages, which write nothing to the game). Amends the cache path of
`docs/reference/content-packs.md` and the in-place write of `NEVR_RegisterResourceOverride` for textures. Read together with the
plugin-level ABI design, which uses the same shadow builder.

## Context

The game reads every resource through one function, `CResourceManager::FillResourceFileRequest` (echovr.exe `0x140fa1fe0`,
libr15.so `0x25439f0`): it binary-searches the package manifest for an (on-disk type, name) pair and fills a read request with a
file handle, a chunk and offsets. The base loads, the archive loader, the streamed mips and the forced full mip load all call it
(4 functions on PC, 6 call sites on Quest). The runtime hooks it on both platforms.

A texture is two entries under one name, each named by its on-disk type: buffer 0 is a descriptor, buffer 1 is the pixels
(`src/runtime/patch/resource_buffer_key.h`). On a Quest the poster `ui_mpl_poster_echo_pass` (name `0x3fa6d25bc24a7b01`) reads as:

| index | type | size | alignment | chunk | offset in chunk | chunk decompressed |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | `0xe2efe7289d5985b8` | 248 | 16 | 231 | 493112 | 524120 |
| 1 | `0x489bb35d53ca50e9` | 8,388,608 | 16 | 239 | 0 | 8,388,608 |

Both reads come from one thread. The PC stock sizes differ (256 and 8,388,756). The sizes are properties of the stock game data.

The v1 CDN path (ADR 0005) fetches tint packages and writes nothing to the game. A resource-override callback exists on both
platforms, but it sees only finished primary buffers whose owner is a `CResource`, so it never reaches a streamed mip, and it
writes in place, so a payload must fit the buffer the stock read allocated and the registry holds a copy for the life of the
process.

## Decision

1. **The seam is the resolver.** A CDN buffer is served by calling the game's own function with a **shadow manager** in place of
   the live one. The shadow is a 16-byte manager and a manifest in the engine's own layout (`src/core/resource_shadow.h`), built
   from the cache's records. The engine fills the request itself and its own reader reads our file into a buffer its own allocator
   makes. No hook is added: the hook on the resolver exists on both platforms. The shadow builder is shared with the plugin-level
   package registry.
2. **Precedence: CDN, then stock, then plugin packages.** A CDN entry is a deliberate, published replacement of a stock name
   and is served before stock. A plugin package never replaces a stock name: a package that collides with stock is refused, so a
   server and its clients resolve a name to the same bytes. Each rule has its reason; neither changes the other.
3. **One process-wide chunk-index counter, first value `0x01000000`.** Shadow chunk words start above the stock manifest's 10,304
   chunks, because the engine's block cache is keyed by the chunk index alone: a cached block of one shadow would be served as
   another's. So every shadow in the process (CDN, plugin packages, a CDN republish) takes its indices from one counter that
   never gives a value out twice, and a build that finds fewer than it needs below `0x08000000` takes none and fails. Below that
   limit `index * 0x10` stays under 2^31, so the game's index multiply lands on the same entry in 32 or 64 bits, signed or unsigned.
4. **The manifest supersedes ADR 0005's.** One JSON document keyed `(platform, on-disk type, name)` (`src/cdn/cdn_manifest.h`), for
   any on-disk type, published as one zstd frame (`manifest.json.zst`) whose header states the content size. The client decodes it with
   the libzstd the runtime already links (not the game's `CSysCompression`, which needs the engine's allocator and function table
   before the engine runs) and holds the declared size to the device's memory before it decodes anything. A record of 0 bytes is
   listed in its label's `empty` list (`labels.<label>.empty`, each record with the `platform` it belongs to). `Mount` (`src/cdn/cdn_store.cpp`) mounts it on that label's first chunk, only when the label is on, the platform is the plan's and the label mounted an object. The top-level `empty` list is read for the one label of a manifest that has exactly one (`ParseManifest` in `src/cdn/cdn_manifest.cpp`); with two or more labels a top-level record is refused as `unscoped_empty`. The schema version stays 1: a client built before the label-level list reads it as an unknown key and mounts what it mounted before. The client decides how to read a manifest from its bytes, never from its name: a body that
   begins with the zstd frame magic (`28 B5 2F FD`) is decoded as above, and any other body is read as the JSON text under the same
   text limit (`src/cdn/cdn_manifest.h` ParseManifestBody). A path in `assets.manifest` is checked only as a path (relative, plain
   characters, no `..`); its name says nothing about the format. A blob is one stock-format chunk: one zstd frame whose decompressed
   bytes are the buffer.
   The runtime never decompresses a blob; the SHA-256 of the stored frame proves it is the published one. The manifest is part of the
   signed chain; the client's check lands in 6.19 (see Not claimed).
   A label may list `scripts`: entries `{name, platform, stock_source, stock_sha256}`, each a script served from a copy of the player's own stock file made on the device under the new name. No script byte travels. A `scripts` entry that carries `edits` (`rekey_edits`), a frame's fields (`image_entry`), its own stock source as its name (`stock_hash`), anything but the four fields in their forms (`bad_script`), or a platform and name another entry of the label has (`duplicate`) refuses its label whole (`ParseManifest`, `cdn_refused`).
   A label whose CScriptResource records, entries or records of 0 bytes, name a script that is neither on the device nor held from its own
   `scripts` list is not mounted (`script_undelivered`), at the boot mount and at a fetch alike, because the game has no existence check
   before a script load (`src/cdn/cdn_script_gate.h`).
5. **The host is `cargo.echo.taxi`, bucket `nevr-cargo`.** `blobs/sha256/<hex>` (immutable), `v2/manifests/<sha256>.json.zst` (kept by
   hash), `v2/manifest.json.zst` (the current copy, short cache), the manifest every client of this schema reads by default. `v1/` stays
   for clients built before labels carried `scripts`. A client whose CDN answers HTTP 404 for `v2/manifest.json.zst` reads
   `v1/manifest.json.zst` and holds its labels (`lobby_posters`) as before, and logs one Info `cdn_manifest result=fallback`; a 5xx or a
   timeout is a failed manifest fetch, never a fallback, and a config that names its own manifest never falls back. A test device names
   `v1/test/manifest.json.zst` through `assets.cdn_url`. `cargo-publish` (prefix `v1/` or `v2/`) writes every blob at `blobs/sha256/<hex>` in the bucket root (the same shared set for both prefixes), then the by-hash manifest (`v1/manifests/<sha256>.json.zst` under `v1/`, `v2/manifests/<sha256>.json.zst` under `v2/`), then `<prefix>manifest.json.zst`, in that order; under `v2/` it writes no `v1/` key; it never replaces a key that exists, so a manifest already there is replaced by a deliberate step outside that tool (`-replace-live` is for `v1/` only). The manifest-publish token is held by the project owner's delegate;
   whether an R2 token can be limited to a key prefix is open and not needed here.
6. **Objects are appended to a few store files and hashed once.** A blob is streamed into `store-<n>.pack` (at most 4 GiB: the engine's
   chunk offset is 32 bits) while it is hashed; its frame header is checked against the record (`cdn_validate.h`); when size, header
   and SHA-256 match, its bytes are synced and then one fixed record (SHA-256, file, offset, sizes, crc) is appended to `blobs.idx`
   and synced. A failure or a kill gives the bytes back at the next open. The manifest is saved as it was published. At boot the
   store reads the index and measures its files; nothing is read or hashed. At mount each store file is opened once, read-only,
   held for the life of the process, and serves every object in it. On Quest the directory is `<internalDataPath>/nevr/cache/`.
7. **Never block a client's boot, except to fetch the boot-only labels its cache does not hold.** The runtime mounts what the cache holds at boot with no network, fetches in the background on a
   client only, and mounts what arrives. A first launch may show the stock texture; a second launch shows the CDN texture from its
   first load with no request. Every request of a CDN key reads the CDN file; there is no served-once latch. A label in the run's boot-only list (a client: `combat_content` and every label with `scripts`) is mounted only as the boot set had it: a later set carries the boot set's records for it, and what arrives is stored and mounted at the next start, because its records decide what a session simulates. A client fetches its boot-only labels before the game reads its first resource only when its cache does not hold them whole (no saved manifest; or no record of the pin label, or an object not stored, in a saved manifest no earlier boot fetch has settled) or an earlier run marked a set newer than the saved one, and only for a label it serves and the run does not refuse, and never on the last start of a self-update trial. The wait ends when an object delivers no byte for 15 s, at the manifest request's own transfer bounds, or at a ceiling of 120 s. A saved manifest whose objects cannot be had is settled by one boot fetch, and a full disk is tried again only once free space has grown by what the label needs. A client whose cache holds them, a label off by config, a refused label and a run with no boot-only label make no request before boot. The reason: a client on another combat set than its server's cannot play that server's combat sessions. A dedicated server fetches its labels before its boot set (decision 10).
8. **Limits come from the device and the manifest, never from a constant** (`src/cdn/cdn_limits.h`). The manifest text, the entry
   count, one object's size, the storage a plan may add and the store files held open are each a share of the device's free memory,
   free space and free descriptors, read when the run starts; a missing fact stops the run with its name. What remains constant is
   what a format defines (`src/cdn/cdn_format.h`: SHA-256, hex, CRC-32, the zstd frame header, the blob index; and the engine's layout: a 4 GiB
   store file, 32-bit sizes, an alignment that is a power of two of at most 4096). Every memory-based bound on every path, the CDN
   limits and the first-run data step's manifest read, goes through one reader and one function (`src/core/device_memory.h`). A resolver
   pin is thread-local, as the game keeps its own per-thread state (FillResourceFileRequest echovr.exe `0x140fa1fe0`: slot lookup `0x140fa2155`, `TlsGetValue` through `CPool::GetOrCreate` `0x140fa2171`, allocation `0x140fa218d`), so
   no table size limits the threads that read resources. A zstd manifest's decoded size is taken from its frame header, as the game takes a
   manifest's decompressed length from its file header (libr15 `0x2b9dd10`), and a JSON manifest's size is the bytes received; the game bounds a manifest only by its allocator
   (`CSysCompression::DecompressAndReadFile` `0x2b9e0a0`), and here it is bounded by the share of the device's memory. A
   label is planned whole or skipped whole, with the reason named. A payload whose size differs from its stock buffer's still needs
   its descriptor (the per-binary pair table, `Platform::pairs`).
9. **Label states: defaults in code, config only changes them.** `lobby_posters` is on, `game` (the whole-game label) is required;
   any label not listed is off. A dedicated server reads its own defaults (`kServerLabelDefaults`, `src/cdn/cdn_plan.h`): `combat_content` and `game` are on, every other label is off; what it fetches of them is only what its session's map and mode need (decision 10). Config (`assets.labels.<label>: on|off|required`, `assets.required_only`) changes states; the
   manifest never does. The PC client and the Quest read the same keys through one reader (`src/cdn/cdn_config.h`): `assets.cdn_url` (the base),
   `assets.manifest` (the manifest's path below it), `assets.required_only` and `assets.labels`; with none of them in `config.yaml` the settings
   are the defaults above (a PC dedicated server does not read them: its start keeps the code's defaults). `required` never blocks a level load or a match, and a server cannot require labels of a client.
   The one requirement a server makes of a client is the cargo pin of its pin labels (`combat_content`), and only in a session on one of
   six combat levels: the four combat maps of `src/core/combat_level_class.h` and the two pebbles levels (`src/core/cargo_session_pin.h`).
   Those labels' records decide what a combat session simulates, and two sets split its players. A lobby is not compared: on PC the
   combat lobby is a sub-level every player loads, Arena players too, so comparing there would split the lobby's Arena players. A client
   on another set leaves that session, with a notice that names the cause and the action; every other session is never blocked.
   `required` labels still never block a level load or a match. Not guarded: a lobby whose players hold different combat sets, and a
   custom combat map (`docs/adr/0048-custom-maps-channel.md`), whose level is none of the six. Falsifier for the scope: a session on a
   level outside the six that reads `combat_content` records, played by a client on another set.
   Status on this tree: a PC client arms the decision (`src/runtime/content/cargo_pin.cpp`, `Arm`) and a PC server writes its boot set's
   pin (`BindServerFeed`, `SetCargoServerPin`), and, once a session's demand publishes a set, that set's (`BindServerDemand`,
   `SetDemandSet`), by the same rule. A PC server states EchoCombat only while its boot set holds a whole set
   (`nevr_cargo_pin::ServerHoldsSet`, `nevr_server_features::CombatFeatures`, `src/runtime/combat/combat.cpp`; PLAN-v7 5.5 F7), and its
   features line says `reason=no_combat_set` when it holds none. A server whose data directory has no nEVR root runs no CDN start and
   holds no set: it writes `kCargoPinNone` (`nevr_cargo_pin::BindServerWithoutSet`), so a client with a set leaves its combat sessions.
10. **Client textures; server game data on demand.** A dedicated server fetches no texture cargo. At boot it fetches only the boot-only
    labels (`combat_content`, `kBootOnlyLabels`, `src/cdn/cdn_run.h`) before its one boot set, stored and then mounted once from the cache,
    bounded by `kServerBootFetchMs`; a fetch that ends at the bound or fails leaves the cache's set. A server with no whole set writes
    `kCargoPinNone` as its pin and states no EchoCombat (`nevr_cdn::StartServer`, `ServerBoot`, `nevr_cargo_pin::ServerHoldsSet`), so a
    client with a set leaves its combat sessions. It makes no background fetch, and its boot set does not change in the run.
    When it learns a session's game mode,
    and its map when the session names one, it takes the objects they need across every level the mode can load from the manifest, in
    every label its defaults turn on, `game` included, and resolves each in this order: the nEVR cache, then the game's installed files
    when the manifest names the object's content hash, then the CDN. An object is accepted only when it is the manifest's, checked once
    when it is stored, and only what the server lacks is fetched. The server holds the session's start until the set is mounted, with a
    bounded wait; a needed object that cannot be had, or a wait that runs out, ends that session and not the server, and a partial set is
    never run. When the session's manifest cannot be had (the CDN unreachable or answering an error; not a refused manifest), the
    session resolves from the copy the store saved, held to the record of its hash that the fetch wrote beside it, as the first-run step
    goes on from it (decision 11, `SavedCopyMayServe`); the copy is not verified, as a fetched one is not (Not claimed). The other exception is custom maps (`docs/adr/0048-custom-maps-channel.md`, decision 13).
    The installed-files clause is true only after R6-c (7); until then the sentence is written with it and the edge passes no installed
    source (the tracker is #2793).
11. **Whole-game mode.** On Quest, `assets.whole_game: true` (needs `assets.manifest`) says the manifest holds every asset of the game, so
    the first-run data step (`docs/adr/0011-quest-game-data-first-run.md`) does not fetch the data zip and never ends the process for
    missing `_data`, in any build. The engine reads each boot package set's manifest file straight from disk, with no resolver hook in the
    path, and stops at init when one is absent; a manifest with package count 0 is accepted. So the step writes the two zero-package
    manifests (`src/quest/data/boot_stub.h`, sets `r14netclient` and `r14netclient_en_US`) where they are absent, keeps any manifest that is
    there, and then calls the launch's setup (`data_wiring::Options::all_assets_ready`: the download and the mount of the shadow manifest,
    which the first archive load needs) before the engine starts. The step runs that function when one is set and ends the launch with its
    message when it answers not-ok (status `worker_refused`). The sentinel (`src/quest/sentinel/entry.cpp`, `InstallPermissionWaitHook`) sets that
    function beside the mode, from the same configuration: `nevr_quest::cdn::MakeProductionFirstRunWorker` (`src/quest/cdn/cdn_worker.h`) mounts what the cache
    holds, then runs the CDN worker with `RunConfig::first_run`, which stores every object of every served label through the first-run
    prefetch (`src/cdn/cdn_prefetch.h`, over an adapter on the CDN store in `src/cdn/cdn_run.cpp`), ends at the first object that
    cannot be had, saves the manifest and mounts the shadow. It answers ok only when the store is whole. When the manifest cannot be refreshed (a failed request, or a body over the size limit) and the set mounted from the saved manifest at the start left no name out, it answers ok with one Warning (`cdn_first_run result=manifest_not_refreshed`), so an offline launch over a complete cache boots; a missing name, a refused manifest or an empty cache still ends the launch with the message. A stub that cannot be written ends the launch with a message, because the engine
    could not start either. A manifest that is already there is kept and logged (Warning when it is not the stub or cannot be read); the step
    does not check that the engine will accept it.

## Alternatives

- **Serve at the read-finished callback.** It reads the stock bytes first and writes ours over them, holds a resident copy, needs
  the payload to fit the stock buffer, and cannot replace a streamed mip. Rejected for textures; it stays for in-memory overrides.
- **Fill the request field by field.** It copies ten stores and the thread-local pool step the game's function ends with; any
  drift is ours. Calling the game's function with a shadow manager gets the engine's own result.
- **Extend ADR 0005's `.evrp` packages.** One symbol per package, a header with reserved bytes, and a payload the engine cannot
  read as it reads stock. Rejected.
- **Hand the cache to the game as a package (`CResourceManager::AddPackage`).** A package is handed over whole and once. What a
  client is served would be chosen per load, by the guild of each lobby session success (#2356, work item 6), and it would
  be fetched in the background without blocking the boot (decision 7). A package would have to be complete in the cache before
  it is handed over, there would be one for every guild a player can meet, and a load could not get the stock buffer for a name
  whose bytes have not arrived.
  The resolver hook answers each request with what the cache holds at that moment. Rejected.

## Measured

- `cargo.echo.taxi` presents a leaf from Google Trust Services (WE1) chained to GTS Root R4. `curl --cacert` with only the
  self-signed GTS Root R4 PEM from `src/quest/data/data_host_roots.h` (SHA-256 `349dfa40...3c7d`, the pin there) verified the
  connection (`ssl_verify_result` 0), so the three-root set already pinned for the data host chains to it.
- The poster's two Quest reads are the table above.

## Not claimed

- **Manifest authenticity in 6.18.** The CDN manifest is part of the signed chain; the client's check lands in 6.19
  (`KNOWN-WRONG #2787`). Until it does, `ManifestVerified` answers false, so a signed-only run mounts no label with `scripts`.
- **That the engine builds a texture whose buffer 1 differs in size from stock.** The first test keeps buffer 1 at the stock size.
- **Raw disassembly of the Quest chunk-index arithmetic.** The shadow's base keeps both multiplies equal; the headset run decides.
- **The headset descriptor limit.** A mount holds one descriptor per store file, and the budget is read from the device (Decision 8); the value on a headset is not recorded here.
- **Tint packages.** The v1 tint path writes nothing; removing it is a later change.
