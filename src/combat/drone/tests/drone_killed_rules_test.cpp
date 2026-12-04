// Tests for combat/drone/drone_killed_rules.h: the drone_killed codec (docs/adr/0050-combat-message-schema.md section 4 row 6,
// sections 2, 3 and 5) and the kill rule (section 3's "Idempotent", section 4's "server to all"). The codec is checked by round
// trip, by parsing every encoder output with nlohmann::json, and by each refusal token; the rule by its applied, duplicate and
// refused outcomes, the 16-bit wrap of the kill number, and the bounded ring. The literals below are the ADR's values, written
// here once more; the SDK's bound is compared with its literal, not with itself.
#include "combat/drone/drone_killed_rules.h"
#include "combat/drone/drone_kill_targets.h"
#include "combat/tests/combat_host_fake.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dk = nevr_drone_killed;

namespace {

// ADR 0050 section 1 and 2: the typed body bound (kBroadcastMaxBody), the largest body of this message (section 4 row 6), the
// bound of the kill ring (section 3, "Idempotent") and the value range (section 5).
constexpr std::size_t kAdrBodyBytes = 1007;
constexpr std::size_t kAdrLargestBodyBytes = 28;
constexpr std::size_t kAdrRememberedKills = 32;
constexpr std::uint32_t kAdrMaxValue = 65535;
// ADR 0050 section 4 row 6 and section 5: the body has exactly two fields, `kill` and `drone`, and no other key.
constexpr std::size_t kAdrBodyFields = 2;

// Peers for the rule: the server's authority peer and a peer that is not it.
constexpr std::uint64_t kAuthority = 0x5a17;
constexpr std::uint64_t kOtherPeer = 0x9c42;

// The kill numbers and drone indexes the rule cases send.
constexpr std::uint32_t kFirstKill = 7;
constexpr std::uint32_t kSecondKill = 8;
constexpr std::uint32_t kRefusedKill = 11;
constexpr std::uint32_t kDrone = 3;
constexpr std::uint32_t kRefusedDrone = 4;

struct Pair {
  std::uint32_t kill;
  std::uint32_t drone;
};

// Values across the range, the two bounds included.
constexpr std::array<Pair, 6> kPairs{{
    {0, 0},
    {0, kAdrMaxValue},
    {kAdrMaxValue, 0},
    {kAdrMaxValue, kAdrMaxValue},
    {1, 2},
    {12345, 678},
}};

// The refusal tokens of the body, each with the spelling the host's RefusalName and ADR 0050 section 3 give it.
struct TokenName {
  dk::Refusal refusal;
  const char* token;
};
constexpr std::array<TokenName, 10> kTokenNames{{
    {dk::Refusal::kNone, "none"},
    {dk::Refusal::kEmpty, "empty"},
    {dk::Refusal::kOversize, "oversize"},
    {dk::Refusal::kBadBody, "bad_body"},
    {dk::Refusal::kUnknownField, "unknown_field"},
    {dk::Refusal::kMissingField, "missing_field"},
    {dk::Refusal::kWrongType, "wrong_type"},
    {dk::Refusal::kOutOfRange, "out_of_range"},
    {dk::Refusal::kWrongSender, "wrong_sender"},
    {dk::Refusal::kNotForServer, "not_for_server"},
}};

// A body that breaks one rule, and the refusal it must get.
struct BodyCase {
  const char* name;
  std::string body;
  dk::Refusal want;
};

const std::array<BodyCase, 25> kBodyCases{{
    {"not_json", "{", dk::Refusal::kBadBody},
    {"array", R"([1,2])", dk::Refusal::kBadBody},
    {"number", "5", dk::Refusal::kBadBody},
    {"null", "null", dk::Refusal::kBadBody},
    {"unterminated_object", R"({"kill":1,"drone":2)", dk::Refusal::kBadBody},
    {"unknown_key", R"({"kill":1,"drone":2,"extra":3})", dk::Refusal::kUnknownField},
    {"unknown_key_capitalised", R"({"kill":1,"drone":2,"Kill":3})", dk::Refusal::kUnknownField},
    {"missing_drone", R"({"kill":1})", dk::Refusal::kMissingField},
    {"missing_kill", R"({"drone":1})", dk::Refusal::kMissingField},
    {"empty_object", "{}", dk::Refusal::kMissingField},
    {"kill_string", R"({"kill":"1","drone":2})", dk::Refusal::kWrongType},
    {"kill_float", R"({"kill":1.5,"drone":2})", dk::Refusal::kWrongType},
    {"kill_whole_float", R"({"kill":1.0,"drone":2})", dk::Refusal::kWrongType},
    {"kill_bool", R"({"kill":true,"drone":2})", dk::Refusal::kWrongType},
    {"kill_null", R"({"kill":null,"drone":2})", dk::Refusal::kWrongType},
    {"drone_array", R"({"kill":1,"drone":[2]})", dk::Refusal::kWrongType},
    {"drone_object", R"({"kill":1,"drone":{}})", dk::Refusal::kWrongType},
    {"drone_string", R"({"kill":1,"drone":"2"})", dk::Refusal::kWrongType},
    {"kill_minus_one", R"({"kill":-1,"drone":2})", dk::Refusal::kWrongType},
    {"drone_minus_one", R"({"kill":1,"drone":-1})", dk::Refusal::kWrongType},
    {"kill_above_range", R"({"kill":65536,"drone":2})", dk::Refusal::kOutOfRange},
    {"drone_above_range", R"({"kill":1,"drone":65536})", dk::Refusal::kOutOfRange},
    {"kill_huge", R"({"kill":18446744073709551615,"drone":2})", dk::Refusal::kOutOfRange},
    {"kill_minus_huge", R"({"kill":-9223372036854775808,"drone":2})", dk::Refusal::kWrongType},
    {"drone_huge", R"({"kill":1,"drone":18446744073709551616})", dk::Refusal::kWrongType},
}};

}  // namespace

// ---- the game event the message reports (ReVault project echovr, echovr.exe: node 100895252 for 0x140ccf3a0, node 100895203 for
// ProcessDamageServer 0x140d29770). The literals are the bytes and addresses as read there, written here once more.

namespace {

// The death announcement, and the three call sites that reach it (searched all 1,041 binaries for `CALL 0x140ccf3a0`).
constexpr std::uint64_t kReadDeathAnnouncementVa = 0x140ccf3a0;
constexpr std::size_t kReadDeathAnnouncementCallers = 3;
// ProcessDamageServer's slot read: MOVZX EDX,DX at 0x140d297a5.
constexpr std::uint64_t kReadMovzxVa = 0x140d297a5;
constexpr std::array<std::uint8_t, 3> kReadMovzxBytes = {0x0f, 0xb7, 0xd2};
// The x86 encoding the bytes are read against: 0f b7 is MOVZX r32,r/m16; ModRM mod 3 is a register operand, register 2 is EDX/DX.
constexpr std::uint8_t kMovzxR32Rm16First = 0x0f;
constexpr std::uint8_t kMovzxR32Rm16Second = 0xb7;
constexpr unsigned kModRmModShift = 6;
constexpr unsigned kModRmRegShift = 3;
constexpr std::uint8_t kModRmFieldMask = 0x7;
constexpr std::uint8_t kModRmModMask = 0x3;
constexpr std::uint8_t kModRegister = 3;
constexpr std::uint8_t kRegEdx = 2;
constexpr unsigned kWordBits = 16;
constexpr std::size_t kModRmByte = 2;  // the third byte: 0f b7 <ModRM>

}  // namespace

TEST(DroneKilledGame, TheReportedEventIsTheDeathAnnouncementOfThePcTable) {
  EXPECT_EQ(dk::game::kDeathAnnouncementVa, kReadDeathAnnouncementVa);
  EXPECT_EQ(dk::game::kDeathAnnouncementVa, nevr_combat_drone_kill::kDeathNotify.va);
  ASSERT_EQ(nevr_combat_drone_kill::kDeathNotifySites.size(), kReadDeathAnnouncementCallers);
  for (const auto& site : nevr_combat_drone_kill::kDeathNotifySites) {
    EXPECT_EQ(site.callee, dk::game::kDeathAnnouncementVa);
    EXPECT_TRUE(nevr_combat_drone_kill::CallDecodes(site));
  }
}

TEST(DroneKilledGame, TheSlotNumberIsTheHandlesLowSixteenBitsAndFillsTheDroneRange) {
  EXPECT_EQ(dk::game::kSlotIndexMovzxVa, kReadMovzxVa);
  EXPECT_EQ(dk::game::kSlotIndexMovzx, kReadMovzxBytes);
  // MOVZX r32, r/m16 in its register form, destination EDX and source DX: a 16-bit read of the handle register.
  EXPECT_EQ(dk::game::kSlotIndexMovzx[0], kMovzxR32Rm16First);
  EXPECT_EQ(dk::game::kSlotIndexMovzx[1], kMovzxR32Rm16Second);
  const std::uint8_t modrm = dk::game::kSlotIndexMovzx[kModRmByte];
  EXPECT_EQ((modrm >> kModRmModShift) & kModRmModMask, kModRegister);
  EXPECT_EQ((modrm >> kModRmRegShift) & kModRmFieldMask, kRegEdx);
  EXPECT_EQ(modrm & kModRmFieldMask, kRegEdx);
  EXPECT_EQ(dk::game::kSlotIndexBits, kWordBits);
  // The drone field's range is the slot number's: 0 to 2^16 - 1, the ADR's value.
  EXPECT_EQ(static_cast<std::uint64_t>(dk::kMaxValue) + 1, std::uint64_t{1} << dk::game::kSlotIndexBits);
  EXPECT_EQ(dk::kMaxValue, kAdrMaxValue);
}

// ---- the codec ------------------------------------------------------------------------------------------------------------

TEST(DroneKilledCodec, TheBodyBoundIsTheSdkValueOfTheAdr) {
  EXPECT_EQ(dk::kMaxBodyBytes, kAdrBodyBytes);
}

TEST(DroneKilledCodec, TheLargestBodyIsTheAdrValue) {
  EXPECT_EQ(dk::kLargestBodyBytes, kAdrLargestBodyBytes);
  EXPECT_EQ(dk::EncodeDroneKilled(kAdrMaxValue, kAdrMaxValue).size(), kAdrLargestBodyBytes);
}

TEST(DroneKilledCodec, TheRefusalTokensAreTheHostsSpellings) {
  for (const TokenName& row : kTokenNames) {
    EXPECT_EQ(std::string(dk::RefusalName(row.refusal)), row.token);
  }
}

TEST(DroneKilledCodec, EveryEncodedBodyParsesAsJsonWithBothFields) {
  for (const Pair& p : kPairs) {
    const std::string body = dk::EncodeDroneKilled(p.kill, p.drone);
    ASSERT_FALSE(body.empty());
    const nlohmann::json json = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
    ASSERT_TRUE(json.is_object()) << body;
    EXPECT_EQ(json.size(), kAdrBodyFields) << body;
    EXPECT_EQ(json.at("kill").get<std::uint32_t>(), p.kill) << body;
    EXPECT_EQ(json.at("drone").get<std::uint32_t>(), p.drone) << body;
  }
}

TEST(DroneKilledCodec, EveryEncodedBodyDecodesToItsValues) {
  for (const Pair& p : kPairs) {
    const std::string body = dk::EncodeDroneKilled(p.kill, p.drone);
    const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(body);
    EXPECT_EQ(got.refusal, dk::Refusal::kNone) << body;
    EXPECT_EQ(got.message.kill, p.kill) << body;
    EXPECT_EQ(got.message.drone, p.drone) << body;
  }
}

TEST(DroneKilledCodec, EachBitOfEachFieldRoundTripsOnItsOwn) {
  // Every bit of the 16-bit range, set alone in each field: a shift or a mask that drops or moves a bit shows here.
  constexpr std::uint32_t kBits = 16;
  for (std::uint32_t bit = 0; bit < kBits; ++bit) {
    const std::uint32_t one = std::uint32_t{1} << bit;
    for (const Pair p : {Pair{one, 0}, Pair{0, one}}) {
      const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(dk::EncodeDroneKilled(p.kill, p.drone));
      ASSERT_EQ(got.refusal, dk::Refusal::kNone) << "bit " << bit;
      EXPECT_EQ(got.message.kill, p.kill) << "bit " << bit;
      EXPECT_EQ(got.message.drone, p.drone) << "bit " << bit;
    }
  }
}

TEST(DroneKilledCodec, EncodeRefusesAValueAboveTheRange) {
  EXPECT_TRUE(dk::EncodeDroneKilled(kAdrMaxValue + 1, 0).empty());
  EXPECT_TRUE(dk::EncodeDroneKilled(0, kAdrMaxValue + 1).empty());
}

TEST(DroneKilledDecode, AnEmptyBodyIsEmpty) {
  EXPECT_EQ(dk::DecodeDroneKilled("").refusal, dk::Refusal::kEmpty);
}

TEST(DroneKilledDecode, ABodyOfTheBoundIsAcceptedAndOneByteOverIsOversize) {
  const std::string body = R"({"kill":1,"drone":2})";
  const std::string atBound = body + std::string(kAdrBodyBytes - body.size(), ' ');
  const std::string overBound = body + std::string(kAdrBodyBytes + 1 - body.size(), ' ');
  ASSERT_EQ(atBound.size(), kAdrBodyBytes);
  ASSERT_EQ(overBound.size(), kAdrBodyBytes + 1);
  EXPECT_EQ(dk::DecodeDroneKilled(atBound).refusal, dk::Refusal::kNone);
  EXPECT_EQ(dk::DecodeDroneKilled(overBound).refusal, dk::Refusal::kOversize);
}

TEST(DroneKilledDecode, EachBrokenBodyGetsItsOwnToken) {
  for (const BodyCase& c : kBodyCases) {
    SCOPED_TRACE(c.name);
    const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(c.body);
    EXPECT_EQ(got.refusal, c.want) << c.body;
  }
}

TEST(DroneKilledDecode, ARefusedBodyCarriesNoValue) {
  const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(R"({"kill":1,"drone":65536})");
  EXPECT_EQ(got.refusal, dk::Refusal::kOutOfRange);
  EXPECT_EQ(got.message.kill, 0u);
  EXPECT_EQ(got.message.drone, 0u);
}

// ---- the kill rule --------------------------------------------------------------------------------------------------------

TEST(DroneKilledRule, AKillFromTheAuthorityIsAppliedOnce) {
  dk::KillLedger ledger;
  const dk::Decision first = ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kFirstKill, kDrone});
  EXPECT_EQ(first.outcome, dk::Decision::Outcome::kApplied);
  EXPECT_EQ(first.refusal, dk::Refusal::kNone);
  EXPECT_EQ(first.message.kill, kFirstKill);
  EXPECT_EQ(first.message.drone, kDrone);

  const dk::Decision repeat = ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kFirstKill, kDrone});
  EXPECT_EQ(repeat.outcome, dk::Decision::Outcome::kDuplicate);
  EXPECT_EQ(repeat.refusal, dk::Refusal::kNone);
}

TEST(DroneKilledRule, ADifferentKillNumberIsAppliedAfterAnother) {
  dk::KillLedger ledger;
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kFirstKill, kDrone}).outcome,
            dk::Decision::Outcome::kApplied);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kSecondKill, kDrone}).outcome,
            dk::Decision::Outcome::kApplied);
}

TEST(DroneKilledRule, AKillFromAnotherPeerIsRefusedAsWrongSender) {
  dk::KillLedger ledger;
  const dk::Decision got = ledger.Decide(dk::Role::kClient, kOtherPeer, kAuthority, dk::DroneKilled{kRefusedKill, kRefusedDrone});
  EXPECT_EQ(got.outcome, dk::Decision::Outcome::kRefused);
  EXPECT_EQ(got.refusal, dk::Refusal::kWrongSender);
}

TEST(DroneKilledRule, AKillWithNoAuthorityYetIsRefusedAsWrongSender) {
  dk::KillLedger ledger;
  const dk::Decision got = ledger.Decide(dk::Role::kClient, kAuthority, std::nullopt, dk::DroneKilled{kRefusedKill, kRefusedDrone});
  EXPECT_EQ(got.outcome, dk::Decision::Outcome::kRefused);
  EXPECT_EQ(got.refusal, dk::Refusal::kWrongSender);
}

TEST(DroneKilledRule, ARefusedKillLeavesNoMemoryBehind) {
  dk::KillLedger ledger;
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kOtherPeer, kAuthority, dk::DroneKilled{kRefusedKill, kRefusedDrone}).outcome,
            dk::Decision::Outcome::kRefused);
  // The authority's kill 11 is the first one this client has acted on: the refused copy did not take its place.
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kRefusedKill, kRefusedDrone}).outcome,
            dk::Decision::Outcome::kApplied);
}

TEST(DroneKilledRule, TheOldestOfTheLastKillsIsStillADuplicate) {
  // The ring holds the last kAdrRememberedKills kill numbers: after kills 0..31 the oldest, 0, is still in it, so 0 again is a
  // duplicate. A ring of 31 would have forgotten it and applied it again.
  dk::KillLedger ledger;
  for (std::uint32_t kill = 0; kill < kAdrRememberedKills; ++kill) {
    ASSERT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kill, 0}).outcome,
              dk::Decision::Outcome::kApplied);
  }
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{0, 0}).outcome,
            dk::Decision::Outcome::kDuplicate);
}

TEST(DroneKilledRule, AServerDoesNotTakeThisMessage) {
  dk::KillLedger ledger;
  const dk::Decision got = ledger.Decide(dk::Role::kServer, kAuthority, kAuthority, dk::DroneKilled{kFirstKill, kDrone});
  EXPECT_EQ(got.outcome, dk::Decision::Outcome::kRefused);
  EXPECT_EQ(got.refusal, dk::Refusal::kNotForServer);
}

TEST(DroneKilledRule, EveryKillNumberOfTheSixteenBitsIsAppliedOnce) {
  dk::KillLedger ledger;
  for (std::uint32_t kill = 0; kill <= kAdrMaxValue; ++kill) {
    const dk::Decision got = ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kill, 0});
    ASSERT_EQ(got.outcome, dk::Decision::Outcome::kApplied) << kill;
  }
}

TEST(DroneKilledRule, AfterKillNumber65535TheNumberZeroIsAppliedAsANewKill) {
  // The server's kill count is 16 bits on the wire (its low 16 bits), so the number after 65535 is 0. The 0 after the wrap is a
  // new kill and is applied; a repeat of either number right after its own use is a duplicate.
  dk::KillLedger ledger;
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kAdrMaxValue, 0}).outcome,
            dk::Decision::Outcome::kApplied);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{0, 0}).outcome,
            dk::Decision::Outcome::kApplied);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kAdrMaxValue, 0}).outcome,
            dk::Decision::Outcome::kDuplicate);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{0, 0}).outcome,
            dk::Decision::Outcome::kDuplicate);
}

TEST(DroneKilledRule, AKillNumberThatLeftTheRingIsAppliedAgain) {
  // The ring holds the last kAdrRememberedKills kill numbers (ADR section 3). Kill 0 is the first one applied; after 32 more
  // distinct kills it has left the ring and is applied again, while kill 32 is still in it.
  dk::KillLedger ledger;
  for (std::uint32_t kill = 0; kill < kAdrRememberedKills; ++kill) {
    ASSERT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{kill, 0}).outcome,
              dk::Decision::Outcome::kApplied);
  }
  ASSERT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority,
                          dk::DroneKilled{static_cast<std::uint32_t>(kAdrRememberedKills), 0})
                .outcome,
            dk::Decision::Outcome::kApplied);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority, dk::DroneKilled{0, 0}).outcome,
            dk::Decision::Outcome::kApplied);
  EXPECT_EQ(ledger.Decide(dk::Role::kClient, kAuthority, kAuthority,
                          dk::DroneKilled{static_cast<std::uint32_t>(kAdrRememberedKills), 0})
                .outcome,
            dk::Decision::Outcome::kDuplicate);
}

// ---- the send -------------------------------------------------------------------------------------------------------------

namespace {

// ADR 0050 section 4, row 6: the message's id as the ADR records it (combat_messages_test holds the same literal).
constexpr std::uint64_t kAdrDroneKilledId = 0x183e8372dfe2e8beULL;
// The send's peer and values. Kill and drone differ, so a swap of the two shows.
constexpr std::uint64_t kSendPeer = 0x7e11;
constexpr std::int64_t kSendKill = 3;
constexpr std::int64_t kSendDrone = 5;

// A send whose value is outside the range. Each is refused, never clamped.
struct SendRefusal {
  const char* name;
  std::int64_t kill;
  std::int64_t drone;
};
constexpr std::array<SendRefusal, 4> kSendRefusals{{
    {"kill above the range", 65536, kSendDrone},
    {"drone minus one", kSendKill, -1},
    {"kill minus one", -1, kSendDrone},
    {"drone above the range", kSendKill, 65536},
}};

// The body of a sent message, as text.
std::string SentBody(const nevr_combat::SentMessage& sent) {
  return std::string(reinterpret_cast<const char*>(sent.body.data()), sent.body.size());
}

}  // namespace

TEST(DroneKilledSend, OneMessageOfTheDroneKilledTypeGoesToThePeer) {
  nevr_combat::FakeHost host;
  EXPECT_EQ(dk::SendDroneKilled(host, kSendPeer, kSendKill, kSendDrone), nevr_combat::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), 1u);
  EXPECT_EQ(host.sent[0].peer, kSendPeer);
  EXPECT_EQ(host.sent[0].type, kAdrDroneKilledId);
}

TEST(DroneKilledSend, TheBodyParsesAsJsonAndCarriesTheTwoValues) {
  nevr_combat::FakeHost host;
  ASSERT_EQ(dk::SendDroneKilled(host, kSendPeer, kSendKill, kSendDrone), nevr_combat::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), 1u);
  const std::string body = SentBody(host.sent[0]);
  const nlohmann::json json = nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false);
  ASSERT_TRUE(json.is_object()) << body;
  EXPECT_EQ(json.size(), kAdrBodyFields) << body;
  EXPECT_EQ(json.at("kill").get<std::int64_t>(), kSendKill) << body;
  EXPECT_EQ(json.at("drone").get<std::int64_t>(), kSendDrone) << body;
}

TEST(DroneKilledSend, TheSentBodyDecodesToTheSameValues) {
  nevr_combat::FakeHost host;
  ASSERT_EQ(dk::SendDroneKilled(host, kSendPeer, kSendKill, kSendDrone), nevr_combat::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), 1u);
  const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(SentBody(host.sent[0]));
  EXPECT_EQ(got.refusal, dk::Refusal::kNone);
  EXPECT_EQ(got.message.kill, static_cast<std::uint32_t>(kSendKill));
  EXPECT_EQ(got.message.drone, static_cast<std::uint32_t>(kSendDrone));
}

// The two sends in the bounds test: the smallest pair of values and the largest pair.
constexpr std::size_t kBoundsSends = 2;

TEST(DroneKilledSend, TheBoundsAreSentWhole) {
  nevr_combat::FakeHost host;
  EXPECT_EQ(dk::SendDroneKilled(host, kSendPeer, 0, 0), nevr_combat::HostStatus::kOk);
  EXPECT_EQ(dk::SendDroneKilled(host, kSendPeer, kAdrMaxValue, kAdrMaxValue), nevr_combat::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), kBoundsSends);
  EXPECT_EQ(host.sent[1].body.size(), kAdrLargestBodyBytes);
}

TEST(DroneKilledSend, AValueOutsideItsRangeIsRefusedAndNothingIsSent) {
  for (const SendRefusal& c : kSendRefusals) {
    SCOPED_TRACE(c.name);
    nevr_combat::FakeHost host;
    EXPECT_EQ(dk::SendDroneKilled(host, kSendPeer, c.kill, c.drone), nevr_combat::HostStatus::kBadArgument);
    EXPECT_TRUE(host.sent.empty());
  }
}

TEST(DroneKilledSend, TheHostsAnswerIsReturnedAndAFailedSendLeavesNoMessage) {
  nevr_combat::FakeHost host;
  host.sendStatus = nevr_combat::HostStatus::kSendFailed;
  EXPECT_EQ(dk::SendDroneKilled(host, kSendPeer, kSendKill, kSendDrone), nevr_combat::HostStatus::kSendFailed);
  EXPECT_TRUE(host.sent.empty());
}
