---
# atwd read contract
read: whole
read_via: cat docs/adr/0018-quest-resource-request-log.md
audience: all
areas: [quest-hooks, logging, quest-maps-cdn]
summary: A GOT hook on FillResourceFileRequest logs requests (in release, failures and shadow serves), serves loose files.
---

# ADR 0018: a log of every resource request the Quest game makes

Status: accepted, implemented (`src/quest/sentinel/resource_request_hook.{h,cpp}`, #871; the loose-file overlay, #1737 C5). Installed in every build; per-request log lines are development builds only (`nevr_build::kIsDev`); a release build writes failed requests, the CDN and map-set serve and failure lines and the hook's own install and counter records, rate limited (amendment #1797), and no line for a request that succeeded and that no shadow served (the overlay's counts are counters in a release build). On a manifest hit the hook only reads, except for a key the published CDN shadow holds, which replaces stock (ADR 0045 decisions 1-2, `3e164b5b1`): then the game's own function runs with that shadow's manager in place of the live one, and the request it fills and its result are the game's function's. A key only a map-set shadow holds, and the game's manifest does not, is filled the same way from the map sets' manager (ADR 0048 decision 8, `da17b52e7`: a map never replaces a stock name). On a manifest miss that neither shadow holds it may serve a loose file (amendment #1737 C5). Not yet observed on a headset: the Prediction section is what the first run must show.

## Context
A resource override (#871) replaces the bytes of a named game resource with a player-supplied file. Before any request is rewritten the keys must be known: which (type, name) pairs the Quest asks for, on which threads, in which order, and how a streamed mip is named. `CResourceManager::FillResourceFileRequest` (libr15 disassembly `0x26439f0`, pinned vaddr `0x25439f0`) is the one function every manifest resource passes through before `ReadFileAsync`: it binary-searches the manifest by (type symbol, name symbol) and fills a `SFileRequestData` (package file handle, chunk index, chunk offsets and sizes, offset in the chunk, size, alignment). It returns 0 on a hit and an error object on a miss. Six call sites in four functions reach it through one PLT stub (pinned `0xf30730`, `JUMP_SLOT` pinned `0x36efa80`): `ResourceLoadInternal` (two sites), the archive request filler (two), `CGTextureCache::RequestNewMipmaps` (each streamed mip), `CGTextureResource::BeginForceLoadAllMips`.

## Decision
One GOT hook on the `FillResourceFileRequest` slot, a `CallbackThunk` with the caller's return address (`kCaller`), original next: the handler asks the CDN shadow (ADR 0045) and the map-set shadow (ADR 0048) and, on a manifest miss that neither holds, the overlay: a loose file it serves is answered with 0 and the game's function is not called, and in every other case it calls the game's function (with the live manager, or the answering shadow's), records on the schedule described below, and returns its result.

Per request, one `resource_request` line the first time a key `(type, name, index)` is seen and again at the 2nd, 4th, 8th ... repeat (`seen`), so a request made thousands of times does not fill the log. It carries the key, the owner (`x5`), whether an allocator was passed, the return value, the call site (return address relative to the libr15 load base, named when it is one of `resource_load_a`, `resource_load_b`, `archive_load_a`, `archive_load_b`, `mip_request`, `force_load_all_mips`), the thread id, and the filled request (package handle, chunk index, chunk file offset, compressed and decompressed sizes, offset in the chunk, size, alignment). A call that returned nonzero is one `resource_request_miss` line (key, return value, call site); the request is not read.

## Prediction (written before a headset run)
1. `resource_request_install` with `result=installed`; `resource_request_calls` changes within the first second of the reporter's grace window or before the main menu. No change in 60 s means the slot is off the path.
2. No `resource_request_miss` line in a healthy launch.
3. Every `resource_request` line: handle is not -1, chunk is not -1, alignment is a power of two (0x10 is common).
4. Streamed mips: the first line whose key is not a base load shows `index` 7 or higher, `site` `mip_request`, and an owner that is not the `CResource` a base load of the same texture logs. Joined offline with the symbol cache (`<texture>_mip<N>`, N 8 to 13), each such name matches one `<texture>_mip<N>`; the prediction is N = index + 1.
5. Base loads log twice for a resource with a second buffer (index 0 and 1).
6. At least two distinct thread ids; mip requests come from a thread that makes no base load.

Wrong if: no `resource_request` line before the main menu (slot off the path); a hit with handle or chunk -1; a nonzero return for a name the PC manifest holds; a completion the later callback hook sees with no matching request line.

## Not claimed
That a request can be rewritten at this seam on a manifest hit: the hook reads it and never writes it there. What `x3` carries (the body does not use it). The thread identity of any caller (the log decides). The hook on other builds of libr15: the slot and the six call sites are pinned to build id `b243509c08ce677aeb95fa348016949b3fc45230` and checked against the real library by `just test-quest-hooks-pinned`.

## Amendment (#1797): failed requests in a release build
A release build writes one `resource_request_miss` line for a call that returned nonzero, the same line a development build writes (key, return value, call site, thread id; a symbol hash, never a name string, nothing of the request), so a half-loaded lobby leaves its failed loads in the sentinel log. It writes no `resource_request` line for a request that succeeded; a request filled from a CDN or map-set shadow is counted and writes `cdn_served` or `map_set_served` Info lines in every build on a schedule of its own (at a key's 1st, 2nd, 4th ... serve while the key has a slot in the shadow's serve table (256 slots each for the CDN and the map sets; a key without one is counted and not written); ADR 0045, ADR 0048; `3e164b5b1`, `da17b52e7`). The hook was already in the path and holds the result: what it adds to a request is the shadow lookups, the manifest search that decides a miss, and the result comparisons; a request the manifest misses may also be served from a loose file (amendment #1737 C5); the failure bookkeeping takes a key-table slot and a place in the rate window with atomics only (no lock and no destructor in the game's frame).

Bounds, leaving the game's call untouched: a failing key is written at its 1st, 2nd, 4th, 8th ... repeat (`seen`). At most `kFailureLinesPerWindow` (10) lines per `kFailureWindowMs` (10000 ms, `CLOCK_MONOTONIC`) window (clock divided by window length). The first failure of a later window writes one `resource_request_miss_suppressed` line with `count` (failures earlier windows dropped), `window_ms` and `limit` before its own line, the shape of `docs/standards/logging.md` Rule 16; a window that dropped none writes none, and a count not yet said at process end is not written. A key with no slot in the key table is announced once by `resource_request_table_full` and its failures take their places in the window like any other. A development build is unchanged: every failure under the `resource_request_cap` line cap, no window.

Not verified on a headset: that a half-loaded lobby produces failed requests through this function (the hook sees the manifest search's result, not a failure after the request is filled, for example in the read itself).

## Amendment (#1737 C5): the loose-file overlay
Installed in every build. On a manifest miss (the handler's own binary search of the manifest finds no record for the (type, name) pair, the same search the game runs) the handler serves a loose file in the platform data directory, with the same steps as the reference build's cave (`echoquest-combat/tools/qcp_patches.py`, P9): `GetUnpackagedResourcePath`, then `CSysFile::Open` (flags 1), then `CSysFile::Size`, then the request's owner, index, handle, uncompressed size, memory space and valid word. Only `ServeLoose` writes the request. If any of the three stages fails, the game's function runs as it would have and raises its own 'Cannot find resource'. A manifest hit never reaches the overlay: the game's call runs first.

Logging: a served file is one `resource_overlay_served` line and a failed stage one `resource_overlay_failed` line, both development-only, sharing a cap of 32 lines. The counters `resource_overlay_served` and `resource_overlay_failed` count in every build, so a release build reports overlay outcomes through the counters only.

Known risk: the open file handle is not closed (the reference build does not close it either). See the #1737 C5 pull request for the risk list.
