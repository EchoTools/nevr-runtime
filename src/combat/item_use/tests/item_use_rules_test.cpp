// Tests for combat/item_use/item_use_rules.h (docs/adr/0050-combat-message-schema.md sections 2 to 5).
//
// The request and each of the four outcomes round-trip (encode, parse as JSON, decode), the largest bodies are the ADR's sizes,
// and every refusal token has its own case: empty, oversize (one past 1007), bad JSON, missing field, wrong type (a negative
// integer included), out of range, unknown word, unknown field, and the encoder's refusals.
#include "combat/item_use/item_use_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "nevr/broadcast.h"

namespace iu = nevr_combat::item_use;
using iu::Item;
using iu::Refusal;

namespace {

// ADR 0050 section 4, "Largest body (bytes)": item_use 37, veil, point, teleport and overcharge 17.
constexpr std::size_t kAdrRequestBodyBytes = 37;
constexpr std::size_t kAdrOutcomeBodyBytes = 17;

// ADR 0050 section 4, the CSymbol64 column, as the ADR records it (not recomputed through the hash).
constexpr std::uint64_t kAdrItemUseType = 0x901a325648d9e307ULL;
constexpr std::uint64_t kAdrVeilType = 0xc20415287cb531f8ULL;
constexpr std::uint64_t kAdrPointType = 0x287dd9a66033b320ULL;
constexpr std::uint64_t kAdrTeleportType = 0x8d0b3b5e67c3e216ULL;
constexpr std::uint64_t kAdrOverchargeType = 0x4dc76acdb0cd3281ULL;
// Message types that are none of the item-use outcomes: the request's own, a neighbour (drone_killed, medigun_beam) and zero.
constexpr std::uint64_t kAdrDroneKilledType = 0x183e8372dfe2e8beULL;
constexpr std::uint64_t kAdrMedigunBeamType = 0xb18c5cafeb0d9eb9ULL;
constexpr std::uint64_t kNoType = 0;

constexpr std::uint32_t kSomeId = 123456;
constexpr std::uint32_t kIdZero = 0;  // below kMinRequestId: the encoder refuses it
constexpr std::uint64_t kDecoderIdPastMax = 4294967296ULL;
constexpr std::uint64_t kDecoderIdMaxU64 = 18446744073709551615ULL;
constexpr std::uint32_t kBitsInId = 32;
// The ADR's bounds as literals, so the header's constants are checked against the record and not against themselves.
constexpr std::size_t kAdrMaxBodyBytes = 1007;  // ADR 0050 section 2
constexpr std::size_t kAdrPastBoundBytes = kAdrMaxBodyBytes + 1;
constexpr std::uint32_t kAdrMinRequestId = 1;  // ADR 0050 section 5
constexpr std::uint32_t kAdrMaxRequestId = 4294967295U;  // ADR 0050 section 5
constexpr std::size_t kAdrItemCount = 4;  // the four carried types, VPTO
// The request type and the four outcome types (TheFiveTypesAreDistinct).
constexpr std::size_t kMessageTypeCount = kAdrItemCount + 1;
// The ids written in the literal bodies below: kGoodRequest and the outcome padding body carry 5, the spaced request 9 and the good
// outcome 42.
constexpr std::uint32_t kGoodRequestId = 5;
constexpr std::uint32_t kSpacedRequestId = 9;
constexpr std::uint32_t kGoodOutcomeId = 42;
// A value that is none of the refusal tokens.
constexpr int kNoSuchRefusal = 99;

// The bodies the refusal cases send. A helper makes the request body for a value the cases vary.
constexpr const char* kGoodRequest = R"({"id":5,"item":"veil"})";

// The padded bodies: a valid request with trailing JSON whitespace up to a total size.
constexpr std::size_t kJustOverBound = iu::kMaxBodyBytes + 1;
constexpr std::size_t kHugeBody = 100000;

static_assert(iu::kMaxBodyBytes == nevr::kBroadcastMaxBody, "the body bound is the SDK's broadcast bound");
static_assert(iu::kMaxBodyBytes == kAdrMaxBodyBytes, "ADR 0050 section 2: the largest body is 1007 bytes");
static_assert(iu::kMinRequestId == kAdrMinRequestId, "ADR 0050 section 5: the id starts at 1");
static_assert(iu::kMaxRequestId == kAdrMaxRequestId, "ADR 0050 section 5: the id ends at 4294967295");
static_assert(iu::kItems.size() == kAdrItemCount, "the four carried types, VPTO");

nlohmann::json ParseJson(const std::string& body) { return nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false); }

// Compares refusal tokens by name, so a failing case prints the token that came back.
void ExpectRefusal(Refusal got, Refusal want) {
  EXPECT_EQ(std::string(iu::RefusalName(got)), std::string(iu::RefusalName(want)));
}

std::string PadTo(const std::string& body, std::size_t size) {
  std::string out = body;
  out.resize(size, ' ');
  return out;
}

const char* ExpectedWord(Item item) {
  switch (item) {
    case Item::kVeil: return "veil";
    case Item::kPoint: return "point";
    case Item::kTeleport: return "teleport";
    case Item::kOvercharge: return "overcharge";
  }
  return "";
}

std::uint64_t ExpectedOutcomeType(Item item) {
  switch (item) {
    case Item::kVeil: return kAdrVeilType;
    case Item::kPoint: return kAdrPointType;
    case Item::kTeleport: return kAdrTeleportType;
    case Item::kOvercharge: return kAdrOverchargeType;
  }
  return kNoType;
}

}  // namespace

// ---- the ids and the words

TEST(ItemUseRulesIds, TheRequestAndEachOutcomeTypeIsTheAdrsLiteral) {
  EXPECT_EQ(iu::kItemUseMessageType, kAdrItemUseType);
  EXPECT_EQ(iu::OutcomeType(Item::kVeil), kAdrVeilType);
  EXPECT_EQ(iu::OutcomeType(Item::kPoint), kAdrPointType);
  EXPECT_EQ(iu::OutcomeType(Item::kTeleport), kAdrTeleportType);
  EXPECT_EQ(iu::OutcomeType(Item::kOvercharge), kAdrOverchargeType);
}

TEST(ItemUseRulesIds, TheFiveTypesAreDistinct) {
  const std::array<std::uint64_t, kMessageTypeCount> types{{iu::kItemUseMessageType, iu::OutcomeType(Item::kVeil),
                                                            iu::OutcomeType(Item::kPoint), iu::OutcomeType(Item::kTeleport),
                                                            iu::OutcomeType(Item::kOvercharge)}};
  for (std::size_t a = 0; a < types.size(); ++a) {
    for (std::size_t b = a + 1; b < types.size(); ++b) {
      SCOPED_TRACE(a);
      EXPECT_NE(types[a], types[b]) << b;
    }
  }
}

TEST(ItemUseRulesIds, AValueThatIsNoItemHasNoTypeAndNoWord) {
  const Item none = static_cast<Item>(iu::kItems.size());
  EXPECT_EQ(iu::OutcomeType(none), kNoType);
  EXPECT_EQ(iu::ItemWord(none), nullptr);
}

TEST(ItemUseRulesIds, EachItemHasItsWord) {
  for (const Item item : iu::kItems) {
    SCOPED_TRACE(ExpectedWord(item));
    ASSERT_NE(iu::ItemWord(item), nullptr);
    EXPECT_EQ(std::string(iu::ItemWord(item)), std::string(ExpectedWord(item)));
  }
}

TEST(ItemUseRulesIds, EachOutcomeTypeNamesItsItemAndNoOtherTypeNamesOne) {
  for (const Item item : iu::kItems) {
    SCOPED_TRACE(ExpectedWord(item));
    const auto found = iu::ItemOfOutcomeType(ExpectedOutcomeType(item));
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(*found, item);
  }
  for (const std::uint64_t type : {iu::kItemUseMessageType, kAdrDroneKilledType, kAdrMedigunBeamType, kNoType}) {
    SCOPED_TRACE(type);
    EXPECT_FALSE(iu::ItemOfOutcomeType(type).has_value());
  }
}

TEST(ItemUseRulesIds, TheRefusalNamesAreTheAdrsTokens) {
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kNone)), "none");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kEmpty)), "empty");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kOversize)), "oversize");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kBadBody)), "bad_body");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kMissingField)), "missing_field");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kWrongType)), "wrong_type");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kOutOfRange)), "out_of_range");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kUnknownWord)), "unknown_word");
  EXPECT_EQ(std::string(iu::RefusalName(Refusal::kUnknownField)), "unknown_field");
  EXPECT_EQ(std::string(iu::RefusalName(static_cast<Refusal>(kNoSuchRefusal))), "unknown");
}

// ---- the request: round trips

TEST(ItemUseRulesRequest, EachItemRoundTripsAtEveryBoundOfItsId) {
  for (const Item item : iu::kItems) {
    for (const std::uint32_t id : {iu::kMinRequestId, kSomeId, iu::kMaxRequestId}) {
      SCOPED_TRACE(ExpectedWord(item));
      SCOPED_TRACE(id);
      const std::string body = iu::EncodeItemUse({item, id});
      ASSERT_FALSE(body.empty());
      const nlohmann::json parsed = ParseJson(body);
      ASSERT_TRUE(parsed.is_object()) << body;
      EXPECT_EQ(parsed.at("item").get<std::string>(), std::string(ExpectedWord(item)));
      EXPECT_EQ(parsed.at("id").get<std::uint32_t>(), id);
      EXPECT_EQ(parsed.size(), iu::kUseKeys.size());
      const auto back = iu::DecodeItemUse(body);
      ExpectRefusal(back.refusal, Refusal::kNone);
      EXPECT_EQ(back.value.item, item);
      EXPECT_EQ(back.value.id, id);
    }
  }
}

TEST(ItemUseRulesRequest, EveryBitOfTheIdRoundTrips) {
  for (std::uint32_t bit = 0; bit < kBitsInId; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint32_t id = std::uint32_t{1} << bit;
    const auto back = iu::DecodeItemUse(iu::EncodeItemUse({Item::kPoint, id}));
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.id, id);
  }
}

TEST(ItemUseRulesRequest, TheLargestBodyIsTheAdrsSize) {
  EXPECT_EQ(iu::EncodeItemUse({Item::kOvercharge, iu::kMaxRequestId}).size(), kAdrRequestBodyBytes);
  for (const Item item : iu::kItems) {
    EXPECT_LE(iu::EncodeItemUse({item, iu::kMaxRequestId}).size(), kAdrRequestBodyBytes) << ExpectedWord(item);
  }
}

TEST(ItemUseRulesRequest, KeyOrderAndWhitespaceDoNotMatter) {
  const auto a = iu::DecodeItemUse(R"({ "item" : "teleport" , "id" : 9 })");
  ExpectRefusal(a.refusal, Refusal::kNone);
  EXPECT_EQ(a.value.item, Item::kTeleport);
  EXPECT_EQ(a.value.id, kSpacedRequestId);
}

// ---- the outcomes: round trips

TEST(ItemUseRulesOutcome, EachOfTheFourOutcomesRoundTripsAtEveryBound) {
  for (const Item item : iu::kItems) {
    ASSERT_TRUE(iu::ItemOfOutcomeType(iu::OutcomeType(item)).has_value());
    ASSERT_EQ(*iu::ItemOfOutcomeType(iu::OutcomeType(item)), item);
    for (const std::uint32_t id : {iu::kMinRequestId, kSomeId, iu::kMaxRequestId}) {
      SCOPED_TRACE(ExpectedWord(item));
      SCOPED_TRACE(id);
      const std::string body = iu::EncodeItemOutcome({id});
      ASSERT_FALSE(body.empty());
      const nlohmann::json parsed = ParseJson(body);
      ASSERT_TRUE(parsed.is_object()) << body;
      EXPECT_EQ(parsed.at("id").get<std::uint32_t>(), id);
      EXPECT_EQ(parsed.size(), iu::kOutcomeKeys.size());
      const auto back = iu::DecodeItemOutcome(body);
      ExpectRefusal(back.refusal, Refusal::kNone);
      EXPECT_EQ(back.value.id, id);
    }
  }
}

TEST(ItemUseRulesOutcome, EveryBitOfTheIdRoundTrips) {
  for (std::uint32_t bit = 0; bit < kBitsInId; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint32_t id = std::uint32_t{1} << bit;
    const auto back = iu::DecodeItemOutcome(iu::EncodeItemOutcome({id}));
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.id, id);
  }
}

TEST(ItemUseRulesOutcome, TheLargestBodyIsTheAdrsSize) {
  EXPECT_EQ(iu::EncodeItemOutcome({iu::kMaxRequestId}).size(), kAdrOutcomeBodyBytes);
}

// ---- the request: every refusal

TEST(ItemUseRulesRequest, AGoodBodyIsTaken) {
  const auto got = iu::DecodeItemUse(kGoodRequest);
  ExpectRefusal(got.refusal, Refusal::kNone);
  EXPECT_EQ(got.value.item, Item::kVeil);
  EXPECT_EQ(got.value.id, kGoodRequestId);
}

TEST(ItemUseRulesRequest, RefusesAnEmptyBody) { ExpectRefusal(iu::DecodeItemUse("").refusal, Refusal::kEmpty); }

TEST(ItemUseRulesRequest, RefusesABodyThatIsNotAJsonObject) {
  for (const char* body : {"not json", "{", "[]", "[1,2]", "5", "\"veil\"", "null", "true", R"({"id":5,"item":)"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kBadBody);
  }
}

TEST(ItemUseRulesRequest, RefusesAMissingField) {
  for (const char* body : {R"({"id":5})", R"({"item":"veil"})", "{}"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kMissingField);
  }
}

TEST(ItemUseRulesRequest, RefusesAnItemThatIsNotAString) {
  for (const char* body : {R"({"id":5,"item":1})", R"({"id":5,"item":true})", R"({"id":5,"item":null})",
                           R"({"id":5,"item":["veil"]})", R"({"id":5,"item":{"veil":1}})", R"({"id":5,"item":1.5})",
                           R"({"id":5,"item":-1})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kWrongType);
  }
}

TEST(ItemUseRulesRequest, RefusesAnIdThatIsNoUnsignedInteger) {
  for (const char* body : {R"({"id":"5","item":"veil"})", R"({"id":1.5,"item":"veil"})", R"({"id":1.0,"item":"veil"})",
                           R"({"id":true,"item":"veil"})", R"({"id":null,"item":"veil"})", R"({"id":[5],"item":"veil"})",
                           R"({"id":{"a":5},"item":"veil"})", R"({"id":1e3,"item":"veil"})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kWrongType);
  }
}

TEST(ItemUseRulesRequest, ANegativeIdIsWrongTypeNeverClampedToZero) {
  for (const char* body : {R"({"id":-1,"item":"veil"})", R"({"id":-5,"item":"veil"})", R"({"id":-4294967295,"item":"veil"})",
                           R"({"id":-9223372036854775808,"item":"veil"})", R"({"id":-0,"item":"veil"})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kWrongType);
  }
}

TEST(ItemUseRulesRequest, RefusesAnIdOutsideItsBound) {
  const std::string zero = R"({"id":0,"item":"veil"})";
  ExpectRefusal(iu::DecodeItemUse(zero).refusal, Refusal::kOutOfRange);
  const std::string pastMax = R"({"id":)" + std::to_string(kDecoderIdPastMax) + R"(,"item":"veil"})";
  ExpectRefusal(iu::DecodeItemUse(pastMax).refusal, Refusal::kOutOfRange);
  const std::string maxU64 = R"({"id":)" + std::to_string(kDecoderIdMaxU64) + R"(,"item":"veil"})";
  ExpectRefusal(iu::DecodeItemUse(maxU64).refusal, Refusal::kOutOfRange);
  // Both ends of the bound are taken.
  const std::string one = R"({"id":1,"item":"veil"})";
  ExpectRefusal(iu::DecodeItemUse(one).refusal, Refusal::kNone);
  const std::string max = R"({"id":4294967295,"item":"veil"})";
  ExpectRefusal(iu::DecodeItemUse(max).refusal, Refusal::kNone);
}

TEST(ItemUseRulesRequest, RefusesAnItemThatIsNoneOfTheFour) {
  for (const char* body : {R"({"id":5,"item":"Veil"})", R"({"id":5,"item":"VEIL"})", R"({"id":5,"item":""})",
                           R"({"id":5,"item":"medigun"})", R"({"id":5,"item":"veil "})", R"({"id":5,"item":"ve"})",
                           R"({"id":5,"item":"V"})", R"({"id":5,"item":"overchargee"})", R"({"id":5,"item":"scout"})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kUnknownWord);
  }
}

TEST(ItemUseRulesRequest, RefusesAKeyThatTheTypeDoesNotList) {
  for (const char* body : {R"({"id":5,"item":"veil","extra":1})", R"({"id":5,"item":"veil","seq":1})",
                           R"({"id":5,"item":"veil","Id":5})", R"({"id":5,"item":"veil","x":null})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemUse(body).refusal, Refusal::kUnknownField);
  }
}

TEST(ItemUseRulesRequest, TheChecksRunInTheOrderOfTheCode) {
  // The item is read before the id, and the id before the unlisted keys.
  ExpectRefusal(iu::DecodeItemUse(R"({"id":"x","item":7})").refusal, Refusal::kWrongType);
  ExpectRefusal(iu::DecodeItemUse(R"({"id":0,"item":"scout"})").refusal, Refusal::kUnknownWord);
  ExpectRefusal(iu::DecodeItemUse(R"({"id":0})").refusal, Refusal::kMissingField);
  ExpectRefusal(iu::DecodeItemUse(R"({"item":"scout","extra":1})").refusal, Refusal::kUnknownWord);
  ExpectRefusal(iu::DecodeItemUse(R"({"item":"veil","extra":1})").refusal, Refusal::kMissingField);
  ExpectRefusal(iu::DecodeItemUse(R"({"id":0,"item":"veil","extra":1})").refusal, Refusal::kOutOfRange);
  ExpectRefusal(iu::DecodeItemUse(R"({"id":"x","item":"scout"})").refusal, Refusal::kUnknownWord);
  ExpectRefusal(iu::DecodeItemUse(R"({"id":5,"item":"scout"})").refusal, Refusal::kUnknownWord);
}

TEST(ItemUseRulesRequest, ABodyOfExactlyTheBoundIsTakenAndOneMoreIsOversize) {
  const std::string atBound = PadTo(kGoodRequest, iu::kMaxBodyBytes);
  ASSERT_EQ(atBound.size(), kAdrMaxBodyBytes);
  const auto taken = iu::DecodeItemUse(atBound);
  ExpectRefusal(taken.refusal, Refusal::kNone);
  EXPECT_EQ(taken.value.item, Item::kVeil);
  const std::string pastBound = PadTo(kGoodRequest, kJustOverBound);
  ASSERT_EQ(pastBound.size(), kAdrPastBoundBytes);
  ExpectRefusal(iu::DecodeItemUse(pastBound).refusal, Refusal::kOversize);
  ExpectRefusal(iu::DecodeItemUse(PadTo(kGoodRequest, kHugeBody)).refusal, Refusal::kOversize);
}

TEST(ItemUseRulesRequest, TheSizeIsCheckedBeforeTheBodyIsRead) {
  // A body that is not JSON is bad_body at the bound and oversize one byte past it: the parse never runs on the larger one.
  ExpectRefusal(iu::DecodeItemUse(std::string(iu::kMaxBodyBytes, 'x')).refusal, Refusal::kBadBody);
  ExpectRefusal(iu::DecodeItemUse(std::string(kJustOverBound, 'x')).refusal, Refusal::kOversize);
}

// ---- the outcome: every refusal

TEST(ItemUseRulesOutcome, AGoodBodyIsTaken) {
  const auto got = iu::DecodeItemOutcome(R"({"id":42})");
  ExpectRefusal(got.refusal, Refusal::kNone);
  EXPECT_EQ(got.value.id, kGoodOutcomeId);
}

TEST(ItemUseRulesOutcome, RefusesAnEmptyBody) { ExpectRefusal(iu::DecodeItemOutcome("").refusal, Refusal::kEmpty); }

TEST(ItemUseRulesOutcome, RefusesABodyThatIsNotAJsonObject) {
  for (const char* body : {"not json", "[]", "5", "null", "{"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemOutcome(body).refusal, Refusal::kBadBody);
  }
}

TEST(ItemUseRulesOutcome, RefusesAMissingId) {
  for (const char* body : {"{}", R"({"item":"veil"})", R"({"Id":5})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemOutcome(body).refusal, Refusal::kMissingField);
  }
}

TEST(ItemUseRulesOutcome, RefusesAnIdThatIsNoUnsignedInteger) {
  for (const char* body : {R"({"id":"5"})", R"({"id":1.5})", R"({"id":true})", R"({"id":null})", R"({"id":[1]})", R"({"id":-1})",
                           R"({"id":-4294967295})", R"({"id":-0})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemOutcome(body).refusal, Refusal::kWrongType);
  }
}

TEST(ItemUseRulesOutcome, RefusesAnIdOutsideItsBound) {
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":0})").refusal, Refusal::kOutOfRange);
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":4294967296})").refusal, Refusal::kOutOfRange);
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":18446744073709551615})").refusal, Refusal::kOutOfRange);
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":1})").refusal, Refusal::kNone);
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":4294967295})").refusal, Refusal::kNone);
}

TEST(ItemUseRulesOutcome, RefusesAKeyThatTheTypeDoesNotList) {
  // The outcome's item is the message type: a body that also names it is refused, not read.
  for (const char* body : {R"({"id":5,"item":"veil"})", R"({"id":5,"extra":1})"}) {
    SCOPED_TRACE(body);
    ExpectRefusal(iu::DecodeItemOutcome(body).refusal, Refusal::kUnknownField);
  }
  ExpectRefusal(iu::DecodeItemOutcome(R"({"id":0,"extra":1})").refusal, Refusal::kOutOfRange);
}

TEST(ItemUseRulesOutcome, ABodyOfExactlyTheBoundIsTakenAndOneMoreIsOversize) {
  const std::string atBound = PadTo(R"({"id":5})", iu::kMaxBodyBytes);
  ASSERT_EQ(atBound.size(), kAdrMaxBodyBytes);
  ExpectRefusal(iu::DecodeItemOutcome(atBound).refusal, Refusal::kNone);
  const std::string pastBound = PadTo(R"({"id":5})", kJustOverBound);
  ASSERT_EQ(pastBound.size(), kAdrPastBoundBytes);
  ExpectRefusal(iu::DecodeItemOutcome(pastBound).refusal, Refusal::kOversize);
  ExpectRefusal(iu::DecodeItemOutcome(std::string(kJustOverBound, 'x')).refusal, Refusal::kOversize);
  ExpectRefusal(iu::DecodeItemOutcome(std::string(iu::kMaxBodyBytes, 'x')).refusal, Refusal::kBadBody);
}

// ---- the encoders refuse what the decoders would

TEST(ItemUseRulesEncoder, RefusesAnIdOutsideItsBound) {
  for (const Item item : iu::kItems) {
    SCOPED_TRACE(ExpectedWord(item));
    EXPECT_TRUE(iu::EncodeItemUse({item, kIdZero}).empty());
    EXPECT_FALSE(iu::EncodeItemUse({item, iu::kMinRequestId}).empty());
    EXPECT_FALSE(iu::EncodeItemUse({item, iu::kMaxRequestId}).empty());
  }
  EXPECT_TRUE(iu::EncodeItemOutcome({kIdZero}).empty());
  EXPECT_FALSE(iu::EncodeItemOutcome({iu::kMinRequestId}).empty());
  EXPECT_FALSE(iu::EncodeItemOutcome({iu::kMaxRequestId}).empty());
}

TEST(ItemUseRulesEncoder, RefusesAnItemThatIsNoneOfTheFour) {
  EXPECT_TRUE(iu::EncodeItemUse({static_cast<Item>(iu::kItems.size()), kSomeId}).empty());
}

TEST(ItemUseRulesEncoder, EveryBodyItMakesIsOneJsonObjectTheDecoderTakes) {
  for (const Item item : iu::kItems) {
    const std::string body = iu::EncodeItemUse({item, kSomeId});
    EXPECT_TRUE(ParseJson(body).is_object()) << body;
    EXPECT_EQ(std::string_view(body).find('\n'), std::string_view::npos);
  }
}
