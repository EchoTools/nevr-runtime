// Tests for combat/medigun: the codec of nevr_combat_medigun_beam (the client's request) and nevr_combat_medigun_state (the server's state)
// of docs/adr/0050-combat-message-schema.md section 4 (rows 7 and 8), the field bounds of section 5, the refusal tokens of section 3,
// and the rule that holds each owner's beam: the sequence read on 15 bits, the timeout of section 7 (Cat's OwnerOn, 2500 ms), and the
// admission of section 4. Every ADR literal is written here once and compared with the header's constant, so a header that drifts
// from the ADR fails a case.
#include "combat/medigun/medigun_rules.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mg = nevr_combat::medigun;

namespace {

// ADR 0050 literals. Section 5: slot 0 to 15, seq 0 to 32767.
constexpr std::uint32_t kAdrSlotCount = 16;
constexpr std::uint32_t kAdrMaxSlot = 15;
constexpr std::uint32_t kAdrMaxSeq = 32767;
// Section 1: a body is at most 1007 bytes.
constexpr std::size_t kAdrMaxBodyBytes = 1007;
// Section 7 (medigun_beam): a beam unheard for 2500 ms ends.
constexpr std::uint64_t kAdrBeamTimeoutMs = 2500;

// The bounds, and the values one step past each, that the decoder refuses.
constexpr std::uint32_t kFirstSlot = 0;
constexpr std::uint32_t kLastSlot = kAdrMaxSlot;
constexpr std::uint32_t kFirstSeq = 0;
constexpr std::uint32_t kLastSeq = kAdrMaxSeq;
constexpr std::uint32_t kSlotAboveRange = kAdrSlotCount;
constexpr std::uint32_t kSeqAboveRange = kAdrMaxSeq + 1;
constexpr std::size_t kOversizeBytes = kAdrMaxBodyBytes + 1;

// Times for the rule. The clock is handed in, so every case is exact.
constexpr std::uint64_t kStartMs = 1000;
constexpr std::uint64_t kOneMs = 1;
constexpr std::uint32_t kSlotA = 2;
constexpr std::uint64_t kRefreshOffsetMs = 1000;

// Sequences the rule cases use: the first accepted message is sequence 1, the second is kSecondSeq, and the stale cases start from
// kStaleBaseSeq and compare against kOlderSeq.
constexpr std::uint32_t kSecondSeq = 2;
constexpr std::uint32_t kStaleBaseSeq = 10;
constexpr std::uint32_t kOlderSeq = 9;

// The message's keys: slot, on and seq (section 4, rows 7 and 8).
constexpr std::size_t kBeamKeyCount = 3;

// ADR 0050 section 4, rows 7 and 8: the largest body of either message is 34 bytes (the longest value of each field: `on` false).
constexpr std::size_t kAdrLargestBeamBodyBytes = 34;

// Sequence cases on the 15-bit circle (section 5: 0 to 32767). Half the circle is 16384.
constexpr std::uint32_t kHalfCircle = 16384;
constexpr std::size_t kSeqCaseCount = 8;

// Admission cases: the three inputs of each admission, 2 by 2 by 2.
constexpr std::size_t kAdmitCaseCount = 8;

// The two codecs under test: the request and the state.
constexpr std::size_t kCodecCount = 2;

using DecodeFn = mg::Decoded<mg::Beam> (*)(std::string_view);
using EncodeFn = std::string (*)(const mg::Beam&);

struct Codec {
  const char* name;
  EncodeFn encode;
  DecodeFn decode;
};

constexpr std::array<Codec, kCodecCount> kCodecs{{
    {"medigun_beam", &mg::EncodeBeamRequest, &mg::DecodeBeamRequest},
    {"medigun_state", &mg::EncodeBeamState, &mg::DecodeBeamState},
}};

TEST(MedigunCodec, HeaderBoundsEqualTheAdrLiterals) {
  static_assert(mg::kSlotCount == kAdrSlotCount);
  static_assert(mg::kMaxSlot == kAdrMaxSlot);
  static_assert(mg::kMaxSeq == kAdrMaxSeq);
  static_assert(mg::kMaxBodyBytes == kAdrMaxBodyBytes);
  static_assert(mg::kBeamTimeoutMs == kAdrBeamTimeoutMs);
  SUCCEED();
}

TEST(MedigunCodec, RoundTripsBothMessagesAtEveryBound) {
  for (const Codec& codec : kCodecs) {
    for (const std::uint32_t slot : {kFirstSlot, kLastSlot}) {
      for (const std::uint32_t seq : {kFirstSeq, kLastSeq}) {
        for (const bool on : {true, false}) {
          const mg::Beam sent{slot, on, seq};
          const std::string body = codec.encode(sent);
          ASSERT_FALSE(body.empty()) << codec.name;
          const auto got = codec.decode(body);
          ASSERT_TRUE(got.ok()) << codec.name << " refused " << mg::RefusalName(got.refusal);
          EXPECT_EQ(got.value.slot, slot) << codec.name;
          EXPECT_EQ(got.value.on, on) << codec.name;
          EXPECT_EQ(got.value.seq, seq) << codec.name;
        }
      }
    }
  }
}

TEST(MedigunCodec, EveryEncoderOutputParsesAsAJsonObjectWithTheThreeKeys) {
  for (const Codec& codec : kCodecs) {
    const std::string body = codec.encode(mg::Beam{kLastSlot, true, kLastSeq});
    ASSERT_FALSE(body.empty()) << codec.name;
    const nlohmann::json parsed = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
    ASSERT_FALSE(parsed.is_discarded()) << codec.name;
    ASSERT_TRUE(parsed.is_object()) << codec.name;
    EXPECT_EQ(parsed.size(), kBeamKeyCount) << codec.name;
    EXPECT_TRUE(parsed.at("slot").is_number_unsigned()) << codec.name;
    EXPECT_TRUE(parsed.at("on").is_boolean()) << codec.name;
    EXPECT_TRUE(parsed.at("seq").is_number_unsigned()) << codec.name;
    EXPECT_EQ(parsed.at("slot").get<std::uint32_t>(), kLastSlot) << codec.name;
    EXPECT_EQ(parsed.at("seq").get<std::uint32_t>(), kLastSeq) << codec.name;
  }
}

TEST(MedigunCodec, EncoderRefusesWhatTheDecoderWouldRefuse) {
  for (const Codec& codec : kCodecs) {
    EXPECT_TRUE(codec.encode(mg::Beam{kSlotAboveRange, true, kFirstSeq}).empty()) << codec.name;
    EXPECT_TRUE(codec.encode(mg::Beam{kFirstSlot, true, kSeqAboveRange}).empty()) << codec.name;
  }
}

// The largest body is measured, not assumed: every bound and both flag values are encoded, and the longest is the ADR's 34 bytes,
// for both encoders, and inside the 1007-byte bound.
TEST(MedigunCodec, LargestBodyIsTheAdrLiteralForBothEncoders) {
  for (const Codec& codec : kCodecs) {
    std::size_t largest = 0;
    for (const std::uint32_t slot : {kFirstSlot, kLastSlot}) {
      for (const std::uint32_t seq : {kFirstSeq, kLastSeq}) {
        for (const bool on : {true, false}) {
          const std::string body = codec.encode(mg::Beam{slot, on, seq});
          ASSERT_FALSE(body.empty()) << codec.name;
          if (body.size() > largest) largest = body.size();
        }
      }
    }
    EXPECT_EQ(largest, kAdrLargestBeamBodyBytes) << codec.name;
    EXPECT_LE(largest, kAdrMaxBodyBytes) << codec.name;
  }
}

// One row per refusal token. A body that is not JSON is bad_body; one that is valid JSON but not an object is bad_body too.
struct Row {
  const char* name;
  std::string body;
  mg::Refusal want;
};

std::vector<Row> RefusalRows() {
  return {
      {"empty", "", mg::Refusal::kEmpty},
      {"oversize", std::string(kOversizeBytes, ' '), mg::Refusal::kOversize},
      {"not_json", "slot", mg::Refusal::kBadBody},
      {"not_an_object", "[0,true,0]", mg::Refusal::kBadBody},
      {"missing_slot", R"({"on":true,"seq":0})", mg::Refusal::kMissingField},
      {"missing_on", R"({"slot":0,"seq":0})", mg::Refusal::kMissingField},
      {"missing_seq", R"({"slot":0,"on":true})", mg::Refusal::kMissingField},
      {"slot_is_a_string", R"({"slot":"0","on":true,"seq":0})", mg::Refusal::kWrongType},
      {"slot_is_a_float", R"({"slot":1.5,"on":true,"seq":0})", mg::Refusal::kWrongType},
      {"on_is_an_integer", R"({"slot":0,"on":1,"seq":0})", mg::Refusal::kWrongType},
      {"on_is_a_string", R"({"slot":0,"on":"true","seq":0})", mg::Refusal::kWrongType},
      {"seq_is_a_bool", R"({"slot":0,"on":true,"seq":false})", mg::Refusal::kWrongType},
      {"seq_is_a_float", R"({"slot":0,"on":true,"seq":3.0})", mg::Refusal::kWrongType},
      {"slot_above_15", R"({"slot":16,"on":true,"seq":0})", mg::Refusal::kOutOfRange},
      {"slot_minus_one", R"({"slot":-1,"on":true,"seq":0})", mg::Refusal::kWrongType},
      {"seq_above_32767", R"({"slot":0,"on":true,"seq":32768})", mg::Refusal::kOutOfRange},
      {"seq_minus_one", R"({"slot":0,"on":true,"seq":-1})", mg::Refusal::kWrongType},
      {"seq_u64_max", R"({"slot":0,"on":true,"seq":18446744073709551615})", mg::Refusal::kOutOfRange},
      {"extra_key", R"({"slot":0,"on":true,"seq":0,"pause":true})", mg::Refusal::kUnknownField},
  };
}

TEST(MedigunCodec, EveryRefusalTokenHasItsCase) {
  for (const Codec& codec : kCodecs) {
    for (const Row& row : RefusalRows()) {
      const auto got = codec.decode(row.body);
      EXPECT_EQ(got.refusal, row.want) << codec.name << " " << row.name << " got " << mg::RefusalName(got.refusal);
      EXPECT_FALSE(got.ok()) << codec.name << " " << row.name;
    }
  }
}

TEST(MedigunCodec, RefusalNamesAreTheAdrTokens) {
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kEmpty), "empty");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kOversize), "oversize");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kBadBody), "bad_body");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kMissingField), "missing_field");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kWrongType), "wrong_type");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kOutOfRange), "out_of_range");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kUnknownField), "unknown_field");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kWrongSender), "wrong_sender");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kNotForServer), "not_for_server");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kNotForClient), "not_for_client");
  EXPECT_STREQ(mg::RefusalName(mg::Refusal::kMedigunOff), "medigun_off");
}

TEST(MedigunCodec, BodyAtTheBoundIsTakenAndOneByteMoreIsRefused) {
  const std::string base = R"({"slot":15,"on":true,"seq":32767})";
  ASSERT_LT(base.size(), kAdrMaxBodyBytes);
  // JSON allows trailing whitespace, so padding a valid body to the bound keeps it valid.
  const std::string atBound = base + std::string(kAdrMaxBodyBytes - base.size(), ' ');
  ASSERT_EQ(atBound.size(), kAdrMaxBodyBytes);
  const std::string overBound = atBound + ' ';
  for (const Codec& codec : kCodecs) {
    EXPECT_TRUE(codec.decode(atBound).ok()) << codec.name;
    EXPECT_EQ(codec.decode(overBound).refusal, mg::Refusal::kOversize) << codec.name;
  }
}

TEST(MedigunRule, SequenceIsNewerOnTheFifteenBitCircle) {
  struct SeqCase {
    std::uint32_t seq;
    std::uint32_t last;
    bool newer;
  };
  constexpr std::array<SeqCase, kSeqCaseCount> kCases{{
      {1, 0, true},
      {0, 0, false},                        // equal: no effect
      {0, kAdrMaxSeq, true},                // the wrap: 0 comes after 32767
      {kAdrMaxSeq, 0, false},               // and 32767 comes before 0
      {kHalfCircle - 1, 0, true},           // the furthest ahead still read as newer
      {kHalfCircle, 0, false},              // exactly half a circle is not newer
      {0, kHalfCircle, false},              // the same ambiguity from the other side
      {kLastSeq, kFirstSeq + kOneMs, false},
  }};
  for (const SeqCase& c : kCases) {
    EXPECT_EQ(mg::SeqNewer(c.seq, c.last), c.newer) << "seq " << c.seq << " last " << c.last;
  }
}

TEST(MedigunRule, OnThenOff) {
  mg::BeamBook book;
  EXPECT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_TRUE(book.On(kSlotA, kStartMs));
  EXPECT_EQ(book.Apply(kSlotA, false, kSecondSeq, kStartMs + kOneMs), mg::Effect::kOff);
  EXPECT_FALSE(book.On(kSlotA, kStartMs + kOneMs));
}

TEST(MedigunRule, StaleOrEqualSequenceHasNoEffect) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, kStaleBaseSeq, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Apply(kSlotA, false, kOlderSeq, kStartMs + kOneMs), mg::Effect::kStale);
  EXPECT_TRUE(book.On(kSlotA, kStartMs + kOneMs));
  EXPECT_EQ(book.Apply(kSlotA, true, kStaleBaseSeq, kStartMs + kOneMs), mg::Effect::kStale);
  // A stale on did not renew the beam: it still ends at the timeout measured from the accepted message.
  EXPECT_EQ(book.Tick(kStartMs + kAdrBeamTimeoutMs), std::size_t{1});
  EXPECT_FALSE(book.On(kSlotA, kStartMs + kAdrBeamTimeoutMs));
}

TEST(MedigunRule, SequenceWrapsFromTheTopOfTheCircle) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, kLastSeq, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Apply(kSlotA, false, kFirstSeq, kStartMs + kOneMs), mg::Effect::kOff);
  EXPECT_EQ(book.Apply(kSlotA, true, kLastSeq, kStartMs + kOneMs + kOneMs), mg::Effect::kStale);
}

TEST(MedigunRule, TimeoutTurnsABeamOffAtExactlyTheBoundary) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Tick(kStartMs + kAdrBeamTimeoutMs - kOneMs), std::size_t{0});
  EXPECT_TRUE(book.On(kSlotA, kStartMs + kAdrBeamTimeoutMs - kOneMs));
  EXPECT_EQ(book.Tick(kStartMs + kAdrBeamTimeoutMs), std::size_t{1});
  EXPECT_FALSE(book.On(kSlotA, kStartMs + kAdrBeamTimeoutMs));
}

TEST(MedigunRule, ARefreshingOnRenewsTheTimeout) {
  mg::BeamBook book;
  constexpr std::uint64_t kRefreshMs = kStartMs + kRefreshOffsetMs;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Apply(kSlotA, true, kSecondSeq, kRefreshMs), mg::Effect::kRefreshed);
  EXPECT_EQ(book.Tick(kStartMs + kAdrBeamTimeoutMs), std::size_t{0});
  EXPECT_EQ(book.Tick(kRefreshMs + kAdrBeamTimeoutMs), std::size_t{1});
}

TEST(MedigunRule, AnOnAfterTheTimeoutStartsAgain) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  // The beam expired and no Tick ran: the next on is an on, not a refresh of an expired beam.
  EXPECT_EQ(book.Apply(kSlotA, true, kSecondSeq, kStartMs + kAdrBeamTimeoutMs), mg::Effect::kOn);
}

TEST(MedigunRule, ABackwardsClockDoesNotEndABeam) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Tick(kStartMs - kOneMs), std::size_t{0});
  EXPECT_TRUE(book.On(kSlotA, kStartMs - kOneMs));
}

TEST(MedigunRule, SlotsKeepTheirOwnBeams) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kFirstSlot, true, 1, kStartMs), mg::Effect::kOn);
  ASSERT_EQ(book.Apply(kLastSlot, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_EQ(book.Apply(kFirstSlot, false, kSecondSeq, kStartMs), mg::Effect::kOff);
  EXPECT_FALSE(book.On(kFirstSlot, kStartMs));
  EXPECT_TRUE(book.On(kLastSlot, kStartMs));
  EXPECT_EQ(book.Apply(kSlotAboveRange, true, 1, kStartMs), mg::Effect::kNoSlot);
}

// A book with the memory after its sixteen slots made visible: `beyond` is the record a read one past the last slot would reach
// (the book is exactly the sixteen slots, so `beyond` starts where slot 16 would). It holds a beam that is on and unexpired, so
// an On that read past the array would answer true. The static_assert pins the layout the case relies on.
struct BookWithTrailer {
  mg::BeamBook book;
  mg::BeamBook::Slot beyond{};
};
static_assert(sizeof(mg::BeamBook) == mg::kSlotCount * sizeof(mg::BeamBook::Slot),
              "the book is the sixteen slots, so the trailer follows the last one");

// The slot as a caller hands it in at run time. A constant slot would let the compiler fold an access past the array and reject it
// at build time (-Werror), so the case reads the value through a volatile and the access is made at run time.
std::uint32_t SlotFromTheCaller(std::uint32_t slot) {
  volatile std::uint32_t handed = slot;
  return handed;
}

TEST(MedigunRule, OnAboveTheLastSlotIsOffAndReadsNothingPastTheArray) {
  BookWithTrailer held;
  held.beyond = mg::BeamBook::Slot{/*seen=*/true, /*on=*/true, /*seq=*/kSecondSeq, /*lastMs=*/kStartMs};
  // The book is reached through a volatile pointer, so the compiler cannot see its contents and fold the read past the array into
  // the zeros of the slots it can see.
  BookWithTrailer* volatile handle = &held;
  mg::BeamBook& book = handle->book;
  EXPECT_FALSE(book.On(SlotFromTheCaller(kSlotAboveRange), kStartMs));
  EXPECT_FALSE(book.On(SlotFromTheCaller(kSlotAboveRange + 1), kStartMs));
  EXPECT_EQ(book.Apply(SlotFromTheCaller(kSlotAboveRange), true, 1, kStartMs), mg::Effect::kNoSlot);
}

TEST(MedigunRule, OnReadsTheTimeoutWithoutATick) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  EXPECT_TRUE(book.On(kSlotA, kStartMs + kAdrBeamTimeoutMs - kOneMs));
  EXPECT_FALSE(book.On(kSlotA, kStartMs + kAdrBeamTimeoutMs));
}

TEST(MedigunRule, ABeamEndedByTickStaysOffWhenTheClockReadsEarlier) {
  mg::BeamBook book;
  ASSERT_EQ(book.Apply(kSlotA, true, 1, kStartMs), mg::Effect::kOn);
  ASSERT_EQ(book.Tick(kStartMs + kAdrBeamTimeoutMs), std::size_t{1});
  // Ended is ended: a clock that reads earlier than the last message does not bring the beam back.
  EXPECT_FALSE(book.On(kSlotA, kStartMs));
}

// One admission case: the role that receives the message, the host's Admit for that role, the gate, and the refusal it must give.
struct AdmitCase {
  mg::Role role;
  bool senderAdmitted;
  bool gateOn;
  mg::Refusal want;
};

// Every combination of the three inputs, so each pair of refusals is pinned in the order ADR 0050 section 4 gives (the sender, then
// the direction, then the gate), both where the pair conflicts and where only one of them holds.
constexpr std::array<AdmitCase, kAdmitCaseCount> kRequestCases{{
    {mg::Role::kServer, true, true, mg::Refusal::kNone},
    {mg::Role::kServer, true, false, mg::Refusal::kMedigunOff},
    {mg::Role::kServer, false, true, mg::Refusal::kWrongSender},
    {mg::Role::kServer, false, false, mg::Refusal::kWrongSender},   // the sender before the gate
    {mg::Role::kClient, true, true, mg::Refusal::kNotForClient},
    {mg::Role::kClient, true, false, mg::Refusal::kNotForClient},   // the direction before the gate
    {mg::Role::kClient, false, true, mg::Refusal::kWrongSender},    // the sender before the direction
    {mg::Role::kClient, false, false, mg::Refusal::kWrongSender},   // the sender before both
}};

constexpr std::array<AdmitCase, kAdmitCaseCount> kStateCases{{
    {mg::Role::kClient, true, true, mg::Refusal::kNone},
    {mg::Role::kClient, true, false, mg::Refusal::kMedigunOff},
    {mg::Role::kClient, false, true, mg::Refusal::kWrongSender},
    {mg::Role::kClient, false, false, mg::Refusal::kWrongSender},   // the sender before the gate
    {mg::Role::kServer, true, true, mg::Refusal::kNotForServer},
    {mg::Role::kServer, true, false, mg::Refusal::kNotForServer},   // the direction before the gate
    {mg::Role::kServer, false, true, mg::Refusal::kWrongSender},    // the sender before the direction
    {mg::Role::kServer, false, false, mg::Refusal::kWrongSender},   // the sender before both
}};

TEST(MedigunRule, AdmitBeamRequestTakesTheSenderBeforeTheDirectionAndTheGate) {
  for (std::size_t i = 0; i < kRequestCases.size(); ++i) {
    const AdmitCase& c = kRequestCases[i];
    EXPECT_EQ(mg::AdmitBeamRequest(c.role, c.senderAdmitted, c.gateOn), c.want) << "request row " << i;
  }
}

TEST(MedigunRule, AdmitBeamStateTakesTheSenderBeforeTheDirectionAndTheGate) {
  for (std::size_t i = 0; i < kStateCases.size(); ++i) {
    const AdmitCase& c = kStateCases[i];
    EXPECT_EQ(mg::AdmitBeamState(c.role, c.senderAdmitted, c.gateOn), c.want) << "state row " << i;
  }
}

}  // namespace
