#pragma once

#include "core/pch.h"
#include "core/hooking.h"
#include "core/logging.h"   // N126: PatchDetour reports a failed hook at Warning
#include "abi/echovr_functions.h"
#include "runtime/hook/process_memory.h"
#include "runtime/hook/addresses.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/write_ranges.h"

#include <cstdio>
#include <cstring>

/// Install a MinHook detour on a function pointer.
/// Returns TRUE if the hook was installed, FALSE on failure.
///
/// N84: on success the target address is recorded with HookGuard, so a later
/// module detouring the same address can be detected at runtime. Instrumenting
/// here rather than at each call site means every PatchDetour is covered and a
/// new one cannot forget to opt in. The target must be read BEFORE Attach —
/// afterwards *ppPointer is the trampoline, not the function we hooked.
/// N84/C2: `name` is REQUIRED, not defaulted. It was `const char* name = nullptr`
/// and 22 of 24 call sites omitted it — so HookGuard's overwrite alarm, whose
/// whole diagnostic value is naming the clobbered address, printed
/// `name=(unnamed)` for almost every address it guarded. A default argument made
/// the omission invisible; making it required turns it into a compile error.
template <typename T>
inline BOOL PatchDetour(T* ppPointer, PVOID pDetour, const char* name) {
  void* target = *reinterpret_cast<void**>(ppPointer);
  const BOOL ok = nevr_hooking::Attach(reinterpret_cast<PVOID*>(ppPointer), pDetour);
  if (ok) {
    nevr_hook_guard::Record(target, name);
    // Per item, so Debug (logging.md, Rule 13): a boot logs one of these per hook, the aggregate is the caller's.
    Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] hook installed name=%s va=%p; HookGuard checks its bytes",
        name ? name : "(unnamed)", target);
  } else {
    // N126. A failed hook was SILENT and its return was ignored by 9 of 10 call
    // sites, which log "installed" unconditionally on the next line — so a
    // server-critical patch that never installed (BugSplat crash suppression,
    // the GameSpace crash fix) still printed "installed", and there was no
    // failure signal at ANY level. Report it here, at the one choke point every
    // detour passes through, so no call site can forget. Warning, not Debug: a
    // missing hook is an operator-actionable degradation, and this fires ONLY on
    // failure — a healthy boot, where every hook installs, adds no new line.
    // During boot Log() reports through the boot tee itself (core/logging.h).
    const char* const shown = name ? name : "(unnamed)";
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] hook FAILED name=%s target=%p reason=%s — detour not installed",
        shown, target, nevr_hooking::LastAttachError());
  }
  return ok;
}

/// Remove the hook PatchDetour installed at `target` and forget its HookGuard record. The record goes first: the
/// removal writes the game's bytes back, and a VerifyAll between the two would report that write as an overwrite.
/// Returns the MinHook status. A status other than MH_OK or MH_ERROR_NOT_CREATED means the hook is still in place
/// and no longer guarded; the caller logs it.
inline MH_STATUS PatchRetire(void* target) {
  nevr_hook_guard::Retire(target);
  return MH_RemoveHook(target);
}

/// The result of one lifted compare-and-swap on a slot (PatchSlot and PatchSlotRetire share it).
namespace nevr_patch_slot {

enum class Result {
  kStored,      // the slot held `from`; it holds `to` now
  kMismatch,    // the slot held `found`, not `from`; nothing was written
  kLiftFailed,  // the page could not be made writable; nothing was written
};

struct Outcome {
  Result result;
  void* found;          // kMismatch: the value the slot held
  DWORD error;          // kLiftFailed: the Win32 error of the protection call
  DWORD restoreError;   // 0, or the Win32 error of putting the protection back (the store stands either way)
};

/// Make the slot's page writable, replace `from` with `to` in one compare-and-swap, and put the page's protection
/// back. `protect` has VirtualProtect's signature; a test passes one that fails or acts while the page is lifted.
/// The page is put back after a mismatch too, so a refusal leaves the protection as it found it.
template <typename Protect>
inline Outcome CompareExchange(void** slot, void* from, void* to, Protect&& protect) {
  DWORD oldProtect = 0;
  if (!protect(static_cast<LPVOID>(slot), sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    return Outcome{Result::kLiftFailed, nullptr, GetLastError(), ERROR_SUCCESS};
  }
  // One compare-and-swap: a slot that changed after the caller read it (or while the page was lifted) is never written.
  void* const found = InterlockedCompareExchangePointer(static_cast<PVOID volatile*>(slot), to, from);
  DWORD ignoredProtect = 0;
  DWORD restoreError = ERROR_SUCCESS;
  if (!protect(static_cast<LPVOID>(slot), sizeof(void*), oldProtect, &ignoredProtect)) restoreError = GetLastError();
  return Outcome{found == from ? Result::kStored : Result::kMismatch, found, ERROR_SUCCESS, restoreError};
}

inline unsigned long long Va(const void* p) {
  return static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(p));
}

}  // namespace nevr_patch_slot

/// ADR 0034 rule 1, the PC slot write: replace a function pointer held in a game module's data (a script DLL's slot, a
/// vtable entry) with `replacement`, only while the slot holds `expected`. One compare-and-swap, so a slot that changed
/// after the caller read it is never written; a page that is not writable is made writable for the store and put back.
/// A refusal (a slot that holds anything else, a second write on a held slot, a null `name`, a null or unaligned
/// slot, a page that cannot be lifted) writes nothing, records nothing and logs one Warning (logging.md, Rule 6);
/// it returns FALSE and the caller treats the hook as not installed. On success the slot's own word is recorded with
/// HookGuard (N84), so a slot something else rewrites is reported like a detour something else overwrote.
/// `name` is required (N84): a null `name` is refused at run time here, where PatchDetour substitutes "(unnamed)".
/// `protect` has VirtualProtect's signature; PatchSlot below passes the real one.
template <typename Protect>
inline BOOL PatchSlotWithOps(void** slot, void* expected, void* replacement, const char* name, Protect&& protect) {
  using nevr_patch_slot::Va;
  if (name == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot hook refused name=(none) slot=0x%llX reason=no_name; a hook has no name HookGuard can report "
        "it under, so nothing was written and the hook is not installed",
        Va(slot));
    return FALSE;
  }
  if (slot == nullptr || (reinterpret_cast<std::uintptr_t>(slot) % sizeof(void*)) != 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot hook refused name=%s slot=0x%llX reason=bad_slot; the address is null or not aligned to a "
        "word, so nothing was written and the hook is not installed",
        name, Va(slot));
    return FALSE;
  }
  const nevr_patch_slot::Outcome outcome = nevr_patch_slot::CompareExchange(slot, expected, replacement, protect);
  if (outcome.result == nevr_patch_slot::Result::kLiftFailed) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot hook FAILED name=%s slot=0x%llX error=%lu reason=protect_failed; the page could not be made "
        "writable, so nothing was written and the hook is not installed",
        name, Va(slot), outcome.error);
    return FALSE;
  }
  if (outcome.restoreError != ERROR_SUCCESS) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot protection not restored name=%s slot=0x%llX error=%lu; the slot was written and stays "
        "hooked, its page stays writable",
        name, Va(slot), outcome.restoreError);
  }
  if (outcome.result == nevr_patch_slot::Result::kMismatch) {
    const char* const owner = nevr_hook_guard::OwnerOf(slot);
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot hook refused name=%s slot=0x%llX expected=0x%llX actual=0x%llX owner=%s "
        "reason=slot_changed; the slot does not hold the value the hook was written against (owner=none: no hook of "
        "this runtime has recorded the slot, so it was rewritten by something else or by a hook that has stored it "
        "and not yet recorded it), so nothing was written and the hook is not installed",
        name, Va(slot), Va(expected), Va(outcome.found), owner != nullptr ? owner : "none");
    return FALSE;
  }
  nevr_hook_guard::RecordSlot(slot, name, replacement);
  // Per item, so Debug (logging.md, Rule 13): the aggregate is the caller's.
  Log(EchoVR::LogLevel::Debug,
      "[NEVR.PATCH] slot hooked name=%s slot=0x%llX expected=0x%llX replacement=0x%llX; HookGuard checks its word",
      name, Va(slot), Va(expected), Va(replacement));
  return TRUE;
}

inline BOOL PatchSlot(void** slot, void* expected, void* replacement, const char* name) {
  return PatchSlotWithOps(slot, expected, replacement, name,
                          [](LPVOID address, SIZE_T size, DWORD newProtect, PDWORD oldProtect) {
                            return VirtualProtect(address, size, newProtect, oldProtect);
                          });
}

/// Remove the hook PatchSlot installed: forget the slot's HookGuard record first (the store below changes the word the
/// record holds, and a VerifyAll between the two would report it as an overwrite, as PatchRetire orders it), then put
/// `original` back with one compare-and-swap that succeeds only while the slot holds `replacement`. A slot that holds
/// anything else keeps it, and one Warning names the hook, the slot, the value found and ours. Returns TRUE only when
/// the slot was put back.
template <typename Protect>
inline BOOL PatchSlotRetireWithOps(void** slot, void* original, void* replacement, const char* name, Protect&& protect) {
  using nevr_patch_slot::Va;
  const char* const shown = name != nullptr ? name : "(unnamed)";
  nevr_hook_guard::Retire(slot);
  const nevr_patch_slot::Outcome outcome = nevr_patch_slot::CompareExchange(slot, replacement, original, protect);
  if (outcome.result == nevr_patch_slot::Result::kLiftFailed) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot not put back name=%s slot=0x%llX error=%lu reason=protect_failed; the page could not be made "
        "writable, so the slot keeps the hook's value and the hook is still in place, no longer guarded",
        shown, Va(slot), outcome.error);
    return FALSE;
  }
  if (outcome.restoreError != ERROR_SUCCESS) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot protection not restored name=%s slot=0x%llX error=%lu; its page stays writable", shown,
        Va(slot), outcome.restoreError);
  }
  if (outcome.result == nevr_patch_slot::Result::kMismatch) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] slot not put back name=%s slot=0x%llX found=0x%llX ours=0x%llX; something else rewrote the "
        "slot, so it keeps what it holds",
        shown, Va(slot), Va(outcome.found), Va(replacement));
    return FALSE;
  }
  Log(EchoVR::LogLevel::Debug,
      "[NEVR.PATCH] slot retired name=%s slot=0x%llX original=0x%llX replacement=0x%llX", shown, Va(slot),
      Va(original), Va(replacement));
  return TRUE;
}

inline BOOL PatchSlotRetire(void** slot, void* original, void* replacement, const char* name) {
  return PatchSlotRetireWithOps(slot, original, replacement, name,
                                [](LPVOID address, SIZE_T size, DWORD newProtect, PDWORD oldProtect) {
                                  return VirtualProtect(address, size, newProtect, oldProtect);
                                });
}

/// ADR 0034 rule 1, the PC byte write (#1774). A byte patch of game code or game data is a write the manager owns: it
/// replaces `size` bytes at `site` with `replacement` only while they hold `expected`, refuses a site another owner
/// already holds, records what it wrote in HookGuard (kind "bytes"), and logs each refusal at Warning (N126, Rule 6).
/// The expected bytes are a fixed argument, never read from the page at the time of the write: a site whose bytes differ
/// is refused, not written blind. Protection is lifted for the compare and the store and put back before the instruction
/// cache is flushed, as ProcessMemcpy orders it. Returns FALSE when nothing was written; a failed restore or flush is
/// logged and the bytes stand, because they cannot be taken back.
namespace nevr_patch_bytes {

/// The largest patch PatchBytes takes. The largest site in the tree is 40 bytes (#1774, row P10); the bound keeps the
/// held bytes on the stack, because a patch can run under the loader lock during boot, where no heap is taken.
constexpr std::size_t kMaxPatchBytes = 64;

/// Two lowercase hex digits per byte in a log line.
constexpr std::size_t kHexDigitsPerByte = 2;

/// The game image address of a module offset (the offset from `EchoVR::g_GameBaseAddress`).
inline void* GameAddress(std::uintptr_t offset) { return EchoVR::g_GameBaseAddress + offset; }

/// Formats `n` bytes as lowercase hex into `out`, NUL-terminated. `out` holds n * kHexDigitsPerByte + 1 bytes.
inline void FormatHex(const unsigned char* src, std::size_t n, char* out) {
  for (std::size_t i = 0; i < n; ++i) {
    std::snprintf(out + i * kHexDigitsPerByte, kHexDigitsPerByte + 1, "%02x", static_cast<unsigned>(src[i]));
  }
  out[n * kHexDigitsPerByte] = '\0';
}

/// The result of one lifted compare-and-store (PatchBytesWithOps shares it).
enum class Result {
  kWritten,     // the bytes held `expected`; they hold `replacement` now
  kMismatch,    // the bytes held something else; nothing was written, `found` holds them
  kLiftFailed,  // the page could not be made writable; nothing was written
};

struct Outcome {
  Result result;
  DWORD error;         // kLiftFailed: the Win32 error of the protection call
  DWORD restoreError;  // 0, or the Win32 error of putting the protection back (the bytes stand either way)
  DWORD flushError;    // 0, or the Win32 error of the instruction cache flush (the bytes stand either way)
};

/// Lifts the protection of [site, site + size), compares the bytes with `expected` and stores `replacement` only when
/// they match, then restores the protection and flushes the stored bytes. `protect` and `flush` have VirtualProtect's
/// and FlushInstructionCache's signatures, so a test can make each fail. On a mismatch the bytes the site held are copied
/// to `found` (`size` bytes).
template <typename Protect, typename Flush>
inline Outcome StoreBytes(void* site, const void* expected, const void* replacement, std::size_t size, unsigned char* found,
                          Protect&& protect, Flush&& flush) {
  DWORD oldProtect = 0;
  if (!protect(site, static_cast<SIZE_T>(size), PAGE_EXECUTE_READWRITE, &oldProtect)) {
    return Outcome{Result::kLiftFailed, GetLastError(), ERROR_SUCCESS, ERROR_SUCCESS};
  }
  Outcome out{Result::kWritten, ERROR_SUCCESS, ERROR_SUCCESS, ERROR_SUCCESS};
  if (std::memcmp(site, expected, size) != 0) {
    std::memcpy(found, site, size);
    out.result = Result::kMismatch;
  } else {
    std::memcpy(site, replacement, size);
  }
  DWORD ignoredProtect = 0;
  if (!protect(site, static_cast<SIZE_T>(size), oldProtect, &ignoredProtect)) out.restoreError = GetLastError();
  if (out.result == Result::kWritten && !flush(GetCurrentProcess(), site, static_cast<SIZE_T>(size))) {
    out.flushError = GetLastError();
  }
  return out;
}

}  // namespace nevr_patch_bytes

/// The PC byte write with `protect` and `flush` injected (PatchBytes passes the real ones). Refusals are checked in
/// this order, and each writes nothing, records nothing and logs one Warning: a null name (N84), a null or empty or
/// oversized patch, a site another owner already holds (the owner is named), a page that cannot be lifted, and bytes
/// that are not `expected`.
template <typename Protect, typename Flush>
inline BOOL PatchBytesWithOps(void* site, const void* expected, const void* replacement, std::size_t size,
                              const char* name, Protect&& protect, Flush&& flush) {
  using nevr_patch_slot::Va;
  if (name == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch refused name=(none) site=0x%llX size=%llu reason=no_name; a patch has no name HookGuard "
        "can report it under, so nothing was written and the patch is not installed",
        Va(site), static_cast<unsigned long long>(size));
    return FALSE;
  }
  if (site == nullptr || expected == nullptr || replacement == nullptr || size == 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch refused name=%s site=0x%llX size=%llu reason=bad_site; the site or its bytes are null "
        "or the size is zero, so nothing was written and the patch is not installed",
        name, Va(site), static_cast<unsigned long long>(size));
    return FALSE;
  }
  if (size > nevr_patch_bytes::kMaxPatchBytes) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch refused name=%s site=0x%llX size=%llu max=%llu reason=too_long; the patch is larger than "
        "the bound, so nothing was written and the patch is not installed",
        name, Va(site), static_cast<unsigned long long>(size),
        static_cast<unsigned long long>(nevr_patch_bytes::kMaxPatchBytes));
    return FALSE;
  }
  if (const char* const owner = nevr_hook_guard::OwnerOf(site)) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch refused name=%s site=0x%llX owner=%s reason=owned; the site already has a patch or a hook "
        "of this runtime, so nothing was written and this patch is not installed",
        name, Va(site), owner);
    return FALSE;
  }
  unsigned char found[nevr_patch_bytes::kMaxPatchBytes];
  const nevr_patch_bytes::Outcome outcome =
      nevr_patch_bytes::StoreBytes(site, expected, replacement, size, found, protect, flush);
  if (outcome.result == nevr_patch_bytes::Result::kLiftFailed) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch FAILED name=%s site=0x%llX error=%lu reason=protect_failed; the page could not be made "
        "writable, so nothing was written and the patch is not installed",
        name, Va(site), outcome.error);
    return FALSE;
  }
  if (outcome.restoreError != ERROR_SUCCESS) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch protection not restored name=%s site=0x%llX error=%lu; the page stays writable",
        name, Va(site), outcome.restoreError);
  }
  if (outcome.result == nevr_patch_bytes::Result::kMismatch) {
    char expectedHex[nevr_patch_bytes::kMaxPatchBytes * nevr_patch_bytes::kHexDigitsPerByte + 1];
    char actualHex[nevr_patch_bytes::kMaxPatchBytes * nevr_patch_bytes::kHexDigitsPerByte + 1];
    nevr_patch_bytes::FormatHex(static_cast<const unsigned char*>(expected), size, expectedHex);
    nevr_patch_bytes::FormatHex(found, size, actualHex);
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch refused name=%s site=0x%llX size=%llu expected=%s actual=%s reason=bytes_changed; the "
        "site does not hold the bytes the patch was written against, so nothing was written and the patch is not installed",
        name, Va(site), static_cast<unsigned long long>(size), expectedHex, actualHex);
    return FALSE;
  }
  if (outcome.flushError != ERROR_SUCCESS) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] byte patch instruction cache flush failed name=%s site=0x%llX error=%lu reason=flush_failed; the "
        "bytes were written and stay, so the patch is installed",
        name, Va(site), outcome.flushError);
  }
  nevr_hook_guard::RecordPatch(site, name, replacement, size);
  nevr_write_ranges::Record(site, size, name);
  // Per item, so Debug (logging.md, Rule 13): the aggregate is the caller's.
  Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] byte patch written name=%s site=0x%llX size=%llu; HookGuard checks its bytes",
      name, Va(site), static_cast<unsigned long long>(size));
  return TRUE;
}

/// PatchBytes with the real VirtualProtect and FlushInstructionCache. The caller names the bytes it expects and the bytes it
/// writes, both `size` long; a patch of a fixed array is the array form below.
inline BOOL PatchBytes(void* site, const void* expected, const void* replacement, std::size_t size, const char* name) {
  return PatchBytesWithOps(
      site, expected, replacement, size, name,
      [](LPVOID address, SIZE_T len, DWORD newProtect, PDWORD oldProtect) {
        return VirtualProtect(address, len, newProtect, oldProtect);
      },
      [](HANDLE process, LPCVOID address, SIZE_T len) { return FlushInstructionCache(process, address, len); });
}

/// The array form: the expected bytes and the replacement are two arrays of one type and length.
template <typename T, std::size_t N>
inline BOOL PatchBytes(void* site, const T (&expected)[N], const T (&replacement)[N], const char* name) {
  return PatchBytes(site, expected, replacement, sizeof(T) * N, name);
}

/// PatchBytes for a site the same `name` already wrote: the rollback of a checked patch (its writer is handed the bytes the
/// patch wrote as the expected bytes), and the same patch taken again after its module was reloaded (a fresh image holds the
/// stock bytes again). The record of that earlier write is forgotten first, as PatchRetire orders it, so PatchBytes does not
/// refuse the site as owned. A site another owner holds is refused exactly as PatchBytes refuses it (#1774).
inline BOOL PatchBytesRewrite(void* site, const void* expected, const void* replacement, std::size_t size, const char* name) {
  if (site != nullptr && name != nullptr) {
    const char* const owner = nevr_hook_guard::OwnerOf(site);
    if (owner != nullptr && std::strcmp(owner, name) == 0) nevr_hook_guard::Retire(site);
  }
  return PatchBytes(site, expected, replacement, size, name);
}

/// Layout must match the declaration in gameserver.cpp (used via GetProcAddress).
struct NevrUPnPConfig {
  BOOL   enabled;
  UINT16 port;
  CHAR   internalIp[46];
  CHAR   externalIp[46];
};
