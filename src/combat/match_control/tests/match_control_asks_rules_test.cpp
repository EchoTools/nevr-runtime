// Tests for combat/match_control/match_control_asks_rules.h: the codec of the two match-control asks a client sends its server
// (docs/adr/0050-combat-message-schema.md sections 4 and 5, messages #9 nevr_combat_rules_ask and #10 nevr_combat_map_ask).
//
// The round trip covers every rule and its value, the refusals cover each token of section 3 for these bodies, and a table
// maps each of the five asks Cat's veilnet.cpp sends to the combat ask that replaces it. The table names the meaning of Cat's
// ask and the symbol that carries it; it copies none of Cat's byte encodings, because a body here is JSON.
//
// The literals in this file are the ADR's own rows (section 5 bounds, section 4 ids), each written once in a named constant.
#include "combat/match_control/match_control_asks_rules.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "combat/combat_messages.h"
#include "nevr/broadcast.h"
#include "runtime/combat/match_control_rules.h"

namespace mc = nevr_combat::match_control;

namespace {

// ADR 0050 section 2: the largest body, and one byte over it.
constexpr std::size_t kBoundBodyBytes = 1007;
constexpr std::size_t kOverBoundBodyBytes = 1008;

// ADR 0050 section 4, the ids of #9 and #10, recomputed with the repository's Go hash (combat_messages_test.cpp holds the same literals).
constexpr std::uint64_t kRulesAskHex = 0x908a2fa7953c8a85ULL;
constexpr std::uint64_t kMapAskHex = 0x15a7a0fd4fc56f13ULL;

// ADR 0050 section 5: `quarters` is 1 to 10, `map` is 0 to 3. The refused values sit one step outside each bound.
constexpr std::uint8_t kLowestQuarters = 1;
constexpr std::uint8_t kHighestQuarters = 10;
constexpr std::uint8_t kQuartersBelowLowest = 0;
constexpr std::uint8_t kQuartersAboveHighest = 11;
constexpr std::uint8_t kLowestMap = 0;
constexpr std::uint8_t kHighestMap = 3;
constexpr std::uint8_t kMapAboveHighest = 4;

// A rules_ask has its `rule` key and one value key; a map_ask has its `map` key alone.
constexpr std::size_t kRulesAskKeys = 2;
constexpr std::size_t kMapAskKeys = 1;

// ADR 0050 section 4, the table's largest-body column: 38 bytes for rules_ask (#9), 9 for map_ask (#10). Each is the compact
// dump of the longest value of the message's fields: {"loadout":"classic","rule":"loadout"} and {"map":3}.
constexpr std::size_t kLargestRulesAskBodyBytes = 38;
constexpr std::size_t kLargestMapAskBodyBytes = 9;

// The four bytes of "\xff\xfe\x00\x01" that the invalid_utf8_bytes case sends (the literal's NUL is the fourth).
constexpr std::size_t kInvalidUtf8Bytes = 4;

// The ADR pins the bound to the SDK's constant: a case that fails here means one of the two was changed alone.
static_assert(mc::kMaxAskBodyBytes == kBoundBodyBytes, "the ask bound is ADR 0050 section 2's 1007");
static_assert(mc::kMaxAskBodyBytes == nevr::kBroadcastMaxBody, "the ask bound is the SDK's broadcast body bound");
static_assert(mc::kMinRateQuarters == kLowestQuarters);
static_assert(mc::kMaxRateQuarters == kHighestQuarters);

// Each body of a case is one JSON object of the sizes above; it is padded with spaces, which JSON allows between tokens.
std::string PadTo(std::string body, std::size_t size) {
  body.append(size - body.size(), ' ');
  return body;
}

nlohmann::json ParseStrict(const std::string& body) {
  return nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
}

// ---- The round trip: every rule, every value of it, and the encoder's own output parsed as JSON.

struct RulesCase {
  const char* name;
  mc::RulesAsk ask;
  const char* valueKey;  // the one key the rule carries besides `rule`
};

const RulesCase kRulesCases[] = {
    {"loadout_all", {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kAll}, "loadout"},
    {"loadout_classic", {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kClassic}, "loadout"},
    {"loadout_new", {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kNew}, "loadout"},
    {"series10_only_on", {.rule = mc::AskRule::kSeries10Only, .on = true}, "on"},
    {"series10_only_off", {.rule = mc::AskRule::kSeries10Only, .on = false}, "on"},
    {"pause_on", {.rule = mc::AskRule::kPause, .on = true}, "on"},
    {"pause_off", {.rule = mc::AskRule::kPause, .on = false}, "on"},
    {"rate_lowest", {.rule = mc::AskRule::kRate, .quarters = kLowestQuarters}, "quarters"},
    {"rate_highest", {.rule = mc::AskRule::kRate, .quarters = kHighestQuarters}, "quarters"},
};

TEST(MatchControlAsks, EveryRulesAskRoundTripsAndItsBodyIsJsonWithItsKeys) {
  for (const RulesCase& c : kRulesCases) {
    const auto body = mc::EncodeRulesAsk(c.ask);
    ASSERT_TRUE(body.has_value()) << c.name;
    const nlohmann::json parsed = ParseStrict(*body);
    ASSERT_FALSE(parsed.is_discarded()) << c.name << ": " << *body;
    EXPECT_EQ(parsed.size(), kRulesAskKeys) << c.name;
    EXPECT_TRUE(parsed.contains("rule")) << c.name;
    EXPECT_TRUE(parsed.contains(c.valueKey)) << c.name;
    EXPECT_LE(body->size(), kBoundBodyBytes) << c.name;

    const auto back = mc::DecodeRulesAsk(*body);
    ASSERT_TRUE(back.has_value()) << c.name << ": " << *body;
    EXPECT_EQ(*back, c.ask) << c.name;
  }
}

struct MapCase {
  const char* name;
  std::uint8_t map;
};

const MapCase kMapCases[] = {
    {"map_lowest", kLowestMap},
    {"map_highest", kHighestMap},
};

TEST(MatchControlAsks, EveryMapAskRoundTripsAndItsBodyIsJsonWithItsKey) {
  for (const MapCase& c : kMapCases) {
    const auto body = mc::EncodeMapAsk(mc::MapAsk{.map = c.map});
    ASSERT_TRUE(body.has_value()) << c.name;
    const nlohmann::json parsed = ParseStrict(*body);
    ASSERT_FALSE(parsed.is_discarded()) << c.name << ": " << *body;
    EXPECT_EQ(parsed.size(), kMapAskKeys) << c.name;
    EXPECT_TRUE(parsed.contains("map")) << c.name;

    const auto back = mc::DecodeMapAsk(*body);
    ASSERT_TRUE(back.has_value()) << c.name << ": " << *body;
    EXPECT_EQ(back->map, c.map) << c.name;
  }
}

TEST(MatchControlAsks, TheTwoTypesAreTheAdrIds) {
  EXPECT_EQ(mc::kRulesAskMessageType, kRulesAskHex);
  EXPECT_EQ(mc::kMapAskMessageType, kMapAskHex);
}

// ---- Cat's five asks (veilnet.cpp), each with the combat ask that replaces it. The meaning is what Cat's code does with the
// value it reads; the body is the JSON of this codec. A case proves the ask this codec states for that meaning round trips.

struct CatAsk {
  const char* catSymbol;  // where Cat reads it
  const char* meaning;
  bool isMap;
  mc::RulesAsk rules;
  mc::MapAsk map;
};

const CatAsk kCatAsks[] = {
    // LOADOUTS: a 'C' whose id is LOADOUT_ALL, LOADOUT_CLASSIC or LOADOUT_NEW, taken in a private match (veilnet.cpp, Tick:
    // `if (rule_ask && p.id <= LOADOUT_NEW)`).
    {"LOADOUT_NEW (veilnet.cpp, Tick, p.id <= LOADOUT_NEW)", "podium asks for the NEW loadout", false,
     {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kNew}, {}},
    {"LOADOUT_ALL (veilnet.cpp, Tick, p.id <= LOADOUT_NEW)", "podium asks for the ALL loadout", false,
     {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kAll}, {}},
    // SERIES-10 ONLY: WANT_CHASSIS (0x80, veilnet.cpp's WANT_CHASSIS), bit 0 the value; Tick reads `p.id & WANT_CHASSIS`.
    {"WANT_CHASSIS (veilnet.cpp:488, Tick)", "podium asks for SERIES-10 ONLY on", false,
     {.rule = mc::AskRule::kSeries10Only, .on = true}, {}},
    // POINT RATE: WANT_RATE (0x40, veilnet.cpp's WANT_RATE), the value in quarters in id >> 8, taken when kRateSteps holds it (Tick).
    {"WANT_RATE (veilnet.cpp:499, Tick, kRateSteps)", "podium asks for POINT RATE at 10 quarters", false,
     {.rule = mc::AskRule::kRate, .quarters = kHighestQuarters}, {}},
    // PAUSE: WANT_PAUSE (0x20, veilnet.cpp's WANT_PAUSE), bit 0 the value; Tick reads `(p.id & WANT_CHASSIS|WANT_RATE|WANT_PAUSE) == WANT_PAUSE`.
    {"WANT_PAUSE (veilnet.cpp:591, Tick)", "podium asks for PAUSE on", false,
     {.rule = mc::AskRule::kPause, .on = true}, {}},
    // MAP: WANT_MAP (0x20000000, veilnet.cpp's WANT_MAP) | map index 0..3, taken as a map ask in any privacy (Tick).
    {"WANT_MAP (veilnet.cpp:615, Tick)", "podium asks for map 3 (SURGE)", true, {}, {.map = kHighestMap}},
};

TEST(MatchControlAsks, EachOfCatsAsksIsCarriedByItsCombatAsk) {
  for (const CatAsk& c : kCatAsks) {
    if (c.isMap) {
      const auto body = mc::EncodeMapAsk(c.map);
      ASSERT_TRUE(body.has_value()) << c.catSymbol;
      const auto back = mc::DecodeMapAsk(*body);
      ASSERT_TRUE(back.has_value()) << c.catSymbol << " (" << c.meaning << "): " << *body;
      EXPECT_EQ(*back, c.map) << c.catSymbol;
    } else {
      const auto body = mc::EncodeRulesAsk(c.rules);
      ASSERT_TRUE(body.has_value()) << c.catSymbol;
      const auto back = mc::DecodeRulesAsk(*body);
      ASSERT_TRUE(back.has_value()) << c.catSymbol << " (" << c.meaning << "): " << *body;
      EXPECT_EQ(*back, c.rules) << c.catSymbol;
    }
  }
}

// ---- The wire words and keys: the JSON the encoder writes carries the ADR's words (section 5), read back from the parsed body.

struct WireCase {
  mc::RulesAsk ask;
  const char* rule;
  const char* key;
  nlohmann::json value;
};

const WireCase kWireCases[] = {
    {.ask = {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kAll}, .rule = "loadout", .key = "loadout", .value = "all"},
    {.ask = {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kClassic}, .rule = "loadout", .key = "loadout", .value = "classic"},
    {.ask = {.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kNew}, .rule = "loadout", .key = "loadout", .value = "new"},
    {.ask = {.rule = mc::AskRule::kSeries10Only, .on = true}, .rule = "series10_only", .key = "on", .value = true},
    {.ask = {.rule = mc::AskRule::kPause, .on = true}, .rule = "pause", .key = "on", .value = true},
    {.ask = {.rule = mc::AskRule::kRate, .quarters = kHighestQuarters}, .rule = "rate", .key = "quarters", .value = kHighestQuarters},
};

TEST(MatchControlAsks, TheWireWordsAndKeysAreTheAdrWords) {
  for (const WireCase& c : kWireCases) {
    const auto body = mc::EncodeRulesAsk(c.ask);
    ASSERT_TRUE(body.has_value()) << c.rule;
    const nlohmann::json parsed = ParseStrict(*body);
    ASSERT_FALSE(parsed.is_discarded()) << c.rule;
    ASSERT_TRUE(parsed.contains("rule")) << c.rule;
    EXPECT_EQ(parsed["rule"].get<std::string>(), c.rule);
    ASSERT_TRUE(parsed.contains(c.key)) << c.rule << " key " << c.key;
    EXPECT_EQ(parsed[c.key], c.value) << c.rule;
  }
}

// ---- Refusals of a rules_ask body.

struct BodyCase {
  const char* name;
  std::string body;
  mc::AskRefusal refusal;
};

const BodyCase kRulesRefusals[] = {
    {"not_json", "not json", mc::AskRefusal::kBadBody},
    {"empty_body", "", mc::AskRefusal::kBadBody},
    {"json_array", R"([1,2])", mc::AskRefusal::kBadBody},
    {"json_number", "7", mc::AskRefusal::kBadBody},
    {"trailing_garbage", R"({"rule":"pause","on":true} x)", mc::AskRefusal::kBadBody},
    {"invalid_utf8_bytes", std::string("\xff\xfe\x00\x01", kInvalidUtf8Bytes), mc::AskRefusal::kBadBody},
    {"missing_rule", R"({"quarters":3})", mc::AskRefusal::kMissingField},
    {"rule_not_a_word", R"({"rule":7,"quarters":3})", mc::AskRefusal::kWrongType},
    {"rule_unknown_word", R"({"rule":"speed","quarters":3})", mc::AskRefusal::kUnknownWord},
    {"rule_upper_case", R"({"rule":"RATE","quarters":3})", mc::AskRefusal::kUnknownWord},
    {"loadout_missing_value", R"({"rule":"loadout"})", mc::AskRefusal::kMissingField},
    {"loadout_unknown_word", R"({"rule":"loadout","loadout":"old"})", mc::AskRefusal::kUnknownWord},
    {"loadout_number_not_word", R"({"rule":"loadout","loadout":1})", mc::AskRefusal::kWrongType},
    {"series10_on_as_number", R"({"rule":"series10_only","on":1})", mc::AskRefusal::kWrongType},
    {"series10_on_as_string", R"({"rule":"series10_only","on":"true"})", mc::AskRefusal::kWrongType},
    {"series10_missing_on", R"({"rule":"series10_only"})", mc::AskRefusal::kMissingField},
    {"pause_missing_on", R"({"rule":"pause"})", mc::AskRefusal::kMissingField},
    {"pause_on_as_number", R"({"rule":"pause","on":0})", mc::AskRefusal::kWrongType},
    {"rate_missing_quarters", R"({"rule":"rate"})", mc::AskRefusal::kMissingField},
    {"rate_quarters_zero", R"({"rule":"rate","quarters":0})", mc::AskRefusal::kOutOfRange},
    {"rate_quarters_eleven", R"({"rule":"rate","quarters":11})", mc::AskRefusal::kOutOfRange},
    {"rate_quarters_negative", R"({"rule":"rate","quarters":-1})", mc::AskRefusal::kWrongType},
    {"rate_quarters_float", R"({"rule":"rate","quarters":3.0})", mc::AskRefusal::kWrongType},
    {"rate_quarters_string", R"({"rule":"rate","quarters":"3"})", mc::AskRefusal::kWrongType},
    {"rate_with_on_key", R"({"rule":"rate","quarters":3,"on":true})", mc::AskRefusal::kUnknownField},
    {"loadout_with_quarters", R"({"rule":"loadout","loadout":"all","quarters":3})", mc::AskRefusal::kUnknownField},
    {"pause_with_loadout", R"({"rule":"pause","on":true,"loadout":"all"})", mc::AskRefusal::kUnknownField},
    {"over_bound", PadTo(R"({"rule":"pause","on":true})", kOverBoundBodyBytes), mc::AskRefusal::kOversize},
};

TEST(MatchControlAsks, EveryRulesAskRefusalIsItsToken) {
  for (const BodyCase& c : kRulesRefusals) {
    const auto got = mc::DecodeRulesAsk(c.body);
    ASSERT_FALSE(got.has_value()) << c.name << " was accepted";
    EXPECT_EQ(got.error(), c.refusal) << c.name << " refused as " << mc::AskRefusalName(got.error());
  }
}

TEST(MatchControlAsks, ABodyOfExactlyTheBoundIsTakenAndOneByteMoreIsOversize) {
  const std::string atBound = PadTo(R"({"rule":"pause","on":true})", kBoundBodyBytes);
  ASSERT_EQ(atBound.size(), kBoundBodyBytes);
  const auto accepted = mc::DecodeRulesAsk(atBound);
  ASSERT_TRUE(accepted.has_value());
  EXPECT_EQ(accepted->rule, mc::AskRule::kPause);
  EXPECT_TRUE(accepted->on);

  const std::string overBound = PadTo(R"({"rule":"pause","on":true})", kOverBoundBodyBytes);
  const auto refused = mc::DecodeRulesAsk(overBound);
  ASSERT_FALSE(refused.has_value());
  EXPECT_EQ(refused.error(), mc::AskRefusal::kOversize);
}

// ---- Refusals of a map_ask body.

const BodyCase kMapRefusals[] = {
    {"not_json", "map 1", mc::AskRefusal::kBadBody},
    {"json_array", R"([1])", mc::AskRefusal::kBadBody},
    {"missing_map", R"({})", mc::AskRefusal::kMissingField},
    {"map_below_zero", R"({"map":-1})", mc::AskRefusal::kWrongType},
    {"map_above_three", R"({"map":4})", mc::AskRefusal::kOutOfRange},
    {"map_float", R"({"map":2.0})", mc::AskRefusal::kWrongType},
    {"map_fraction", R"({"map":1.5})", mc::AskRefusal::kWrongType},
    {"map_string", R"({"map":"1"})", mc::AskRefusal::kWrongType},
    {"map_boolean", R"({"map":true})", mc::AskRefusal::kWrongType},
    {"map_with_rule_key", R"({"map":1,"rule":"pause"})", mc::AskRefusal::kUnknownField},
    {"over_bound", PadTo(R"({"map":1})", kOverBoundBodyBytes), mc::AskRefusal::kOversize},
};

TEST(MatchControlAsks, EveryMapAskRefusalIsItsToken) {
  for (const BodyCase& c : kMapRefusals) {
    const auto got = mc::DecodeMapAsk(c.body);
    ASSERT_FALSE(got.has_value()) << c.name << " was accepted";
    EXPECT_EQ(got.error(), c.refusal) << c.name << " refused as " << mc::AskRefusalName(got.error());
  }
}

TEST(MatchControlAsks, TheMapBoundsAreTheOnesTheCodecRefuses) {
  EXPECT_TRUE(mc::DecodeMapAsk(R"({"map":0})").has_value());
  EXPECT_TRUE(mc::DecodeMapAsk(R"({"map":3})").has_value());
  EXPECT_FALSE(mc::DecodeMapAsk(R"({"map":4})").has_value());
}

// ---- The encoder refuses a value its decoder would refuse, so nothing that is not a valid body leaves the sender.

TEST(MatchControlAsks, EncoderRefusesAnOutOfBoundsValue) {
  const auto rateLow = mc::EncodeRulesAsk({.rule = mc::AskRule::kRate, .quarters = kQuartersBelowLowest});
  ASSERT_FALSE(rateLow.has_value());
  EXPECT_EQ(rateLow.error(), mc::AskRefusal::kOutOfRange);

  const auto rateHigh = mc::EncodeRulesAsk({.rule = mc::AskRule::kRate, .quarters = kQuartersAboveHighest});
  ASSERT_FALSE(rateHigh.has_value());
  EXPECT_EQ(rateHigh.error(), mc::AskRefusal::kOutOfRange);

  const auto map = mc::EncodeMapAsk(mc::MapAsk{.map = kMapAboveHighest});
  ASSERT_FALSE(map.has_value());
  EXPECT_EQ(map.error(), mc::AskRefusal::kOutOfRange);
}

// ---- The refusal tokens are the ADR's words.

TEST(MatchControlAsks, RefusalTokensAreTheAdrWords) {
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kOversize), "oversize");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kBadBody), "bad_body");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kMissingField), "missing_field");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kWrongType), "wrong_type");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kOutOfRange), "out_of_range");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kUnknownWord), "unknown_word");
  EXPECT_STREQ(mc::AskRefusalName(mc::AskRefusal::kUnknownField), "unknown_field");
}

TEST(MatchControlAsks, TheLargestBodiesAreTheAdrSizes) {
  std::size_t largestRules = 0;
  for (const RulesCase& c : kRulesCases) {
    const auto body = mc::EncodeRulesAsk(c.ask);
    ASSERT_TRUE(body.has_value());
    largestRules = std::max(largestRules, body->size());
  }
  EXPECT_EQ(largestRules, kLargestRulesAskBodyBytes);
  const auto classic = mc::EncodeRulesAsk({.rule = mc::AskRule::kLoadout, .loadout = mc::Loadout::kClassic});
  ASSERT_TRUE(classic.has_value());
  EXPECT_EQ(classic->size(), kLargestRulesAskBodyBytes);
  std::size_t largestMap = 0;
  for (std::uint8_t map = kLowestMap; map <= kHighestMap; ++map) {
    const auto body = mc::EncodeMapAsk({.map = map});
    ASSERT_TRUE(body.has_value());
    largestMap = std::max(largestMap, body->size());
  }
  EXPECT_EQ(largestMap, kLargestMapAskBodyBytes);
}

// The three headers that meet in the PC edge (this one, the announce header, and the runtime's match_control_rules.h) compile
// in one translation unit, and name the same loadouts and map count. A second definition of any shared name fails this unit.
TEST(MatchControlAsks, TheThreeMatchControlHeadersCompileTogetherAndAgree) {
  static_assert(mc::kAskMapCount == nevr_combat::match_control::kMapCount);
  static_assert(static_cast<std::uint8_t>(mc::Loadout::kAll) == nevr_combat::match_control::kLoadoutAll);
  static_assert(static_cast<std::uint8_t>(mc::Loadout::kClassic) == nevr_combat::match_control::kLoadoutClassic);
  static_assert(static_cast<std::uint8_t>(mc::Loadout::kNew) == nevr_combat::match_control::kLoadoutNew);
  SUCCEED();
}

}  // namespace
