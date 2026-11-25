// Tests for combat/item_use/item_use_rules.h (docs/adr/0050-combat-message-schema.md sections 2 to 5).
//
// The request and each of the four outcomes round-trip (encode, parse as JSON, decode), the largest bodies are the ADR's sizes,
// and every refusal token has its own case: empty, oversize (one past 1007), bad JSON, missing field, wrong type (a negative
// integer included), out of range, unknown word, unknown field, and the encoder's refusals.
//
// Then the item-use rule (the second half of the header): the server's decision on an item_use request and a client's decision on
// an outcome (ADR sections 3 and 4, rows 1 to 5).
#include "combat/item_use/item_use_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "nevr/broadcast.h"
#include "runtime/patch/ec_rules.h"

namespace iu = nevr_combat::item_use;
using iu::Item;
using iu::Refusal;
using iu::Role;
using iu::RuleRefusal;
using iu::Verdict;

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

// ======== the item-use rule
//
// The item-use rule: the server's decision on an item_use request and a client's decision on an outcome
// (docs/adr/0050-combat-message-schema.md sections 3 and 4, rows 1 to 5).
//
// The server: one outcome per request from a peer of the match, to every other peer; a repeated id gets none; a peer that is not in
// the match is refused; the ring holds the last 32 requests. A client: an outcome only from its authority, once per id, one token
// per taken outcome in the item's own block, and the block's life as ec_rules.h counts it. The numbers the ADR and ec_rules.h fix
// are written here once more as their own constants; the one that lives in ec_rules.h too is tied to it by a case.

namespace {

// The message types are the codec's cases' kAdr*Type constants above (ADR 0050 section 4), and kIdZero is theirs too.

// ADR section 3 "Idempotent": the ring of 32. ec_rules.h kTokenLife: 15000000 in 100 ns units, and 10000 of those are a millisecond.
constexpr std::size_t kAdrRing = 32;
constexpr std::uint32_t kAdrRing32 = 32;
constexpr std::uint64_t kEcTokenLife100ns = 15000000;
constexpr std::uint64_t k100nsPerMs = 10000;
constexpr std::uint64_t kAdrTokenLifeMs = 1500;

// Peers: the match of the server cases is A, B and C; D is in no match; the client's authority is the server, and a stranger is not.
constexpr std::uint64_t kPeerA = 0x1a01;
constexpr std::uint64_t kPeerB = 0x2b02;
constexpr std::uint64_t kPeerC = 0x3c03;
constexpr std::uint64_t kPeerD = 0x4d04;
constexpr std::uint64_t kAuthority = 0x5e05;
constexpr std::uint64_t kStranger = 0x6f06;
constexpr std::uint64_t kZeroPeer = 0;

// Request ids.
constexpr std::uint32_t kIdOne = 1;
constexpr std::uint32_t kIdTwo = 2;
constexpr std::uint32_t kIdThree = 3;
constexpr std::uint32_t kIdSeven = 7;
constexpr std::uint32_t kIdBig = 0xabcd1234u;
constexpr std::uint32_t kIdMax = 0xffffffffu;
constexpr std::uint32_t kIdOffset = 100;
constexpr std::uint32_t kExtraRequests = 5;
// A refused request is sent this many times, to show that none of them is remembered.
constexpr int kRefusedRepeats = 2;
// The ring is filled this many times over, and then kExtraRequests more.
constexpr std::uint32_t kRingRounds = 2;

// An Item value that is none of the four (the cast is what a caller that skipped the decoder could make).
constexpr int kNoItemValue = 4;

// Times, in milliseconds.
constexpr std::uint64_t kT0 = 10000;
constexpr std::uint64_t kJustBeforeExpiry = kAdrTokenLifeMs - 1;
constexpr std::uint64_t kLater = 500;
constexpr std::uint32_t kTwoTokens = 2;
constexpr std::uint32_t kThreeTokens = 3;
constexpr std::uint32_t kFourTokens = 4;

struct ItemType {
  Item item;
  std::uint64_t type;
  const char* word;
};

constexpr std::array<ItemType, 4> kItemTypes{{
    {Item::kVeil, kAdrVeilType, "veil"},
    {Item::kPoint, kAdrPointType, "point"},
    {Item::kTeleport, kAdrTeleportType, "teleport"},
    {Item::kOvercharge, kAdrOverchargeType, "overcharge"},
}};

const std::vector<std::uint64_t> kMatch{kPeerA, kPeerB, kPeerC};

iu::ItemUse Use(Item item, std::uint32_t id) { return iu::ItemUse{item, id}; }

Item BadItem() { return static_cast<Item>(kNoItemValue); }

}  // namespace

// ---- the numbers

TEST(ItemUseRulesNumbers, TheRingIsTheAdrsAndEcRulesRing) {
  EXPECT_EQ(iu::kRememberedRequests, kAdrRing);
  nevr_ec::BasicState<int> ec;
  EXPECT_EQ(sizeof(ec.seen) / sizeof(ec.seen[0]), iu::kRememberedRequests);
}

TEST(ItemUseRulesNumbers, TheTokenLifeIsEcRulesTokenLifeInMilliseconds) {
  EXPECT_EQ(nevr_ec::kTokenLife, kEcTokenLife100ns);
  EXPECT_EQ(iu::kTokenLifeMs, kEcTokenLife100ns / k100nsPerMs);
  EXPECT_EQ(iu::kTokenLifeMs, kAdrTokenLifeMs);
}

TEST(ItemUseRulesNumbers, TheMessageTypesAreTheAdrsValues) {
  EXPECT_EQ(iu::kItemUseMessageType, kAdrItemUseType);
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    EXPECT_EQ(iu::OutcomeType(row.item), row.type);
  }
}

TEST(ItemUseRulesNames, EachVerdictAndEachRuleRefusalHasItsOwnToken) {
  EXPECT_STREQ(iu::VerdictName(Verdict::kGranted), "granted");
  EXPECT_STREQ(iu::VerdictName(Verdict::kDuplicate), "duplicate");
  EXPECT_STREQ(iu::VerdictName(Verdict::kRefused), "refused");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kNone), "none");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kWrongSender), "wrong_sender");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kNotForServer), "not_for_server");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kNotForClient), "not_for_client");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kUnknownType), "unknown_type");
  EXPECT_STREQ(iu::RuleRefusalName(RuleRefusal::kOutOfRange), "out_of_range");
}

// ---- the direction of a message type

TEST(ItemUseRulesDirection, AServerTakesTheRequestAndNothingElse) {
  EXPECT_EQ(iu::DirectionRefusal(Role::kServer, kAdrItemUseType), RuleRefusal::kNone);
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    EXPECT_EQ(iu::DirectionRefusal(Role::kServer, row.type), RuleRefusal::kNotForServer);
  }
  EXPECT_EQ(iu::DirectionRefusal(Role::kServer, kAdrDroneKilledType), RuleRefusal::kUnknownType);
  EXPECT_EQ(iu::DirectionRefusal(Role::kServer, kNoType), RuleRefusal::kUnknownType);
}

TEST(ItemUseRulesDirection, AClientTakesTheFourOutcomesAndNothingElse) {
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    EXPECT_EQ(iu::DirectionRefusal(Role::kClient, row.type), RuleRefusal::kNone);
  }
  EXPECT_EQ(iu::DirectionRefusal(Role::kClient, kAdrItemUseType), RuleRefusal::kNotForClient);
  EXPECT_EQ(iu::DirectionRefusal(Role::kClient, kAdrDroneKilledType), RuleRefusal::kUnknownType);
  EXPECT_EQ(iu::DirectionRefusal(Role::kClient, kNoType), RuleRefusal::kUnknownType);
}

// ---- the server

TEST(ItemUseRulesServer, EachItemGetsOneOutcomeOfItsOwnTypeWithTheRequestsId) {
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    iu::ServerRule rule;
    const iu::UseDecision d = rule.Decide(kPeerB, kMatch, Use(row.item, kIdBig));
    EXPECT_EQ(d.verdict, Verdict::kGranted);
    EXPECT_EQ(d.refusal, RuleRefusal::kNone);
    EXPECT_EQ(d.item, row.item);
    EXPECT_EQ(d.id, kIdBig);
    EXPECT_EQ(d.outcomeType, row.type);
  }
}

TEST(ItemUseRulesServer, TheOutcomeGoesToEveryMatchPeerButTheRequester) {
  iu::ServerRule rule;
  const iu::UseDecision d = rule.Decide(kPeerB, kMatch, Use(Item::kVeil, kIdOne));
  ASSERT_EQ(d.verdict, Verdict::kGranted);
  const std::vector<std::uint64_t> expected{kPeerA, kPeerC};
  EXPECT_EQ(d.recipients, expected);
}

TEST(ItemUseRulesServer, TheFirstAndTheLastPeerOfTheMatchAreEachSkippedWhenTheyAsk) {
  iu::ServerRule first;
  const std::vector<std::uint64_t> afterFirst{kPeerB, kPeerC};
  EXPECT_EQ(first.Decide(kPeerA, kMatch, Use(Item::kPoint, kIdOne)).recipients, afterFirst);
  iu::ServerRule last;
  const std::vector<std::uint64_t> beforeLast{kPeerA, kPeerB};
  EXPECT_EQ(last.Decide(kPeerC, kMatch, Use(Item::kPoint, kIdOne)).recipients, beforeLast);
}

TEST(ItemUseRulesServer, ALoneRequesterIsGrantedAndHasNoOneToTell) {
  iu::ServerRule rule;
  const std::vector<std::uint64_t> alone{kPeerA};
  const iu::UseDecision d = rule.Decide(kPeerA, alone, Use(Item::kOvercharge, kIdOne));
  EXPECT_EQ(d.verdict, Verdict::kGranted);
  EXPECT_TRUE(d.recipients.empty());
  EXPECT_EQ(d.outcomeType, kAdrOverchargeType);
}

TEST(ItemUseRulesServer, ARequestIdSeenTwiceGetsNoSecondOutcome) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdSeven)).verdict, Verdict::kGranted);
  const iu::UseDecision again = rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdSeven));
  EXPECT_EQ(again.verdict, Verdict::kDuplicate);
  EXPECT_EQ(again.refusal, RuleRefusal::kNone);
  EXPECT_EQ(again.id, kIdSeven);
  EXPECT_EQ(again.item, Item::kVeil);
  EXPECT_EQ(again.outcomeType, 0u);
  EXPECT_TRUE(again.recipients.empty());
}

TEST(ItemUseRulesServer, TheIdIsTheRequestWhateverTheItemOfTheRepeatIs) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdSeven)).verdict, Verdict::kGranted);
  const iu::UseDecision again = rule.Decide(kPeerA, kMatch, Use(Item::kTeleport, kIdSeven));
  EXPECT_EQ(again.verdict, Verdict::kDuplicate);
  EXPECT_EQ(again.outcomeType, 0u);
}

TEST(ItemUseRulesServer, TheSameIdFromAnotherMatchPeerIsAnotherRequest) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdSeven)).verdict, Verdict::kGranted);
  const iu::UseDecision other = rule.Decide(kPeerB, kMatch, Use(Item::kVeil, kIdSeven));
  EXPECT_EQ(other.verdict, Verdict::kGranted);
  const std::vector<std::uint64_t> expected{kPeerA, kPeerC};
  EXPECT_EQ(other.recipients, expected);
}

TEST(ItemUseRulesServer, ADifferentIdFromTheSamePeerIsAnotherRequest) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdTwo)).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesServer, APeerOutsideTheMatchIsRefusedAsWrongSender) {
  iu::ServerRule rule;
  const iu::UseDecision d = rule.Decide(kPeerD, kMatch, Use(Item::kVeil, kIdOne));
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kWrongSender);
  EXPECT_EQ(d.outcomeType, 0u);
  EXPECT_TRUE(d.recipients.empty());
}

TEST(ItemUseRulesServer, AnEmptyMatchTakesNoRequest) {
  iu::ServerRule rule;
  const std::vector<std::uint64_t> none;
  const iu::UseDecision d = rule.Decide(kPeerA, none, Use(Item::kVeil, kIdOne));
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kWrongSender);
}

TEST(ItemUseRulesServer, APeerZeroIsAMatchPeerWhenTheMatchHoldsIt) {
  iu::ServerRule rule;
  const std::vector<std::uint64_t> withZero{kPeerA, kZeroPeer};
  const iu::UseDecision d = rule.Decide(kZeroPeer, withZero, Use(Item::kVeil, kIdOne));
  EXPECT_EQ(d.verdict, Verdict::kGranted);
  const std::vector<std::uint64_t> expected{kPeerA};
  EXPECT_EQ(d.recipients, expected);
}

TEST(ItemUseRulesServer, ARefusedRequestIsNotRememberedSoThePeerJoiningLaterIsTaken) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerD, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kRefused);
  const std::vector<std::uint64_t> grown{kPeerA, kPeerD};
  EXPECT_EQ(rule.Decide(kPeerD, grown, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesServer, AnIdOfZeroIsOutOfRangeAndIsNeverRemembered) {
  iu::ServerRule rule;
  for (int i = 0; i < kRefusedRepeats; ++i) {
    SCOPED_TRACE(i);
    const iu::UseDecision d = rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdZero));
    EXPECT_EQ(d.verdict, Verdict::kRefused);
    EXPECT_EQ(d.refusal, RuleRefusal::kOutOfRange);
    EXPECT_EQ(d.outcomeType, 0u);
  }
}

TEST(ItemUseRulesServer, TheLargestIdIsGranted) {
  iu::ServerRule rule;
  const iu::UseDecision d = rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdMax));
  EXPECT_EQ(d.verdict, Verdict::kGranted);
  EXPECT_EQ(d.id, kIdMax);
}

TEST(ItemUseRulesServer, AnItemThatIsNoneOfTheFourIsOutOfRangeAndIsNeverRemembered) {
  iu::ServerRule rule;
  const iu::UseDecision d = rule.Decide(kPeerA, kMatch, Use(BadItem(), kIdOne));
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kOutOfRange);
  EXPECT_EQ(d.outcomeType, 0u);
  EXPECT_TRUE(d.recipients.empty());
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesServer, TheSenderIsCheckedBeforeTheValues) {
  iu::ServerRule rule;
  const iu::UseDecision d = rule.Decide(kPeerD, kMatch, Use(BadItem(), kIdZero));
  EXPECT_EQ(d.refusal, RuleRefusal::kWrongSender);
}

TEST(ItemUseRulesServer, TheRingHoldsTheLastThirtyTwoRequests) {
  iu::ServerRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + i)).verdict, Verdict::kGranted) << i;
  }
  // The oldest of the last 32 is still a duplicate, and so is the newest.
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kDuplicate);
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + kAdrRing32 - 1)).verdict, Verdict::kDuplicate);
}

TEST(ItemUseRulesServer, TheThirtyThirdRequestEvictsTheOldestAndTheOldestFirst) {
  iu::ServerRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + i)).verdict, Verdict::kGranted);
  }
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + kAdrRing32)).verdict, Verdict::kGranted);
  // Ids 2..33 are the last 32; id 1 left the ring and is acted on again, which in turn evicts id 2, then id 3.
  for (std::uint32_t i = 1; i <= kAdrRing; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + i)).verdict, Verdict::kDuplicate);
  }
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdTwo)).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdThree)).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesServer, TheRingWrapsAroundMoreThanOnce) {
  iu::ServerRule rule;
  constexpr std::uint32_t kCount = kAdrRing32 * kRingRounds + kExtraRequests;
  for (std::uint32_t i = 0; i < kCount; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOffset + i)).verdict, Verdict::kGranted) << i;
  }
  for (std::uint32_t i = 0; i < kCount - kAdrRing32; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOffset + i)).verdict, Verdict::kGranted);
  }
}

TEST(ItemUseRulesServer, ADuplicateTakesNoPlaceInTheRing) {
  iu::ServerRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + i)).verdict, Verdict::kGranted);
  }
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdSeven)).verdict, Verdict::kDuplicate);
  }
  ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOffset)).verdict, Verdict::kGranted);
  // Only id 1 left the ring: ids 2 to 33 are still remembered.
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdTwo)).verdict, Verdict::kDuplicate);
}

TEST(ItemUseRulesServer, ARefusedRequestTakesNoPlaceInTheRing) {
  iu::ServerRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne + i)).verdict, Verdict::kGranted);
  }
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerD, kMatch, Use(Item::kVeil, kIdOffset + i)).verdict, Verdict::kRefused);
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdZero)).verdict, Verdict::kRefused);
  }
  EXPECT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kDuplicate);
}

TEST(ItemUseRulesServer, ThePeersShareOneRingOfThirtyTwo) {
  iu::ServerRule rule;
  ASSERT_EQ(rule.Decide(kPeerB, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOffset + i)).verdict, Verdict::kGranted);
  }
  // 32 later requests of another peer pushed the first one out.
  EXPECT_EQ(rule.Decide(kPeerB, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
}

// ---- the client

namespace {

iu::ItemOutcome Outcome(std::uint32_t id) { return iu::ItemOutcome{id}; }

}  // namespace

TEST(ItemUseRulesClient, AnOutcomeFromTheAuthorityAddsOneTokenToItsItem) {
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    iu::ClientRule rule;
    const iu::OutcomeDecision d = rule.Decide(kAuthority, kAuthority, row.type, Outcome(kIdBig), kT0);
    EXPECT_EQ(d.verdict, Verdict::kGranted);
    EXPECT_EQ(d.refusal, RuleRefusal::kNone);
    EXPECT_EQ(d.item, row.item);
    EXPECT_EQ(d.id, kIdBig);
    EXPECT_EQ(d.block.count, 1u);
    EXPECT_EQ(d.block.expiryMs, kT0 + kAdrTokenLifeMs);
    EXPECT_EQ(rule.TokensAt(row.item, kT0), 1u);
  }
}

TEST(ItemUseRulesClient, TheTokensOfTheFourItemsAreFourBlocks) {
  iu::ClientRule rule;
  std::uint32_t id = kIdOffset;
  std::uint32_t wanted = 1;
  for (const ItemType& row : kItemTypes) {
    for (std::uint32_t i = 0; i < wanted; ++i) {
      ASSERT_EQ(rule.Decide(kAuthority, kAuthority, row.type, Outcome(id++), kT0).verdict, Verdict::kGranted);
    }
    ++wanted;
  }
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0), 1u);
  EXPECT_EQ(rule.TokensAt(Item::kPoint, kT0), kTwoTokens);
  EXPECT_EQ(rule.TokensAt(Item::kTeleport, kT0), kThreeTokens);
  EXPECT_EQ(rule.TokensAt(Item::kOvercharge, kT0), kFourTokens);
}

TEST(ItemUseRulesClient, AnOutcomeFromAnyoneButTheAuthorityIsRefusedAsWrongSenderAndAddsNothing) {
  iu::ClientRule rule;
  const iu::OutcomeDecision d = rule.Decide(kStranger, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0);
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kWrongSender);
  EXPECT_EQ(d.block.count, 0u);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0), 0u);
  // Nothing was remembered: the authority's outcome with the same id is taken.
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesClient, WithNoAuthorityYetNothingIsTaken) {
  iu::ClientRule rule;
  const iu::OutcomeDecision d = rule.Decide(kAuthority, std::nullopt, kAdrVeilType, Outcome(kIdOne), kT0);
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kWrongSender);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0), 0u);
}

TEST(ItemUseRulesClient, AnAuthorityPeerOfZeroIsTakenWhenItIsThere) {
  iu::ClientRule rule;
  EXPECT_EQ(rule.Decide(kZeroPeer, kZeroPeer, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kAuthority, kZeroPeer, kAdrVeilType, Outcome(kIdTwo), kT0).refusal, RuleRefusal::kWrongSender);
}

TEST(ItemUseRulesClient, ARequestFromTheAuthorityIsNotForAClient) {
  iu::ClientRule rule;
  const iu::OutcomeDecision d = rule.Decide(kAuthority, kAuthority, kAdrItemUseType, Outcome(kIdOne), kT0);
  EXPECT_EQ(d.verdict, Verdict::kRefused);
  EXPECT_EQ(d.refusal, RuleRefusal::kNotForClient);
}

TEST(ItemUseRulesClient, AnotherMessageTypeIsUnknownToTheRule) {
  iu::ClientRule rule;
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrDroneKilledType, Outcome(kIdOne), kT0).refusal, RuleRefusal::kUnknownType);
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kNoType, Outcome(kIdOne), kT0).refusal, RuleRefusal::kUnknownType);
}

TEST(ItemUseRulesClient, TheSenderIsCheckedBeforeTheDirection) {
  iu::ClientRule rule;
  EXPECT_EQ(rule.Decide(kStranger, kAuthority, kAdrItemUseType, Outcome(kIdOne), kT0).refusal, RuleRefusal::kWrongSender);
}

TEST(ItemUseRulesClient, TheDirectionIsCheckedBeforeTheId) {
  iu::ClientRule rule;
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrItemUseType, Outcome(kIdZero), kT0).refusal, RuleRefusal::kNotForClient);
}

TEST(ItemUseRulesClient, AnIdOfZeroIsOutOfRangeAndAddsNothing) {
  iu::ClientRule rule;
  for (int i = 0; i < kRefusedRepeats; ++i) {
    SCOPED_TRACE(i);
    const iu::OutcomeDecision d = rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdZero), kT0);
    EXPECT_EQ(d.verdict, Verdict::kRefused);
    EXPECT_EQ(d.refusal, RuleRefusal::kOutOfRange);
    EXPECT_EQ(d.block.count, 0u);
  }
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0), 0u);
}

TEST(ItemUseRulesClient, TheLargestIdIsTaken) {
  iu::ClientRule rule;
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdMax), kT0).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesClient, AnIdSeenTwiceAddsNoSecondToken) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrPointType, Outcome(kIdSeven), kT0).verdict, Verdict::kGranted);
  const iu::OutcomeDecision again = rule.Decide(kAuthority, kAuthority, kAdrPointType, Outcome(kIdSeven), kT0 + kLater);
  EXPECT_EQ(again.verdict, Verdict::kDuplicate);
  EXPECT_EQ(again.refusal, RuleRefusal::kNone);
  EXPECT_EQ(again.item, Item::kPoint);
  EXPECT_EQ(again.id, kIdSeven);
  EXPECT_EQ(again.block.count, 1u);
  EXPECT_EQ(again.block.expiryMs, kT0 + kAdrTokenLifeMs);
  EXPECT_EQ(rule.TokensAt(Item::kPoint, kT0 + kLater), 1u);
  EXPECT_EQ(rule.Block(Item::kPoint).expiryMs, kT0 + kAdrTokenLifeMs);
}

TEST(ItemUseRulesClient, TheIdIsTheOutcomeWhateverTheItemOfTheRepeatIs) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrPointType, Outcome(kIdSeven), kT0).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdSeven), kT0).verdict, Verdict::kDuplicate);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0), 0u);
}

TEST(ItemUseRulesClient, ARefusedOutcomeTakesNoPlaceInTheRing) {
  iu::ClientRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne + i), kT0).verdict, Verdict::kGranted);
  }
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kStranger, kAuthority, kAdrVeilType, Outcome(kIdOffset + i), kT0).verdict, Verdict::kRefused);
    ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdZero), kT0).verdict, Verdict::kRefused);
  }
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kDuplicate);
}

TEST(ItemUseRulesClient, TheRingHoldsTheLastThirtyTwoOutcomesAndEvictsTheOldestFirst) {
  iu::ClientRule rule;
  for (std::uint32_t i = 0; i < kAdrRing; ++i) {
    ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne + i), kT0).verdict, Verdict::kGranted);
  }
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kDuplicate);
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne + kAdrRing32), kT0).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdTwo), kT0).verdict, Verdict::kDuplicate);
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdTwo), kT0).verdict, Verdict::kGranted);
}

TEST(ItemUseRulesClient, TokensWithinOneLifeAddUpAndEachRenewsTheLife) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  const iu::OutcomeDecision second =
      rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdTwo), kT0 + kJustBeforeExpiry);
  EXPECT_EQ(second.verdict, Verdict::kGranted);
  EXPECT_EQ(second.block.count, kTwoTokens);
  EXPECT_EQ(second.block.expiryMs, kT0 + kJustBeforeExpiry + kAdrTokenLifeMs);
}

TEST(ItemUseRulesClient, ABlockAtItsExpiryStartsAgainAtOne) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdTwo), kT0 + kJustBeforeExpiry).verdict, Verdict::kGranted);
  const std::uint64_t expiry = kT0 + kJustBeforeExpiry + kAdrTokenLifeMs;
  const iu::OutcomeDecision third = rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdThree), expiry);
  EXPECT_EQ(third.block.count, 1u);
  EXPECT_EQ(third.block.expiryMs, expiry + kAdrTokenLifeMs);
}

TEST(ItemUseRulesClient, ABlockPastItsExpiryStartsAgainAtOne) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrOverchargeType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrOverchargeType, Outcome(kIdTwo), kT0 + kLater).verdict, Verdict::kGranted);
  const std::uint64_t later = kT0 + kLater + kAdrTokenLifeMs + kLater;
  EXPECT_EQ(rule.Decide(kAuthority, kAuthority, kAdrOverchargeType, Outcome(kIdThree), later).block.count, 1u);
}

TEST(ItemUseRulesClient, ATokenIsHeldUntilTheMillisecondBeforeItsExpiry) {
  iu::ClientRule rule;
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrVeilType, Outcome(kIdOne), kT0).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0 + kJustBeforeExpiry), 1u);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0 + kAdrTokenLifeMs), 0u);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0 + kAdrTokenLifeMs + kLater), 0u);
}

TEST(ItemUseRulesClient, AnItemThatNeverGotATokenHoldsNone) {
  const iu::ClientRule rule;
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    EXPECT_EQ(rule.TokensAt(row.item, kT0), 0u);
    EXPECT_EQ(rule.Block(row.item).count, 0u);
    EXPECT_EQ(rule.Block(row.item).expiryMs, 0u);
  }
}

TEST(ItemUseRulesClient, TheClientsOwnUseAddsALocalTokenForEveryItemButTheTeleport) {
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    iu::ClientRule rule;
    const bool teleport = row.item == Item::kTeleport;
    EXPECT_EQ(iu::ClientRule::LocalUseGivesToken(row.item), !teleport);
    EXPECT_EQ(rule.NoteLocalUse(row.item, kT0), !teleport);
    EXPECT_EQ(rule.TokensAt(row.item, kT0), teleport ? 0u : 1u);
    EXPECT_EQ(rule.Block(row.item).expiryMs, teleport ? 0u : kT0 + kAdrTokenLifeMs);
  }
}

TEST(ItemUseRulesClient, ALocalTokenAndAnOutcomeShareTheItemsBlockAndOnlyThatBlock) {
  iu::ClientRule rule;
  ASSERT_TRUE(rule.NoteLocalUse(Item::kPoint, kT0));
  ASSERT_EQ(rule.Decide(kAuthority, kAuthority, kAdrPointType, Outcome(kIdOne), kT0 + kLater).verdict, Verdict::kGranted);
  EXPECT_EQ(rule.TokensAt(Item::kPoint, kT0 + kLater), kTwoTokens);
  EXPECT_EQ(rule.TokensAt(Item::kVeil, kT0 + kLater), 0u);
  EXPECT_EQ(rule.TokensAt(Item::kTeleport, kT0 + kLater), 0u);
  EXPECT_EQ(rule.TokensAt(Item::kOvercharge, kT0 + kLater), 0u);
}

// ---- the two sides together

TEST(ItemUseRulesRoundTrip, TheServersOutcomeIsTheBodyAClientDecodesAndTakes) {
  iu::ServerRule server;
  const iu::UseDecision granted = server.Decide(kPeerA, kMatch, Use(Item::kOvercharge, kIdBig));
  ASSERT_EQ(granted.verdict, Verdict::kGranted);
  const std::string body = iu::EncodeItemOutcome(iu::ItemOutcome{granted.id});
  const iu::Parsed<iu::ItemOutcome> parsed = iu::DecodeItemOutcome(body);
  ASSERT_EQ(parsed.refusal, iu::Refusal::kNone);
  iu::ClientRule client;
  const iu::OutcomeDecision taken = client.Decide(kAuthority, kAuthority, granted.outcomeType, parsed.value, kT0);
  EXPECT_EQ(taken.verdict, Verdict::kGranted);
  EXPECT_EQ(taken.item, Item::kOvercharge);
  EXPECT_EQ(client.TokensAt(Item::kOvercharge, kT0), 1u);
}

// ======== the server's own token, the use watcher, the rates and the kinds
//
// What the relay's core (item_use.h) asks of the rules: whether the server adds a token to its own block, a client's use watcher and
// the request id it draws, the rates the five types register with, and the word a log line calls each type. The id mix and the
// token rule are tied to ec_rules.h, which the Quest and the PC both still run.

namespace {

// ec_rules.h WatchUses: the mix is tick * 2654435761 ^ pid << 16 ^ count ^ k; the carried types in the order "VPTO".
constexpr std::uint32_t kEcMixMultiplier = 2654435761U;
constexpr unsigned kEcMixShift = 16;
constexpr std::uint32_t kTick = 123456U;
constexpr std::uint32_t kPid = 0x1c4U;
constexpr std::uint32_t kCountA = 7U;
constexpr std::uint32_t kCountB = 41U;
constexpr std::uint32_t kCountC = 5000U;
constexpr std::uint32_t kCountD = 19U;
constexpr std::uint32_t kTickLater = 123466U;
constexpr std::uint32_t kPidOther = 0x2d5U;
// The page ec_rules.h reads: the cells sit at these offsets from its start, and a use counter is a u32.
constexpr std::size_t kEcPageBytes = nevr_ec::kPageSize;
constexpr std::uint64_t kEcNow100 = 5000000;
constexpr std::size_t kPageAlignment = 8;
constexpr std::size_t kThreeUses = 3;
constexpr std::size_t kThirdUse = 2;  // the index of the third use of a pass

// The ADR's rate: 10 messages in 10 s for each (peer, type), written here once more as its own constants.
constexpr std::uint32_t kAdrRatePerWindow = 10;
constexpr std::uint64_t kAdrRateWindowMs = 10000;

// The word each type's log line carries: the message's name without nevr_combat_ (ADR section 8).
constexpr const char* kKindPrefix = "nevr_combat_";

}  // namespace

TEST(ItemUseRulesServerToken, AGrantedUseGivesTheServersOwnBlockATokenForEveryItemButTheTeleport) {
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    iu::ServerRule server;
    const iu::UseDecision granted = server.Decide(kPeerA, kMatch, Use(row.item, kIdOne));
    ASSERT_EQ(granted.verdict, Verdict::kGranted);
    EXPECT_EQ(granted.serverToken, row.item != Item::kTeleport);
    EXPECT_EQ(iu::LocalUseGivesToken(row.item), row.item != Item::kTeleport);
  }
}

TEST(ItemUseRulesServerToken, ARefusedOrRepeatedUseGivesNoToken) {
  iu::ServerRule server;
  EXPECT_FALSE(server.Decide(kPeerD, kMatch, Use(Item::kVeil, kIdOne)).serverToken);  // not in the match
  ASSERT_EQ(server.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne)).verdict, Verdict::kGranted);
  const iu::UseDecision again = server.Decide(kPeerA, kMatch, Use(Item::kVeil, kIdOne));
  ASSERT_EQ(again.verdict, Verdict::kDuplicate);
  EXPECT_FALSE(again.serverToken);
}

TEST(ItemUseRulesRequestId, TheMixIsEcRulesWatchUsesMixForEveryItem) {
  // ec_rules.h draws the same id for the same (tick, pid, counter, item); the page below holds each item's counter at the value tried.
  for (const Item item : iu::kItems) {
    SCOPED_TRACE(iu::ItemWord(item));
    const std::size_t k = static_cast<std::size_t>(item);
    alignas(kPageAlignment) std::array<std::uint8_t, kEcPageBytes> page{};
    std::uint32_t seen[iu::kItems.size()] = {};
    nevr_ec::BasicState<int> state(nevr_ec::kAllTypes);
    nevr_ec::Store32(page.data() + nevr_ec::UseOf(static_cast<int>(k)), kCountA + static_cast<std::uint32_t>(k));
    nevr_ec::Use out[iu::kItems.size()] = {};
    ASSERT_EQ(nevr_ec::WatchUses(state, page.data(), seen, kTick, kPid, kEcNow100, out), 1);
    EXPECT_EQ(iu::DrawRequestId(kTick, kPid, kCountA + static_cast<std::uint32_t>(k), item), out[0].id);
  }
}

TEST(ItemUseRulesRequestId, TheMixConstantsAreEcRulesAndEachInputChangesTheId) {
  EXPECT_EQ(iu::kIdMixMultiplier, kEcMixMultiplier);
  EXPECT_EQ(iu::kIdMixProcessShift, kEcMixShift);
  const std::uint32_t base = iu::DrawRequestId(kTick, kPid, kCountA, Item::kPoint);
  EXPECT_NE(base, iu::DrawRequestId(kTickLater, kPid, kCountA, Item::kPoint));
  EXPECT_NE(base, iu::DrawRequestId(kTick, kPidOther, kCountA, Item::kPoint));
  EXPECT_NE(base, iu::DrawRequestId(kTick, kPid, kCountB, Item::kPoint));
  EXPECT_NE(base, iu::DrawRequestId(kTick, kPid, kCountA, Item::kOvercharge));
}

TEST(ItemUseRulesRequestId, AnIdOfZeroIsNeverDrawn) {
  // 0 ^ 0 ^ 3 ^ 3 is 0: the mix lands on the one value ADR section 5 refuses, and the draw answers the lowest id instead.
  const std::uint32_t three = static_cast<std::uint32_t>(Item::kOvercharge);
  EXPECT_EQ(iu::DrawRequestId(0, 0, three, Item::kOvercharge), iu::kMinRequestId);
  EXPECT_EQ(iu::DrawRequestId(0, 0, 0, Item::kVeil), iu::kMinRequestId);
  EXPECT_NE(iu::DrawRequestId(0, 0, 1, Item::kVeil), 0u);
}

TEST(ItemUseRulesUseWatcher, AMovedCounterIsOneUseOfItsItemAndNothingMovedIsNone) {
  for (const Item item : iu::kItems) {
    SCOPED_TRACE(iu::ItemWord(item));
    iu::UseCounters counters{};
    iu::UseWatcher watcher(counters);
    EXPECT_EQ(watcher.Observe(counters, kTick, kPid).count, 0u);
    counters[static_cast<std::size_t>(item)] = kCountA;
    const iu::UsePass pass = watcher.Observe(counters, kTick, kPid);
    ASSERT_EQ(pass.count, 1u);
    EXPECT_EQ(pass.uses[0].item, item);
    EXPECT_EQ(pass.uses[0].id, iu::DrawRequestId(kTick, kPid, kCountA, item));
    EXPECT_EQ(watcher.Observe(counters, kTickLater, kPid).count, 0u);  // the same value again is no new use
  }
}

TEST(ItemUseRulesUseWatcher, TheWatcherBeginsAtTheCountersItIsHandedSoEarlierUsesAreNone) {
  iu::UseCounters counters{kCountA, kCountB, kCountC, kCountD};
  iu::UseWatcher watcher(counters);
  EXPECT_EQ(watcher.Observe(counters, kTick, kPid).count, 0u);
}

TEST(ItemUseRulesUseWatcher, SeveralCountersMovingInOnePassAreOneUseEachInItemOrder) {
  iu::UseCounters counters{};
  iu::UseWatcher watcher(counters);
  counters = {kCountA, 0, kCountC, kCountD};
  const iu::UsePass pass = watcher.Observe(counters, kTick, kPid);
  ASSERT_EQ(pass.count, kThreeUses);
  EXPECT_EQ(pass.uses[0].item, Item::kVeil);
  EXPECT_EQ(pass.uses[1].item, Item::kTeleport);
  EXPECT_EQ(pass.uses[kThirdUse].item, Item::kOvercharge);
  EXPECT_EQ(pass.uses[1].id, iu::DrawRequestId(kTick, kPid, kCountC, Item::kTeleport));
  EXPECT_EQ(pass.uses[kThirdUse].id, iu::DrawRequestId(kTick, kPid, kCountD, Item::kOvercharge));
}

TEST(ItemUseRulesUseWatcher, ACounterThatMovedFarOrWrappedIsStillOneUse) {
  iu::UseCounters counters{};
  iu::UseWatcher watcher(counters);
  counters[0] = kCountC;  // 5000 uses between two passes: one request, as ec_rules.h WatchUses sends one
  ASSERT_EQ(watcher.Observe(counters, kTick, kPid).count, 1u);
  counters[0] = 0;  // the 32-bit counter wrapped around to where the watcher began
  EXPECT_EQ(watcher.Observe(counters, kTick, kPid).count, 1u);
}

TEST(ItemUseRulesRate, EachTypeIsBoundedTenForTenSecondsAsTheAdrSays) {
  EXPECT_EQ(iu::kRatePerWindow, kAdrRatePerWindow);
  EXPECT_EQ(iu::kRateWindowMs, kAdrRateWindowMs);
}

TEST(ItemUseRulesKind, EachTypesKindIsItsMessageNameWithoutThePrefix) {
  EXPECT_STREQ(iu::KindOf(kAdrItemUseType), "item_use");
  for (const ItemType& row : kItemTypes) {
    SCOPED_TRACE(row.word);
    EXPECT_STREQ(iu::KindOf(row.type), row.word);
    EXPECT_EQ(EchoVR::CSymbol64Hash((std::string(kKindPrefix) + row.word).c_str()), row.type);
  }
  EXPECT_EQ(EchoVR::CSymbol64Hash((std::string(kKindPrefix) + "item_use").c_str()), kAdrItemUseType);
  EXPECT_STREQ(iu::KindOf(kAdrDroneKilledType), "unknown");
  EXPECT_STREQ(iu::KindOf(kNoType), "unknown");
}
