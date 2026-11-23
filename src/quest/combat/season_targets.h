/* The engine addresses of `season` (season.h), ported from afk_season.cpp at cae98284 (lines 382-384 and the CodeMatches table, :475-502).
 * Every address is an ELF virtual address in libr15 (upstream writes them r15+X, the same value; the disassembly's address is the ELF address plus
 * 0x100000). Upstream measured them on a libr15 whose md5 its comments name (4911ef7f); the store file this repository pins is another file
 * (sha256 8dd9a961..., build ID in pinned_targets.h), and every word and string below was read in the store file at the address given
 * (src/quest/tests/season_pinned_test.cpp checks them again, `just test-quest-hooks-pinned`, which needs the store APK). The fold pins libr15 by build ID
 * (libr15_identity.h); no md5 is checked.
 *
 *   CResourceManager::AddPackage(CSymbol64, const char*) @ kAddFnVaddr, libr15's own function; its JUMP_SLOT is kSlotAddVaddr (`readelf -rW`:
 *       R_AARCH64_JUMP_SLOT 0x36c1d30 -> 0x2543238 _ZN10NRadEngine16CResourceManager10AddPackageENS_9CSymbol64EPKc). It tail-calls
 *       CPackageManifest::AddPackage (0x2540904) with the manifest at [rm + 8].
 *   CEngine::InitGlobals adds the base package, then the language package, through that slot; the language call returns to kLangReturnVaddr
 *       (`mov w20, w0; cbnz w0, <fail>`: a non-zero result stops the engine's init).
 *   The engine's paths (CFileTypes output dir, project, the manifest's root) are read from the globals below and from the manifest object.
 * The hook swaps the one slot through the sentinel's hook manager (season.h); the slot must hold base + kAddFnVaddr (AddTarget).
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "quest/combat/pinned_words.h"
#include "quest/sentinel/callback_thunk.h"
#include "quest/sentinel/got_hook.h"
#include "quest/sentinel/pinned_targets.h"

namespace nevr_quest::combat::season::targets {

// The exported name of the function whose JUMP_SLOT is the one slot the module takes (the dynsym entry of libr15, checked by season_pinned_test).
inline constexpr const char* kAddSymbol = "_ZN10NRadEngine16CResourceManager10AddPackageENS_9CSymbol64EPKc";

// The slot's wrapper: one caller-aware thunk, so the handler is told the instruction after the game's call and can tell InitGlobals' language add
// from every other call of the function.
using AddSig = int(void* resourceManager, std::uint64_t name, const char* path);
struct AddTag {};
using AddThunk = sentinel::CallbackThunk<AddTag, AddSig, /*kCaller=*/true>;

inline constexpr std::uint64_t kSlotAddVaddr = 0x36c1d30ULL;      // JUMP_SLOT of AddPackage (upstream :382)
inline constexpr std::uint64_t kAddFnVaddr = 0x2543238ULL;        // AddPackage's first word; the slot must hold base + it (stock)
inline constexpr std::uint64_t kLangReturnVaddr = 0x2aa9040ULL;   // the return address of the language add in InitGlobals
inline constexpr std::uint64_t kRmGlobalVaddr = 0x376ed60ULL;     // CResourceManager* (.bss)
inline constexpr std::uint64_t kFtGlobalVaddr = 0x37628c0ULL;     // CFileTypes* (.bss)
inline constexpr std::uintptr_t kFtOut = 0xc80;                   // CFileTypes: the output directory string
inline constexpr std::uintptr_t kFtProject = 0x1c88;              // CFileTypes: the project string
inline constexpr std::uintptr_t kRmManifest = 0x8;                // CResourceManager: the manifest object
inline constexpr std::uintptr_t kManRoot = 0x160;                 // CPackageManifest: the root string
inline constexpr std::uintptr_t kManPkgsA = 0xe8;                 // CPackageManifest: the packages (HasPackages)
inline constexpr std::uintptr_t kManPkgsB = 0x70;                 // CPackageManifest: the packages (second word)

// The words CodeMatches reads: the function, the add's call sites in InitGlobals, the manifest and path code. One instruction of the store libr15 each.
using Word = pinned::Word;
inline constexpr Word kWords[] = {
    {"AddPackage: stp x21, x20, [sp, #-0x20]!", 0x2543238ULL, 0xa9be53f5U},
    {"AddPackage: ldr x0, [x21, #0x8] (the manifest)", 0x254325cULL, 0xf94006a0U},
    {"AddPackage: b CPackageManifest::AddPackage@plt", 0x2543270ULL, 0x17a6e9c4U},
    {"InitGlobals: bl AddPackage@plt (base)", 0x2aa8fe4ULL, 0x9790af2bU},
    {"InitGlobals: adrp x23, RM global page", 0x2aa8f2cULL, 0xd0006637U},
    {"InitGlobals: ldr x8, [x23, #0xd60]", 0x2aa902cULL, 0xf946b2e8U},
    {"InitGlobals: bl AddPackage@plt (language)", 0x2aa903cULL, 0x9790af15U},
    {"InitGlobals: mov w20, w0 (the return the wrapper waits for)", 0x2aa9040ULL, 0x2a0003f4U},
    {"InitGlobals: cbnz w0, fail", 0x2aa9044ULL, 0x35000f60U},
    {"CPackageManifest::Initialize: str x1, [x0, #0x160] (root)", 0x2540888ULL, 0xf900b001U},
    {"AddPackage: stp x21, x23, [sp, #0x30] (path arg 0)", 0x2540a54ULL, 0xa9035ff5U},
    {"AddPackage: ldr x24, [x22, #0x160] (root)", 0x2540ed0ULL, 0xf940b2d8U},
    {"ReadManifestFile: ldr x0, [x23, #0x8c0] (CFileTypes global)", 0x2541430ULL, 0xf94462e0U},
    {"CFileTypes::GetOutputDirectory: add x0, x0, #0xc80", 0x11ebfd0ULL, 0x91320000U},
    {"CFileTypes::GetProject: mov w8, #0x1c88", 0x11ec438ULL, 0x52839108U},
    {"CPackageManifest::HasPackages: ldr x8, [x0, #0xe8]", 0x25408e4ULL, 0xf9407408U},
    {"CPackageManifest::HasPackages: ldr x8, [x0, #0x70]", 0x25408f4ULL, 0xf9403808U},
};
inline constexpr std::size_t kWordCount = sizeof(kWords) / sizeof(kWords[0]);
inline constexpr pinned::Pins kPins = {kWords, kWordCount, nullptr, 0};  // season_pinned_test checks them in the real libr15

// The strings the path formats are: "%s/%s/%s/manifests", "%s/%s/%s/packages" and "%016llx_%u" (ELF addresses below).
struct Str {
  const char* what;
  std::uint64_t vaddr;
  const char* text;
};
inline constexpr Str kStrings[] = {
    {"manifest path format", 0x31eba8aULL, "%s/%s/%s/manifests"},
    {"package path format", 0x31eba9dULL, "%s/%s/%s/packages"},
    {"package file name format", 0x31ebaafULL, "%016llx_%u"},
};
inline constexpr std::size_t kStringCount = sizeof(kStrings) / sizeof(kStrings[0]);

// The slot as a manager target on a libr15 loaded at `base`: the slot must hold the real function (base + kAddFnVaddr), so a slot something else
// already took is refused and left alone, never chained over.
inline sentinel::GotTarget AddTarget(std::uintptr_t base) {
  sentinel::GotTarget target(sentinel::pinned::kLibR15, kAddSymbol, sentinel::RelocKind::kJumpSlot, sentinel::pinned::LibR15PatchedBuildId(),
                             kSlotAddVaddr);
  target.expectedOriginal = reinterpret_cast<const void*>(base + kAddFnVaddr);
  return target.Owned("combat_season");
}

}  // namespace nevr_quest::combat::season::targets
