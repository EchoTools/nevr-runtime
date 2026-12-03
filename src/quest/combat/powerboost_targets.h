/* The pinned slots, functions and code word of POWER BOOST (powerboost.h).
 *
 * Every address is an ELF virtual address in the store libr15 (build ID in pinned_targets.h, `LibR15PatchedBuildId`); the disassembly's
 * address is the ELF address plus 0x100000. src/quest/tests/got_pinned_test.cpp checks every relocation, every symbol's address and the
 * code word against the real file (`just test-quest-hooks-pinned`, which needs the store APK). `readelf -rW` of the store libr15:
 *
 *   R53  CR15NetHealBubbleCS::SetTargetInsideBubble  JUMP_SLOT 0x36d7d08 -> 0x2158954  (one caller: UpdateActiveHealBubble 0x2157b98)
 *   R55  CPhTarget::ResolveBody                      JUMP_SLOT 0x36ca098 -> 0x19a27ac  (771 `bl` to its PLT stub 0xee5360, no `b`)
 *        CPhysicsCS::PrimaryBody                     JUMP_SLOT 0x36f6110 -> 0x1677d34  (called, not hooked)
 *   R56  UpdateActiveHealBubble's per-target `bl 0xee5360` at 0x2157998 (word 0x97b63672), which returns to 0x215799c
 *
 * Rows R51, R52 and R54 (HealNode::Enter, Heal and its GLOB_DAT word, DamageFromClient) are not pinned: they are the heal-marker route, which
 * neither platform has (runtime/patch/powerboost_rules.h decodes no marker), and nothing here reads a heal amount or sends anything.
 *
 * Built with -fno-exceptions, like every translation unit that includes callback_thunk.h.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "quest/sentinel/callback_thunk.h"
#include "quest/sentinel/got_hook.h"
#include "quest/sentinel/pinned_targets.h"

namespace nevr_quest::combat::powerboost {

inline constexpr const char* kLinkSymbol =
    "_ZN10NRadEngine8NRadGame19CR15NetHealBubbleCS21SetTargetInsideBubbleENS_18SCompactPoolHandleENS_16CComponentHandleINS0_25CR15NetHealBubbleTargetCSEEERKNS_8C3VectorEj";
inline constexpr const char* kResolveSymbol = "_ZNK10NRadEngine9CPhTarget11ResolveBodyEv";
inline constexpr const char* kPrimarySymbol = "_ZNK10NRadEngine10CPhysicsCS11PrimaryBodyENS_18SCompactPoolHandleE";

// The slots, the functions and the cone's call site (ELF vaddrs).
struct Pins {
  std::uint64_t linkSlot, linkFn;
  std::uint64_t resolveSlot, resolveFn;
  std::uint64_t primarySlot, primaryFn;
  std::uint64_t coneCall, coneRet;  // the `bl` and the instruction after it (the return address the entry acts on)
};
inline constexpr Pins kPins = {0x36d7d08ULL, 0x2158954ULL, 0x36ca098ULL, 0x19a27acULL, 0x36f6110ULL, 0x1677d34ULL, 0x2157998ULL, 0x215799cULL};

// `bl 0xee5360` (ResolveBody's PLT stub) at 0x2157998: imm26 = (0xee5360 - 0x2157998) / 4.
inline constexpr std::uint32_t kConeCallWord = 0x97b63672u;

// The hooked function's signature, as the game calls it (arm64: x0 this, x1 a compact pool handle, x2 the target, x3 the position, w4).
using LinkSig = void(void* cs, std::uint64_t bubble, const void* target, const void* pos, std::uint64_t arg);
struct LinkTag {};
// One thunk per hooked word (callback_thunk.h).
using LinkThunk = sentinel::CallbackThunk<LinkTag, LinkSig>;

// A slot as a manager target on a libr15 loaded at `base`: the slot must hold the real function (base + fn).
inline sentinel::GotTarget Target(const char* symbol, sentinel::RelocKind kind, std::uint64_t slot, std::uintptr_t base, std::uint64_t fn) {
  sentinel::GotTarget target(sentinel::pinned::kLibR15, symbol, kind, sentinel::pinned::LibR15PatchedBuildId(), slot);
  target.expectedOriginal = reinterpret_cast<const void*>(base + fn);
  return target.Owned("combat_powerboost");
}
inline sentinel::GotTarget LinkTarget(std::uintptr_t base, const Pins& p) {
  return Target(kLinkSymbol, sentinel::RelocKind::kJumpSlot, p.linkSlot, base, p.linkFn);
}
inline sentinel::GotTarget ResolveTarget(std::uintptr_t base, const Pins& p) {
  return Target(kResolveSymbol, sentinel::RelocKind::kJumpSlot, p.resolveSlot, base, p.resolveFn);
}

}  // namespace nevr_quest::combat::powerboost
