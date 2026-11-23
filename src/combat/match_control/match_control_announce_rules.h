#pragma once

// The match-control announcements of docs/adr/0050-combat-message-schema.md: the server's rules (message 11, `nevr_combat_rules`,
// the nine keys of section 5) and the map it switches to (message 12, `nevr_combat_map_switch`). Each body is one JSON object,
// written with nlohmann::json::dump() and read with its non-throwing parse. A refused body is a token from the closed list of
// section 3, and nothing is clamped: a value outside its bound is refused, and a sender that obeys this record never sends one.
//
// This core is platform-free: the standard library, nlohmann/json and combat/combat_messages.h, and no runtime header. The packed
// rules word (Cat's 'G' bits, section 5) is written here from the field bounds; the test holds it to the runtime's packing in
// src/runtime/combat/match_control_rules.h, which the test may include and this header may not.
//
// The codec sends nothing and takes nothing: admission (sender and direction) and the rate are the combat core's (ADR 0050
// sections 3, 4 and 7). Log: none, the codec is pure.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "combat/combat_messages.h"

namespace nevr_combat::match_control {

// The type each body belongs to (ADR 0050 section 4). The caller routes by these; the test ties them to the ADR's literal ids.
inline constexpr std::uint64_t kRulesMessageType = kRulesType;
inline constexpr std::uint64_t kMapSwitchMessageType = kMapSwitchType;

// ADR 0050 section 1: the body limit of a typed message. peer_message_rules.h names the same number kMaxTypedBodyBytes.
inline constexpr std::size_t kMaxBodyBytes = 1007;

// ADR 0050 section 5: point_rate and payload_speed are quarters, 1 to 10 (veilnet.cpp kRateSteps, the steps of the RULES row).
inline constexpr std::uint32_t kRateMin = 1;
inline constexpr std::uint32_t kRateMax = 10;

// ADR 0050 section 5: the map is 0 to 3, below kMapCount (DYSON, COMBUSTION, FISSION, SURGE: match_control_rules.h kMapNames).
inline constexpr std::uint32_t kMapIndexMax = 3;

// ADR 0050 section 5: round_total_s is finite, from 0 up to this many seconds (match_control_rules.h kMaxRoundSeconds), and must be
// exactly a 32-bit float.
inline constexpr float kRoundSecondsMax = 1.0e6f;

// ADR 0050 section 5: the packed 'G' word (the runtime's Pack in match_control_rules.h). LOADOUTS in bits 0-1, SERIES-10 ONLY in 2,
// PAUSE in 3-4, the payload map in 5, driving to the checkpoint in 6, PAUSE queued in 7, POINT RATE in 8-15, PAYLOAD SPEED in
// 16-23. Bits 24 and up are not carried: the checkpoint bits leave the wire (section 5).
inline constexpr std::uint32_t kWordLoadoutMask = 3;
inline constexpr unsigned kWordChassisShift = 2;
inline constexpr unsigned kWordPauseShift = 3;
inline constexpr std::uint32_t kWordPauseMask = 3;
inline constexpr unsigned kWordMapShift = 5;
inline constexpr unsigned kWordSkipShift = 6;
inline constexpr unsigned kWordPauseQueuedShift = 7;
inline constexpr unsigned kWordRateShift = 8;
inline constexpr unsigned kWordSpeedShift = 16;
inline constexpr std::uint32_t kWordByteMask = 0xff;
inline constexpr std::uint32_t kWordFlag = 1;
// The first bit no field carries: the checkpoint bits 24 and 25 (the runtime's kCheckpointShift) and any above them.
inline constexpr unsigned kWordCarriedBits = 24;
inline constexpr unsigned kWordCheckpointShift = 24;
inline constexpr std::uint32_t kWordCheckpointMask = 3;

// LOADOUTS (section 5): the words all, classic, new in that order, and their values 0, 1, 2.
enum class Loadout : std::uint8_t { kAll = 0, kClassic = 1, kNew = 2 };

// PAUSE (section 5): the words off, on, resuming, and their values 0, 1, 2.
enum class PauseState : std::uint8_t { kOff = 0, kOn = 1, kResuming = 2 };

// The nine fields of `rules` (section 5's table), named as the body names them. The round time is seconds, a float.
struct RulesMessage {
  Loadout loadout = Loadout::kAll;
  bool series10Only = false;
  PauseState pause = PauseState::kOff;
  bool payloadMap = false;
  bool drivingToCheckpoint = false;
  bool pauseQueued = false;
  std::uint32_t pointRate = kRateMin;     // quarters, kRateMin to kRateMax
  std::uint32_t payloadSpeed = kRateMin;  // quarters, kRateMin to kRateMax
  float roundTotalS = 0.0f;               // seconds, finite, 0 to kRoundSecondsMax, exactly a 32-bit float
};

// `map_switch` (section 5): the map index, 0 to kMapIndexMax.
struct MapSwitchMessage {
  std::uint32_t map = 0;
};

// The refusal tokens of ADR 0050 section 3 that a body can meet. Admission tokens (wrong_sender, not_for_server and the others)
// are the combat core's and are not produced here.
enum class Refusal : std::uint8_t {
  kNone,
  kEmpty,
  kOversize,
  kBadBody,
  kMissingField,
  kWrongType,
  kOutOfRange,
  kUnknownWord,
  kUnknownField,
};

inline const char* RefusalName(Refusal r) {
  switch (r) {
    case Refusal::kNone: return "none";
    case Refusal::kEmpty: return "empty";
    case Refusal::kOversize: return "oversize";
    case Refusal::kBadBody: return "bad_body";
    case Refusal::kMissingField: return "missing_field";
    case Refusal::kWrongType: return "wrong_type";
    case Refusal::kOutOfRange: return "out_of_range";
    case Refusal::kUnknownWord: return "unknown_word";
    case Refusal::kUnknownField: return "unknown_field";
  }
  return "none";
}

// A decode result: the refusal token, or kNone with the value read.
template <typename T>
struct Decoded {
  Refusal refusal = Refusal::kNone;
  T value{};
  bool Ok() const { return refusal == Refusal::kNone; }
};

namespace detail {

inline constexpr std::string_view kRulesKeys[] = {"loadout",      "series10_only", "pause",           "payload_map",
                                                  "driving_to_checkpoint", "pause_queued", "point_rate", "payload_speed",
                                                  "round_total_s"};
inline constexpr std::string_view kMapKeys[] = {"map"};

template <std::size_t N>
bool IsKnownKey(std::string_view key, const std::string_view (&keys)[N]) {
  for (std::string_view known : keys) {
    if (known == key) return true;
  }
  return false;
}

inline const char* LoadoutWord(Loadout l) {
  switch (l) {
    case Loadout::kAll: return "all";
    case Loadout::kClassic: return "classic";
    case Loadout::kNew: return "new";
  }
  return "all";
}

inline const char* PauseWord(PauseState p) {
  switch (p) {
    case PauseState::kOff: return "off";
    case PauseState::kOn: return "on";
    case PauseState::kResuming: return "resuming";
  }
  return "off";
}

inline bool LoadoutValid(Loadout l) { return static_cast<std::uint8_t>(l) <= static_cast<std::uint8_t>(Loadout::kNew); }
inline bool PauseValid(PauseState p) { return static_cast<std::uint8_t>(p) <= static_cast<std::uint8_t>(PauseState::kResuming); }
inline bool RateValid(std::uint32_t q) { return q >= kRateMin && q <= kRateMax; }
inline bool RoundValid(float s) { return std::isfinite(s) && s >= 0.0f && s <= kRoundSecondsMax; }

inline bool RulesInRange(const RulesMessage& m) {
  return LoadoutValid(m.loadout) && PauseValid(m.pause) && RateValid(m.pointRate) && RateValid(m.payloadSpeed) &&
         RoundValid(m.roundTotalS);
}

// An integer field: a JSON integer, no sign, no fraction, within [lo, hi].
inline Refusal ReadUnsigned(const nlohmann::json& v, std::uint32_t lo, std::uint32_t hi, std::uint32_t* out) {
  if (!v.is_number_integer()) return Refusal::kWrongType;
  if (!v.is_number_unsigned()) return Refusal::kOutOfRange;
  const auto n = v.get<std::uint64_t>();
  if (n < lo || n > hi) return Refusal::kOutOfRange;
  *out = static_cast<std::uint32_t>(n);
  return Refusal::kNone;
}

inline Refusal ReadFlag(const nlohmann::json& v, bool* out) {
  if (!v.is_boolean()) return Refusal::kWrongType;
  *out = v.get<bool>();
  return Refusal::kNone;
}

inline Refusal ReadLoadout(const nlohmann::json& v, Loadout* out) {
  if (!v.is_string()) return Refusal::kWrongType;
  const std::string& w = v.get_ref<const std::string&>();
  if (w == "all") {
    *out = Loadout::kAll;
  } else if (w == "classic") {
    *out = Loadout::kClassic;
  } else if (w == "new") {
    *out = Loadout::kNew;
  } else {
    return Refusal::kUnknownWord;
  }
  return Refusal::kNone;
}

inline Refusal ReadPause(const nlohmann::json& v, PauseState* out) {
  if (!v.is_string()) return Refusal::kWrongType;
  const std::string& w = v.get_ref<const std::string&>();
  if (w == "off") {
    *out = PauseState::kOff;
  } else if (w == "on") {
    *out = PauseState::kOn;
  } else if (w == "resuming") {
    *out = PauseState::kResuming;
  } else {
    return Refusal::kUnknownWord;
  }
  return Refusal::kNone;
}

// A round time: a JSON number, finite, 0 to kRoundSecondsMax, and exactly the float it names. A number that is not a float
// (0.1) is refused rather than rounded.
inline Refusal ReadRoundSeconds(const nlohmann::json& v, float* out) {
  if (!v.is_number()) return Refusal::kWrongType;
  const double d = v.get<double>();
  if (!std::isfinite(d) || d < 0.0 || d > static_cast<double>(kRoundSecondsMax)) return Refusal::kOutOfRange;
  const float f = static_cast<float>(d);
  if (static_cast<double>(f) != d) return Refusal::kOutOfRange;
  *out = f;
  return Refusal::kNone;
}

inline const nlohmann::json& Field(const nlohmann::json& object, const char* key) { return *object.find(std::string(key)); }

inline bool Has(const nlohmann::json& object, const char* key) { return object.find(std::string(key)) != object.end(); }

inline Refusal ReadRules(const nlohmann::json& object, RulesMessage* m) {
  for (const auto& item : object.items()) {
    if (!IsKnownKey(item.key(), kRulesKeys)) return Refusal::kUnknownField;
  }
  for (std::string_view key : kRulesKeys) {
    if (!Has(object, std::string(key).c_str())) return Refusal::kMissingField;
  }
  RulesMessage r;
  Refusal e = ReadLoadout(Field(object, "loadout"), &r.loadout);
  if (e != Refusal::kNone) return e;
  e = ReadFlag(Field(object, "series10_only"), &r.series10Only);
  if (e != Refusal::kNone) return e;
  e = ReadPause(Field(object, "pause"), &r.pause);
  if (e != Refusal::kNone) return e;
  e = ReadFlag(Field(object, "payload_map"), &r.payloadMap);
  if (e != Refusal::kNone) return e;
  e = ReadFlag(Field(object, "driving_to_checkpoint"), &r.drivingToCheckpoint);
  if (e != Refusal::kNone) return e;
  e = ReadFlag(Field(object, "pause_queued"), &r.pauseQueued);
  if (e != Refusal::kNone) return e;
  e = ReadUnsigned(Field(object, "point_rate"), kRateMin, kRateMax, &r.pointRate);
  if (e != Refusal::kNone) return e;
  e = ReadUnsigned(Field(object, "payload_speed"), kRateMin, kRateMax, &r.payloadSpeed);
  if (e != Refusal::kNone) return e;
  e = ReadRoundSeconds(Field(object, "round_total_s"), &r.roundTotalS);
  if (e != Refusal::kNone) return e;
  *m = r;
  return Refusal::kNone;
}

inline Refusal ReadMap(const nlohmann::json& object, MapSwitchMessage* m) {
  for (const auto& item : object.items()) {
    if (!IsKnownKey(item.key(), kMapKeys)) return Refusal::kUnknownField;
  }
  if (!Has(object, "map")) return Refusal::kMissingField;
  MapSwitchMessage r;
  const Refusal e = ReadUnsigned(Field(object, "map"), 0, kMapIndexMax, &r.map);
  if (e != Refusal::kNone) return e;
  *m = r;
  return Refusal::kNone;
}

// The body framing shared by both messages: empty, over the limit, then one JSON object. Parsing never throws.
template <typename Read, typename T>
Decoded<T> DecodeObject(std::string_view body, Read read) {
  Decoded<T> out;
  if (body.empty()) {
    out.refusal = Refusal::kEmpty;
    return out;
  }
  if (body.size() > kMaxBodyBytes) {
    out.refusal = Refusal::kOversize;
    return out;
  }
  const nlohmann::json object = nlohmann::json::parse(std::string(body), nullptr, false);
  if (object.is_discarded() || !object.is_object()) {
    out.refusal = Refusal::kBadBody;
    return out;
  }
  out.refusal = read(object, &out.value);
  return out;
}

}  // namespace detail

// The `rules` body of a message that is in range; an empty string for one the decoder would refuse (the encoder sends nothing it
// would refuse). nlohmann writes the keys in sorted order.
inline std::string EncodeRules(const RulesMessage& m) {
  if (!detail::RulesInRange(m)) return {};
  nlohmann::json body = nlohmann::json::object();
  body["loadout"] = detail::LoadoutWord(m.loadout);
  body["series10_only"] = m.series10Only;
  body["pause"] = detail::PauseWord(m.pause);
  body["payload_map"] = m.payloadMap;
  body["driving_to_checkpoint"] = m.drivingToCheckpoint;
  body["pause_queued"] = m.pauseQueued;
  body["point_rate"] = m.pointRate;
  body["payload_speed"] = m.payloadSpeed;
  body["round_total_s"] = static_cast<double>(m.roundTotalS);
  return body.dump();
}

inline Decoded<RulesMessage> DecodeRules(std::string_view body) {
  return detail::DecodeObject<decltype(&detail::ReadRules), RulesMessage>(body, &detail::ReadRules);
}

// The `map_switch` body of an index in range; an empty string otherwise.
inline std::string EncodeMapSwitch(const MapSwitchMessage& m) {
  if (m.map > kMapIndexMax) return {};
  nlohmann::json body = nlohmann::json::object();
  body["map"] = m.map;
  return body.dump();
}

inline Decoded<MapSwitchMessage> DecodeMapSwitch(std::string_view body) {
  return detail::DecodeObject<decltype(&detail::ReadMap), MapSwitchMessage>(body, &detail::ReadMap);
}

// The packed 'G' word of a message in range (the runtime's Pack, bit for bit, with the checkpoint bits clear). The round time is
// not in the word: Cat sent it as 'R'.
inline std::uint32_t PackRulesWord(const RulesMessage& m) {
  return (static_cast<std::uint32_t>(m.loadout) & kWordLoadoutMask) |
         ((m.series10Only ? kWordFlag : 0u) << kWordChassisShift) |
         ((static_cast<std::uint32_t>(m.pause) & kWordPauseMask) << kWordPauseShift) |
         ((m.payloadMap ? kWordFlag : 0u) << kWordMapShift) |
         ((m.drivingToCheckpoint ? kWordFlag : 0u) << kWordSkipShift) |
         ((m.pauseQueued ? kWordFlag : 0u) << kWordPauseQueuedShift) |
         ((m.pointRate & kWordByteMask) << kWordRateShift) |
         ((m.payloadSpeed & kWordByteMask) << kWordSpeedShift);
}

// The fields of a packed word. A word no server sends is refused, not read as a default: LOADOUTS 3, PAUSE 3, any bit from 24 up,
// POINT RATE or PAYLOAD SPEED outside 1 to 10. The round time of the result is 0, as the word does not carry it.
inline Decoded<RulesMessage> UnpackRulesWord(std::uint32_t word) {
  Decoded<RulesMessage> out;
  const std::uint32_t loadout = word & kWordLoadoutMask;
  const std::uint32_t pause = (word >> kWordPauseShift) & kWordPauseMask;
  const std::uint32_t rate = (word >> kWordRateShift) & kWordByteMask;
  const std::uint32_t speed = (word >> kWordSpeedShift) & kWordByteMask;
  if (loadout > static_cast<std::uint32_t>(Loadout::kNew) || pause > static_cast<std::uint32_t>(PauseState::kResuming) ||
      (word >> kWordCarriedBits) != 0 || !detail::RateValid(rate) || !detail::RateValid(speed)) {
    out.refusal = Refusal::kOutOfRange;
    return out;
  }
  RulesMessage r;
  r.loadout = static_cast<Loadout>(loadout);
  r.series10Only = ((word >> kWordChassisShift) & kWordFlag) != 0;
  r.pause = static_cast<PauseState>(pause);
  r.payloadMap = ((word >> kWordMapShift) & kWordFlag) != 0;
  r.drivingToCheckpoint = ((word >> kWordSkipShift) & kWordFlag) != 0;
  r.pauseQueued = ((word >> kWordPauseQueuedShift) & kWordFlag) != 0;
  r.pointRate = rate;
  r.payloadSpeed = speed;
  out.value = r;
  return out;
}

}  // namespace nevr_combat::match_control
