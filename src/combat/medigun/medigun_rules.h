#pragma once

// The MEDIGUN decisions of docs/adr/0050-combat-message-schema.md, in one header (section 10: a component's decisions, its message
// codec among them, live in <component>_rules.h, and a codec has no file of its own). Two parts:
//
// 1. The codec of nevr_combat_medigun_beam (the client's request) and nevr_combat_medigun_state (the server's state), section 4
//    rows 7 and 8. Both carry the same three keys (section 5): `slot` the beam owner's heal-bubble slot, 0 to 15; `on` a flag;
//    `seq` the owner's sequence, 0 to 32767 (15 bits). A body is one JSON object (section 2), written and read by nlohmann-json.
//    The codec never throws. A value the decoder would refuse is never sent: the encoder answers an empty string for it (the host's
//    EncodeCapabilities does the same for a gear name).
//
// 2. The rule that holds each owner's beam: the on and off state, from the messages that set it. The server takes a beam request
//    from a peer in its match and states the beam to the others; a client takes the state only from its authority peer (section 4).
//    A beam that is on and unheard for kBeamTimeoutMs ends (section 7).
//
// Pure: no clock, no log, no platform header. The rule is handed its time, so a test sets the clock; it holds the sixteen slots in one
// array and never allocates. The edge reads an Effect and writes its record. The same BeamBook serves the server and the client.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "combat/combat_messages.h"

namespace nevr_combat::medigun {

// ADR 0050 section 5: the heal-bubble slot, 16 of them (SlotOfBubble in src/runtime/combat/powerboost.cpp).
inline constexpr std::uint32_t kSlotCount = 16;
inline constexpr std::uint32_t kMaxSlot = kSlotCount - 1;
// ADR 0050 section 5: the sequence is 15 bits (Cat's `g_seq & 0x7fff`, bits 17 to 31 of its id, SendMedigun).
inline constexpr std::uint32_t kMaxSeq = 32767;
// Half the sequence circle: a sequence this far, or further, ahead of the last accepted one is read as older (SeqNewer).
inline constexpr std::uint32_t kSeqHalfModulus = 16384;
// ADR 0050 section 1: a body is at most 1007 bytes (kMaxTypedBodyBytes, peer_message_rules.h: 1024 minus the 17-byte arm).
inline constexpr std::size_t kMaxBodyBytes = 1007;
// ADR 0050 section 7 (medigun_beam): a beam unheard for 2500 ms ends. Cat's OwnerOn (src/runtime/combat/powerboost.cpp) is the
// same test: a beam is on while `now - o.at < 2500`.
inline constexpr std::uint64_t kBeamTimeoutMs = 2500;

// The message ids this codec's bodies belong to (combat_messages.h). The two must stay distinct for the dispatch to route them apart.
static_assert(kMedigunBeamType != kMedigunStateType, "the request and the state are two messages");

// The refusal tokens (ADR 0050 section 3). The codec names the body tokens; the rule names the admission tokens. The names are the
// tokens a log line's `reason` shows (RefusalName).
enum class Refusal {
  kNone,          // taken
  kEmpty,         // no body bytes
  kOversize,      // more than kMaxBodyBytes bytes
  kBadBody,       // not a JSON object
  kMissingField,  // one of the three keys is absent
  kWrongType,     // a key holds a value of the wrong JSON type (a float or a string for an integer, an integer for `on`)
  kOutOfRange,    // an integer outside its bound: refused, never clamped
  kUnknownField,  // a key the message does not list
  kWrongSender,   // not the authority peer (client), not a peer in the match (server)
  kNotForServer,  // a server-to-clients message received by the server
  kNotForClient,  // a client-to-server message received by a client
  kMedigunOff,    // the server's combat.medigun is off, or the client's server does not state MEDIGUN
};

inline const char* RefusalName(Refusal refusal) {
  switch (refusal) {
    case Refusal::kNone: return "none";
    case Refusal::kEmpty: return "empty";
    case Refusal::kOversize: return "oversize";
    case Refusal::kBadBody: return "bad_body";
    case Refusal::kMissingField: return "missing_field";
    case Refusal::kWrongType: return "wrong_type";
    case Refusal::kOutOfRange: return "out_of_range";
    case Refusal::kUnknownField: return "unknown_field";
    case Refusal::kWrongSender: return "wrong_sender";
    case Refusal::kNotForServer: return "not_for_server";
    case Refusal::kNotForClient: return "not_for_client";
    case Refusal::kMedigunOff: return "medigun_off";
  }
  return "unknown";
}

// The fields of one message. Both nevr_combat_medigun_beam and nevr_combat_medigun_state carry exactly these.
struct Beam {
  std::uint32_t slot = 0;
  bool on = false;
  std::uint32_t seq = 0;
};

// A decoded body: its refusal, and the value when there is none. Decode never throws, so no exception carries a refusal out.
template <typename T>
struct Decoded {
  Refusal refusal = Refusal::kNone;
  T value{};

  [[nodiscard]] bool ok() const { return refusal == Refusal::kNone; }
};

namespace detail {

// The keys, in the order the decoder reads them. A body's own key count is checked after the three reads, so a missing key is
// reported as missing and an extra key only when the three are present and right.
inline constexpr const char* kSlotKey = "slot";
inline constexpr const char* kOnKey = "on";
inline constexpr const char* kSeqKey = "seq";
inline constexpr std::size_t kBeamKeyCount = 3;

// An integer field: a JSON integer with no sign and no fraction, from 0 up to `max` (ADR 0050 section 3: nlohmann's
// is_number_unsigned). A negative integer, a float or any other type is the wrong type; an unsigned integer above `max` is out
// of range.
inline Refusal ReadUnsigned(const nlohmann::json& body, const char* key, std::uint32_t max, std::uint32_t* out) {
  const auto it = body.find(key);
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_number_unsigned()) return Refusal::kWrongType;
  const std::uint64_t value = it->get<std::uint64_t>();
  if (value > max) return Refusal::kOutOfRange;
  *out = static_cast<std::uint32_t>(value);
  return Refusal::kNone;
}

// A flag: JSON true or false, never 0 or 1 (ADR 0050 section 3).
inline Refusal ReadFlag(const nlohmann::json& body, const char* key, bool* out) {
  const auto it = body.find(key);
  if (it == body.end()) return Refusal::kMissingField;
  if (!it->is_boolean()) return Refusal::kWrongType;
  *out = it->get<bool>();
  return Refusal::kNone;
}

// Both messages share one body, so one encoder and one decoder serve each pair (the two names are the two message types).
inline bool InBounds(const Beam& beam) { return beam.slot <= kMaxSlot && beam.seq <= kMaxSeq; }

inline std::string EncodeBeam(const Beam& beam) {
  if (!InBounds(beam)) return {};
  const nlohmann::json body = {{kSlotKey, beam.slot}, {kOnKey, beam.on}, {kSeqKey, beam.seq}};
  return body.dump();
}

inline Decoded<Beam> DecodeBeam(std::string_view bytes) {
  Decoded<Beam> out;
  if (bytes.empty()) {
    out.refusal = Refusal::kEmpty;
    return out;
  }
  if (bytes.size() > kMaxBodyBytes) {
    out.refusal = Refusal::kOversize;
    return out;
  }
  // The non-throwing parse: a body that is not JSON comes back discarded, and one that is not an object has no keys. Both are
  // bad_body (the host's own decoders say the same).
  const nlohmann::json body = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, /*allow_exceptions=*/false);
  if (body.is_discarded() || !body.is_object()) {
    out.refusal = Refusal::kBadBody;
    return out;
  }
  Beam beam;
  if ((out.refusal = ReadUnsigned(body, kSlotKey, kMaxSlot, &beam.slot)) != Refusal::kNone) return out;
  if ((out.refusal = ReadFlag(body, kOnKey, &beam.on)) != Refusal::kNone) return out;
  if ((out.refusal = ReadUnsigned(body, kSeqKey, kMaxSeq, &beam.seq)) != Refusal::kNone) return out;
  if (body.size() != kBeamKeyCount) {
    out.refusal = Refusal::kUnknownField;
    return out;
  }
  out.value = beam;
  return out;
}

}  // namespace detail

// nevr_combat_medigun_beam, client to server: the body of a beam the client asks for. Empty when a field is out of bounds.
inline std::string EncodeBeamRequest(const Beam& beam) { return detail::EncodeBeam(beam); }
inline Decoded<Beam> DecodeBeamRequest(std::string_view bytes) { return detail::DecodeBeam(bytes); }

// nevr_combat_medigun_state, server to others: the body of the server's state of an owner's beam. Empty when out of bounds.
inline std::string EncodeBeamState(const Beam& beam) { return detail::EncodeBeam(beam); }
inline Decoded<Beam> DecodeBeamState(std::string_view bytes) { return detail::DecodeBeam(bytes); }

// ---- The rule ---------------------------------------------------------------------------------------------------------------------

// Which side of the wire the rule runs on. A client takes the state and sends a request; a server takes the request and sends
// the state.
enum class Role { kClient, kServer };

// Is `seq` newer than `last` on the 15-bit circle? It is newer when it is ahead of `last` by 1 up to kSeqHalfModulus - 1, counting
// round the top: 0 is newer than 32767, and 32767 is older than 0. Equal is not newer (a repeat has no second effect), and a
// sequence exactly kSeqHalfModulus ahead is not newer either, because the two readings of it are equally close.
inline bool SeqNewer(std::uint32_t seq, std::uint32_t last) {
  const std::uint32_t ahead = (seq - last) & kMaxSeq;
  return ahead != 0 && ahead < kSeqHalfModulus;
}

// What Apply did with one message.
enum class Effect {
  kOn,         // the beam turned on
  kRefreshed,  // the beam was on and its time is renewed
  kOff,        // the beam is off now (it turned off, or it was off)
  kStale,      // the sequence is not newer than the last accepted for the slot: nothing changed
  kNoSlot,     // the slot is not one of the sixteen: nothing changed
};

class BeamBook {
 public:
  // The record of one slot: whether a message has been accepted for it, the last accepted sequence, whether the beam is on, and
  // the time of the last message that turned it on or renewed it.
  struct Slot {
    bool seen = false;
    bool on = false;
    std::uint32_t seq = 0;
    std::uint64_t lastMs = 0;
  };

  // Applies one accepted beam message for `slot` at time `nowMs`. The first message for a slot is always newer. A message whose
  // sequence is not newer has no effect and reports kStale. An expired beam (unheard for kBeamTimeoutMs, not yet ended by Tick)
  // counts as off, so an on after it is kOn, not a refresh.
  Effect Apply(std::uint32_t slot, bool on, std::uint32_t seq, std::uint64_t nowMs) noexcept {
    if (slot > kMaxSlot) return Effect::kNoSlot;
    Slot& record = slots_[slot];
    if (record.seen && !SeqNewer(seq, record.seq)) return Effect::kStale;
    record.seen = true;
    record.seq = seq;
    if (!on) {
      record.on = false;
      return Effect::kOff;
    }
    const bool wasOn = record.on && !Expired(record, nowMs);
    record.on = true;
    record.lastMs = nowMs;
    return wasOn ? Effect::kRefreshed : Effect::kOn;
  }

  // Ends every beam unheard for kBeamTimeoutMs at `nowMs`: a beam is on until its last message is kBeamTimeoutMs old, and off at
  // exactly that age. Returns how many it ended. A clock that reads earlier than a beam's last message ends nothing.
  std::size_t Tick(std::uint64_t nowMs) noexcept {
    std::size_t ended = 0;
    for (Slot& record : slots_) {
      if (record.on && Expired(record, nowMs)) {
        record.on = false;
        ++ended;
      }
    }
    return ended;
  }

  // Is the slot's beam on at `nowMs`? Reads the same clock as Tick, so it agrees with Tick without it being called first.
  [[nodiscard]] bool On(std::uint32_t slot, std::uint64_t nowMs) const noexcept {
    if (slot > kMaxSlot) return false;
    const Slot& record = slots_[slot];
    return record.on && !Expired(record, nowMs);
  }

 private:
  static bool Expired(const Slot& record, std::uint64_t nowMs) noexcept {
    return nowMs >= record.lastMs && nowMs - record.lastMs >= kBeamTimeoutMs;
  }

  std::array<Slot, kSlotCount> slots_{};
};

// Admission, in the order ADR 0050 section 4 gives: the host's Admit first, then the direction, then the gate. `senderAdmitted` is
// the host's Admit for the role that receives the message: a server's peer in its match, or a client's authority peer. A refusal
// of the sender wins over a refusal of the direction or the gate, so a message from the wrong peer is wrong_sender whatever else
// it breaks.

// Admission of a beam request (nevr_combat_medigun_beam, client to server). A client never takes one. The server takes it only
// while its combat.medigun is on.
inline Refusal AdmitBeamRequest(Role role, bool senderAdmitted, bool serverMedigunOn) {
  if (!senderAdmitted) return Refusal::kWrongSender;
  if (role == Role::kClient) return Refusal::kNotForClient;
  if (!serverMedigunOn) return Refusal::kMedigunOff;
  return Refusal::kNone;
}

// Admission of a beam state (nevr_combat_medigun_state, server to others). The server never takes one. A client takes it only
// while its server states MEDIGUN (ADR 0050 section 4, row 8).
inline Refusal AdmitBeamState(Role role, bool senderAdmitted, bool serverStatesMedigun) {
  if (!senderAdmitted) return Refusal::kWrongSender;
  if (role == Role::kServer) return Refusal::kNotForServer;
  if (!serverStatesMedigun) return Refusal::kMedigunOff;
  return Refusal::kNone;
}

}  // namespace nevr_combat::medigun
