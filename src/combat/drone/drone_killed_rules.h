// drone_killed_rules.h: the drone_killed message (nevr_combat_drone_killed, docs/adr/0050-combat-message-schema.md section 4,
// row 6): its JSON codec and the rule that applies one kill once.
//
// The server sends it to every peer of its match when a drone's health runs out. A client takes it only from its authority peer,
// the server, and applies each kill number once.
//
// The game event it reports (ReVault project echovr, echovr.exe; reconstruction node 100895252, claude-sonnet-5-5, grade H):
// CR15NetDamageableCS's death announcement at 0x140ccf3a0 (game::kDeathAnnouncementVa), `void (damageable, u32 handle)`, which
// dispatches the OnDeath component event (symbol 0xa4c9beeed373373e, the 8 bytes at 0x141ca62a8) for one slot. Its three callers,
// and no other (searched all 1,041 binaries for `CALL 0x140ccf3a0`): 0x140d29499 in fcn.140d29390 and 0x140d2995c and 0x140d29cc6
// in ProcessDamageServer 0x140d29770 (reconstruction node 100895203), each when the slot's health reaches 0, each passing its own
// handle unchanged. ProcessDamageServer indexes its handle map with the handle's low 16 bits (MOVZX EDX,DX, bytes 0f b7 d2 at
// 0x140d297a5: game::kSlotIndexMovzx), so the slot number is 16 bits wide, which is the range of `drone`.
//
// Body (ADR 0050 sections 2, 3 and 5): one JSON object {"drone":<n>,"kill":<n>}. Both integers are 0 to 65535 and both are
// required. There is no other key. `kill` is the server's own count of the death announcements it saw, its low 16 bits (a nEVR
// value, counted by Messages::Killed in drone_killed.h, not read from the game); `drone` is the announced handle's low 16 bits, the slot number above. A value outside its
// range is refused, never clamped.
//
// Refusal tokens are the host's (src/runtime/compat/peer_message_rules.h, RefusalName) and the combat core's (ADR 0050
// section 3): empty, oversize, bad_body, unknown_field, missing_field, wrong_type, out_of_range, wrong_sender,
// not_for_server. Nothing in this file logs; the edge writes the records (ADR 0050 section 8).
//
// Pure C++, header only: the standard library, nlohmann/json, the SDK's nevr/broadcast.h and the combat core's own
// combat/combat_host.h and combat/combat_messages.h. The combat core takes no runtime or platform header
// (docs/quest/combat/combat_host.md), so this file builds for PC and Quest from the same source. Its send takes the edge as a
// parameter (the CombatHost concept), so it writes no log and touches no game memory.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "nevr/broadcast.h"

namespace nevr_drone_killed {

// ADR 0050 section 5: `kill` and `drone` are integers from 0 to 65535.
inline constexpr std::uint32_t kMaxValue = 65535;

// The game facts `drone` rests on, read in ReVault (node 100895252 for the announcement, node 100895203 for ProcessDamageServer)
// and checked by drone_killed_rules_test.cpp (DroneKilledGame) against the PC drone-kill table, combat/drone/drone_kill_targets.h.
namespace game {

// CR15NetDamageableCS's death announcement: the function whose u32 handle argument `drone` carries.
inline constexpr std::uint64_t kDeathAnnouncementVa = 0x140ccf3a0;

// ProcessDamageServer's read of the handle's slot number: MOVZX EDX,DX (0f b7 = MOVZX r32,r/m16; ModRM d2 = register form, reg EDX,
// r/m DX), so the slot number is the low kSlotIndexBits bits of the handle.
inline constexpr std::uint64_t kSlotIndexMovzxVa = 0x140d297a5;
inline constexpr std::array<std::uint8_t, 3> kSlotIndexMovzx = {0x0f, 0xb7, 0xd2};
inline constexpr std::uint32_t kSlotIndexBits = 16;

}  // namespace game

// ADR 0050 section 1 and section 2: the body bound is the SDK's kBroadcastMaxBody, 1007 bytes (the typed Envelope's 17 bytes of
// overhead below its 1024-byte limit). The codec refuses a larger body before it parses it.
inline constexpr std::size_t kMaxBodyBytes = static_cast<std::size_t>(nevr::kBroadcastMaxBody);

// ADR 0050 section 4, row 6: the largest body, both fields at kMaxValue, is 28 bytes.
inline constexpr std::size_t kLargestBodyBytes = 28;

// ADR 0050 section 3, "Idempotent": the identity is the (sender, id) pair. This ring's sender is always the authority peer and the
// ring is emptied when that peer changes (KillLedger::SeeAuthority), so its id-only key gives the pair's verdict; the ring is the
// bound on memory, and a kill number that has left it is applied again.
inline constexpr std::size_t kRememberedKills = 32;

// The two keys of the body (ADR 0050 section 5, row drone_killed).
inline constexpr const char* kKillKey = "kill";
inline constexpr const char* kDroneKey = "drone";

// The refusal tokens this message can meet, in the spelling the host's RefusalName and ADR 0050 section 3 give them.
enum class Refusal {
  kNone,
  kEmpty,         // no body bytes
  kOversize,      // more than kMaxBodyBytes
  kBadBody,       // not a JSON object
  kUnknownField,  // a key the message does not list
  kMissingField,  // `kill` or `drone` absent
  kWrongType,     // a field that is not an unsigned integer: a string, a float, a boolean, null, an array, an object, or a
                  // negative integer (ADR 0050 section 3: an integer "with no sign")
  kOutOfRange,    // an unsigned integer above kMaxValue
  kWrongSender,   // on a client: not the authority peer, or no authority yet
  kNotForServer,  // received by a server: the server sends this type, it never takes it
};

inline const char* RefusalName(Refusal r) {
  switch (r) {
    case Refusal::kNone: return "none";
    case Refusal::kEmpty: return "empty";
    case Refusal::kOversize: return "oversize";
    case Refusal::kBadBody: return "bad_body";
    case Refusal::kUnknownField: return "unknown_field";
    case Refusal::kMissingField: return "missing_field";
    case Refusal::kWrongType: return "wrong_type";
    case Refusal::kOutOfRange: return "out_of_range";
    case Refusal::kWrongSender: return "wrong_sender";
    case Refusal::kNotForServer: return "not_for_server";
  }
  return "unknown";
}

struct DroneKilled {
  std::uint32_t kill = 0;   // the server's kill count, 0 to kMaxValue
  std::uint32_t drone = 0;  // the drone's damageable index, 0 to kMaxValue
};

struct DroneKilledDecoded {
  Refusal refusal = Refusal::kNone;
  DroneKilled message;  // meaningful only when refusal is kNone
};

namespace detail {

// Reads one required integer field. Never throws: nlohmann's accessors are used only after the type is known.
inline Refusal ReadField(const nlohmann::json& object, const char* key, std::uint32_t* value) {
  const auto it = object.find(key);
  if (it == object.end()) return Refusal::kMissingField;
  if (!it->is_number_unsigned()) return Refusal::kWrongType;  // ADR 0050 section 3: an integer with no sign
  const std::uint64_t v = it->get<std::uint64_t>();
  if (v > kMaxValue) return Refusal::kOutOfRange;
  *value = static_cast<std::uint32_t>(v);
  return Refusal::kNone;
}

}  // namespace detail

/// The body of a drone_killed message, or an empty string when a value is out of range: a sender does not send what a
/// receiver would refuse (the decoder accepts every body this returns).
inline std::string EncodeDroneKilled(std::uint32_t kill, std::uint32_t drone) {
  if (kill > kMaxValue || drone > kMaxValue) return {};
  return nlohmann::json{{kKillKey, kill}, {kDroneKey, drone}}.dump();
}

/// Sends one drone_killed message to `peer` through the combat core's edge (combat/combat_host.h). `kill` is the server's kill
/// count, its low 16 bits (the caller masks it), and `drone` the drone's damageable index (index & 0xffff); both must be 0 to
/// kMaxValue. A value outside that range is refused with kBadArgument and nothing is sent: never clamped. Otherwise the answer
/// is the edge's. Its caller is the server's sender, combat/drone/drone_killed.h Messages::Killed (ADR 0050 section 7: once per
/// drone death, on the server only).
template <class Host>
  requires nevr_combat::CombatHost<Host>
nevr_combat::HostStatus SendDroneKilled(Host& host, std::uint64_t peer, std::int64_t kill, std::int64_t drone) {
  if (kill < 0 || kill > static_cast<std::int64_t>(kMaxValue) || drone < 0 || drone > static_cast<std::int64_t>(kMaxValue)) {
    return nevr_combat::HostStatus::kBadArgument;
  }
  const std::string body = EncodeDroneKilled(static_cast<std::uint32_t>(kill), static_cast<std::uint32_t>(drone));
  const nevr_combat::Bytes bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
  return host.Send(peer, nevr_combat::kDroneKilledType, bytes);
}

/// Reads one drone_killed body. Checks run in this order and the first failure is the refusal: empty, oversize, not a JSON
/// object (bad_body), a key the message does not list (unknown_field), then each field in turn (missing_field, wrong_type,
/// out_of_range). Never throws.
inline DroneKilledDecoded DecodeDroneKilled(std::string_view body) {
  DroneKilledDecoded out;
  if (body.empty()) {
    out.refusal = Refusal::kEmpty;
    return out;
  }
  if (body.size() > kMaxBodyBytes) {
    out.refusal = Refusal::kOversize;
    return out;
  }
  // allow_exceptions=false: a body that is not JSON parses to a discarded value, which is not an object and so is bad_body.
  const nlohmann::json json = nlohmann::json::parse(body.data(), body.data() + body.size(), nullptr, /*allow_exceptions=*/false);
  if (!json.is_object()) {
    out.refusal = Refusal::kBadBody;
    return out;
  }
  for (const auto& item : json.items()) {
    if (item.key() != kKillKey && item.key() != kDroneKey) {
      out.refusal = Refusal::kUnknownField;
      return out;
    }
  }
  out.refusal = detail::ReadField(json, kKillKey, &out.message.kill);
  if (out.refusal == Refusal::kNone) out.refusal = detail::ReadField(json, kDroneKey, &out.message.drone);
  if (out.refusal != Refusal::kNone) out.message = DroneKilled{};
  return out;
}

// The sender's side of the rule. The host's Admit runs before the rule (it is not in this file).
enum class Role { kClient, kServer };

/// What the rule decided for one drone_killed message. Act on the message only when outcome is kApplied.
struct Decision {
  enum class Outcome { kApplied, kDuplicate, kRefused };
  Outcome outcome = Outcome::kRefused;
  Refusal refusal = Refusal::kNone;  // set when outcome is kRefused
  DroneKilled message;               // the message decided (kApplied and kDuplicate)
};

/// The kill rule (ADR 0050 section 3, section 4 row 6): a kill from the authority peer is applied once per kill number; a
/// repeat of a kill number the ring still holds is a duplicate with no effect; a message from anyone but the authority is
/// refused and changes nothing, so a refused message never takes a place in the ring.
///
/// Kill numbers are the low 16 bits of the server's count, so after 65535 comes 0 again. The ring holds the last
/// kRememberedKills kill numbers, so 0 is applied again on the wrap, and a number that has left the ring is applied again.
///
/// Each server counts its kills from 1, so a kill number names a kill only within one server's session. The ring belongs to the
/// authority it was filled from: when the authority a client reads changes, or the client has none (it left the session), the ring
/// is emptied (SeeAuthority), so a new or restarted server's first kills are applied and not taken for duplicates. The key stays
/// the kill number alone (ADR 0050 section 3).
class KillLedger {
 public:
  /// The authority the client reads now (empty: none, between sessions). A value other than the last one seen empties the ring.
  void SeeAuthority(std::optional<std::uint64_t> authority) {
    if (authority == authority_) return;
    authority_ = authority;
    count_ = 0;
    next_ = 0;
  }

  /// Decides one decoded message from `sender`. `authority` is the server's peer for a client; empty when no session has one.
  Decision Decide(Role role, std::uint64_t sender, std::optional<std::uint64_t> authority, const DroneKilled& message) {
    Decision out;
    out.message = message;
    if (role == Role::kServer) {
      out.refusal = Refusal::kNotForServer;
      return out;
    }
    SeeAuthority(authority);
    if (!authority || sender != *authority) {
      out.refusal = Refusal::kWrongSender;
      return out;
    }
    if (Seen(message.kill)) {
      out.outcome = Decision::Outcome::kDuplicate;
      return out;
    }
    Remember(message.kill);
    out.outcome = Decision::Outcome::kApplied;
    return out;
  }

 private:
  bool Seen(std::uint32_t kill) const {
    for (std::size_t i = 0; i < count_; ++i) {
      if (seen_[i] == kill) return true;
    }
    return false;
  }

  void Remember(std::uint32_t kill) {
    seen_[next_] = kill;
    next_ = (next_ + 1) % kRememberedKills;
    if (count_ < kRememberedKills) ++count_;
  }

  std::array<std::uint32_t, kRememberedKills> seen_{};
  std::size_t count_ = 0;
  std::size_t next_ = 0;
  std::optional<std::uint64_t> authority_;
};

}  // namespace nevr_drone_killed
