#pragma once

// The match-control asks a client sends its server (docs/adr/0050-combat-message-schema.md sections 3 to 5): message #9
// nevr_combat_rules_ask, which asks for a rule, and message #10 nevr_combat_map_ask, which asks for a map.
//
// A client asks; the server decides from its own state (section 3). These two codecs say what an ask carries. A body is one
// JSON object, written with nlohmann::json::dump() and read with its non-throwing parse, and every field is typed and bounded.
// A body is never clamped: a value outside its bound, a field of another rule, a wrong type or an unknown word is refused with
// its token, and nothing acts on it.
//
// Platform-free: the standard library, nlohmann/json and combat/combat_messages.h. Writes no log line; the platform half that
// takes these messages logs their refusals (ADR 0050 section 8). Cat's asks these replace are read in the test table
// (combat/match_control/tests/match_control_asks_rules_test.cpp), not copied.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "combat/combat_messages.h"
#include "combat/match_control/match_control_announce_rules.h"

namespace nevr_combat::match_control {

// ADR 0050 section 2 and section 1: the largest body is 1007 bytes. The SDK's nevr::kBroadcastMaxBody holds the same value
// (sdk/include/nevr/broadcast.h), and the host's kMaxTypedBodyBytes (src/runtime/compat/peer_message_rules.h) its own.
inline constexpr std::size_t kMaxAskBodyBytes = 1007;

// ADR 0050 section 5, the rules_ask row `quarters`: 1 to 10, the steps of kRateSteps (src/runtime/combat/veilnet.cpp).
inline constexpr std::uint8_t kMinRateQuarters = 1;
inline constexpr std::uint8_t kMaxRateQuarters = 10;

// ADR 0050 section 5, the map_ask row `map`: 0 to 3, below the four maps DYSON, COMBUSTION, FISSION, SURGE
// (src/combat/legacy_wire/rules_word_rules.h, kMapCount and kMapNames). That header is the runtime's and may not be included
// here (this codec is platform-free), so the count is named kAskMapCount; the asks test ties the two with static_asserts.
inline constexpr std::uint8_t kAskMapCount = 4;
inline constexpr std::uint8_t kMaxMap = kAskMapCount - 1;

// The ids the bodies are sent with: the constants of combat_messages.h, which the ADR's section 4 fixes.
inline constexpr std::uint64_t kRulesAskMessageType = kRulesAskType;
inline constexpr std::uint64_t kMapAskMessageType = kMapAskType;

// The rules a rules_ask names. Each carries `rule` and exactly the one value key its rule names (ADR section 5).
enum class AskRule { kLoadout, kSeries10Only, kRate, kPause };

// Loadout (all, classic, new; ADR section 5, the rules_ask row `loadout`) is the announce header's enum, defined once
// there for both directions: the same enumerators, values 0 to 2, and the same words.

struct RulesAsk {
  AskRule rule = AskRule::kLoadout;
  Loadout loadout = Loadout::kAll;  // rule kLoadout only
  bool on = false;                  // rule kSeries10Only and kPause only
  std::uint8_t quarters = 0;        // rule kRate only: kMinRateQuarters to kMaxRateQuarters
  friend bool operator==(const RulesAsk&, const RulesAsk&) = default;
};

struct MapAsk {
  std::uint8_t map = 0;  // 0 to kMaxMap
  friend bool operator==(const MapAsk&, const MapAsk&) = default;
};

// The refusal tokens of a body (ADR 0050 section 3): the ones this codec decides. The host's admission tokens are its own.
enum class AskRefusal {
  kOversize,      // more than kMaxAskBodyBytes
  kBadBody,       // not JSON, or not a JSON object
  kMissingField,  // a key the rule needs is absent
  kWrongType,     // a field of the wrong JSON type: a float, a string, a negative integer, where an unsigned integer or a flag belongs
  kOutOfRange,    // an unsigned integer outside its bound (above it, or below a minimum above 0)
  kUnknownWord,   // a word not in its listed set
  kUnknownField,  // a key the rule does not list
};

inline const char* AskRefusalName(AskRefusal r) {
  switch (r) {
    case AskRefusal::kOversize: return "oversize";
    case AskRefusal::kBadBody: return "bad_body";
    case AskRefusal::kMissingField: return "missing_field";
    case AskRefusal::kWrongType: return "wrong_type";
    case AskRefusal::kOutOfRange: return "out_of_range";
    case AskRefusal::kUnknownWord: return "unknown_word";
    case AskRefusal::kUnknownField: return "unknown_field";
  }
  return "unknown";
}

template <typename T>
using AskResult = std::expected<T, AskRefusal>;

namespace ask_detail {

inline constexpr const char* kRuleKey = "rule";
inline constexpr const char* kLoadoutKey = "loadout";
inline constexpr const char* kOnKey = "on";
inline constexpr const char* kQuartersKey = "quarters";
inline constexpr const char* kMapKey = "map";

inline constexpr const char* kLoadoutRule = "loadout";
inline constexpr const char* kSeries10Rule = "series10_only";
inline constexpr const char* kRateRule = "rate";
inline constexpr const char* kPauseRule = "pause";

inline constexpr const char* kLoadoutAllWord = "all";
inline constexpr const char* kLoadoutClassicWord = "classic";
inline constexpr const char* kLoadoutNewWord = "new";

// The body as a JSON object, or the refusal it earns. The size is checked before the parse, so an oversize body is never read.
inline AskResult<nlohmann::json> ParseObject(std::string_view body) {
  if (body.size() > kMaxAskBodyBytes) return std::unexpected(AskRefusal::kOversize);
  if (body.empty()) return std::unexpected(AskRefusal::kBadBody);
  nlohmann::json parsed = nlohmann::json::parse(body.data(), body.data() + body.size(), nullptr, /*allow_exceptions=*/false);
  if (parsed.is_discarded() || !parsed.is_object()) return std::unexpected(AskRefusal::kBadBody);
  return parsed;
}

// The value of `key`, or missing_field.
inline AskResult<const nlohmann::json*> Field(const nlohmann::json& obj, const char* key) {
  const auto it = obj.find(key);
  if (it == obj.end()) return std::unexpected(AskRefusal::kMissingField);
  return &*it;
}

// A word: a JSON string. The caller checks it against its listed set (unknown_word).
inline AskResult<std::string> ReadWord(const nlohmann::json& obj, const char* key) {
  const auto field = Field(obj, key);
  if (!field) return std::unexpected(field.error());
  if (!(*field)->is_string()) return std::unexpected(AskRefusal::kWrongType);
  return (*field)->get<std::string>();
}

// A flag: a JSON true or false, never 0 or 1 (ADR section 3).
inline AskResult<bool> ReadFlag(const nlohmann::json& obj, const char* key) {
  const auto field = Field(obj, key);
  if (!field) return std::unexpected(field.error());
  if (!(*field)->is_boolean()) return std::unexpected(AskRefusal::kWrongType);
  return (*field)->get<bool>();
}

// An unsigned integer with no fraction in [lowest, highest]: one above the bound, or one below it when the bound starts above 0, is
// out_of_range. A negative integer is no unsigned integer, so it is wrong_type (ADR 0050 section 3: "no sign"), as a float or any
// other JSON type is.
inline AskResult<std::uint8_t> ReadInRange(const nlohmann::json& obj, const char* key, std::uint8_t lowest, std::uint8_t highest) {
  const auto field = Field(obj, key);
  if (!field) return std::unexpected(field.error());
  const nlohmann::json& value = **field;
  if (value.is_number_unsigned()) {
    const std::uint64_t n = value.get<std::uint64_t>();
    if (n < lowest || n > highest) return std::unexpected(AskRefusal::kOutOfRange);
    return static_cast<std::uint8_t>(n);
  }
  return std::unexpected(AskRefusal::kWrongType);
}

// True when every key of the object is one of `allowed`. A key the rule does not list is unknown_field.
inline bool KeysAre(const nlohmann::json& obj, std::initializer_list<const char*> allowed) {
  for (auto it = obj.begin(); it != obj.end(); ++it) {
    bool known = false;
    for (const char* key : allowed) known = known || it.key() == key;
    if (!known) return false;
  }
  return true;
}

}  // namespace ask_detail

/// Reads a rules_ask body. Never throws: every malformed body is a refusal. The checks run in the order the code makes them:
/// size, then JSON object, then the `rule` word, then the one value key the rule names, then the keys it does not list.
/// (ADR 0050 states no order for these checks; the order here is the code's own.)
inline AskResult<RulesAsk> DecodeRulesAsk(std::string_view body) {
  const auto parsed = ask_detail::ParseObject(body);
  if (!parsed) return std::unexpected(parsed.error());
  const nlohmann::json& obj = *parsed;
  const auto rule = ask_detail::ReadWord(obj, ask_detail::kRuleKey);
  if (!rule) return std::unexpected(rule.error());

  RulesAsk ask;
  if (*rule == ask_detail::kLoadoutRule) {
    ask.rule = AskRule::kLoadout;
    const auto word = ask_detail::ReadWord(obj, ask_detail::kLoadoutKey);
    if (!word) return std::unexpected(word.error());
    if (*word == ask_detail::kLoadoutAllWord) {
      ask.loadout = Loadout::kAll;
    } else if (*word == ask_detail::kLoadoutClassicWord) {
      ask.loadout = Loadout::kClassic;
    } else if (*word == ask_detail::kLoadoutNewWord) {
      ask.loadout = Loadout::kNew;
    } else {
      return std::unexpected(AskRefusal::kUnknownWord);
    }
    if (!ask_detail::KeysAre(obj, {ask_detail::kRuleKey, ask_detail::kLoadoutKey})) return std::unexpected(AskRefusal::kUnknownField);
    return ask;
  }
  if (*rule == ask_detail::kSeries10Rule || *rule == ask_detail::kPauseRule) {
    ask.rule = *rule == ask_detail::kSeries10Rule ? AskRule::kSeries10Only : AskRule::kPause;
    const auto on = ask_detail::ReadFlag(obj, ask_detail::kOnKey);
    if (!on) return std::unexpected(on.error());
    ask.on = *on;
    if (!ask_detail::KeysAre(obj, {ask_detail::kRuleKey, ask_detail::kOnKey})) return std::unexpected(AskRefusal::kUnknownField);
    return ask;
  }
  if (*rule == ask_detail::kRateRule) {
    ask.rule = AskRule::kRate;
    const auto quarters = ask_detail::ReadInRange(obj, ask_detail::kQuartersKey, kMinRateQuarters, kMaxRateQuarters);
    if (!quarters) return std::unexpected(quarters.error());
    ask.quarters = *quarters;
    if (!ask_detail::KeysAre(obj, {ask_detail::kRuleKey, ask_detail::kQuartersKey})) return std::unexpected(AskRefusal::kUnknownField);
    return ask;
  }
  return std::unexpected(AskRefusal::kUnknownWord);
}

/// Writes a rules_ask body. A value its rule's bound refuses is refused here too, so no body leaves a sender that the decoder
/// would refuse. A field the rule does not carry is not written.
inline AskResult<std::string> EncodeRulesAsk(const RulesAsk& ask) {
  nlohmann::json obj;
  switch (ask.rule) {
    case AskRule::kLoadout:
      obj[ask_detail::kRuleKey] = ask_detail::kLoadoutRule;
      obj[ask_detail::kLoadoutKey] = detail::LoadoutWord(ask.loadout);
      break;
    case AskRule::kSeries10Only:
      obj[ask_detail::kRuleKey] = ask_detail::kSeries10Rule;
      obj[ask_detail::kOnKey] = ask.on;
      break;
    case AskRule::kPause:
      obj[ask_detail::kRuleKey] = ask_detail::kPauseRule;
      obj[ask_detail::kOnKey] = ask.on;
      break;
    case AskRule::kRate:
      if (ask.quarters < kMinRateQuarters || ask.quarters > kMaxRateQuarters) return std::unexpected(AskRefusal::kOutOfRange);
      obj[ask_detail::kRuleKey] = ask_detail::kRateRule;
      obj[ask_detail::kQuartersKey] = ask.quarters;
      break;
  }
  return obj.dump();
}

/// Reads a map_ask body: the one key `map`, an integer 0 to kMaxMap.
inline AskResult<MapAsk> DecodeMapAsk(std::string_view body) {
  const auto parsed = ask_detail::ParseObject(body);
  if (!parsed) return std::unexpected(parsed.error());
  const nlohmann::json& obj = *parsed;
  const auto map = ask_detail::ReadInRange(obj, ask_detail::kMapKey, 0, kMaxMap);
  if (!map) return std::unexpected(map.error());
  if (!ask_detail::KeysAre(obj, {ask_detail::kMapKey})) return std::unexpected(AskRefusal::kUnknownField);
  return MapAsk{.map = *map};
}

/// Writes a map_ask body. A map at or above kAskMapCount is refused here, as DecodeMapAsk refuses it.
inline AskResult<std::string> EncodeMapAsk(const MapAsk& ask) {
  if (ask.map > kMaxMap) return std::unexpected(AskRefusal::kOutOfRange);
  nlohmann::json obj;
  obj[ask_detail::kMapKey] = ask.map;
  return obj.dump();
}

}  // namespace nevr_combat::match_control
