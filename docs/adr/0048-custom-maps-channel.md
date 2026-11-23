---
# atwd read contract
read: whole
read_via: cat docs/adr/0048-custom-maps-channel.md
audience: all
---

# ADR 0048: Custom maps are served from a CDN as content-addressed pieces under one signed manifest per lobby group

Status: proposed. Issue #2733. Applies to the custom-map channel's core in `src/core/` (`map_types.h`, `map_format.h`,
`minisign_verify.h`, `map_manifest.h`, `map_index.h`, `map_derive.h`, `map_run.h`, `map_fetch_queue.h`, `config_alias.h`,
`script_image_rules.h`, `resource_set_registry.h`), its build fragment `src/core/maps.cmake`, and the `maps` section of
`config.yaml` (`src/core/nevr_config.cpp`, flat keys in `src/runtime/lifecycle/service_map.cpp`). Reuses ADR 0045
(`docs/adr/0045-cdn-texture-delivery.md`): its resolver and precedence (decisions 1 and 2), its one chunk-index counter
(decision 3), never blocking the boot (decision 7) and limits from the device (decision 8), and records one exception to its
decision 10. The log tag is `[NEVR.MAPS]`.

## Context

A custom map today is a level file that the player installs by hand and EchoMapLoader mounts. The channel delivers a lobby group's
maps instead: nevr fetches them in the background, verifies them once, and mounts them, beside every pack and
plugin set that works today. The constraints: nothing that works now may change (with no `maps.base_url` nevr behaves exactly as
before), maps only add resources, and no game bytes travel on the CDN.

A client and a dedicated server must hold the same maps for a session, or they split the players. The one id both learn from the
session they are in is the lobby group id.

## Decision

1. **One signature, everything else by hash.** A group's manifest (`nevr-maps-manifest` v1) is signed with minisign Ed25519
   (Monocypher, `third_party/monocypher/`). It pins each map's package index (`nevr-map-package` v1) by sha256 and size, the index
   pins each member, and each member is a list of pieces. There is no per-blob signature. The signature is checked before any JSON
   is parsed.
2. **Pieces are cut at frame boundaries by the publisher.** A set member is cut after a zstd frame once a piece holds 512 KiB and
   the frame's sha256 starts below 64, or before 8 MiB. The client only concatenates pieces in order, so the rule can change
   without a client release; the client refuses a piece over `kMaxPieceBytes` (`map_format.h`). The client never unzips; the
   `.nevrmap` archive is an upload container only.
3. **Freshness.** One serial floor per signed channel name, group and signing key, compared strictly; an equal serial must carry
   equal body bytes. A per-`(id, platform)` version floor. A `base_url` is bound to the channel name of its first verified manifest
   (`maps.channel` names it outright). A manifest meets the highest floors of the keys trusted now for its group: a key no longer
   trusted (test to official) holds nobody back, and a rollback under any trusted key is refused (`FloorBook`, `map_manifest.h`).
   One group's floors never hold another back. Official keys are compiled in or set in `maps.official_keys`, author keys in
   `maps.trusted_keys`; the two are never trusted for the same `base_url` (`mixed_keys`). Past `expires`, a map with scripts does
   not mount; a script-free map still does. The mount re-verifies each stored manifest's signature and holds each map's package
   index to its pin by the stamp recorded when the fetch hashed it (decision 4) before anything mounts; it hashes no index and no
   member file.
4. **Integrity at rest.** A member's bytes are hashed once, at fetch. At mount each file is opened share-read and held for the
   process (`MapFs::OpenHeld`), and its `FileStamp` (volume, 128-bit file id, size, last write), read through the held handle, must
   equal the cache index's. A changed stamp defers the map to a re-hash on the worker, never on the boot thread (ADR 0045
   decision 7).
5. **Maps only add resources.** A map's set mounts through the shared resource-set registry (`src/core/resource_set_registry.h`),
   which refuses stock keys, collisions and override tables. A map's edited rules reach the game through config aliases
   (`src/core/config_alias.h`): a map may alias at most `kMaxConfigAliases` (4) allowlisted keys (v1: `mp_arena_rules`) to its own
   `<id>_<suffix>` records. An alias is live while any level of its map is loaded, and membership is a set, never a count. When two
   loaded maps alias one key, the main level's map wins, otherwise the lowest map id; the result depends only on which maps are
   loaded. A map whose aliases cannot all be staged keeps nothing it registered. config.yaml's arena values
   (`arena.round_time`, `arena.point_score_celebration_time`, `arena.mercy_win_point_spread`) win over a live map's aliased rule
   for the same key, because a host's round length is the operator's and a map must not change it unseen: the alias picks the
   record the game reads, the host's value replaces the value read for those three paths
   (`src/runtime/lifecycle/arena_rules_hook.cpp`), and each map's key is logged once per time its alias goes live, as an Info line
   naming the map, the key and config.yaml's value, and saying that config.yaml overrides the alias for that key. The line
   does not claim the replaced value came from the map's record; a Debug record of the record the game read from,
   beside the record the lookup answered, shows which it was.
6. **Scripts.** A map's script DLLs are registered before its set, all or nothing, and only if each passes the PE rules
   (`src/core/script_image_rules.h`: PE32+ AMD64 DLL, no imports, TLS or CLR, entry point 0, exactly one unforwarded
   `setup_bindings` export in code, allowed sections only, no writable-and-executable section; the Quest twin checks the ELF shape
   of a map's library). Stock and content-pack script hashes are refused. Which scripted maps a server mounts is decision 18; no
   allow list exists.
7. **Signed-only.** Under `-require-signed-plugins`, a map's scripts count as signed only when the manifest that pins them is
   signed by a compiled-in official key; a key set in `maps.official_keys` or `maps.trusted_keys` never satisfies it, because a
   flag that config could satisfy would not restrict anything. A map whose scripts do not count is refused `signed_only`, and
   script-free maps still mount. No official key is compiled in yet (decision 12), so under that flag every map script is refused.
8. **Precedence.** ADR 0045 decision 2 holds: cargo, then stock, then plugin sets and maps, and a map never replaces a stock name.
   A plugin set or a content pack keeps its keys (the existing mount report). A local copy of the same level wins over the CDN
   copy: the CDN map is skipped with `map_skipped reason=local_map`, so the two never mix per key.
9. **Version pin.** Players match only on the same map version: the pin is `id@version`, with `source_sha256` (the map document
   the export read) tying the PC and Quest packages of one version together. nevr reports its pins at login (`LoginEntries`); the
   registration report is not called yet (KNOWN-WRONG #2796, see What is built). A client whose version differs from the session's
   pin leaves before loading.
   Two cases do not leave, and the decision table (`map_session_pin.h`) keeps both:
   - **`kUnpinned`.** A session whose owner JSON states no pin (`nevr_map_pin` 0) is logged as `map_unpinned` and the client stays (a map it lists and holds on disk is still asked for and held for, decision 16).
     The client has no version to compare, and a server that states none has nothing to match; leaving would split the players of
     every server that does not write a pin. What would change it: every server writing a pin, which needs the registration report
     (KNOWN-WRONG #2796, decision 9 above).
   - **`kLocal` (PC only).** A client that holds a local copy of the session's map (a hand-installed level file, decision 8) stays
     in the session and logs `local_map` once, as a Warning. The copy is the player's own file, and leaving would stop every session
     of that map for a player who keeps it. What would change it: a rule that a hand-installed copy never plays a channel session;
     then `kLocal` leaves like any other mismatch.
10. **Revocation.** `revoked_ids`, an id missing from the manifest, or a listed sha256 (index, member or piece) drops the map at
    the next mount that sees it. A DLL already loaded is not unloaded mid-session (not defended).
11. **Refused in v1:** `submode` and `engine_limits` (they write game data) and new sound banks (an unmeasured event-id
    collision). The v1 package index names three member roles, a set, scripts and recipes (`map_format.h`), so a package has no
    place for any of them.
12. **No compiled default host and no compiled official key.** `maps.base_url` must be configured until the official bucket and
    content key are chosen, and no official key is compiled in until then.
13. **A server fetches the content of the group it hosts: the one exception to ADR 0045 decision 10.** Texture cargo stays client
    only. A dedicated server fetches the maps of the lobby group it is allocated for, because hosts must not choose which assets
    they support: a host that served only some groups' maps would split the players. What would change it: nothing short of a
    service that hands each server its maps itself.
14. **One signed manifest per lobby group.** Each group has one manifest under `base_url`, `guilds/<group id>/manifest`
    (`GroupManifestUrl`, `map_run.h`), and objects are content addressed, so a map two groups list at one version, and a piece two
    maps share, are fetched and stored once. The group id is in the signed body, and a manifest whose group is not the path's is
    refused (`guild_mismatch`). Reason: a small change costs a small download, and this is the CDN's existing layout. What would
    change it: when the service names the client's manifest (#2356), the service chooses which manifest a client reads; the path
    layout stays.
15. **The group id is opaque.** It is a lowercase, path-safe string of 1 to `kGroupIdMaxBytes` characters of `[0-9a-z-]`
    (`IsPathSafeGroupId`, `map_manifest.h`; the bound in `map_format.h`), used as a path segment, a cache key and a field of the
    signed body. It is never parsed as a UUID, because the service may change the form of group ids and the maps code must not
    change when it does. What would change it: a group id form that needs other characters, which would change the bound's
    character set, not the code that uses it.
16. **Clients and servers follow their groups; no local config chooses maps.** There is no `maps.subscribed` and no
    `maps.server_allow`: no key chooses which maps a player or a host has, because a client and a server must never disagree
    because of local config. A client asks for its session's group when a lobby session succeeds (`map_fetch_queue.h`); the
    fetch runs in the background and the maps mount in the same run (ADR 0045 decision 7 had them mount at the next launch; the
    later mount changes that for the maps a session fetched: the registry builds one new shadow of every mounted set, the
    resolver is given it in place of the earlier one, and the player is told to join the session again when the map is ready).
    A map is never withdrawn once mounted.
    **Amendment (KFC-PORT K7): no map mounts at boot.** A client's boot lists the cached maps and mounts none; a map mounts when a
    session asks for it. A request that needs a fetch mounts after it and after the check of its group's manifest (a newer version is
    stored first and a copy no manifest lists is never mounted). A request for a map already stored at the listed version
    (the pin's view says `not_asked`) mounts that stored version with no fetch and no manifest check of its own; the group's request
    that checks the manifest is held by the gap between extra passes (ten minutes), so inside the gap a map can mount at a version the
    channel has since replaced and keeps it until the next start (`mounted_other_version`). Before, the boot mounted every cached map of the groups the cache index named, so a map mounted from a manifest
    the channel had since replaced could not be swapped in the run. This changes what an existing install does at start: the same
    maps play, but each loads when a session names it (a join to a cached map leaves with "Loading <id>; join again when it is
    ready", or waits through the join hold, decision 17's client twin), where a map was available at once. The rule is code, not
    config (`nevr_maps::MountOnDemandFor`). "At once" for that request means as soon as the one worker thread is idle, with no wait for
    the gap between extra passes (it shares the thread with a pass in a download); only a request that needs a fetch waits for the gap.
    **Amendment (the channel author's version rule): a mounted map the channel has replaced is not played.** A map this run mounted at one version
    while the channel now lists a newer one (`mounted_other_version`) is not played in this run, whatever version the session's server
    runs: the client leaves the session with "Map <id> was updated; restart the game to play it." (`map_skew reason=updated`, with the
    level, the pin and both versions), and the newer version, stored, mounts at the next start, because a mounted set is
    never replaced in the process. The reasons: no build sets `maps.base_url` by default (decision 12), so the channel has no players but its
    author's testing, and his behaviour is the spec for the port rather than a second rule he would have to work around; leaving keeps a client on the version the channel serves, the same
    version a server checks its group against at every session create (decision 17), so a client and a server do not disagree inside
    a run; and the rule is code (`DecideClient`, `src/core/map_session_pin.cpp`), not a protocol or a config contract, so changing it
    later is one commit with its test (`src/core/tests/map_request_test.cpp`).
    **A client whose cache root another game process holds** (the player's own dedicated server on the same PC, a second client) runs no fetch worker, and every mount after the boot is the worker's, so it takes the old rule for that run: `MountOnDemandFor(is_server, root_busy)` is false and its boot mounts every cached map. Chosen over serving mounts without the worker because the boot mount is what such a client did before and reads files only; no mount is attempted under the other process's fetch, and nothing is fetched for that run. The PC edge takes the root lock at boot, before the rule is decided.
    **A session that states no pin** (`kUnpinned`) never makes the client leave for a version mismatch (the hold below can still leave on its timeout or a failed load), but nothing mounts at boot any more: a session whose
    level is a map this client lists and holds on disk (`not_asked`) asks for that map's mount in the same way, and the load waits for
    it (the join hold), so the cached map plays as it did when the boot mounted it. A map not cached, or refused, is a stay with no
    request, as before. **A cached map whose mount defers** (a moved file stamp, a changed stock file) is deferred at the request's
    mount, because the on-demand boot defers nothing; the channel keeps the deferred set (`Channel::TakeDeferred`), the mount-only
    request is asked for again as a fetching request (`MapRequests::RetryAfterRehash`), its fetch hashes the map first (the one place
    a stored file is hashed) and its mount then grants it, so the player joins again when the map is ready. A dedicated server keeps the boot mount of its cached groups and mounts the group it
    fetches for its session (decision 17). Until #2356, the groups a client
    fetches are the ones it last played in, kept in the cache index, latest first, as many as the device's storage share holds
    (ADR 0045 decision 8). What would change it: #2356, where the service names each client's manifest.
17. **A server takes its group from its session and holds joins for it.** A dedicated server learns its group from the session
    it is allocated for, as a client does. When that group's maps are not mounted, it fetches them and holds joins with the maps
    channel's own join hold, independent of `network.join_hold_ms` (which stays the levels-settle hold), because defaults live in
    code and hosting needs no configuration. The hold's timeout comes from the set's size and the measured download rate, capped by
    a named ceiling. At the timeout the session starts on stock content with a Warning, because a host must never hang a session on
    a download. A `guilds: any` server fetches only the group it is allocated for. What would change it: the registration answer
    returning the resolved group ids, which lets a server prefetch its listed guilds before allocation (#2743).
18. **A server mounts its groups' scripted maps on the manifest signature.** There is no allow list: the signature is the
    channel's one authority. Under `-require-signed-plugins` decision 7 applies to a server as to a client, so only a manifest
    signed by a compiled-in official key counts. What would change it: accepting decision 7's official key (decision 12), which
    changes which manifests count under the flag, not this rule.

## What is built

The core is built into `nevr_core` and tested by its GTests (`src/core/maps.cmake`): the formats and the minisign verifier
(decisions 1, 3, 11, 14, 15), the fetch, the resume, the recipe rebuild and the cached mount over the `nevr_cdn::Env` seam
(decisions 2, 4, 10, and the cache index of decision 16), the registry's map entry points and the script image rules (decisions 5
and 6), the config aliases' pure rules (decision 5), the `signed_only` refusal of a map whose manifest is not official (decision
7), and the request queue (`map_fetch_queue.h`). The official-key list is empty (decision 12): `CompiledOfficialKeys` returns
nothing, and `maps.official_keys` and `maps.trusted_keys` are read with the `mixed_keys` check (decision 3).

The channel's starts are built. The PC boots the channel from `src/runtime/lifecycle/boot.cpp` (`nevr_map_channel::pc::Boot`,
then `StartFetch`), with the PC glue in `src/runtime/content/map_channel.cpp`. The Quest starts it from
`src/quest/integration/production_steps.cpp` (`StartFromConfig`, `src/quest/cdn/map_start.cpp`, which calls `Start` in
`src/quest/cdn/map_service.cpp`). Both give the background pass the recorded groups (`RecordedGroupSeams`: this run's session
requests merged with the cache index's groups), and a session success queues its group on both platforms. On the PC,
`ArmSessionGroupRequest` (`src/core/map_channel.cpp`, which sets `SetSessionGroupRequest`) is called in the boot
(`src/runtime/content/map_channel.cpp`), and a client also installs the request entry with `nevr_maps::InstallRequestSeams`
(`InstallClientRequests`, the same file). On the Quest, `Start` installs the request entry with `nevr_maps::InstallRequestSeams`
(`src/core/map_request.cpp`), which sets `SetSessionGroupRequest` and the session pin's map request itself; no Quest code calls
`ArmSessionGroupRequest`. No local level name or local id is supplied on either
platform (`local_level_names` is never assigned; `local_map_ids` is unset), so no CDN map is skipped as local (decision 8: the
core decides it, `src/core/map_local_precedence.cpp`, but nothing gives it names). KNOWN-WRONG #TBD at that site.

The config-alias hooks are built (`src/runtime/content/config_alias_hook.cpp`, `src/quest/sentinel/config_alias_hook.cpp`, with
the arena override's precedence line in `src/runtime/lifecycle/arena_rules_hook.cpp`). The session pin (decision 9) has its pure
core and both game halves (`map_session_pin.h`, `runtime/content/map_session_pin_game.cpp` on the PC,
`quest/cdn/map_pin_game.cpp` on the Quest). The PC calls its tick every frame (`src/runtime/frame/tick.cpp`), and its login
carries the pins (`LoginEntries`, `src/runtime/compat/ws_bridge.cpp`). The Quest's login sets `map_report` to `LoginEntries`
(`src/quest/integration/production_steps.cpp`). The Quest's `Start` calls `pin::InstallTick` (`src/quest/cdn/map_service.cpp`), which
registers the pin's frame work (`src/quest/cdn/map_pin_game.cpp`) and logs `map_pin status=on`. Both platforms' mount paths set the
mounted pins: the grants record them (`NoteMapsGranted`) and the mount observer, once the registry's mount completed, makes them
mounted (`NoteMapsMounted`), so a server writes the pin of the map it mounted and a client decides a skew from its own mounted maps.
`RegistrationEntries` has no caller (KNOWN-WRONG #2796 at that site).

The server's group fetch and its join hold are wired. The PC boot runs the channel on a dedicated server, and `StartFetch` starts a
server worker (`StartServerWorker`, `src/runtime/content/map_channel.cpp`) that fetches only the group the server is allocated
for. That worker registers `SetRequestFetch`, so `OnSessionCreate` (`src/runtime/server/map_hold.cpp`, called from
`src/runtime/server/gameserver_callbacks.cpp`) arms the maps hold (`src/core/map_server_hold.h`, `src/runtime/server/join_hold.cpp`).
The signed-only rule of decision 18 is `ServerMountsScripts`, which the mount calls (`src/core/map_run.cpp`).

Every session create checks its group again, also when its maps are mounted (`SessionCheckFor`, `src/core/map_server_hold.h`: a
mounted group is `kRecheck`, and the joins wait for the manifest check). A new version of a mounted map cannot be hosted in the
process (a mounted set is never replaced: `mounted_other_version`), so the hold stands with no deadline until the session ends, and a
`map update` Warning names the maps: the server hosts neither version. A failed check of a mounted group lifts the hold with a
Warning (`FailedCheckGoesAhead`): the session goes ahead on what is mounted. It does not lift the update's hold, or another group's
(`FailedCheckHeldFor`): the joins keep waiting, and the Warning says so. The server does not exit on an update, and nothing
restarts it by itself (KNOWN-WRONG #TBD).

A server's group fetch never evicts a map this process mounted (`FetchScope::in_use`, set by `FetchServerGroup` in
`src/runtime/content/map_channel.cpp`): the running server serves its files. A whole-group fetch also keeps every map the group lists; what limits a group is the device's
storage share (ADR 0045 decision 8), and no cap of its own applies. A fetch whose only failures are maps of its own (no room for one,
its download or its package failed; `FetchReport::failed_maps` and `only_maps_failed`, `src/core/map_run.h`) still mounts what it
stored (`MountsWhatStored`): a server mounts the rest of its group and names each failed map in a `map group partial` Warning, and a
client's request mounts its other maps and fails only the failed map's request and join hold (`ReportForMap`). A fetch that failed
as a whole (the manifest, the index write, a stop, an asked map the manifest does not list) mounts nothing, and a server's check
Warning names its reason.

A client's join hold for a map whose set a mount then refused (a stock key, a level that needs a resource nothing serves, or a
shadow that could not be built) leaves at once with "Map <id> could not be loaded this run." (`NoteMapsRefused`): no mount this
run can serve it. A grant whose set the worker registered after
a running later mount took its sets is decided by the next mount's observer, not withdrawn by the running one
(`GrantLedger::Take` with `AwaitsLaterMount`).

Known limit: an eviction drops the map from the cache index, and writes the index, before it deletes the map's directory (`Evict`,
`src/core/map_run.cpp`). A directory that cannot be deleted (a file in it held open by another process) keeps its bytes on disk while
the budget counts them as freed, and the next fetch's garbage collection tries it again (`map_gc result=held`).

## Consequences

- With no `maps.base_url`, nevr starts no thread, makes no directory, installs no hook and writes one Info record,
  `map_start reason=not_configured`.
- The channel reaches files through two seams. Main's `nevr_cdn::Env` (`src/cdn/cdn_env.h`) is the texture cargo's own:
  `ReadSmallFile`, `MakeDirs`, `WriteFileAtomically`, `OpenAppend` (`Append`, `Truncate`, `Sync`), `QueryDevice`, `NewHasher`,
  `OpenBlob`, `ReadBlob`, `CloseBlob`, `NowMs`, `Get` and `Event`; the channel adds nothing to it and has no temporary file: a fetch appends each verified piece to a member file
  in a staging directory, cuts back a failed piece's bytes with `Truncate`, and renames the directory into place. `nevr_maps::MapFs`
  (`map_types.h`) adds what only a map needs: a held share-read handle and its stamp, its final path, a directory listing, a
  removal and a rename of a whole directory. The hasher is the portable SHA-256 (`src/quest/data/sha256.h`): the Quest `Env`
  (`src/cdn/env_posix.cpp`) uses it today. The PC Env (`src/cdn/env_windows.cpp`) hashes with BCrypt instead.
- A rekeyed script (decision 6) is served from a copy of the player's own stock script, made on the device: the PC's script provider
  (`src/runtime/content/script_provider.cpp`, `RegisterRekey`) writes it to `<version dir>\rekeyed\scripts\<hash16>.dll` through
  `nevr_cdn::WindowsEnv::WriteFileAtomically`, so the channel still adds nothing to the Env; the temporary file that call makes beside
  the target is the Env's own, and it is moved over the target or deleted before the call returns. The copy is opened share-read, hashed
  again through that handle (its digest must be the pin's `stock_sha256`) and held for the process. A copy already there with the right
  digest is kept; any other file there is replaced. The reason for a copy: the loader gives one module per file, so a load of the
  rekeyed path that was answered with the stock file's path returned the stock module. The rebuild's writer (`ChannelDeriver`,
  `RegisterDerived`) is not reused, because it does a different job: it runs on the fetch thread, only for a pin with `edits`, applies
  them under a recipe digest and stamp the manifest pins and the cache index records (`map_derive.h`), and the mount holds its output
  by that stamp; a pin without `edits` (`rekeys` in `map_run.cpp`) has no recipe, no result digest and no stamp, so reusing it would
  need a new field in the signed package format for no gain. The provider's copy has the digest that is already pinned, `stock_sha256`.
- The limits are ADR 0045 decision 8's: one document's bytes, a recipe's buffers and the groups the cache keeps are shares of the
  device's memory and free space (`MapDocumentBytes`, `map_manifest.h`), never a constant. What a format defines stays constant in
  `map_format.h`, which cites the format.
- The cache lives in `<root>\cache\maps\` (`src/core/nevr_root.h`), outside `content\` and outside the files `asset_cache`
  enumerates.
- An attacker who can rewrite `%LOCALAPPDATA%\nevr` and restore file stamps can already replace nevr (ADR 0010): not defended.
- Expiry blocks scripted maps only, so script-free maps keep working offline.
