#pragma once

#include <cstddef>
#include <cstdint>

/// HookGuard — runtime detection of a second detour on an address we already own.
///
/// N84. The static checker (tools/verify_hook_invariants.py) finds double-detours
/// by scanning source, so it only sees plugins in this tree. A third-party plugin
/// is a DLL we never compile — no source-level check can reach it.
///
/// So this detects the EFFECT rather than the SOURCE: snapshot the bytes at every
/// address we detour, immediately after installing, then re-verify after each
/// plugin loads. If the bytes changed, something re-hooked our target. That works
/// against code we have never seen, which is the whole point.
///
/// Why it matters here specifically: gamepatches links MinHook from
/// extern/minhook, plugins link the vcpkg minhook::minhook port. Separate static
/// copies, separate private hook tables — MinHook cannot tell you that another
/// MinHook already owns the address. The second installer reads our JMP stub and
/// trampolines off it as if it were the original prologue.
namespace nevr_hook_guard {

/// Snapshot the first bytes at `target` under `name`. Called automatically by
/// PatchDetour (gamepatches_internal.h) after a successful install, so every
/// PatchDetour call site is covered without touching the site.
/// The table has no cap: when every slot is taken it adds a chunk (VirtualAlloc, no heap). Only an
/// allocation that fails drops the call; the drop is counted (DroppedCount) and reported at ERROR by
/// the next VerifyAll — never silent — but it never fails the boot: this is a diagnostic. It does
/// not log itself, because it runs in the boot phase, before the game's log exists.
void Record(const void* target, const char* name);

/// Record `target` under `name` with the first bytes the owner of the hook read there after enabling it
/// (16 bytes), instead of reading them now. The wrapper hook belongs to the host (runtime/host), which
/// hands the runtime what it wrote; a hook that changed the bytes since is then a mismatch at the first
/// VerifyAll. Same table, same never-fails contract as Record.
void RecordBytes(const void* target, const char* name, const unsigned char (&bytes)[16]);

/// Record the word at `slot` under `name`: the pointer-sized word it holds after a hook wrote `value` there
/// (PatchSlot in patching.h, ADR 0034 rule 1). A slot's record is that one word and nothing past it, where a
/// detour's record is the first 16 bytes of the function, so a neighbouring slot, or data beside it that the game
/// changes, is never reported as an overwrite. VerifyAll compares the word, FindOverlap reports it (kind "slot") and
/// IsOurDetour is false for it, which is no function's entry. Same table, same never-fails contract as Record.
void RecordSlot(const void* slot, const char* name, const void* value);

/// Record the bytes a byte patch wrote at `site` (PatchBytes in patching.h, ADR 0034 rule 1): the first min(size, 16)
/// of them, a record of kind "bytes". VerifyAll compares those bytes, FindOverlap reports the range as kind "bytes", and
/// IsOurDetour is false for it: a patched address is no function's detour. Same table, same never-fails contract as Record.
void RecordPatch(const void* site, const char* name, const void* bytes, std::size_t size);

/// The name a live record at exactly `target` was recorded under, or null when none is. The name is the call site's
/// string literal, not owned by the caller. A refusal names its owner with it (ADR 0034 rule 5).
const char* OwnerOf(const void* target);

/// Re-read every recorded address and compare. Logs one ERROR per mismatch with
/// the address, the name, expected vs actual bytes, and `context` (what just
/// happened — normally the plugin filename). Returns the number of mismatches.
/// Cheap: a handful of 16-byte memcmps.
int VerifyAll(const char* context);

/// Whether `target` is an address this runtime detoured and still holds: recorded, and its first bytes
/// equal the snapshot taken after install. Code that calls a game function the runtime may have
/// detoured (whose original prologue is then gone) uses this to call through our own detour, and to
/// refuse anything else.
bool IsOurDetour(const void* target);

/// Forget every live record at `target`, because the hook there is being removed. Call it before the removal
/// writes the game's bytes back (PatchRetire in patching.h does), so the restored bytes are not reported as an
/// overwrite. Returns the number of records forgotten. 0 means nothing was recorded there: the call is refused,
/// and that is logged at Warning. A successful retire logs at Debug. Logs through Log(), like VerifyAll.
int Retire(const void* target);

/// How many addresses are currently recorded (live records: a retired record is not counted).
int RecordedCount();

/// A range the runtime already owns, as FindOverlap reports it.
struct Overlap {
  std::uintptr_t start;
  std::size_t length;
  const char* name;  // the hook's or the writer's name
  const char* kind;  // "hook": a recorded detour (its first 16 bytes); "slot": a recorded slot's word (RecordSlot);
                     // "bytes": a byte patch's first bytes (RecordPatch); "write": a range ProcessMemcpy wrote
};

/// Whether [start, start + length) overlaps anything this runtime hooked or wrote: a live HookGuard record (the
/// detour's first 16 bytes, which cover MinHook's 5- and 14-byte jumps, or a slot's own word) or a range ProcessMemcpy recorded
/// (write_ranges.h). The first overlap found is copied to `*hit`. A writer that must not land on our hooks asks this
/// before it writes, and refuses the write when it is true.
bool FindOverlap(const void* start, std::size_t length, Overlap* hit);

/// How many Record() calls found every slot taken and could not add a chunk: detours nothing is guarding.
int DroppedCount();

/// How many slots the table holds now. It grows by a chunk when a Record() finds every slot taken.
int Capacity();

#ifdef NEVR_TEST_HOOKS
/// Pause a writer after it fills a reserved slot but before readers may see it.
void SetBeforePublishForTest(void (*callback)());

/// Run `callback` in VerifyAll right after it copies a slot and before it reads the target's bytes, so a
/// test can retire or rewrite the record while VerifyAll holds its copy.
void SetAfterReadForTest(void (*callback)());

/// Replace the function that allocates a chunk (zeroed memory of `bytes`, or null with the Win32 error set), so a
/// test can make the table's growth fail. Null puts VirtualAlloc back; ResetForTest does too.
void SetChunkAllocatorForTest(void* (*allocate)(std::size_t bytes));

/// Test-only: drop every recorded site. The guard is deliberately process-global
/// (hooked addresses live in loaded modules and are never freed in production),
/// which makes tests order-dependent without this — a freed-and-reallocated
/// scratch page can collide with a previous test's record and be counted twice.
void ResetForTest();
#endif

// ADR 0034 H2: a hook installed with a bare Attach is one the guard cannot see. AttachRecorded runs the attach and, when it
// took, records the target under `name`; `attach` and `record` are the caller's, so a test drives both with fakes. The attach
// result is returned unchanged.
template <typename AttachFn, typename RecordFn>
bool AttachRecorded(const void* target, const char* name, AttachFn attach, RecordFn record) {
  const bool took = attach();
  if (took) record(target, name);
  return took;
}

}  // namespace nevr_hook_guard
