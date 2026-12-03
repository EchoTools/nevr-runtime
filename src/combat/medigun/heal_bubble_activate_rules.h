// heal_bubble_activate_rules.h: the decisions of the heal-bubble activation observer, with no game memory and no hook manager.
// The pins are heal_bubble_activate_targets.h; the platform half that installs the detour is heal_bubble_activate.h.
//
// The game's heal bubble is the one place a POWER BOOST use shows in game code: the ability script's node R15NetHealBubbleActivateNode
// ends in CR15NetHealBubbleCS's activation (0x140ca5710) with the bubble's handle. This is the Cat-free source of the local use that
// the marker route (his fix_buff.py script patch, never taken into this tree) used to be, and that the O counter was meant to be but
// is not. ADR 0039: the heal bubble subsystem owns the function's integration; OVERCHARGE
// is one input to it, through the sink the binding is given.
//
// Two decisions:
//   * The observer (ObserveCall): call the original first, so the game's activation is never delayed or changed, then read the bubble's
//     record once and hand the sink one decision. The record is read through `read`, which fails closed: an unreadable record is "no".
//   * The use (DecideLocalUse): the activation is this machine's POWER BOOST use when the bubble is POWER BOOST's (its radius carries
//     a cone angle, powerboost_rules.h BubbleOf), its own damageable is this machine's player, and it carries a duration. The use's
//     seconds are the bubble's own healduration, the content set's ability_properties.buff.dr_duration; its damageable is the
//     bubble's damageable index; its reduction claim is the server's own (kServerDamageReductionPermille), because the bubble holds
//     no reduction and the server never uses the claim (overcharge_rules.h).
//
// The Rule 6 lines are the words a hook install logs (docs/standards/logging.md, Rule 6 and Category G), in equip_init_rules.h's shape.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include "combat/medigun/heal_bubble_activate_targets.h"
#include "combat/overcharge/overcharge_rules.h"
#include "runtime/patch/powerboost_rules.h"

namespace nevr_combat_medigun::heal_bubble_activate {

inline constexpr std::size_t kNoDifference = kHealBubbleActivatePrologueSize;

inline constexpr char kHexDigits[] = "0123456789abcdef";
inline constexpr std::size_t kHexDigitsPerByte = 2;
inline constexpr std::size_t kBitsPerNibble = 4;
inline constexpr std::uint8_t kNibbleMask = 0xF;
inline constexpr std::size_t kHexBufferSize = 32;

// The log line's module field and the hook's name (HookGuard's name for the detour).
inline constexpr const char* kModule = "heal_bubble_activate";
inline constexpr const char* kHookName = "HealBubbleActivate";
// What the player's run loses when the hook is not installed (Category G).
inline constexpr const char* kRefusedConsequence = "OVERCHARGE does not see this client's own use, so the cone links no teammate";

// A damageable index is 16 bits (heal_marker.h kDamageableMask); 0xffff is "no player" (equip_init_targets.h).
inline constexpr std::uint32_t kIndexMask = 0xFFFF;
inline constexpr std::uint32_t kNoPlayerIndex = 0xFFFF;
// SecondsOf rounds to the nearest whole second.
inline constexpr float kRoundHalf = 0.5f;

using Prologue = std::array<std::uint8_t, kHealBubbleActivatePrologueSize>;

struct PrologueVerdict {
  bool matched;
  std::size_t firstDifference;  // the first pinned byte that differs, or kNoDifference
};

inline PrologueVerdict CheckPrologue(const Prologue& actual) {
  for (std::size_t i = 0; i < kHealBubbleActivatePrologueSize; ++i) {
    if (actual[i] != kHealBubbleActivatePrologue[i]) return {false, i};
  }
  return {true, kNoDifference};
}

template <std::size_t N>
std::string HexBytes(const std::array<std::uint8_t, N>& bytes) {
  std::string out;
  out.reserve(N * kHexDigitsPerByte);
  for (std::size_t i = 0; i < N; ++i) {
    out.push_back(kHexDigits[(bytes[i] >> kBitsPerNibble) & kNibbleMask]);
    out.push_back(kHexDigits[bytes[i] & kNibbleMask]);
  }
  return out;
}

inline std::string Hex64(std::uint64_t value) {
  char buffer[kHexBufferSize];
  std::snprintf(buffer, sizeof buffer, "0x%llx", static_cast<unsigned long long>(value));
  return std::string(buffer);
}

inline std::string Head(const char* event, std::uint64_t va) {
  return std::string("[NEVR.COMBAT] ") + event + " module=" + kModule + " name=" + kHookName + " va=" + Hex64(va) +
         " rva=" + Hex64(kHealBubbleActivateRva);
}

// The one Warning a refused install writes when the bytes are not the pinned ones (Rule 6).
inline std::string RefusedLine(std::uint64_t va, const Prologue& actual, const PrologueVerdict& verdict) {
  return Head("hook refused", va) + " expected=" + HexBytes(kHealBubbleActivatePrologue) + " actual=" + HexBytes(actual) +
         " first_difference=" + std::to_string(verdict.firstDifference) + " reason=prologue_mismatch consequence=\"" +
         kRefusedConsequence + "\"";
}

// The Warning a refused install writes when the bytes matched but the install did not go ahead (`overlap`, `unresolved`, `detour_failed`).
inline std::string RefusedLine(std::uint64_t va, const char* reason, const char* status) {
  std::string line = Head("hook refused", va) + " reason=" + reason;
  if (status != nullptr) line += std::string(" status=") + status;
  return line + " consequence=\"" + kRefusedConsequence + "\"";
}

inline std::string AppliedLine(std::uint64_t va) { return Head("hook applied", va); }

// ---- the bubble the activation was called for

// What one activation names: the system, the handle it was called with, and the record's fields the decision reads.
struct Bubble {
  std::uint64_t cs = 0;
  std::uint32_t handle = 0;
  std::uint32_t damageableIndex = 0;  // the record's own damageable, the low 16 bits of the handle's index
  float healDuration = 0.0f;          // seconds
  float healRadius = 0.0f;            // whole metres + cone angle / 100000
};

// `read(address, out, size)` copies `size` readable bytes and returns false when it cannot (equipment_refire_rules.h ReadValue's
// shape). The record the handle names: the handle's low 16 bits index the system's handle map, whose entry's low word is the slot of
// the 0x6c0-byte record array. nullopt when any read fails or the system is null; nothing is read past a failed read.
template <typename Read>
std::optional<Bubble> ReadBubble(Read& read, std::uint64_t cs, std::uint32_t handle) {
  if (cs == 0) return std::nullopt;
  std::uint64_t map = 0;
  std::uint64_t records = 0;
  if (!read(cs + kActivateSystemHandleMap, &map, sizeof map) || !read(cs + kActivateSystemRecords, &records, sizeof records)) {
    return std::nullopt;
  }
  std::uint16_t slot = 0;
  const std::uint64_t index = handle & kActivateHandleIndexMask;
  if (!read(map + index * kActivateHandleEntrySize, &slot, sizeof slot)) return std::nullopt;
  const std::uint64_t record = records + static_cast<std::uint64_t>(slot) * kActivateRecordStride;
  Bubble bubble;
  bubble.cs = cs;
  bubble.handle = handle;
  std::uint16_t damageable = 0;
  if (!read(record + kActivateRecordDamageableHandle, &damageable, sizeof damageable) ||
      !read(record + kActivateRecordHealDuration, &bubble.healDuration, sizeof bubble.healDuration) ||
      !read(record + kActivateRecordHealRadius, &bubble.healRadius, sizeof bubble.healRadius)) {
    return std::nullopt;
  }
  bubble.damageableIndex = damageable;
  return bubble;
}

// ---- the decision

// Why an activation is not this machine's POWER BOOST use. Tokens are the log's `reason` values.
enum class Refusal { kNone, kUnreadable, kNotPowerBoost, kNoLocalIndex, kNotLocal, kNoDuration };

inline const char* RefusalName(Refusal why) {
  switch (why) {
    case Refusal::kNone: return "none";
    case Refusal::kUnreadable: return "unreadable";
    case Refusal::kNotPowerBoost: return "not_power_boost";
    case Refusal::kNoLocalIndex: return "no_local_index";
    case Refusal::kNotLocal: return "not_local";
    case Refusal::kNoDuration: return "no_duration";
  }
  return "unknown";
}

struct Decision {
  Refusal refusal = Refusal::kUnreadable;
  nevr_combat::overcharge::OverchargeUse use{};  // set when refusal is kNone
};

// The use's seconds: the bubble's duration rounded to a whole second, 1 to kMaxSeconds. nullopt for a duration that is not a number,
// is under half a second or is over the codec's largest.
inline std::optional<std::uint32_t> SecondsOf(float healDuration) {
  if (!std::isfinite(healDuration)) return std::nullopt;
  const float rounded = std::floor(healDuration + kRoundHalf);
  if (rounded < static_cast<float>(nevr_combat::overcharge::kMinLinkSeconds) ||
      rounded > static_cast<float>(nevr_combat::overcharge::kMaxSeconds)) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(rounded);
}

// `localIndex` is this machine's player index (cs+0x130 of the equipment system, the low 16 bits; kNoPlayerIndex: none yet).
inline Decision DecideLocalUse(const std::optional<Bubble>& bubble, std::uint32_t localIndex) {
  if (!bubble) return Decision{Refusal::kUnreadable, {}};
  if (nevr_powerboost::BubbleOf(nevr_powerboost::ConeAngle(bubble->healRadius)) != nevr_powerboost::Bubble::kPowerBoost) {
    return Decision{Refusal::kNotPowerBoost, {}};
  }
  const std::uint32_t own = localIndex & kIndexMask;
  if (own == kNoPlayerIndex) return Decision{Refusal::kNoLocalIndex, {}};
  if ((bubble->damageableIndex & kIndexMask) != own) return Decision{Refusal::kNotLocal, {}};
  const std::optional<std::uint32_t> seconds = SecondsOf(bubble->healDuration);
  if (!seconds) return Decision{Refusal::kNoDuration, {}};
  Decision d;
  d.refusal = Refusal::kNone;
  d.use = nevr_combat::overcharge::OverchargeUse{bubble->damageableIndex & kIndexMask,
                                                 nevr_combat::overcharge::kServerDamageReductionPermille, *seconds, false};
  return d;
}

// The sink keeps one decision until the next frame takes it. A use the player made is kept over a later refusal (another bubble's
// activation in the same frame must not erase it); anything else is replaced by the newer decision.
inline bool ReplacesStored(const Decision& stored, const Decision& incoming) noexcept {
  return !(stored.refusal == Refusal::kNone && incoming.refusal != Refusal::kNone);
}

// noexcept: the sink runs inside the detour, on the game's thread, and nothing may unwind out of it.
using UseSink = void (*)(const Bubble& bubble, const Decision& decision) noexcept;

// The observer's body: call the original first, then read the record once, decide and hand the sink the decision. A null sink is
// allowed: nothing is handed. `localIndex` is read after the original returns.
template <typename Original, typename Read, typename LocalIndex>
void ObserveCall(std::uint64_t cs, std::uint32_t handle, Original&& original, Read& read, LocalIndex&& localIndex, UseSink sink) {
  original();
  if (sink == nullptr) return;
  const std::optional<Bubble> bubble = ReadBubble(read, cs, handle);
  const Decision decision = DecideLocalUse(bubble, localIndex());
  sink(bubble.value_or(Bubble{cs, handle, 0, 0.0f, 0.0f}), decision);
}

}  // namespace nevr_combat_medigun::heal_bubble_activate
