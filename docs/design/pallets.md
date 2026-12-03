# Pallets: build spec

The build spec of `docs/adr/0055-pallets.md`. The ADR holds the decisions and their reasons; this file holds the exact formats, the
steps of each piece, the tests to write first and the order of work. Built: the client pieces P1 to P5 (sections 1 and 3, `src/cdn/cdn_manifest.cpp`, `src/cdn/cdn_pallet.h`, `src/cdn/cdn_run.cpp`). Built: the publish pieces P6 to P8 (section 4, in `tools/cmd/`), except the golden manifest of the P1 parser tests, which is not produced. Unimplemented: the later pieces (section 5). Where this file and the
ADR disagree, the ADR wins and this file is fixed.

## 1. The manifest

Schema `nevr-cargo-manifest`, `schema_version` 1, as today (`src/cdn/cdn_manifest.h`). Three keys are added; every other key is
unchanged and still written.

```json
{
  "schema": "nevr-cargo-manifest",
  "schema_version": 1,
  "pallets": {
    "format": "nevr-pallet",
    "version": 1,
    "files": {
      "9f2c...<64 hex>": {"size": 1048590},
      "41ab...<64 hex>": {"size": 220417}
    }
  },
  "labels": {
    "game": {
      "entries": [
        {"platform": "windows-x86_64", "type": "0x4a4c32c49300b8a0", "name": "0x3fa6d25bc24a7b01", "format": "zstd-frame",
         "sha256": "0b1e...<64 hex>", "size": 412, "bytes": 1024, "align": 16,
         "pallet": "9f2c...<64 hex>", "pallet_offset": 0},
        {"platform": "windows-x86_64", "type": "0xbeac1969cb7b8861", "name": "0x3fa6d25bc24a7b01", "format": "zstd-frame",
         "sha256": "77d0...<64 hex>", "size": 1048178, "bytes": 4194304, "align": 4096,
         "pallet": "9f2c...<64 hex>", "pallet_offset": 412},
        {"platform": "windows-x86_64", "type": "0x4a4c32c49300b8a0", "name": "0x11aa22bb33cc44dd", "format": "zstd-frame",
         "sha256": "c3f1...<64 hex>", "size": 388, "bytes": 1024, "align": 16}
      ]
    }
  }
}
```

The third entry is on no pallet: a client fetches it per object. The hashes are elided placeholders (`9f2c...<64 hex>`); a real
manifest, and the P7 golden manifest, carry 64 hex characters.

| Key | Where | Type | Rule |
| --- | --- | --- | --- |
| `pallets` | top level | object | optional; absent means no object is on a pallet |
| `pallets.format` | `pallets` | string | `nevr-pallet`; any other value: the whole `pallets` key is ignored |
| `pallets.version` | `pallets` | unsigned | `1`; any other value: the whole `pallets` key is ignored |
| `pallets.files` | `pallets` | object | key: the pallet's sha256 (64 lowercase hex); value: `{"size": <unsigned, > 0>}` |
| `pallet` | entry | string | 64 lowercase hex, a key of `pallets.files` |
| `pallet_offset` | entry | unsigned | the object's first byte in the pallet |

Reader rules (`ParseManifest`, `src/cdn/cdn_manifest.cpp`). None refuses the manifest or an entry: each makes the entry "not on a
pallet", and is counted under its reason in one `cdn_pallet result=ignored` record per manifest.

| Reason | Condition |
| --- | --- |
| `pallets_format` | `pallets` is not an object, or `format` is not `nevr-pallet` (every entry is then off pallets) |
| `pallets_version` | `version` is not 1 (every entry is then off pallets) |
| `bad_pallet_file` | a `files` key that is not 64 lowercase hex, or a value without an unsigned `size` > 0 (that pallet only) |
| `half_placement` | an entry with one of `pallet` and `pallet_offset` and not the other, or either of the wrong JSON type |
| `unknown_pallet` | an entry's `pallet` is not a key of `files` |
| `past_end` | `pallet_offset + size` is more than the pallet's `size`, or overflows 64 bits |
| `overlap` | two entries of one pallet, with different `sha256`, whose byte ranges overlap (every entry of that pallet is then off pallets) |
| `split_object` | entries with one `sha256` that name different pallets or offsets (every entry of that sha256 is then off pallets) |

Placement belongs to the object (ADR 0055 decision 3): an entry with neither key whose `sha256` another entry places is on that
pallet at that offset, and is not `split_object`. Only two different placements of one `sha256` are.

`pallets`, `pallet` and `pallet_offset` stop counting toward `unknown_fields`. In memory an `Entry` gains `std::uint32_t pallet`
(an index into `Manifest::pallets`, `kNoPallet` when off pallets) and `std::uint64_t pallet_offset`; `Manifest` gains
`std::vector<Pallet> pallets` (`{std::string sha256; std::uint64_t size;}`) and `PalletIgnored ignored_pallet` (one count per reason).
`ManifestEntryMemoryBytes` adds the two fields (12 bytes before padding). `SameMountRecords` (`src/cdn/cdn_run.h`) does not compare them: they do not change
what `Mount` builds.

## 2. The pallet file

```
offset 0                      offset a                      offset b              size
| frame of object A (size_A) | frame of object B (size_B) | ... frame of object N |
```

- Whole zstd frames, end to end, each byte-identical to the object's blob at `blobs/sha256/<object sha256>`. No header, no padding,
  no trailer, no index inside the file.
- File name and key: `blobs/sha256/<sha256 of the whole file>`. Cache-Control: `public, max-age=31536000, immutable`
  (`cacheControlImmutable`, `tools/cmd/cargo-publish/main.go`).
- One object appears once in a pallet. A pallet may hold objects no manifest names (after a repalletize or a removed object).
- Size cap: `-max-pallet-bytes` of the palletize tool, default 256 MiB (ADR 0055, open question 1). An object larger than the cap is
  a pallet of its own.

## 3. Client fetch (first build)

New file src/cdn/cdn_pallet.h and .cpp (new): two pure parts and one streaming part, shared by PC and Quest.

**`PlanPallets(plan items, manifest) -> PalletPlan`** (pure).
1. Take the items the run would fetch today (not cached, not already fetched or failed in this run), in plan order.
2. For each, if its entry is on a pallet, add the entry to that pallet's list; else add it to the per-object list.
3. Order pallets by the plan position of their first needed entry; within a pallet, order the needed entries by `pallet_offset`.
4. Output: the pallets (sha256, size, needed entries, and `entries`: every manifest entry placed on the pallet, one per sha256, the
   needed ones among them) and the per-object list.

**`PalletSplitter`** (streaming; one per pallet GET). Built from the pallet's size, its `entries` (cut in pallet order) and the set of
sha256 the run needs (`wanted`); fed the body as it arrives through the `HttpBody` callback; writes through `PrefetchStore`/`ObjectSink`
(`src/cdn/cdn_prefetch.h`), which the store already adapts (`StorePrefetch`, `src/cdn/cdn_run.h`).
1. Keep `pos`, the pallet byte the next body byte is.
2. Before the next entry's offset: discard bytes.
3. At its offset: if the store holds it at the entry's size (`HoldsSized`), read past it. If the store holds that name at another
   size (`Has` and not `HoldsSized`), read past it and return the entry to the caller if it is wanted, so the per-object path refuses it as today
   (`held_size_mismatch`, `kHeldWrongSize`; never skipped, `src/cdn/cdn_prefetch.h`). Otherwise `Open(sha256, size)`; feed the first header bytes to
   `CheckFrame` (`src/cdn/cdn_validate.h`) against the entry's `size` and `bytes`, hash every byte, write every byte. An entry the run
   does not want is written and checked the same way.
4. At its end: the digest must equal the entry's `sha256`; then `Commit`, and `on_commit` is called for every entry committed, wanted or
   not. Any failed check: `Abort`, and an entry the run wants is marked failed; go on at the next entry's offset.
5. A body byte past the pallet's `size`: end the transfer (`too_long`).
6. At the end of the transfer: every wanted entry not committed (never reached, or failed) is returned to the caller. An entry the run
   does not want that was not committed is neither counted nor returned.

**The run** (`FetchAndMount`, `src/cdn/cdn_run.cpp`). The pallet step is one new step of `FetchAndMount`, at its step 3, before
the branch on `first_run`; it serves every caller of `FetchAndMount` (a client's background fetch, `FetchBeforeBoot` for a client's
boot-only labels and a server's boot set, the first-run service in `src/cdn/cdn_service.cpp`). `Prefetch`, `Transfer` and
`Download` are not changed.
1. `PlanPallets` over the items to fetch (the served labels' items, as both branches take them today). The `StorePrefetch`
   adapter the splitter writes through is built from those same items, so it knows the decompressed size (`bytes`) of every object a
   pallet delivers; an adapter built from a narrower list would commit such an object with `bytes` 0.
2. For each pallet in order: one `env.Get(base_url + "blobs/sha256/" + pallet sha256)` through a `PalletSplitter`, with the run's
   own `keep_going` and a stall bound of `RunConfig::stall_ms` (the bound `Prefetch` is given today; the `Download` loop has none,
   so a pallet GET in a background run gains one), and a byte floor of `kPalletFloorBytesPerSecond` (1024) bytes a second over each
   stall window (`src/cdn/cdn_run.h`). Accept 200 and 206 (`IsWholeBody`). Any other status, a transport failure, a stall or a
   window under the floor: stop that pallet. Cancel stops the run as today.
3. Write one `cdn_pallet` record per pallet (section 6).
4. Append the pallet's returned entries to the per-object list, in plan order.
5. Hand the per-object list to the run's own path, unchanged: a `first_run` run builds `PrefetchConfig::objects` from it and calls
   `Prefetch`; any other run loops `Download` over it. Progress, `cdn_blob` records, `fetchedShas`/`failedShas`, the
   `undeliverable` rule for pin labels, `ClassifyPrefetch` and the `cdn_done` totals count each object once, as stored by whichever
   path stored it; an object a pallet stored counts as fetched. Progress counts, first, the `size` (the stored frame bytes, the unit of `plan.fetch_bytes`) of each object the pallet step
   committed, and a
   `first_run` run's `Prefetch` callback adds its own done bytes to them (today it sets `done_bytes` from `Prefetch`'s count alone),
   so progress never goes backwards.
6. The demand resolve (`ResolveDemand`, `src/cdn/cdn_demand.cpp`) calls `Download` and `Prefetch` directly, not `FetchAndMount`,
   and is not changed.

Storage: the plan's budget is unchanged, because only needed objects are written. Bytes downloaded can exceed bytes stored; the
`cdn_pallet` record carries both.

## 4. Publishing

The order of a publish: `cargo-extract` or `cargo-pack` (a set of new objects and its manifest, unchanged) -> `cargo-merge`
(joins it to the live manifest) -> **`cargo-palletize`** (new) -> `cargo-publish`.

**`cargo-merge`** (`tools/cmd/cargo-merge/main.go`).
1. Read a top-level `pallets` key in either input; refuse a `format` or `version` it does not know.
2. Output `pallets.files` = the union of both inputs'. A pallet sha256 in both with different `size`: refused.
3. An object `sha256` placed on different pallets or offsets across the two inputs: refused (one object, one pallet, ADR 0055
   decision 3). Entries keep their raw bytes, so their `pallet` keys pass through.
4. Write `pallets` after `schema_version`, only when either input has one.

**`cargo-palletize`** (new, tools/cmd/cargo-palletize/, Go, ADR 0044).

```
cargo-palletize -manifest <manifest.json.zst> -manifest-sha256 <hex> -blobs <dir> -out <dir> [-max-pallet-bytes <n>]
```

1. Read the manifest (pinned by its sha256, as `cargo-merge` pins its inputs). Refuse a `pallets` key it does not know.
2. Build the placement of each object sha256 from the entries that carry one (two different placements of one sha256: refused).
   Collect the distinct sha256s that no entry places, keeping, for each, the first (platform, label) that names it, in document
   order. An object any entry already places is never laid out again (ADR 0055 decision 3).
3. Group them by (platform, label); within a group keep document order.
4. Cut each group into pallets: append objects until the next would pass `-max-pallet-bytes`; an object larger than the cap is a
   pallet alone.
5. For each pallet: read each object from `<blobs>/blobs/sha256/<hex>`, check it hashes to its name and its size is the entry's,
   write the bytes end to end to a temporary file in `<out>/blobs/sha256/`, hash the file, rename it to its sha256. Record each
   object's offset.
6. Write the manifest with `pallet` and `pallet_offset` on every entry of a placed sha256 (the new placements, and the existing
   placement copied onto any entry of an already-placed sha256 that lacked it) and the new pallets in `pallets.files`
   (existing ones kept), as one zstd frame `<out>/manifest.json.zst`, refused when it exists. Print its sha256 and the counts
   (pallets, objects, bytes) as one JSON line.
7. Copy each placed object's blob from `-blobs` into `<out>/blobs/sha256/` beside the pallets, so `<out>` is one set
   `cargo-publish -dir <out>` sends whole: the per-object blobs stay published (ADR 0055 decision 8), and one the bucket already
   holds is skipped by its HEAD.

On the first run against a live manifest with no pallets, every object is placed; `-blobs` must hold every object the manifest
names (an extract of the whole set does).

**`cargo-publish`** (`tools/cmd/cargo-publish/main.go`).
1. Upload: unchanged. Pallets are files under `blobs/sha256/`, start with the zstd magic and hash to their names, so `buildPlan`
   takes them; blobs (pallets among them) go before the by-hash manifest, which goes before the live one.
2. New check before anything is sent: every pallet `pallets.files` names is in the set or already in the bucket (signed HEAD of the
   key the set's blobs go to, `blobBase(prefix) + "blobs/sha256/<hex>"`: the bucket root for `v1/` and `v2/`, the prefix's own
   `blobs/sha256/` for a staging prefix); a missing one refuses the publish. Each pallet's stored size must equal its `size`.
3. `-manifest-only`: `verifyBlobsOnCDN` HEADs the named pallets as well as the named blobs.
4. The summary counts pallets apart from blobs.

## 5. Later pieces (not the first build)

**Ranges and resume** (ADR 0055 decision 10). Built: the resume of a stalled whole-pallet transfer. It is a GET of
`bytes=<bytes received>-` on a new connection, after the stalled one ends, at most `kPalletResumeAttempts` (2) times, and none
after the run's ceiling. A 200 answer restarts the pallet from byte zero: the bytes the run already
holds are skipped, not hashed again. A 206 is taken as the body from the asked byte, and its `Content-Range` is not read (a
wrong offset fails the pallet's sha256). The pallet's sha256 is checked over each byte of the pallet once, in order, across the
splice. Not built: `Env::Get` byte ranges for single objects. Their rules are decided with that piece: a range answer must be
206 with a `Content-Range` that names the asked range; one range per request, never a multi-range; neighbouring needed objects
merged when the gap between them is below a bound decided with the piece; a pallet fetched whole when the needed bytes pass the
whole-vs-range threshold.

**Housekeeping** (new, tools/cmd/cargo-housekeep/, ADR 0055 decision 7).
1. List the bucket's manifests: `v1/manifest.json.zst`, `v2/manifest.json.zst`, every key under `v1/manifests/` and
   `v2/manifests/`, and every manifest under each staging prefix. Read each by signed GET; a manifest that cannot be read or parsed
   stops the run with nothing marked or deleted.
2. The named set: every entry's `sha256` and every `pallets.files` key, across all of them.
3. List the root `blobs/sha256/` (a staging prefix's own `<prefix>blobs/sha256/` is not swept by this piece). A key not in the
   named set is marked in the bucket key `housekeeping/marks.json`, written by conditional PUT (If-Match on the ETag read, as
   `-replace-live` writes the live manifest), so two runs cannot lose each other's marks (key, time first seen unnamed); a
   marked key now named is unmarked.
4. Delete a key only when it is marked, still unnamed in this run, and its mark is older than the grace period (14 days, open
   question 2). Write the marks back. Log one record per deletion and one summary.
5. Dry run is the default; `-apply` deletes.

**Repalletize** (a mode of the housekeeping tool, ADR 0055 decisions 6 and 9). Read the live manifest; for each (platform, label)
measure the live bytes of each pallet it uses against the pallet's size; where the label needs pallets whose live share is under a
bound decided with this piece, write new pallets of its live objects (section 4 steps 4-5), write the manifest that points there,
and publish it with `cargo-publish -replace-live`. Old pallets are freed by housekeeping once no served manifest names them.

**Retire per-object blobs** (ADR 0055 decision 8): a housekeeping option, once every supported client build reads pallets.

## 6. Log records

Added to `docs/reference/logs/nevr-cdn.md` with the piece that writes them.

- `cdn_pallet result=ignored source=<boot|fetch> <reason>=<n> ...` (Warning, once per manifest that has any): the counts of
  section 1's table; consequence "these objects are fetched one at a time".
- `cdn_pallet result=<ok|partial|failed> pallet=<sha256> size=<n> needed=<n> stored=<n> held=<n> failed=<n>
  bytes_downloaded=<n> bytes_stored=<n> ms=<n> http_status=<n>` (Info for `ok`, Warning otherwise, with `reason=<http_status|
  transport|stalled|too_long|cancelled>` and the consequence "the rest of this pallet's objects are fetched one at a time").
- `cdn_done` gains `pallets=<n>` and `pallet_bytes=<n>`.

## 7. Tests, red first

Each test is written before its code and shown to fail without it (`mutant-proof`, `nevr-test-row`); a new test file gets its
map rows in the same piece. GTest files are the existing ones under `src/quest/tests/` unless named.

**P1 parser** (`cdn_manifest_test.cpp`)
- A manifest with `pallets` and placed entries parses; each entry's pallet index and offset are the document's.
- One test per row of section 1's reader table: the condition gives that reason's count and leaves the entry (or every entry the
  row names) off pallets, and the manifest and every entry still parse.
- A manifest of today (no `pallets`) parses to the same entries as before, with every entry off pallets.
- `pallets`, `pallet` and `pallet_offset` are not counted in `unknown_fields`; another new key still is.
- `SameMountRecords` is true for two manifests that differ only in pallet placement.

**P2 plan** (cdn_pallet_test.cpp, new)
- Needed entries on two pallets and one off: two pallets in plan order, offsets sorted, one per-object entry.
- A cached entry, and one already fetched in this run, is in no list.
- Two entries with one sha256 are planned once.

**P3 splitter** (cdn_pallet_test.cpp)
- A pallet fed in one chunk, and fed one byte at a time, commits every needed object with the bytes of its blob.
- An object not needed, and one the store holds at its size, is not written.
- An object the store holds under its name at another size is not written and is returned to the caller.
- A corrupted byte inside one needed object: that object is aborted and returned, the objects after it commit.
- A body that ends early returns every needed object not committed; one longer than `size` ends with `too_long`.
- A frame header that disagrees with the entry is refused before any byte of it is written.

**P4 run, background branch** (`cdn_run_test.cpp`, with `cdn_fake_env.h`; a run without `first_run`)
- A cold cache with one pallet: one GET of the pallet, no GET of any object, every object stored, then mounted as today.
- The pallet answers 404: every object of it is fetched per object in the same run, and the run ends `ok`.
- The pallet breaks after its second object: those two are stored from the pallet, the rest per object; `cdn_done` counts each once.
- A pin-label object whose per-object fetch then fails with a 4xx still makes the set `undeliverable`; a pallet failure alone never does.
- A manifest with no `pallets` makes exactly the requests it makes today.
- A pallet that stalls past `RunConfig::stall_ms`, or delivers fewer than `kPalletFloorBytesPerSecond` bytes a second over a window of that length, is stopped (`stalled`) and its objects fetched per object.

**P5 run, `first_run` branch** (`cdn_run_test.cpp` and `cdn_boot_fetch_test.cpp`): the P4 cases for a `first_run` run, whose
per-object path is `Prefetch`; the pallet's leftovers reach `Prefetch` and only them; `ClassifyPrefetch`'s outcome for the run is
unchanged when every object came from a pallet; progress reported to `RunConfig::progress` never decreases across the pallet step
and the `Prefetch` that follows it, and never exceeds the run's total; an object a pallet delivers is committed with its manifest `bytes`, not 0. `cdn_demand_test.cpp`: a demand resolve against a manifest with pallets makes no
pallet request.

**P6 cargo-merge** (`tools/cmd/cargo-merge/main_test.go`): union of two inputs' pallets; same pallet with two sizes refused; one
object on two placements refused; an unknown `pallets` format refused; inputs with no `pallets` give byte-identical output to today.

**P7 cargo-palletize** (tools/cmd/cargo-palletize/main_test.go, new): the bytes at each offset equal the object's blob; the pallet's
name is its sha256; grouping by (platform, label); the size cap, and an object larger than it alone; entries already on a pallet
untouched; an unplaced entry whose sha256 another entry places gets that placement and no new pallet; two placements of one sha256
refused; a blob that does not hash to its name refused, nothing written; the output read by the C++ parser's rules (a golden
manifest checked by the P1 tests).

**P8 cargo-publish** (`tools/cmd/cargo-publish/main_test.go`): a pallet neither in the set nor in the bucket refuses the publish
before anything is sent; a bucket pallet of another size refuses it; `-manifest-only` HEADs pallets; under a staging prefix the HEAD
is of `<prefix>blobs/sha256/<hex>`.

**L1 ranges** (with the piece): a range answer that is not 206 with the asked `Content-Range` is not split as a range; a 200 is
split whole; no request carries two ranges. A resume asks from the bytes the run has received (built, section 5).

**L2 housekeeping** (tools/cmd/cargo-housekeep/main_test.go, new, against a fake bucket): dry run deletes nothing; a manifest that
cannot be read or parsed stops the run with nothing marked or deleted; a key any served manifest names (an entry's `sha256` or a
`pallets.files` key) is never marked; an unnamed key is marked, not deleted, on its first run; a marked key is deleted only on a
later run past the grace period while still unnamed; a marked key that is named again is unmarked; a marks write that loses its
`If-Match` race writes nothing and stops.

**L3 repalletize** (with the piece): the new manifest places every live object on exactly one pallet; each moved object's bytes
at its new offset equal its blob; the publish adds and deletes nothing.

**L4 retire per-object blobs** (with the piece): a blob is retired only when it is on a pallet in every served manifest that names
it, and housekeeping's grace applies to it as to any key.

## 8. Order of work

Each piece lands on its own, in this order. The client pieces are inert until a manifest carries `pallets`; the publish pieces
write nothing live until someone runs them against the live prefix.

| Piece | What | Depends on |
| --- | --- | --- |
| P1 | parser: pallet keys, reader table, memory count | — |
| P2 | `PlanPallets` | P1 |
| P3 | `PalletSplitter` | P1 |
| P4 | `FetchAndMount`'s pallet step, background branch: fallback to `Download`, `cdn_pallet` records, log doc | P2, P3 |
| P5 | the same step's leftovers handed to `Prefetch` in a `first_run` run (boot fetch, first-run service) | P4 |
| P6 | `cargo-merge` learns `pallets` | — |
| P7 | `cargo-palletize` | P6 |
| P8 | `cargo-publish` pallet checks | — |
| — | first palletized publish to a staging prefix, a client pointed at it, then to `v2/` | P1-P8 |
| L1 | ranges for single objects (the resume is built, ADR 0055 decision 10) | P4 |
| L2 | housekeeping (mark and sweep) | P8 |
| L3 | repalletize | L2 |
| L4 | retire per-object blobs | L2, every supported client on P4 |
