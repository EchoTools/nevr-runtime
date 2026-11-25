// Tests for match_control/match_control_announce_rules.h: the `rules` (message 11) and `map_switch` (message 12) bodies of
// docs/adr/0050-combat-message-schema.md sections 2 to 5. Every encoder output is parsed with nlohmann::json here; every refusal
// token has a case; the packed rules word is held to the runtime's packing in src/combat/legacy_wire/rules_word_rules.h, which
// this test may include and the codec may not (it is header-only and platform-free). The figures the codec is held to are the
// ADR's own, written here as literals and compared, never computed through the codec.
#include "combat/match_control/match_control_announce_rules.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "combat/combat_messages.h"
#include "combat/legacy_wire/rules_word_rules.h"

namespace nm = nevr_combat::match_control;
namespace nr = nevr_combat::match_control;  // the runtime's packing lives in the same namespace; nr names it for reading
namespace nc = nevr_combat;

namespace {

// ADR 0050, the figures the codec is held to.
constexpr std::uint64_t kRulesTypeHex = 0x287dd9a47a36b827ULL;     // section 4, message 11
constexpr std::uint64_t kMapSwitchTypeHex = 0x17b66ee6ea9eab66ULL;  // section 4, message 12
constexpr std::size_t kAdrBodyLimit = 1007;                          // section 1, the typed body limit
constexpr std::size_t kAdrRulesLargestBody = 207;                    // section 4, the `rules` row
constexpr std::size_t kAdrMapSwitchLargestBody = 9;                  // section 4, the `map_switch` row
constexpr std::uint32_t kAdrRateMin = 1;                             // section 5, point_rate and payload_speed
constexpr std::uint32_t kAdrRateMax = 10;
constexpr std::uint32_t kAdrMapIndexMax = 3;                         // section 5, map
constexpr std::size_t kRulesFieldCount = 9;                          // section 5, the nine keys of `rules`

// The enumerations the exhaustive cases walk, counted from the codec's own types.
constexpr std::uint32_t kLoadoutCount = 3;   // all, classic, new
constexpr std::uint32_t kPauseCount = 3;     // off, on, resuming
constexpr std::uint32_t kFlagCount = 16;     // series10_only, payload_map, driving_to_checkpoint, pause_queued
constexpr std::uint32_t kSampleRates[] = {1, 4, 10};  // the floor, the default, the ceiling of quarters
constexpr std::size_t kSampleRateCount = sizeof(kSampleRates) / sizeof(kSampleRates[0]);
constexpr std::size_t kNestDepth = 300;

// The codec's constants are the ADR's: compared with the literal figures above, and the shared ones with the runtime's.
static_assert(nm::kMaxBodyBytes == kAdrBodyLimit);
static_assert(nm::kRateMin == kAdrRateMin);
static_assert(nm::kRateMax == kAdrRateMax);
static_assert(nm::kMapIndexMax == kAdrMapIndexMax);
static_assert(nm::kRulesMessageType == kRulesTypeHex);
static_assert(nm::kMapSwitchMessageType == kMapSwitchTypeHex);
static_assert(nm::kRulesMessageType == nc::kRulesType);
static_assert(nm::kMapSwitchMessageType == nc::kMapSwitchType);
static_assert(nm::kMapIndexMax + 1 == static_cast<std::uint32_t>(nr::kMapCount));
static_assert(nm::kRoundSecondsMax == nr::kMaxRoundSeconds);

// A body the decoder accepts: every field at its floor. Each refusal case changes it by one edit.
const std::string kBaseRules =
    R"({"driving_to_checkpoint":false,"loadout":"all","pause":"off","pause_queued":false,"payload_map":false,"payload_speed":1,)"
    R"("point_rate":1,"round_total_s":0.0,"series10_only":false})";

std::string Replace(std::string text, std::string_view from, std::string_view to) {
  const std::size_t at = text.find(from);
  if (at == std::string::npos) {
    ADD_FAILURE() << "test setup: `" << from << "` is not in the base body";
    return text;
  }
  text.replace(at, from.size(), to);
  return text;
}

// The subnormal float whose shortest text is 22 characters: 8 * 2^-149 (ADR section 4). The exponent is named here, not inline.
constexpr int kWorstRoundExponent = -146;
constexpr std::uint32_t kRepresentativeRate = 4;
constexpr std::uint32_t kRepresentativeSpeed = 2;
constexpr float kRepresentativeSeconds = 1020.5f;
constexpr float kWholeSeconds = 600.0f;

float WorstRoundSeconds() { return std::ldexp(1.0f, kWorstRoundExponent); }

nm::RulesMessage Floor() { return nm::RulesMessage{}; }

nm::RulesMessage Ceiling() {
  nm::RulesMessage m;
  m.loadout = nm::Loadout::kNew;
  m.series10Only = true;
  m.pause = nm::PauseState::kResuming;
  m.payloadMap = true;
  m.drivingToCheckpoint = true;
  m.pauseQueued = true;
  m.pointRate = kAdrRateMax;
  m.payloadSpeed = kAdrRateMax;
  m.roundTotalS = nm::kRoundSecondsMax;
  return m;
}

// The body the ADR's section 4 measures as the largest: each word at its longest, flags false, rates at 10 and the round time
// at the float whose shortest text is 22 characters.
nm::RulesMessage Worst(float roundSeconds) {
  nm::RulesMessage m;
  m.loadout = nm::Loadout::kClassic;
  m.pause = nm::PauseState::kResuming;
  m.pointRate = kAdrRateMax;
  m.payloadSpeed = kAdrRateMax;
  m.roundTotalS = roundSeconds;
  return m;
}

bool SameFields(const nm::RulesMessage& a, const nm::RulesMessage& b) {
  return a.loadout == b.loadout && a.series10Only == b.series10Only && a.pause == b.pause && a.payloadMap == b.payloadMap &&
         a.drivingToCheckpoint == b.drivingToCheckpoint && a.pauseQueued == b.pauseQueued && a.pointRate == b.pointRate &&
         a.payloadSpeed == b.payloadSpeed && a.roundTotalS == b.roundTotalS;
}

// The runtime's view of the same fields, for the packing comparison.
nr::RulesWord ToRuntime(const nm::RulesMessage& m) {
  nr::RulesWord r;
  r.loadout = static_cast<std::uint8_t>(m.loadout);
  r.chassis = m.series10Only;
  r.paused = static_cast<nc::rules::Pause>(m.pause);
  r.payloadMap = m.payloadMap;
  r.skipping = m.drivingToCheckpoint;
  r.pauseQueued = m.pauseQueued;
  r.pointRate = static_cast<std::uint8_t>(m.pointRate);
  r.payloadSpeed = static_cast<std::uint8_t>(m.payloadSpeed);
  r.checkpoint = 0;
  return r;
}

nm::RulesMessage FromCombination(std::uint32_t loadout, std::uint32_t pause, std::uint32_t flags, std::size_t rate,
                                 std::size_t speed) {
  nm::RulesMessage m;
  m.loadout = static_cast<nm::Loadout>(loadout);
  m.pause = static_cast<nm::PauseState>(pause);
  m.series10Only = (flags & 1u) != 0;
  m.payloadMap = (flags & 2u) != 0;
  m.drivingToCheckpoint = (flags & 4u) != 0;
  m.pauseQueued = (flags & 8u) != 0;
  m.pointRate = kSampleRates[rate];
  m.payloadSpeed = kSampleRates[speed];
  return m;
}

struct RefusalCase {
  const char* name;
  std::string body;
  nm::Refusal expected;
};

std::vector<RefusalCase> RulesRefusalCases() {
  std::string big = kBaseRules;
  big.append(kAdrBodyLimit + 1 - big.size(), ' ');
  return {
      {"empty body", "", nm::Refusal::kEmpty},
      {"oversize by one byte", big, nm::Refusal::kOversize},
      {"not JSON", "rules", nm::Refusal::kBadBody},
      {"unterminated object", "{", nm::Refusal::kBadBody},
      {"a JSON array", "[1]", nm::Refusal::kBadBody},
      {"a JSON number", "5", nm::Refusal::kBadBody},
      {"deeply nested array", std::string(kNestDepth, '[') + std::string(kNestDepth, ']'), nm::Refusal::kBadBody},
      {"missing loadout", Replace(kBaseRules, "\"loadout\":\"all\",", ""), nm::Refusal::kMissingField},
      {"missing round_total_s", Replace(kBaseRules, ",\"round_total_s\":0.0", ""), nm::Refusal::kMissingField},
      {"unknown key", Replace(kBaseRules, "}", ",\"checkpoint\":0}"), nm::Refusal::kUnknownField},
      {"loadout as a number", Replace(kBaseRules, "\"loadout\":\"all\"", "\"loadout\":3"), nm::Refusal::kWrongType},
      {"loadout in capitals", Replace(kBaseRules, "\"all\"", "\"ALL\""), nm::Refusal::kUnknownWord},
      {"pause as a number", Replace(kBaseRules, "\"pause\":\"off\"", "\"pause\":3"), nm::Refusal::kWrongType},
      {"pause as an unknown word", Replace(kBaseRules, "\"pause\":\"off\"", "\"pause\":\"checkpoint\""), nm::Refusal::kUnknownWord},
      {"series10_only as a number", Replace(kBaseRules, "\"series10_only\":false", "\"series10_only\":0"), nm::Refusal::kWrongType},
      {"payload_map as a string", Replace(kBaseRules, "\"payload_map\":false", "\"payload_map\":\"false\""), nm::Refusal::kWrongType},
      {"point_rate as a string", Replace(kBaseRules, "\"point_rate\":1", "\"point_rate\":\"1\""), nm::Refusal::kWrongType},
      {"point_rate as a float", Replace(kBaseRules, "\"point_rate\":1", "\"point_rate\":1.0"), nm::Refusal::kWrongType},
      {"payload_speed as a float", Replace(kBaseRules, "\"payload_speed\":1", "\"payload_speed\":2.5"), nm::Refusal::kWrongType},
      {"round_total_s as a string", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":\"0\""), nm::Refusal::kWrongType},
      {"round_total_s as null", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":null"), nm::Refusal::kWrongType},
      {"point_rate of zero", Replace(kBaseRules, "\"point_rate\":1", "\"point_rate\":0"), nm::Refusal::kOutOfRange},
      {"point_rate of eleven", Replace(kBaseRules, "\"point_rate\":1", "\"point_rate\":11"), nm::Refusal::kOutOfRange},
      {"point_rate negative", Replace(kBaseRules, "\"point_rate\":1", "\"point_rate\":-4"), nm::Refusal::kOutOfRange},
      {"payload_speed of zero", Replace(kBaseRules, "\"payload_speed\":1", "\"payload_speed\":0"), nm::Refusal::kOutOfRange},
      {"payload_speed of eleven", Replace(kBaseRules, "\"payload_speed\":1", "\"payload_speed\":11"), nm::Refusal::kOutOfRange},
      {"round_total_s negative", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":-1.0"), nm::Refusal::kOutOfRange},
      {"round_total_s over the maximum", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":1000000.5"),
       nm::Refusal::kOutOfRange},
      {"round_total_s not a float", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":0.1"), nm::Refusal::kOutOfRange},
      // nlohmann's parser has no value for 1e400 and discards the body, so the token is bad_body, not out_of_range.
      {"round_total_s overflowing a double", Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":1e400"),
       nm::Refusal::kBadBody},
  };
}

struct MapRefusalCase {
  const char* name;
  std::string body;
  nm::Refusal expected;
};

std::vector<MapRefusalCase> MapRefusalCases() {
  const std::string base = R"({"map":0})";
  std::string big = base;
  big.append(kAdrBodyLimit + 1 - big.size(), ' ');
  return {
      {"empty body", "", nm::Refusal::kEmpty},
      {"oversize by one byte", big, nm::Refusal::kOversize},
      {"not JSON", "map", nm::Refusal::kBadBody},
      {"a JSON array", "[0]", nm::Refusal::kBadBody},
      {"missing map", "{}", nm::Refusal::kMissingField},
      {"unknown key", R"({"map":0,"mpl":1})", nm::Refusal::kUnknownField},
      {"map as a float", R"({"map":1.0})", nm::Refusal::kWrongType},
      {"map as a string", R"({"map":"1"})", nm::Refusal::kWrongType},
      {"map as a boolean", R"({"map":true})", nm::Refusal::kWrongType},
      {"map one past the last", R"({"map":4})", nm::Refusal::kOutOfRange},
      {"map negative", R"({"map":-1})", nm::Refusal::kOutOfRange},
  };
}

// Round trip every field and every named value of the two enumerations, and parse the encoder's output with nlohmann.
TEST(MatchControlAnnounce, RulesFloorRoundTrip) {
  const std::string body = nm::EncodeRules(Floor());
  ASSERT_FALSE(body.empty());
  EXPECT_FALSE(nlohmann::json::parse(body, nullptr, false).is_discarded());
  const auto decoded = nm::DecodeRules(body);
  ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
  EXPECT_TRUE(SameFields(decoded.value, Floor()));
}

TEST(MatchControlAnnounce, RulesCeilingRoundTrip) {
  const std::string body = nm::EncodeRules(Ceiling());
  ASSERT_FALSE(body.empty());
  EXPECT_FALSE(nlohmann::json::parse(body, nullptr, false).is_discarded());
  const auto decoded = nm::DecodeRules(body);
  ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
  EXPECT_TRUE(SameFields(decoded.value, Ceiling()));
}

TEST(MatchControlAnnounce, RulesRepresentativeRoundTrip) {
  nm::RulesMessage m;
  m.loadout = nm::Loadout::kClassic;
  m.pause = nm::PauseState::kOn;
  m.drivingToCheckpoint = true;
  m.pointRate = kRepresentativeRate;
  m.payloadSpeed = kRepresentativeSpeed;
  m.roundTotalS = kRepresentativeSeconds;
  const std::string body = nm::EncodeRules(m);
  ASSERT_FALSE(body.empty());
  const auto decoded = nm::DecodeRules(body);
  ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
  EXPECT_TRUE(SameFields(decoded.value, m));
}

// Every combination of the eight fields the codec carries, over the sample rates: the encoder's output parses, decodes back to
// the same fields, and packs to the word the runtime packs and reads back the same way.
TEST(MatchControlAnnounce, EveryCombinationRoundTripsAndPacksLikeTheRuntime) {
  for (std::uint32_t loadout = 0; loadout < kLoadoutCount; ++loadout) {
    for (std::uint32_t pause = 0; pause < kPauseCount; ++pause) {
      for (std::uint32_t flags = 0; flags < kFlagCount; ++flags) {
        for (std::size_t rate = 0; rate < kSampleRateCount; ++rate) {
          for (std::size_t speed = 0; speed < kSampleRateCount; ++speed) {
            const nm::RulesMessage m = FromCombination(loadout, pause, flags, rate, speed);
            SCOPED_TRACE(nm::EncodeRules(m));
            const std::string body = nm::EncodeRules(m);
            ASSERT_FALSE(body.empty());
            const auto decoded = nm::DecodeRules(body);
            ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
            EXPECT_TRUE(SameFields(decoded.value, m));

            const std::uint32_t word = nm::PackRulesWord(m);
            EXPECT_EQ(word, nr::Pack(ToRuntime(m)));
            EXPECT_EQ(word & (nm::kWordCheckpointMask << nm::kWordCheckpointShift), 0u);
            const nr::RulesWord back = nr::Decode(word);
            EXPECT_EQ(back.loadout, static_cast<std::uint8_t>(m.loadout));
            EXPECT_EQ(back.chassis, m.series10Only);
            EXPECT_EQ(static_cast<int>(back.paused), static_cast<int>(m.pause));
            EXPECT_EQ(back.payloadMap, m.payloadMap);
            EXPECT_EQ(back.skipping, m.drivingToCheckpoint);
            EXPECT_EQ(back.pauseQueued, m.pauseQueued);
            EXPECT_EQ(back.pointRate, m.pointRate);
            EXPECT_EQ(back.payloadSpeed, m.payloadSpeed);

            const auto unpacked = nm::UnpackRulesWord(word);
            ASSERT_TRUE(unpacked.Ok()) << nm::RefusalName(unpacked.refusal);
            EXPECT_TRUE(SameFields(unpacked.value, m));
          }
        }
      }
    }
  }
}

// The round time is the float the sender held: its bits survive the text, including a subnormal float.
TEST(MatchControlAnnounce, RoundTotalKeepsTheFloatItHeld) {
  const float samples[] = {0.0f, 1.0f, 0.0625f, 1234.5f, 999999.9375f, std::numeric_limits<float>::denorm_min(),
                           WorstRoundSeconds()};
  for (float s : samples) {
    nm::RulesMessage m = Floor();
    m.roundTotalS = s;
    const std::string body = nm::EncodeRules(m);
    ASSERT_FALSE(body.empty());
    const auto decoded = nm::DecodeRules(body);
    ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
    EXPECT_EQ(decoded.value.roundTotalS, s) << body;
  }
}

// The ADR's worst case: 207 bytes, under the 1007 limit, and the text is the one nlohmann writes for the value the ADR quotes.
TEST(MatchControlAnnounce, WorstCaseRulesBodyIsTheAdrSize) {
  const float worst = WorstRoundSeconds();  // 8 * 2^-149, the subnormal whose shortest text is 22 characters
  const std::string body = nm::EncodeRules(Worst(worst));
  ASSERT_FALSE(body.empty());
  EXPECT_EQ(body.size(), kAdrRulesLargestBody);
  EXPECT_LE(body.size(), kAdrBodyLimit);
  const auto decoded = nm::DecodeRules(body);
  ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
  EXPECT_EQ(decoded.value.roundTotalS, worst);
}

// The encoder's keys are the nine of section 5, and no tenth one.
TEST(MatchControlAnnounce, RulesBodyCarriesTheNineFieldsOfTheAdr) {
  const auto parsed = nlohmann::json::parse(nm::EncodeRules(Ceiling()), nullptr, false);
  ASSERT_TRUE(parsed.is_object());
  EXPECT_EQ(parsed.size(), kRulesFieldCount);
  for (const char* key : {"loadout", "series10_only", "pause", "payload_map", "driving_to_checkpoint", "pause_queued",
                          "point_rate", "payload_speed", "round_total_s"}) {
    EXPECT_TRUE(parsed.contains(key)) << key;
  }
}

TEST(MatchControlAnnounce, RulesRefusalsAreTheirTokens) {
  for (const RefusalCase& c : RulesRefusalCases()) {
    SCOPED_TRACE(c.name);
    const auto got = nm::DecodeRules(c.body);
    EXPECT_FALSE(got.Ok());
    EXPECT_STREQ(nm::RefusalName(got.refusal), nm::RefusalName(c.expected));
  }
}

// The bound is exact: a body of the limit's size is read; one byte more is refused before it is parsed.
TEST(MatchControlAnnounce, BodyAtTheLimitIsReadAndOneByteOverIsRefused) {
  std::string atLimit = kBaseRules;
  atLimit.append(kAdrBodyLimit - atLimit.size(), ' ');
  ASSERT_EQ(atLimit.size(), kAdrBodyLimit);
  EXPECT_TRUE(nm::DecodeRules(atLimit).Ok());
  atLimit.push_back(' ');
  EXPECT_EQ(nm::DecodeRules(atLimit).refusal, nm::Refusal::kOversize);
}

// A whole-number round time is a JSON number the rules accept (the one number that may have a fraction, not one that must).
TEST(MatchControlAnnounce, RoundTotalAcceptsAWholeNumber) {
  const auto decoded = nm::DecodeRules(Replace(kBaseRules, "\"round_total_s\":0.0", "\"round_total_s\":600"));
  ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
  EXPECT_EQ(decoded.value.roundTotalS, kWholeSeconds);
}

// Text the parser cannot take is refused, never thrown: a truncated body, a lone quote, invalid UTF-8, a NUL.
TEST(MatchControlAnnounce, GarbageIsRefusedNotThrown) {
  const std::string bodies[] = {std::string("{\"loadout\":\"all\""), std::string("\""), std::string("\xff\xfe\xfd"),
                                std::string("{\"map\":0}\0", 10)};
  for (const std::string& body : bodies) {
    EXPECT_NO_THROW(static_cast<void>(nm::DecodeRules(body)));
    EXPECT_NO_THROW(static_cast<void>(nm::DecodeMapSwitch(body)));
    EXPECT_FALSE(nm::DecodeRules(body).Ok());
  }
}

// The encoder refuses a message the decoder would refuse, and returns no body.
TEST(MatchControlAnnounce, EncoderRefusesWhatTheDecoderWouldRefuse) {
  nm::RulesMessage m = Floor();
  m.pointRate = 0;
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.payloadSpeed = kAdrRateMax + 1;
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.roundTotalS = -1.0f;
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.roundTotalS = nm::kRoundSecondsMax + 1.0f;
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.roundTotalS = std::numeric_limits<float>::quiet_NaN();
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.loadout = static_cast<nm::Loadout>(kLoadoutCount);
  EXPECT_TRUE(nm::EncodeRules(m).empty());
  m = Floor();
  m.pause = static_cast<nm::PauseState>(kPauseCount);
  EXPECT_TRUE(nm::EncodeRules(m).empty());
}

// The worst case over the enumerations is one body size: no field makes a longer text than the ADR's.
TEST(MatchControlAnnounce, NoCombinationOfTheEnumerationsIsLongerThanTheWorstCase) {
  std::size_t longest = 0;
  for (std::uint32_t loadout = 0; loadout < kLoadoutCount; ++loadout) {
    for (std::uint32_t pause = 0; pause < kPauseCount; ++pause) {
      for (std::uint32_t flags = 0; flags < kFlagCount; ++flags) {
        nm::RulesMessage m = FromCombination(loadout, pause, flags, kSampleRateCount - 1, kSampleRateCount - 1);
        m.roundTotalS = WorstRoundSeconds();
        const std::string body = nm::EncodeRules(m);
        ASSERT_FALSE(body.empty());
        if (body.size() > longest) longest = body.size();
      }
    }
  }
  EXPECT_EQ(longest, kAdrRulesLargestBody);
}

TEST(MatchControlAnnounce, MapSwitchRoundTripsItsIndices) {
  for (std::uint32_t map = 0; map <= kAdrMapIndexMax; ++map) {
    nm::MapSwitchMessage m;
    m.map = map;
    const std::string body = nm::EncodeMapSwitch(m);
    ASSERT_FALSE(body.empty());
    EXPECT_FALSE(nlohmann::json::parse(body, nullptr, false).is_discarded());
    const auto decoded = nm::DecodeMapSwitch(body);
    ASSERT_TRUE(decoded.Ok()) << nm::RefusalName(decoded.refusal);
    EXPECT_EQ(decoded.value.map, map);
  }
  nm::MapSwitchMessage zero;
  EXPECT_EQ(nm::EncodeMapSwitch(zero), R"({"map":0})");
  nm::MapSwitchMessage last;
  last.map = kAdrMapIndexMax;
  EXPECT_EQ(nm::EncodeMapSwitch(last), R"({"map":3})");
  EXPECT_EQ(nm::EncodeMapSwitch(last).size(), kAdrMapSwitchLargestBody);
}

TEST(MatchControlAnnounce, MapSwitchRefusalsAreTheirTokens) {
  for (const MapRefusalCase& c : MapRefusalCases()) {
    SCOPED_TRACE(c.name);
    const auto got = nm::DecodeMapSwitch(c.body);
    EXPECT_FALSE(got.Ok());
    EXPECT_STREQ(nm::RefusalName(got.refusal), nm::RefusalName(c.expected));
  }
}

TEST(MatchControlAnnounce, MapSwitchEncoderRefusesAnIndexPastTheLast) {
  nm::MapSwitchMessage m;
  m.map = kAdrMapIndexMax + 1;
  EXPECT_TRUE(nm::EncodeMapSwitch(m).empty());
}

// One token per name the ADR's list gives.
TEST(MatchControlAnnounce, RefusalTokensAreTheAdrWords) {
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kEmpty), "empty");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kOversize), "oversize");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kBadBody), "bad_body");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kMissingField), "missing_field");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kWrongType), "wrong_type");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kOutOfRange), "out_of_range");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kUnknownWord), "unknown_word");
  EXPECT_STREQ(nm::RefusalName(nm::Refusal::kUnknownField), "unknown_field");
}

// The packed word is the runtime's word for every valid message; a word no server sends is refused, not read as a default.
TEST(MatchControlAnnounce, UnpackRefusesWhatNoServerSends) {
  constexpr std::uint32_t kLoadoutThree = 3;
  constexpr std::uint32_t kPauseThree = 3u << nm::kWordPauseShift;
  constexpr std::uint32_t kCheckpointUsed = 1u << nm::kWordCheckpointShift;
  constexpr std::uint32_t kRateZero = 0;
  constexpr std::uint32_t kSpeedZero = 0;
  constexpr std::uint32_t kRateEleven = 11u << nm::kWordRateShift;
  constexpr std::uint32_t kSpeedOne = 1u << nm::kWordSpeedShift;
  constexpr std::uint32_t kRateOne = 1u << nm::kWordRateShift;
  EXPECT_EQ(nm::UnpackRulesWord(kLoadoutThree | kRateOne | kSpeedOne).refusal, nm::Refusal::kOutOfRange);
  EXPECT_EQ(nm::UnpackRulesWord(kPauseThree | kRateOne | kSpeedOne).refusal, nm::Refusal::kOutOfRange);
  EXPECT_EQ(nm::UnpackRulesWord(kCheckpointUsed | kRateOne | kSpeedOne).refusal, nm::Refusal::kOutOfRange);
  EXPECT_EQ(nm::UnpackRulesWord(kRateZero | kSpeedOne).refusal, nm::Refusal::kOutOfRange);
  EXPECT_EQ(nm::UnpackRulesWord(kRateOne | kSpeedZero).refusal, nm::Refusal::kOutOfRange);
  EXPECT_EQ(nm::UnpackRulesWord(kRateEleven | kSpeedOne).refusal, nm::Refusal::kOutOfRange);
  EXPECT_TRUE(nm::UnpackRulesWord(kRateOne | kSpeedOne).Ok());
}

// Nothing the codec packs sets the checkpoint bits (24 and 25 of the runtime's word), and the packing of the defaults matches.
TEST(MatchControlAnnounce, PackedDefaultsMatchTheRuntime) {
  const nm::RulesMessage floor = Floor();
  EXPECT_EQ(nm::PackRulesWord(floor), nr::Pack(ToRuntime(floor)));
  EXPECT_EQ(nm::PackRulesWord(Ceiling()) & (nm::kWordCheckpointMask << nm::kWordCheckpointShift), 0u);
  EXPECT_EQ(nr::Pack(ToRuntime(Ceiling())) & (nr::kCheckpointMask << nr::kCheckpointShift), 0u);
}

// The decoder names no field of a later message than the ADR's: a second, separate, dispatch-free check that the two ids the codec
// is keyed by are the ADR's own literals (the id test is combat_messages_test.cpp's; this one holds the codec's constants).
TEST(MatchControlAnnounce, TheCodecsIdsAreTheAdrLiterals) {
  EXPECT_EQ(nm::kRulesMessageType, kRulesTypeHex);
  EXPECT_EQ(nm::kMapSwitchMessageType, kMapSwitchTypeHex);
}

}  // namespace
