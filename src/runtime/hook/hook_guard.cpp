#include "runtime/hook/hook_guard.h"

#include <winsock2.h>
#include <windows.h>

#include <cstring>

#include "core/logging.h"
#include "runtime/hook/write_ranges.h"

namespace {

/// Bytes compared per address. A MinHook detour writes a 5-byte JMP rel32 (or a
/// 14-byte absolute JMP when the target is out of rel32 range), so 16 covers both
/// forms plus a couple of following bytes.
constexpr int kSnapshotBytes = 16;

/// Bytes compared for a slot record: the slot's own pointer-sized word and nothing past it (RecordSlot).
constexpr int kSlotBytes = static_cast<int>(sizeof(void*));
static_assert(kSlotBytes <= kSnapshotBytes, "a slot's word fits the record's buffer");

/// What a record guards. A detour's record is a function's entry (IsOurDetour answers for it); a slot's record is one
/// data word; a byte patch's record is the bytes PatchBytes wrote, which are no function's entry, so a width that
/// happens to equal a detour's is not taken for one.
constexpr unsigned char kKindDetour = 0;
constexpr unsigned char kKindSlot = 1;
constexpr unsigned char kKindBytes = 2;

/// The table has no cap: it is a list of chunks, and a Record() that finds every slot taken adds a chunk. This table is
/// our own, not a game structure, so the game's binaries give it no size, and no count of the install is known before
/// the installs run (one call line records one detour per table row or per script hook; a combat build recorded 173).
/// The first chunk is static, so a boot that records fewer detours allocates nothing; each further chunk is VirtualAlloc'd
/// (no heap; VirtualAlloc takes no loader lock, and MinHook's own trampoline buffer is VirtualAlloc'd on the same
/// installs). A chunk is never freed: hooked addresses live for the process.
///
/// kSitesPerChunk is a growth step, not a limit: how many slots one allocation adds. A boot that records few detours
/// fits the static chunk, and a combat boot adds two chunks; a chunk is a few KiB, so a step this size wastes little
/// of the pages VirtualAlloc commits.
///
/// The table holds live records: a retired record's slot is reused. Only an allocation that fails drops a record:
/// Record() counts the drop (never silent), VerifyAll() reports it at ERROR with the allocation's Win32 error, and
/// DroppedCount() exposes it.
constexpr int kSitesPerChunk = 64;

/// One slot. Writers change a slot only under g_writerLock, with `seq` odd, and readers skip a
/// slot whose `seq` is odd. `gen` is the record's generation (unique per published record), or 0
/// when the slot is free. Readers take no lock: a seqlock read copies the slot only when `seq` is
/// even and unchanged across the copy, so a reader never sees half a record.
struct GuardedSite {
  volatile LONG seq;
  volatile LONG gen;
  volatile LONG reportedGen;  // generation whose overwrite ERROR has been logged — a collision
                              // that stays overwritten (nothing un-overwrites one) must not
                              // re-log the identical ERROR every ~30s periodic check.
  const void* target;
  const char* name;  // string literal from the call site; not owned
  int width;         // how many of `bytes` are compared: kSnapshotBytes for a detour, kSlotBytes for a slot
  unsigned char kind;  // kKindDetour, kKindSlot or kKindBytes
  unsigned char bytes[kSnapshotBytes];
};

struct Snapshot {
  const void* target;
  const char* name;
  int width;
  unsigned char kind;
  unsigned char bytes[kSnapshotBytes];
  LONG gen;
  LONG seq;  // the slot's seq when it was copied: even, and unchanged across the copy
};

/// kSitesPerChunk slots and the link to the next chunk. A chunk is linked (published) by a writer under g_writerLock
/// after its memory is zeroed and before any of its slots is counted in g_slotsUsed, so a reader that scans an index
/// below g_slotsUsed always finds its chunk. Readers follow `next` without a lock.
struct GuardChunk {
  GuardedSite sites[kSitesPerChunk];
  GuardChunk* volatile next;
};

/// Returns zeroed memory of `bytes` for one chunk, or null with the Win32 error set. A test swaps it for one that fails.
using ChunkAllocator = void* (*)(std::size_t bytes);

void* AllocateChunkMemory(std::size_t bytes) {
  // VirtualAlloc'd pages are zero-filled: every slot starts free (gen 0) and stable (seq 0).
  return VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
}

GuardChunk g_firstChunk;               // static: a boot that records few detours allocates nothing
GuardChunk* g_lastChunk = &g_firstChunk;  // written only under g_writerLock
ChunkAllocator g_allocateChunk = &AllocateChunkMemory;

// Serializes Record, RecordBytes, Retire and ResetForTest. An SRW lock, not a spin lock: a
// Record can run under the loader lock during boot, and an uncontended acquire calls no loader
// code. Nothing holds it while logging.
SRWLOCK g_writerLock = SRWLOCK_INIT;

volatile LONG g_generation = 0;   // last generation handed out
volatile LONG g_slotsUsed = 0;    // one past the highest slot index ever claimed: readers scan up to here
volatile LONG g_slotsHeld = kSitesPerChunk;  // slots in the linked chunks
volatile LONG g_recorded = 0;     // live records
volatile LONG g_dropped = 0;           // Record() calls whose chunk allocation failed
volatile LONG g_dropReported = 0;       // g_dropped value VerifyAll() last reported
volatile LONG g_firstDropClaimed = 0;   // one writer fills the three fields below
volatile LONG g_firstDropPublished = 0;
const void* g_firstDropTarget = nullptr;
const char* g_firstDropName = nullptr;
DWORD g_firstDropError = 0;             // the Win32 error of the first failed chunk allocation

/// The slot at table index `i`, or null when no linked chunk holds it. Lock-free: walks the published links.
GuardedSite* SiteAt(LONG i) {
  GuardChunk* chunk = &g_firstChunk;
  LONG base = 0;
  while (chunk != nullptr && i >= base + kSitesPerChunk) {
    chunk = static_cast<GuardChunk*>(InterlockedCompareExchangePointer(
        reinterpret_cast<PVOID volatile*>(&chunk->next), nullptr, nullptr));
    base += kSitesPerChunk;
  }
  return chunk != nullptr ? &chunk->sites[i - base] : nullptr;
}

#ifdef NEVR_TEST_HOOKS
void (*g_beforePublishForTest)() = nullptr;
/// Runs in VerifyAll right after a slot is copied, before the target's bytes are read.
void (*g_afterReadForTest)() = nullptr;
#endif

/// Committed+readable check that does not use IsBadReadPtr (deprecated, and
/// unreliable under Wine).
bool Readable(const void* addr, size_t len) {
  MEMORY_BASIC_INFORMATION mbi;
  if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return false;
  if (mbi.State != MEM_COMMIT) return false;
  if ((mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
  const auto start = static_cast<const unsigned char*>(mbi.BaseAddress);
  const auto want_end = static_cast<const unsigned char*>(addr) + len;
  return want_end <= start + mbi.RegionSize;
}

void FormatBytes(const unsigned char* src, int n, char* out, size_t out_cap) {
  size_t used = 0;
  for (int i = 0; i < n && used + 3 < out_cap; i++) {
    const int written = snprintf(out + used, out_cap - used, "%02x", src[i]);
    if (written <= 0) break;
    used += static_cast<size_t>(written);
  }
  out[used < out_cap ? used : out_cap - 1] = '\0';
}

LONG SlotsInUse() { return InterlockedCompareExchange(&g_slotsUsed, 0, 0); }

/// Copies slot `i` when it holds a record and no writer is changing it. Lock-free: see GuardedSite.
bool ReadSlot(LONG i, Snapshot& out) {
  GuardedSite* site = SiteAt(i);
  if (site == nullptr) return false;
  GuardedSite& s = *site;
  const LONG before = InterlockedCompareExchange(&s.seq, 0, 0);
  if ((before & 1) != 0) return false;
  const LONG gen = InterlockedCompareExchange(&s.gen, 0, 0);
  if (gen == 0) return false;
  out.target = s.target;
  out.name = s.name;
  out.width = s.width;
  out.kind = s.kind;
  memcpy(out.bytes, s.bytes, kSnapshotBytes);
  out.gen = gen;
  out.seq = before;
  return InterlockedCompareExchange(&s.seq, 0, 0) == before;
}

/// True when this call is the first to report the record of generation `gen` in slot `i`. A slot
/// reused by a later record has a new generation, so the new record's first overwrite is reported.
bool ClaimReport(LONG i, LONG gen) {
  GuardedSite* site = SiteAt(i);
  if (site == nullptr) return false;
  GuardedSite& s = *site;
  for (;;) {
    const LONG prev = InterlockedCompareExchange(&s.reportedGen, 0, 0);
    if (prev == gen) return false;
    if (InterlockedCompareExchange(&s.reportedGen, gen, prev) == prev) return true;
  }
}

}  // namespace

namespace nevr_hook_guard {

namespace {

// `bytes` is the owner's record of what it wrote, or null to snapshot what is at `target` now; `width` is how many
// bytes the record holds and VerifyAll compares; `kind` says what the record guards.
void RecordImpl(const void* target, const char* name, const unsigned char* bytes, int width, unsigned char kind) {
  if (target == nullptr) return;
  if (!Readable(target, static_cast<size_t>(width))) return;

  AcquireSRWLockExclusive(&g_writerLock);
  LONG idx = -1;
  GuardedSite* site = nullptr;
  const LONG held = InterlockedCompareExchange(&g_slotsHeld, 0, 0);
  for (LONG i = 0; i < held; i++) {
    GuardedSite* candidate = SiteAt(i);
    if (candidate == nullptr) break;  // a slot below g_slotsHeld is always in a linked chunk; never a null read
    if (InterlockedCompareExchange(&candidate->gen, 0, 0) == 0) {
      idx = i;
      site = candidate;
      break;
    }
  }
  if (site == nullptr) {
    // Every slot is taken: add a chunk. Its first slot is the next index.
    auto* chunk = static_cast<GuardChunk*>(g_allocateChunk(sizeof(GuardChunk)));
    if (chunk == nullptr) {
      const DWORD error = GetLastError();
      ReleaseSRWLockExclusive(&g_writerLock);
      // No Log() here, one line per dropped hook would repeat itself: the drop is counted
      // and VerifyAll() (tick, plugin loader: never under the lock) reports it.
      if (InterlockedCompareExchange(&g_firstDropClaimed, 1, 0) == 0) {
        g_firstDropTarget = target;
        g_firstDropName = name != nullptr ? name : "(unnamed)";
        g_firstDropError = error;
        InterlockedExchange(&g_firstDropPublished, 1);
      }
      InterlockedIncrement(&g_dropped);
      return;
    }
    InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(&g_lastChunk->next), chunk);
    g_lastChunk = chunk;
    idx = held;
    site = &chunk->sites[0];
    InterlockedExchange(&g_slotsHeld, held + kSitesPerChunk);
  }

  GuardedSite& s = *site;
  const LONG gen = InterlockedIncrement(&g_generation);
  InterlockedIncrement(&s.seq);  // odd: readers skip the slot until it is published
  s.target = target;
  s.name = name != nullptr ? name : "(unnamed)";
  s.width = width;
  s.kind = kind;
  memcpy(s.bytes, bytes != nullptr ? bytes : static_cast<const unsigned char*>(target), static_cast<size_t>(width));
#ifdef NEVR_TEST_HOOKS
  if (g_beforePublishForTest != nullptr) g_beforePublishForTest();
#endif
  InterlockedExchange(&s.gen, gen);
  InterlockedIncrement(&g_recorded);
  if (idx + 1 > g_slotsUsed) InterlockedExchange(&g_slotsUsed, idx + 1);
  InterlockedIncrement(&s.seq);  // even: the slot is stable
  ReleaseSRWLockExclusive(&g_writerLock);
}

}  // namespace

void Record(const void* target, const char* name) { RecordImpl(target, name, nullptr, kSnapshotBytes, kKindDetour); }

void RecordBytes(const void* target, const char* name, const unsigned char (&bytes)[16]) {
  static_assert(sizeof(bytes) == kSnapshotBytes, "the host's hook record is the guard's snapshot size");
  RecordImpl(target, name, bytes, kSnapshotBytes, kKindDetour);
}

void RecordSlot(const void* slot, const char* name, const void* value) {
  unsigned char word[kSlotBytes];
  memcpy(word, &value, kSlotBytes);
  RecordImpl(slot, name, word, kSlotBytes, kKindSlot);
}

void RecordPatch(const void* site, const char* name, const void* bytes, std::size_t size) {
  if (bytes == nullptr || size == 0) return;
  const int width = size < static_cast<std::size_t>(kSnapshotBytes) ? static_cast<int>(size) : kSnapshotBytes;
  RecordImpl(site, name, static_cast<const unsigned char*>(bytes), width, kKindBytes);
}

const char* OwnerOf(const void* target) {
  const LONG used = SlotsInUse();
  for (LONG i = 0; i < used; i++) {
    Snapshot snap{};
    if (ReadSlot(i, snap) && snap.target == target) return snap.name;
  }
  return nullptr;
}

bool IsOurDetour(const void* target) {
  if (target == nullptr || !Readable(target, kSnapshotBytes)) return false;
  const LONG used = SlotsInUse();
  for (LONG i = 0; i < used; i++) {
    Snapshot snap{};
    if (!ReadSlot(i, snap) || snap.target != target) continue;
    if (snap.kind != kKindDetour) continue;  // a slot is a data word and a patch is no function's entry
    if (memcmp(target, snap.bytes, kSnapshotBytes) == 0) return true;
  }
  return false;
}

int Retire(const void* target) {
  int retired = 0;
  const char* firstName = nullptr;
  if (target != nullptr) {
    AcquireSRWLockExclusive(&g_writerLock);
    const LONG used = SlotsInUse();
    for (LONG i = 0; i < used; i++) {
      GuardedSite* site = SiteAt(i);
      if (site == nullptr) break;  // an index below g_slotsUsed is always in a linked chunk; never a null read
      GuardedSite& s = *site;
      if (InterlockedCompareExchange(&s.gen, 0, 0) == 0 || s.target != target) continue;
      if (firstName == nullptr) firstName = s.name;
      InterlockedIncrement(&s.seq);  // odd: readers skip the slot while it is freed
      InterlockedExchange(&s.gen, 0);
      InterlockedIncrement(&s.seq);  // even
      InterlockedDecrement(&g_recorded);
      retired++;
    }
    ReleaseSRWLockExclusive(&g_writerLock);
  }
  const unsigned long long va = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(target));
  if (retired == 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] hook retire refused va=0x%llX reason=not_recorded; no guard record was there to forget",
        va);
    return 0;
  }
  Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] hook retired name=%s va=0x%llX records=%d", firstName, va, retired);
  return retired;
}

int VerifyAll(const char* context) {
  const LONG used = SlotsInUse();
  int mismatches = 0;
  int newlyReported = 0;

  for (LONG i = 0; i < used; i++) {
    Snapshot snap{};
    if (!ReadSlot(i, snap)) continue;
#ifdef NEVR_TEST_HOOKS
    if (g_afterReadForTest != nullptr) g_afterReadForTest();
#endif
    if (snap.target == nullptr) continue;
    if (!Readable(snap.target, static_cast<size_t>(snap.width))) continue;

    unsigned char now[kSnapshotBytes];
    memcpy(now, snap.target, static_cast<size_t>(snap.width));
    if (memcmp(now, snap.bytes, static_cast<size_t>(snap.width)) == 0) continue;

    // The bytes differ, and a Retire explains that: it changes the slot (seq, then gen 0) before MH_RemoveHook writes the
    // game's bytes back, so a copy taken across that is not an overwrite. A Record can reuse the slot the same way. A slot
    // whose seq or gen moved since the copy is skipped; an overwrite that is still there is found by the next pass.
    GuardedSite& live = *SiteAt(i);  // ReadSlot found it, and a linked chunk is never unlinked
    if (InterlockedCompareExchange(&live.seq, 0, 0) != snap.seq ||
        InterlockedCompareExchange(&live.gen, 0, 0) != snap.gen) {
      continue;
    }
    mismatches++;
    // Edge-triggered: log this record's ERROR once, the first check that finds
    // it overwritten. Nothing un-overwrites a clobbered hook, so without this
    // gate the identical line repeats every ~30s periodic check forever.
    if (!ClaimReport(i, snap.gen)) continue;
    newlyReported++;

    char expected[kSnapshotBytes * 2 + 1];
    char actual[kSnapshotBytes * 2 + 1];
    FormatBytes(snap.bytes, snap.width, expected, sizeof(expected));
    FormatBytes(now, snap.width, actual, sizeof(actual));

    // ERROR, not Warning: an operator MUST act. Two MinHook instances on one
    // address means the second trampolined off our JMP stub, and which of the
    // two hooks actually runs is not determined by either of them.
    Log(EchoVR::LogLevel::Error,
        "[NEVR.PATCH] hook overwritten name=%s va=0x%llX after=%s "
        "expected=%s actual=%s — another module detoured an address gamepatches "
        "already owns",
        snap.name, static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(snap.target)),
        context != nullptr ? context : "(unknown)", expected, actual);
  }

  // A chunk allocation that failed means detours that nothing is watching. Reported at ERROR each
  // time the dropped count has grown since the last report, so it cannot pass as quiet.
  const LONG dropped = InterlockedCompareExchange(&g_dropped, 0, 0);
  const LONG lastReported = InterlockedExchange(&g_dropReported, dropped);
  if (dropped > lastReported) {
    const bool haveFirst = InterlockedCompareExchange(&g_firstDropPublished, 0, 0) != 0;
    Log(EchoVR::LogLevel::Error,
        "[NEVR.PATCH] hook guard table full cap=%d dropped=%ld first=%s va=0x%llX error=%lu after=%s — "
        "the table could not grow (its chunk allocation failed), so those detours are NOT guarded against overwrite",
        Capacity(), static_cast<long>(dropped), haveFirst ? g_firstDropName : "(unknown)",
        static_cast<unsigned long long>(haveFirst ? reinterpret_cast<uintptr_t>(g_firstDropTarget) : 0),
        static_cast<unsigned long>(haveFirst ? g_firstDropError : 0), context != nullptr ? context : "(unknown)");
  }

  // Aggregate line is edge-triggered too: only fires when THIS check found a
  // new collision, not on every periodic tick for as long as an old one
  // remains overwritten. `mismatches` (the return value) still reports the
  // full current count — only the logging cadence changed.
  if (newlyReported > 0) {
    Log(EchoVR::LogLevel::Error,
        "[NEVR.PATCH] hook guard: %d new overwrite(s) detected after=%s "
        "(%d of %ld guarded address(es) now overwritten, cumulative)",
        newlyReported, context != nullptr ? context : "(unknown)",
        mismatches, static_cast<long>(RecordedCount()));
  }
  return mismatches;
}

int RecordedCount() { return static_cast<int>(InterlockedCompareExchange(&g_recorded, 0, 0)); }

bool FindOverlap(const void* start, std::size_t length, Overlap* hit) {
  if (start == nullptr || length == 0) return false;
  const auto s = reinterpret_cast<std::uintptr_t>(start);
  const LONG used = SlotsInUse();
  for (LONG i = 0; i < used; i++) {
    Snapshot snap{};
    if (!ReadSlot(i, snap)) continue;
    const auto t = reinterpret_cast<std::uintptr_t>(snap.target);
    const auto width = static_cast<std::size_t>(snap.width);
    if (!nevr_write_ranges::Overlaps(s, length, t, width)) continue;
    const char* const kind = snap.kind == kKindDetour ? "hook" : snap.kind == kKindSlot ? "slot" : "bytes";
    if (hit != nullptr) *hit = Overlap{t, width, snap.name, kind};
    return true;
  }
  nevr_write_ranges::Range r{};
  if (nevr_write_ranges::FindOverlap(s, length, &r)) {
    if (hit != nullptr) *hit = Overlap{r.start, r.length, r.name, "write"};
    return true;
  }
  return false;
}

int DroppedCount() { return static_cast<int>(InterlockedCompareExchange(&g_dropped, 0, 0)); }

int Capacity() { return static_cast<int>(InterlockedCompareExchange(&g_slotsHeld, 0, 0)); }

#ifdef NEVR_TEST_HOOKS
void SetBeforePublishForTest(void (*callback)()) { g_beforePublishForTest = callback; }
void SetAfterReadForTest(void (*callback)()) { g_afterReadForTest = callback; }
void SetChunkAllocatorForTest(void* (*allocate)(std::size_t bytes)) {
  AcquireSRWLockExclusive(&g_writerLock);
  g_allocateChunk = allocate != nullptr ? allocate : &AllocateChunkMemory;
  ReleaseSRWLockExclusive(&g_writerLock);
}

void ResetForTest() {
  AcquireSRWLockExclusive(&g_writerLock);
  // The chunks stay linked (a chunk is never freed); every slot in them is freed.
  for (GuardChunk* chunk = &g_firstChunk; chunk != nullptr; chunk = chunk->next) {
    for (GuardedSite& s : chunk->sites) {
      InterlockedExchange(&s.gen, 0);
      InterlockedExchange(&s.reportedGen, 0);
    }
  }
  InterlockedExchange(&g_recorded, 0);
  InterlockedExchange(&g_slotsUsed, 0);
  InterlockedExchange(&g_dropped, 0);
  InterlockedExchange(&g_dropReported, 0);
  InterlockedExchange(&g_firstDropClaimed, 0);
  InterlockedExchange(&g_firstDropPublished, 0);
  g_firstDropTarget = nullptr;
  g_firstDropName = nullptr;
  g_firstDropError = 0;
  g_allocateChunk = &AllocateChunkMemory;
  g_beforePublishForTest = nullptr;
  g_afterReadForTest = nullptr;
  ReleaseSRWLockExclusive(&g_writerLock);
}
#endif

}  // namespace nevr_hook_guard
