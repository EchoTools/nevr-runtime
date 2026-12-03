// cooldown_node_use_rules.h: the decisions of the cooldown-node observer, with no game memory and no hook manager. The pins are
// cooldown_node_use_targets.h; the platform half that installs the detour is cooldown_node_use.h.
//
// Three tac mods are tracked: POWER BOOST (OVERCHARGE), UMBRAL VEIL and POINT. Each is used on the machine of the player who fires the ability. The ability's script ends in the generic
// cooldown node, R15NetAbilityCooldownNode::Enter, which sends SR15NetAbilityActivate to the authority peer ("Cooldown node
// activate" in the game's log). That is the one place this machine sees its own ability fire (rig run A1 of 3 Dec: with UMBRAL VEIL equipped
// the game's log shows "Cooldown node activate" once, and the veil use counter the relay used to read never moved): the heal bubble activation this tree
// observed before (0x140ca5710 and ActivateHealBubbleLocally 0x140ca5930) is entered neither on the client nor on the server when
// POWER BOOST fires (rig run 8: the server's detour was installed and its entry line never appeared; the client's
// ActivateHealBubbleLocally hook never ran). ADR 0039: the ability subsystem owns the node; OVERCHARGE is one input to it, through
// the sink the binding is given.
//
// The node carries no ability id (ability_activate_targets.h, section 2: {handle, activated} and the mode and cooldown bytes), so the ability
// is the one this machine's own equipment record names: the local player's tac mod. AbilityOfTacMod is that table.
//
// Two decisions:
//   * The observer (ObserveCall): read the node's state and data BEFORE the call (the call moves the state from 1 to 2), run the body
//     in the game's place and return its status unchanged, then hand the sink one decision. Every read goes through `read`,
//     which fails closed: an unreadable node is "no".
//   * The use (DecideLocalUse): the call is this machine's use when the node is in its send state, in its activate mode, with its
//     activated byte set, for the local player's slot, and the local player's tac mod is a tracked one. The decision names the ability.
//     For POWER BOOST ("buff") the use's damageable is the local player's damageable handle, the one a hit on that player carries (the game's
//     own slot-to-damageable lookup, LocalFacts::damageable; the equipment index is a different table's index and is never sent), its reduction claim is the server's own, and
//     its seconds are kPowerBoostSeconds, a debt (below): the node carries no duration. A veil or point use carries nothing more: the
//     item-use relay draws its request id and adds the local token (item_use.h OnLocalUse).
//
// DEBT (ADR 0051 rule 5), five fields.
//   debt   -- the use's seconds are a constant, kPowerBoostSeconds, not the ability's own duration (the content set's
//             ability_properties.buff.dr_duration). No echovr binary string and no node data carries that value, and this tree has no
//             read of the content set's buff settings. The link cone and the use window run for this constant.
//   rule   -- ADR 0050 section 5 (a body's values are the game's, not a claim made up by the sender).
//   why    -- the node names neither an ability nor a duration, and the one source of the duration read earlier (the bubble record's
//             healduration) is not reached on either side when the ability fires.
//   owner  -- the coordinator (nevr-pm).
//   ends   -- the duration read from the game (the buff script's settings), or the server taking its own.
//
// The Rule 6 lines are the words a hook install logs (docs/standards/logging.md, Rule 6 and Category G), in equip_init_rules.h's shape.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include "combat/item_use/cooldown_node_use_targets.h"
#include "combat/overcharge/overcharge_rules.h"

namespace nevr_combat_item_use::cooldown_node {

inline constexpr std::size_t kNoDifference = kPrologueSize;

inline constexpr char kHexDigits[] = "0123456789abcdef";
inline constexpr std::size_t kHexDigitsPerByte = 2;
inline constexpr std::size_t kBitsPerNibble = 4;
inline constexpr std::uint8_t kNibbleMask = 0xF;
inline constexpr std::size_t kHexBufferSize = 32;

// The log line's module field and the hook's name (HookGuard's name for the detour).
inline constexpr const char* kModule = "cooldown_node_use";
inline constexpr const char* kHookName = "AbilityCooldownNodeEnter";
// What the player's run loses when the hook is not installed (Category G).
inline constexpr const char* kRefusedConsequence = "OVERCHARGE does not see this client's own use, so the cone links no teammate";

// A slot index is 16 bits (the handle's low half).
inline constexpr std::uint32_t kIndexMask = 0xFFFF;

// The tac mod symbols of UMBRAL VEIL ("smoke") and POINT ("point"): runtime/combat/script_guard.h kSmokeSymbol and kPointSymbol are the same
// values; the binding holds each pair equal with a static_assert, and the rig's `local equipment record` line reads the symbol.
inline constexpr std::uint64_t kUmbralVeilTacMod = 0xe32dc7c9d4804fb5ULL;
inline constexpr std::uint64_t kPointTacMod = 0xe32dc7cad6864aa4ULL;

// The tac mod symbol of POWER BOOST: CSymbol64Hash of "buff". runtime/combat/script_guard.h kBuffSymbol is the same value; the
// binding holds the two equal with a static_assert, and the rig's `local equipment record` line reads it (tac_mod=0xc8c33e48386618b6).
inline constexpr std::uint64_t kPowerBoostTacMod = 0xc8c33e48386618b6ULL;

// The use's seconds: the debt above. A number the node does not carry; the codec's range is overcharge_rules.h kMinLinkSeconds to kMaxSeconds.
inline constexpr std::uint32_t kPowerBoostSeconds = 10;
static_assert(kPowerBoostSeconds >= nevr_combat::overcharge::kMinLinkSeconds && kPowerBoostSeconds <= nevr_combat::overcharge::kMaxSeconds,
              "the debt constant is inside the codec's range");

/// The ability a tracked tac mod is, or kNone for any other.
enum class Ability { kNone, kOvercharge, kVeil, kPoint };

inline Ability AbilityOfTacMod(std::uint64_t tacMod) {
  if (tacMod == kPowerBoostTacMod) return Ability::kOvercharge;
  if (tacMod == kUmbralVeilTacMod) return Ability::kVeil;
  if (tacMod == kPointTacMod) return Ability::kPoint;
  return Ability::kNone;
}

using Prologue = std::array<std::uint8_t, kPrologueSize>;

struct PrologueVerdict {
  bool matched;
  std::size_t firstDifference;  // the first pinned byte that differs, or kNoDifference
};

inline PrologueVerdict CheckPrologue(const Prologue& actual) {
  for (std::size_t i = 0; i < kPrologueSize; ++i) {
    if (actual[i] != kPrologue[i]) return {false, i};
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
         " rva=" + Hex64(kEnterRva);
}

// The one Warning a refused install writes when the bytes are not the pinned ones (Rule 6).
inline std::string RefusedLine(std::uint64_t va, const Prologue& actual, const PrologueVerdict& verdict) {
  return Head("hook refused", va) + " expected=" + HexBytes(kPrologue) + " actual=" + HexBytes(actual) +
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

// ---- the node the call was made for

// What one call names: the node, and the words of it the decision reads.
struct Node {
  std::uint64_t node = 0;
  std::uint64_t state = 0;
  std::uint32_t handle = 0;   // the player slot handle: {u16 slot, u16 generation}
  std::uint8_t mode = 0;      // 0: the activate path
  std::uint8_t activated = 0; // the message's active word
};

// `read(address, out, size)` copies `size` readable bytes and returns false when it cannot (equipment_refire_rules.h ReadValue's shape).
// The state word, then the node data the node's pointer names. nullopt when any read fails or the node is null; nothing is read past a
// failed read. Only a node in its send state has its data read: a node in any other state is returned with its state alone (the
// data of a node in state 0 or 2 is not the send's).
template <typename Read>
std::optional<Node> ReadNode(Read& read, std::uint64_t node) {
  if (node == 0) return std::nullopt;
  Node out;
  out.node = node;
  if (!read(node + kNodeStateOffset, &out.state, sizeof out.state)) return std::nullopt;
  if (out.state != kStateSend) return out;
  std::uint64_t data = 0;
  if (!read(node + kNodeDataPointer, &data, sizeof data) || data == 0) return std::nullopt;
  if (!read(data + kNodeDataHandleOffset, &out.handle, sizeof out.handle) || !read(data + kNodeDataModeOffset, &out.mode, sizeof out.mode) ||
      !read(data + kNodeDataActivatedOffset, &out.activated, sizeof out.activated)) {
    return std::nullopt;
  }
  return out;
}

// ---- the decision

// What this machine knows of its own player when the call is made. Each is read by the binding; an unread one is nullopt.
struct LocalFacts {
  std::optional<std::uint32_t> slotHandle;  // the net game's slot 0 handle (equipment_refire_rules.h LocalSlotHandle)
  std::optional<std::uint64_t> tacMod;      // the tac mod the local equipment record holds
  // The local player's damageable handle, as the game's own lookup gives it for the local slot: the player's slot in the damageable system's
  // game object, then the actor of that slot, then the damageable of (actor, player symbol) through the system's virtual find. It is the
  // handle a hit on this player carries (ProcessDamageServer's second argument), which the server's use window is matched against. nullopt
  // when the system, the slot or the lookup is not available. NOT MEASURED: that the client's handle equals the server's for the same player (each
  // process allocates its own pool handle; the rig compares them, issue #2966). The equipment record's index (cs+0x130) is NOT this: it indexes the equipment
  // component's table (rig 3 Dec: equipment index 25, damageable handle 0x0a for the same player, issue #2966).
  std::optional<std::uint32_t> damageable;
};

// Why a call is not this machine's use of a tracked tac mod. Tokens are the log's `reason` values.
enum class Refusal { kNone, kUnreadable, kNotSend, kNotActivate, kNotActive, kNoLocalHandle, kNotLocal, kNoTacMod, kNotTracked, kNoLocalDamageable };

inline const char* RefusalName(Refusal why) {
  switch (why) {
    case Refusal::kNone: return "none";
    case Refusal::kUnreadable: return "unreadable";
    case Refusal::kNotSend: return "not_send";
    case Refusal::kNotActivate: return "not_activate";
    case Refusal::kNotActive: return "not_active";
    case Refusal::kNoLocalHandle: return "no_local_handle";
    case Refusal::kNotLocal: return "not_local";
    case Refusal::kNoTacMod: return "no_tac_mod";
    case Refusal::kNotTracked: return "not_tracked";
    case Refusal::kNoLocalDamageable: return "no_local_damageable";
  }
  return "unknown";
}

struct Decision {
  Refusal refusal = Refusal::kUnreadable;
  Ability ability = Ability::kNone;              // set when refusal is kNone
  nevr_combat::overcharge::OverchargeUse use{};  // set when refusal is kNone and the ability is kOvercharge
};

// A call that is not a send is the ordinary case (the node runs on more than one call), so the observer never says it. The ones a
// reader should see are the refusals of a send: a node that did send and was not taken for POWER BOOST's.
inline bool IsOrdinaryRefusal(Refusal why) { return why == Refusal::kNotSend; }

// The slot is the handle's low 16 bits (the receiver's compare, ability_activate_targets.h section 3); the generation, its high 16 bits,
// says only whether the handle is stale, and the node's handle is the game's own, so the slot decides.
inline bool SameSlot(std::uint32_t a, std::uint32_t b) { return (a & kIndexMask) == (b & kIndexMask); }

inline Decision DecideLocalUse(const std::optional<Node>& node, const LocalFacts& local) {
  if (!node) return Decision{Refusal::kUnreadable, Ability::kNone, {}};
  if (node->state != kStateSend) return Decision{Refusal::kNotSend, Ability::kNone, {}};
  if (node->mode != kModeActivate) return Decision{Refusal::kNotActivate, Ability::kNone, {}};
  if (node->activated == 0) return Decision{Refusal::kNotActive, Ability::kNone, {}};
  if (!local.slotHandle) return Decision{Refusal::kNoLocalHandle, Ability::kNone, {}};
  if (!SameSlot(node->handle, *local.slotHandle)) return Decision{Refusal::kNotLocal, Ability::kNone, {}};
  if (!local.tacMod) return Decision{Refusal::kNoTacMod, Ability::kNone, {}};
  const Ability ability = AbilityOfTacMod(*local.tacMod);
  if (ability == Ability::kNone) return Decision{Refusal::kNotTracked, Ability::kNone, {}};
  Decision d;
  d.refusal = Refusal::kNone;
  d.ability = ability;
  if (ability != Ability::kOvercharge) return d;
  // The game's find writes a 32-bit 0xffff when it has no damageable for the player (echovr.exe 0x1402d4e19), the lookup's ~0 when the slot is
  // empty: both name no player, so neither is sent.
  if (!local.damageable || *local.damageable == nevr_combat::overcharge::kNoDamageable ||
      (*local.damageable & kIndexMask) == kIndexMask) {
    return Decision{Refusal::kNoLocalDamageable, Ability::kNone, {}};
  }
  d.use = nevr_combat::overcharge::OverchargeUse{*local.damageable, nevr_combat::overcharge::kServerDamageReductionPermille, kPowerBoostSeconds, false};
  return d;
}

// The sink keeps one decision until the next frame takes it. A use the player made is kept over a later refusal; anything else is
// replaced by the newer decision.
inline bool ReplacesStored(const Decision& stored, const Decision& incoming) noexcept {
  return !(stored.refusal == Refusal::kNone && incoming.refusal != Refusal::kNone);
}

// noexcept: the sink runs inside the detour, on the game's thread, and nothing may unwind out of it.
using UseSink = void (*)(const Node& node, const LocalFacts& local, const Decision& decision) noexcept;

// The observer's body. The node is read before the body runs (the body moves the state on), the body runs next and its result is returned
// unchanged (the game reads it as the node's status), and only a node that was in its send state, or one that could not be read, is handed
// on: any other call returns after the body, with nothing read of the local player and nothing handed to the sink. A null sink is allowed.
// `localFacts` is read after the body returns. The body is Enter (cooldown_node_enter.h), which replaces the game's function.
template <typename Body, typename Read, typename Facts>
auto ObserveCall(std::uint64_t node, Body&& body, Read& read, Facts&& localFacts, UseSink sink) -> decltype(body()) {
  if (sink == nullptr) return body();
  const std::optional<Node> before = ReadNode(read, node);
  auto result = body();
  if (before && before->state != kStateSend) return result;
  const LocalFacts local = localFacts();
  const Decision decision = DecideLocalUse(before, local);
  sink(before.value_or(Node{node, 0, 0, 0, 0}), local, decision);
  return result;
}

}  // namespace nevr_combat_item_use::cooldown_node
