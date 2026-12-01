// Tests for combat/overcharge/overcharge_rules.h (docs/adr/0050-combat-message-schema.md sections 2, 3, 4, 5, 7).
//
// The codec: each body round-trips at every bound, the largest encoded bodies are the ADR's sizes, every encoder output parses
// as JSON, and every refusal token has a case (empty, oversize, bad JSON, missing field, wrong type, out of range, unknown key,
// and the encoder's refusals). The rule: a use opens a window that ends at its time, a link is taken only inside it, an
// unlink removes, a tick ends a window and forgets its links, the table bounds hold, and the reduction a target gets is the
// server's own, never a field of a message.
#include "combat/overcharge/overcharge.h"
#include "combat/overcharge/overcharge_rules.h"
#include "combat/overcharge/process_damage_adjust.h"
#include "combat/overcharge/process_damage_server_targets.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "runtime/combat/bindings/pass_through_slot.h"

#include <array>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "nevr/broadcast.h"

namespace oc = nevr_combat::overcharge;
using oc::Refusal;

namespace {

// ADR 0050 section 4, "Largest body (bytes)": overcharge_use 69, overcharge_link 69, overcharge_unlink 25, overcharge 17.
constexpr std::size_t kAdrUseBodyBytes = 69;
constexpr std::size_t kAdrLinkBodyBytes = 69;
constexpr std::size_t kAdrUnlinkBodyBytes = 25;
constexpr std::size_t kAdrOutcomeBodyBytes = 17;

// The ids the rule's cases use. A peer is a 64-bit id; a damageable is a 32-bit handle.
constexpr std::uint64_t kPeerA = 7;
constexpr std::uint64_t kPeerB = 9;
constexpr std::uint64_t kPeerNoWindow = 11;
constexpr std::uint32_t kUserHandle = 1234;
constexpr std::uint32_t kTeammate = 42;
constexpr std::uint32_t kOtherTeammate = 43;
constexpr std::uint32_t kAnyClaimedPermille = 999;
constexpr std::uint32_t kAnyClaimedSeconds = 5;
constexpr std::uint64_t kStartMs = 1000;
constexpr std::uint64_t kWindowSeconds = 2;
constexpr std::uint64_t kWindowMs = kWindowSeconds * oc::kMsPerSecond;
constexpr std::uint64_t kLongWindowSeconds = 10;
constexpr std::uint64_t kShortWindowSeconds = 1;
constexpr std::uint32_t kSomeDamageable = 1234;
constexpr std::uint32_t kSomeSeconds = 10;
constexpr std::uint32_t kSomePermille = 500;
constexpr std::uint32_t kPermilleOverBound = oc::kMaxPermille + 1;
constexpr std::uint32_t kSecondsOverBound = oc::kMaxSeconds + 1;
constexpr std::uint32_t kLinkMinSeconds = 1;
constexpr std::uint32_t kZeroSeconds = 0;
constexpr std::uint64_t kNoWindowMs = 0;
// The peer the eviction case fills the table from: peers 1 and up are taken, the first of the long windows is peer 2.
constexpr std::uint64_t kFirstOtherPeer = 2;
// A use made after the first window has ended without a Tick, and one made a second into an open window.
constexpr std::uint64_t kReuseMs = 5 * oc::kMsPerSecond;
constexpr std::uint64_t kMidWindowMs = oc::kMsPerSecond;

// The window's full table of links, the peer table's fill.
constexpr std::size_t kLinksToFill = oc::kMaxLinks;
constexpr std::size_t kPeersToFill = oc::kMaxPeers;

// The payload used in a few cases, and the server's table value.
constexpr std::uint32_t kReduction = oc::kServerDamageReductionPermille;

// The host's bound (sdk/include/nevr/broadcast.h) and the codec's must be one number.
static_assert(oc::kMaxBodyBytes == nevr::kBroadcastMaxBody, "the body bound is the SDK's broadcast bound");
static_assert(oc::kMaxDamageable + 1 == oc::kNoDamageable, "4294967295 is the one value past the damageable range");
static_assert(oc::kNoDamageable == 4294967295U, "SlotDamageable's no-player value");

// The JSON a test checks: parsed, not compared as text.
nlohmann::json ParseJson(const std::string& body) { return nlohmann::json::parse(body, nullptr, /*allow_exceptions=*/false); }

// Compares refusal tokens by name, so a failing case prints the token that came back.
void ExpectRefusal(Refusal got, Refusal want) {
  EXPECT_EQ(std::string(oc::RefusalName(got)), std::string(oc::RefusalName(want)));
}

// ---- the codec: round trips

TEST(OverchargeCodec, UseRoundTripsAtEveryBound) {
  const oc::OverchargeUse cases[] = {
      {0, 0, 0, false},
      {oc::kMaxDamageable, oc::kMaxPermille, oc::kMaxSeconds, true},
      {kSomeDamageable, kSomePermille, kSomeSeconds, false},
  };
  for (const oc::OverchargeUse& want : cases) {
    const std::string body = oc::EncodeOverchargeUse(want);
    ASSERT_FALSE(body.empty());
    const nlohmann::json parsed = ParseJson(body);
    ASSERT_TRUE(parsed.is_object()) << body;
    EXPECT_EQ(parsed.at("damageable").get<std::uint32_t>(), want.damageable);
    EXPECT_EQ(parsed.at("dr_permille").get<std::uint32_t>(), want.drPermille);
    EXPECT_EQ(parsed.at("seconds").get<std::uint32_t>(), want.seconds);
    EXPECT_EQ(parsed.at("rez").get<bool>(), want.rez);
    EXPECT_EQ(parsed.size(), oc::kUseKeys.size());
    const auto back = oc::DecodeOverchargeUse(body);
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.damageable, want.damageable);
    EXPECT_EQ(back.value.drPermille, want.drPermille);
    EXPECT_EQ(back.value.seconds, want.seconds);
    EXPECT_EQ(back.value.rez, want.rez);
  }
}

TEST(OverchargeCodec, LinkRoundTripsAtEveryBound) {
  const oc::OverchargeLink cases[] = {
      {0, 0, kLinkMinSeconds, false},
      {oc::kMaxDamageable, oc::kMaxPermille, oc::kMaxSeconds, true},
  };
  for (const oc::OverchargeLink& want : cases) {
    const std::string body = oc::EncodeOverchargeLink(want);
    ASSERT_FALSE(body.empty());
    const auto back = oc::DecodeOverchargeLink(body);
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.damageable, want.damageable);
    EXPECT_EQ(back.value.drPermille, want.drPermille);
    EXPECT_EQ(back.value.seconds, want.seconds);
    EXPECT_EQ(back.value.rez, want.rez);
  }
}

TEST(OverchargeCodec, UnlinkAndOutcomeRoundTripAtTheirBounds) {
  for (const std::uint32_t handle : {std::uint32_t{0}, oc::kMaxDamageable}) {
    const std::string body = oc::EncodeOverchargeUnlink({handle});
    ASSERT_FALSE(body.empty());
    const auto back = oc::DecodeOverchargeUnlink(body);
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.damageable, handle);
  }
  for (const std::uint32_t id : {oc::kMinRequestId, oc::kMaxRequestId}) {
    const std::string body = oc::EncodeOverchargeOutcome({id});
    ASSERT_FALSE(body.empty());
    const auto back = oc::DecodeOverchargeOutcome(body);
    ExpectRefusal(back.refusal, Refusal::kNone);
    EXPECT_EQ(back.value.id, id);
  }
}

TEST(OverchargeCodec, LargestBodiesAreTheAdrSizes) {
  EXPECT_EQ(oc::EncodeOverchargeUse({oc::kMaxDamageable, oc::kMaxPermille, oc::kMaxSeconds, false}).size(), kAdrUseBodyBytes);
  EXPECT_EQ(oc::EncodeOverchargeLink({oc::kMaxDamageable, oc::kMaxPermille, oc::kMaxSeconds, false}).size(), kAdrLinkBodyBytes);
  EXPECT_EQ(oc::EncodeOverchargeUnlink({oc::kMaxDamageable}).size(), kAdrUnlinkBodyBytes);
  EXPECT_EQ(oc::EncodeOverchargeOutcome({oc::kMaxRequestId}).size(), kAdrOutcomeBodyBytes);
}

// ---- the codec: refusals (every token has a case)

struct BodyCase {
  const char* body;
  Refusal want;
};

TEST(OverchargeCodec, UseRefusesEachBadBody) {
  const BodyCase cases[] = {
      {"", Refusal::kEmpty},
      {"{", Refusal::kBadBody},
      {"not json", Refusal::kBadBody},
      {"[]", Refusal::kBadBody},
      {"null", Refusal::kBadBody},
      {"42", Refusal::kBadBody},
      {"{}", Refusal::kMissingField},
      {R"({"dr_permille":0,"seconds":0,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":0,"seconds":0,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":0,"dr_permille":0,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":0,"dr_permille":0,"seconds":0})", Refusal::kMissingField},
      {R"({"damageable":"1","dr_permille":0,"seconds":0,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":1.0,"dr_permille":0,"seconds":0,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":-1,"dr_permille":0,"seconds":0,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":1,"dr_permille":0.5,"seconds":0,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":1,"dr_permille":0,"seconds":true,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":1,"dr_permille":0,"seconds":0,"rez":1})", Refusal::kWrongType},
      {R"({"damageable":1,"dr_permille":0,"seconds":0,"rez":"false"})", Refusal::kWrongType},
      {R"({"damageable":4294967295,"dr_permille":0,"seconds":0,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":4294967296,"dr_permille":0,"seconds":0,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":1000,"seconds":0,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0,"seconds":1000,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0,"seconds":0,"rez":false,"extra":1})", Refusal::kUnknownField},
  };
  for (const BodyCase& c : cases) {
    SCOPED_TRACE(c.body);
    ExpectRefusal(oc::DecodeOverchargeUse(c.body).refusal, c.want);
  }
}

TEST(OverchargeCodec, LinkRefusesEachBadBody) {
  const BodyCase cases[] = {
      {"", Refusal::kEmpty},
      {"[1]", Refusal::kBadBody},
      {R"({"dr_permille":0,"seconds":1,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":1,"seconds":1,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":1,"dr_permille":0,"rez":false})", Refusal::kMissingField},
      {R"({"damageable":1,"dr_permille":0,"seconds":1})", Refusal::kMissingField},
      {R"({"damageable":1,"dr_permille":0,"seconds":1.5,"rez":false})", Refusal::kWrongType},
      {R"({"damageable":1,"dr_permille":0,"seconds":1,"rez":0})", Refusal::kWrongType},
      {R"({"damageable":4294967295,"dr_permille":0,"seconds":1,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":1000,"seconds":1,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0,"seconds":0,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0,"seconds":1000,"rez":false})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0,"seconds":1,"rez":false,"x":true})", Refusal::kUnknownField},
  };
  for (const BodyCase& c : cases) {
    SCOPED_TRACE(c.body);
    ExpectRefusal(oc::DecodeOverchargeLink(c.body).refusal, c.want);
  }
}

TEST(OverchargeCodec, UnlinkAndOutcomeRefuseEachBadBody) {
  const BodyCase unlink[] = {
      {"", Refusal::kEmpty},
      {"nope", Refusal::kBadBody},
      {"{}", Refusal::kMissingField},
      {R"({"damageable":"x"})", Refusal::kWrongType},
      {R"({"damageable":4294967295})", Refusal::kOutOfRange},
      {R"({"damageable":1,"dr_permille":0})", Refusal::kUnknownField},
  };
  for (const BodyCase& c : unlink) {
    SCOPED_TRACE(c.body);
    ExpectRefusal(oc::DecodeOverchargeUnlink(c.body).refusal, c.want);
  }
  const BodyCase outcome[] = {
      {"", Refusal::kEmpty},
      {"{}", Refusal::kMissingField},
      {R"({"id":0})", Refusal::kOutOfRange},
      {R"({"id":4294967296})", Refusal::kOutOfRange},
      {R"({"id":-1})", Refusal::kWrongType},
      {R"({"id":"1"})", Refusal::kWrongType},
      {R"({"id":1,"item":"veil"})", Refusal::kUnknownField},
  };
  for (const BodyCase& c : outcome) {
    SCOPED_TRACE(c.body);
    ExpectRefusal(oc::DecodeOverchargeOutcome(c.body).refusal, c.want);
  }
}

TEST(OverchargeCodec, OversizeIsTheBodyPastTheBoundAndNothingElse) {
  // One byte past the bound is oversize before any parse. Exactly the bound is not: it is read, and as it is not a JSON object
  // it is bad_body.
  const std::string over(oc::kMaxBodyBytes + 1, ' ');
  const std::string at(oc::kMaxBodyBytes, ' ');
  ExpectRefusal(oc::DecodeOverchargeUse(over).refusal, Refusal::kOversize);
  ExpectRefusal(oc::DecodeOverchargeLink(over).refusal, Refusal::kOversize);
  ExpectRefusal(oc::DecodeOverchargeUnlink(over).refusal, Refusal::kOversize);
  ExpectRefusal(oc::DecodeOverchargeOutcome(over).refusal, Refusal::kOversize);
  ExpectRefusal(oc::DecodeOverchargeUse(at).refusal, Refusal::kBadBody);
}

// ---- the codec: encoders refuse what a decoder would refuse

TEST(OverchargeCodec, EncoderRefusesWhatTheDecoderWould) {
  EXPECT_TRUE(oc::EncodeOverchargeUse({oc::kNoDamageable, 0, 0, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeUse({1, kPermilleOverBound, 0, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeUse({1, 0, kSecondsOverBound, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeLink({oc::kNoDamageable, 0, kLinkMinSeconds, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeLink({1, 0, kZeroSeconds, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeLink({1, kPermilleOverBound, kLinkMinSeconds, false}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeUnlink({oc::kNoDamageable}).empty());
  EXPECT_TRUE(oc::EncodeOverchargeOutcome({0}).empty());
}

// ---- the rule

TEST(OverchargeRule, AUseOpensAWindowThatEndsAtItsTime) {
  oc::OverchargeRules rules;
  ExpectRefusal(rules.Use(kPeerA, {kUserHandle, kSomePermille, kWindowSeconds, false}, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kWindowMs;
  EXPECT_TRUE(rules.WindowOpen(kPeerA, kStartMs));
  EXPECT_TRUE(rules.WindowOpen(kPeerA, end - 1));  // before
  EXPECT_FALSE(rules.WindowOpen(kPeerA, end));     // at
  EXPECT_FALSE(rules.WindowOpen(kPeerA, end + 1)); // after
}

TEST(OverchargeRule, ALinkInsideTheWindowIsTakenAndOutsideItIsRefused) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kWindowSeconds, false}, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kWindowMs;
  ExpectRefusal(rules.Link(kPeerA, kTeammate, false, end - 1), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, end - 1), kReduction);

  oc::OverchargeRules late;
  ASSERT_EQ(late.Use(kPeerA, {kUserHandle, kSomePermille, kWindowSeconds, false}, kStartMs), Refusal::kNone);
  ExpectRefusal(late.Link(kPeerA, kTeammate, false, end), Refusal::kNotActive);
  EXPECT_EQ(late.LinkCount(kPeerA, end), 0U);
}

TEST(OverchargeRule, ALinkFromAPeerWithNoWindowIsNotActive) {
  oc::OverchargeRules rules;
  ExpectRefusal(rules.Link(kPeerNoWindow, kTeammate, false, kStartMs), Refusal::kNotActive);
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kWindowSeconds, false}, kStartMs), Refusal::kNone);
  ExpectRefusal(rules.Link(kPeerB, kTeammate, false, kStartMs), Refusal::kNotActive);
}

TEST(OverchargeRule, ALinkToNoPlayerIsOutOfRange) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kWindowSeconds, false}, kStartMs), Refusal::kNone);
  ExpectRefusal(rules.Link(kPeerA, oc::kNoDamageable, false, kStartMs), Refusal::kOutOfRange);
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), 0U);
}

TEST(OverchargeRule, AUseOfNoPlayerOrOutOfRangeFieldsOpensNothing) {
  oc::OverchargeRules rules;
  ExpectRefusal(rules.Use(kPeerA, {oc::kNoDamageable, 0, kWindowSeconds, false}, kStartMs), Refusal::kOutOfRange);
  ExpectRefusal(rules.Use(kPeerA, {1, kPermilleOverBound, kWindowSeconds, false}, kStartMs), Refusal::kOutOfRange);
  ExpectRefusal(rules.Use(kPeerA, {1, 0, kSecondsOverBound, false}, kStartMs), Refusal::kOutOfRange);
  EXPECT_FALSE(rules.WindowOpen(kPeerA, kStartMs));
}

TEST(OverchargeRule, AZeroSecondUseOpensNoWindow) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kZeroSeconds, false}, kStartMs), Refusal::kNone);
  EXPECT_FALSE(rules.WindowOpen(kPeerA, kStartMs));
  ExpectRefusal(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNotActive);
}

TEST(OverchargeRule, AnUnlinkRemovesTheTargetAndAnAbsentOneChangesNothing) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kOtherTeammate, false, kStartMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kStartMs), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(kOtherTeammate, kStartMs), kReduction);
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), 1U);
  rules.Unlink(kPeerA, kTeammate);      // not linked any more: no effect
  rules.Unlink(kPeerNoWindow, kTeammate);  // no such peer: no effect
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), 1U);
  EXPECT_EQ(rules.DamageReductionPermille(kOtherTeammate, kStartMs), kReduction);
}

TEST(OverchargeRule, ATickEndsAWindowAndForgetsItsLinks) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kShortWindowSeconds * oc::kMsPerSecond;
  rules.Tick(end - 1);
  EXPECT_EQ(rules.LinkCount(kPeerA, end - 1), 1U);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, end - 1), kReduction);
  rules.Tick(end);
  EXPECT_EQ(rules.LinkCount(kPeerA, end), 0U);
  EXPECT_FALSE(rules.WindowOpen(kPeerA, end));
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, end), 0U);
  ExpectRefusal(rules.Link(kPeerA, kTeammate, false, end), Refusal::kNotActive);
}

TEST(OverchargeRule, AnUnendedWindowGivesNoReductionEvenBeforeTick) {
  // Reductions read the time, so they do not depend on whether Tick has run.
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kShortWindowSeconds * oc::kMsPerSecond;
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, end), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(kUserHandle, end + kWindowMs), 0U);
}

// The claim is read only while the window is open at the time asked. An ended window gives 0 whether or not Tick has run, the
// same rule the links and the reduction follow: a stale slot left by a missing Tick must not return the old claim.
TEST(OverchargeRule, TheClaimIsReadOnlyInsideTheWindowAndZeroAfterIt) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kAnyClaimedPermille, kShortWindowSeconds, false}, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kShortWindowSeconds * oc::kMsPerSecond;
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerA, end - 1), kAnyClaimedPermille);
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerA, end), 0U);  // ended, Tick has not run
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerA, end + kWindowMs), 0U);
  rules.Tick(end);
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerA, end), 0U);
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerNoWindow, kStartMs), 0U);
}

// Tick closes a window for every later query, including one at a time before the window's end. A Tick that cleared only the
// links and kept the slot occupied would leave the window open at end - 1; this case is the one that tells the two apart.
TEST(OverchargeRule, TickedWindowStaysEndedForAnEarlierTime) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kAnyClaimedPermille, kShortWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kShortWindowSeconds * oc::kMsPerSecond;
  rules.Tick(end);
  EXPECT_FALSE(rules.WindowOpen(kPeerA, end - 1));
  EXPECT_EQ(rules.DamageReductionPermille(kUserHandle, end - 1), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, end - 1), 0U);
  EXPECT_EQ(rules.ClaimedDrPermille(kPeerA, end - 1), 0U);
  EXPECT_EQ(rules.LinkCount(kPeerA, end - 1), 0U);
}

// LinkCount reads the window at the time asked, as the claim does: an ended window gives no links whether or not Tick has run.
TEST(OverchargeRule, TheLinkCountIsZeroAfterAnUntickedWindowEnds) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  const std::uint64_t end = kStartMs + kShortWindowSeconds * oc::kMsPerSecond;
  EXPECT_EQ(rules.LinkCount(kPeerA, end - 1), 1U);
  EXPECT_EQ(rules.LinkCount(kPeerA, end), 0U);  // ended, Tick has not run
  EXPECT_EQ(rules.LinkCount(kPeerA, end + kWindowMs), 0U);
}

TEST(OverchargeRule, ASecondUseReplacesTheWindowEnd) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  const std::uint64_t restart = 500;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, restart), Refusal::kNone);
  const std::uint64_t end = restart + kShortWindowSeconds * oc::kMsPerSecond;
  EXPECT_TRUE(rules.WindowOpen(kPeerA, end - 1));
  EXPECT_FALSE(rules.WindowOpen(kPeerA, end));
}

TEST(OverchargeRule, TheLinkTableHoldsKMaxLinksAndNoMore) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, oc::kMaxSeconds, false}, kNoWindowMs), Refusal::kNone);
  for (std::uint32_t i = 1; i <= kLinksToFill; ++i) {
    ASSERT_EQ(rules.Link(kPeerA, i, false, kStartMs), Refusal::kNone) << i;
  }
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), kLinksToFill);
  ExpectRefusal(rules.Link(kPeerA, static_cast<std::uint32_t>(kLinksToFill + 1), false, kStartMs), Refusal::kTableFull);
  ExpectRefusal(rules.Link(kPeerA, 1, false, kStartMs), Refusal::kNone);  // already linked: no second effect, not a full-table refusal
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), kLinksToFill);
}

TEST(OverchargeRule, ThePeerTableEvictsTheWindowThatEndsFirst) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(1, {kUserHandle, 0, kShortWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  for (std::uint64_t peer = kFirstOtherPeer; peer <= kPeersToFill; ++peer) {
    ASSERT_EQ(rules.Use(peer, {kUserHandle, 0, kLongWindowSeconds, false}, kNoWindowMs), Refusal::kNone) << peer;
  }
  ASSERT_EQ(rules.Use(kPeersToFill + 1, {kUserHandle, 0, kLongWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  EXPECT_FALSE(rules.WindowOpen(1, kNoWindowMs));  // the one that ended first made way
  EXPECT_TRUE(rules.WindowOpen(kFirstOtherPeer, kNoWindowMs));
  EXPECT_TRUE(rules.WindowOpen(kPeersToFill + 1, kNoWindowMs));
}

TEST(OverchargeRule, TheUserAndItsLinkedTeammatesGetTheServersReductionAndNothingElse) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(kUserHandle, kStartMs), kReduction);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kStartMs), kReduction);
  EXPECT_EQ(rules.DamageReductionPermille(kOtherTeammate, kStartMs), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(oc::kNoDamageable, kStartMs), 0U);
}

// The key case: the reduction the server applies never comes from a message field. Two rules take the same use and the same
// link with different claimed permille and seconds; the reduction is the server's table value in both, and a claim of 999 is
// recorded and not used.
TEST(OverchargeRule, TheReductionNeverComesFromAMessageField) {
  oc::OverchargeRules honest;
  oc::OverchargeRules claiming;
  ASSERT_EQ(honest.Use(kPeerA, {kUserHandle, 0, kAnyClaimedSeconds, false}, kStartMs), Refusal::kNone);
  ASSERT_EQ(claiming.Use(kPeerA, {kUserHandle, kAnyClaimedPermille, kAnyClaimedSeconds, true}, kStartMs), Refusal::kNone);

  EXPECT_EQ(honest.DamageReductionPermille(kUserHandle, kStartMs), kReduction);
  EXPECT_EQ(claiming.DamageReductionPermille(kUserHandle, kStartMs), kReduction);
  EXPECT_NE(claiming.DamageReductionPermille(kUserHandle, kStartMs), kAnyClaimedPermille);
  EXPECT_EQ(claiming.ClaimedDrPermille(kPeerA, kStartMs), kAnyClaimedPermille);  // recorded as the claim
  EXPECT_EQ(honest.ClaimedDrPermille(kPeerA, kStartMs), 0U);

  // A link carries its own claim, and the rule takes only the target from it.
  const std::string linkBody = oc::EncodeOverchargeLink({kTeammate, kAnyClaimedPermille, kLinkMinSeconds, true});
  const auto link = oc::DecodeOverchargeLink(linkBody);
  ASSERT_EQ(link.refusal, Refusal::kNone);
  ASSERT_EQ(claiming.Link(kPeerA, link.value.damageable, false, kStartMs), Refusal::kNone);
  EXPECT_EQ(claiming.DamageReductionPermille(kTeammate, kStartMs), kReduction);
  EXPECT_NE(claiming.DamageReductionPermille(kTeammate, kStartMs), kAnyClaimedPermille);
}

// The probe: a window ends and Tick never runs; the same peer uses again. The old link must not be live in the new window.
TEST(OverchargeRule, AStaleLinkDoesNotSurviveAnExpiredWindowThatTickNeverClosed) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kNoWindowMs), Refusal::kNone);
  ASSERT_EQ(rules.DamageReductionPermille(kTeammate, kNoWindowMs), kReduction);
  // The first window ended at kShortWindowSeconds. No Tick. The second window opens at kReuseMs.
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kReuseMs), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kReuseMs), 0U);
  EXPECT_EQ(rules.LinkCount(kPeerA, kReuseMs), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(kUserHandle, kReuseMs), kReduction);  // the new use's own handle is in it
  ExpectRefusal(rules.Link(kPeerA, kTeammate, false, kReuseMs), Refusal::kNone);     // linking again is what makes it count
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kReuseMs), kReduction);
}

// A use while the window is still open keeps the links made in it: the window only moves.
TEST(OverchargeRule, ASecondUseInsideAnOpenWindowKeepsItsLinks) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kNoWindowMs), Refusal::kNone);
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kMidWindowMs), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kMidWindowMs), kReduction);
  EXPECT_EQ(rules.LinkCount(kPeerA, kMidWindowMs), 1U);
}

// ---- exhaustive: every value of each bounded field, every bit of a handle, every link slot

bool Ok(Refusal r) { return r == Refusal::kNone; }

TEST(OverchargeCodec, EveryPermilleAndEverySecondsRoundTrips) {
  for (std::uint32_t v = 0; v <= oc::kMaxPermille; ++v) {
    const auto use = oc::DecodeOverchargeUse(oc::EncodeOverchargeUse({kSomeDamageable, v, 0, false}));
    EXPECT_TRUE(Ok(use.refusal)) << v;
    EXPECT_EQ(use.value.drPermille, v) << v;
    const auto link = oc::DecodeOverchargeLink(oc::EncodeOverchargeLink({kSomeDamageable, v, kLinkMinSeconds, false}));
    EXPECT_TRUE(Ok(link.refusal)) << v;
    EXPECT_EQ(link.value.drPermille, v) << v;
  }
  for (std::uint32_t v = 0; v <= oc::kMaxSeconds; ++v) {
    const auto use = oc::DecodeOverchargeUse(oc::EncodeOverchargeUse({kSomeDamageable, 0, v, false}));
    EXPECT_TRUE(Ok(use.refusal)) << v;
    EXPECT_EQ(use.value.seconds, v) << v;
  }
  for (std::uint32_t v = kLinkMinSeconds; v <= oc::kMaxSeconds; ++v) {
    const auto link = oc::DecodeOverchargeLink(oc::EncodeOverchargeLink({kSomeDamageable, 0, v, false}));
    EXPECT_TRUE(Ok(link.refusal)) << v;
    EXPECT_EQ(link.value.seconds, v) << v;
  }
}

TEST(OverchargeCodec, EveryBitOfAHandleAndOfAnOutcomeIdRoundTrips) {
  for (unsigned bit = 0; bit < 32; ++bit) {
    const auto one = static_cast<std::uint32_t>(std::uint32_t{1} << bit);
    const std::uint32_t bitsBelow = one - 1;
    const std::uint32_t allButBit = oc::kNoDamageable ^ one;  // a valid handle: every bit set but this one
    for (const std::uint32_t h : {one, bitsBelow, allButBit}) {
      const auto unlink = oc::DecodeOverchargeUnlink(oc::EncodeOverchargeUnlink({h}));
      EXPECT_TRUE(Ok(unlink.refusal)) << bit << ":" << h;
      EXPECT_EQ(unlink.value.damageable, h) << bit << ":" << h;
      const auto use = oc::DecodeOverchargeUse(oc::EncodeOverchargeUse({h, kSomePermille, kSomeSeconds, false}));
      EXPECT_TRUE(Ok(use.refusal)) << bit << ":" << h;
      EXPECT_EQ(use.value.damageable, h) << bit << ":" << h;
      const auto link = oc::DecodeOverchargeLink(oc::EncodeOverchargeLink({h, kSomePermille, kLinkMinSeconds, false}));
      EXPECT_TRUE(Ok(link.refusal)) << bit << ":" << h;
      EXPECT_EQ(link.value.damageable, h) << bit << ":" << h;
    }
    const auto id = oc::DecodeOverchargeOutcome(oc::EncodeOverchargeOutcome({one}));
    EXPECT_TRUE(Ok(id.refusal)) << bit;
    EXPECT_EQ(id.value.id, one) << bit;
  }
}

TEST(OverchargeCodec, TheRezFlagRoundTripsBothWays) {
  for (const bool rez : {false, true}) {
    const auto use = oc::DecodeOverchargeUse(oc::EncodeOverchargeUse({kSomeDamageable, kSomePermille, kSomeSeconds, rez}));
    EXPECT_TRUE(Ok(use.refusal));
    EXPECT_EQ(use.value.rez, rez);
    const auto link = oc::DecodeOverchargeLink(oc::EncodeOverchargeLink({kSomeDamageable, kSomePermille, kLinkMinSeconds, rez}));
    EXPECT_TRUE(Ok(link.refusal));
    EXPECT_EQ(link.value.rez, rez);
  }
}

TEST(OverchargePins, TheConstantsAreTheStockValuesAndTheAdrBounds) {
  // ability_properties.buff.dr = 0.09 (src/core/combat_balance/balance_values.h, ability_properties.buff.dr) is 90 permille.
  EXPECT_EQ(oc::kServerDamageReductionPermille, 90U);
  EXPECT_EQ(oc::kMaxPeers, 32U);   // AcceptLimiter::kMaxPeers (src/runtime/compat/peer_message_rules.h)
  EXPECT_EQ(oc::kMaxLinks, 64U);   // kBubbles * kLinksPerBubble (src/runtime/patch/powerboost_rules.h), ADR section 7
  EXPECT_EQ(oc::kMaxPermille, 999U);
  EXPECT_EQ(oc::kMaxSeconds, 999U);
  EXPECT_EQ(oc::kMinLinkSeconds, 1U);
  EXPECT_EQ(oc::kMsPerSecond, 1000U);
  EXPECT_EQ(oc::kMinRequestId, 1U);
  EXPECT_EQ(oc::kMinDamageable, 0U);
  EXPECT_EQ(oc::kMaxBodyBytes, 1007U);
}

TEST(OverchargeRule, EachLinkSlotIsTakenAndUnlinkedWithoutDisturbingTheRest) {
  oc::OverchargeRules rules;
  constexpr std::uint32_t kFirstTarget = 100;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, oc::kMaxSeconds, false}, kNoWindowMs), Refusal::kNone);
  for (std::size_t i = 0; i < kLinksToFill; ++i) {
    const auto target = static_cast<std::uint32_t>(kFirstTarget + i);
    ASSERT_EQ(rules.Link(kPeerA, target, false, kStartMs), Refusal::kNone) << i;
    ASSERT_EQ(rules.Link(kPeerA, target, false, kStartMs), Refusal::kNone) << i;  // a re-link: no second slot
  }
  ASSERT_EQ(rules.LinkCount(kPeerA, kStartMs), kLinksToFill);
  for (std::size_t i = 0; i < kLinksToFill; ++i) {
    const auto target = static_cast<std::uint32_t>(kFirstTarget + i);
    EXPECT_EQ(rules.DamageReductionPermille(target, kStartMs), kReduction) << i;
  }
  // Unlink the slots in order. Each swap moves the last link into the gap; every link still held keeps its reduction.
  for (std::size_t i = 0; i < kLinksToFill; ++i) {
    const auto target = static_cast<std::uint32_t>(kFirstTarget + i);
    rules.Unlink(kPeerA, target);
    EXPECT_EQ(rules.DamageReductionPermille(target, kStartMs), 0U) << i;
    EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), kLinksToFill - i - 1) << i;
    for (std::size_t j = i + 1; j < kLinksToFill; ++j) {
      EXPECT_EQ(rules.DamageReductionPermille(static_cast<std::uint32_t>(kFirstTarget + j), kStartMs), kReduction)
          << i << "," << j;
    }
  }
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), 0U);
  // The freed table takes a new target again.
  ExpectRefusal(rules.Link(kPeerA, kTeammate, false, kStartMs), Refusal::kNone);
  EXPECT_EQ(rules.LinkCount(kPeerA, kStartMs), 1U);
}

TEST(OverchargeRule, TheLargestValidHandleIsATargetAndNoPlayerIsNot) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kStartMs), Refusal::kNone);
  ExpectRefusal(rules.Link(kPeerA, oc::kMaxDamageable, false, kStartMs), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(oc::kMaxDamageable, kStartMs), kReduction);
  EXPECT_EQ(rules.DamageReductionPermille(oc::kNoDamageable, kStartMs), 0U);
}

// A free slot holds peer 0 but no window: peer 0 gets a window of its own, through Claim, when it uses.
TEST(OverchargeRule, PeerZeroIsNotAFreeSlot) {
  oc::OverchargeRules rules;
  EXPECT_FALSE(rules.WindowOpen(0, kStartMs));
  EXPECT_EQ(rules.LinkCount(0, kStartMs), 0U);
  ExpectRefusal(rules.Link(0, kTeammate, false, kStartMs), Refusal::kNotActive);
  ASSERT_EQ(rules.Use(0, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kStartMs), Refusal::kNone);
  EXPECT_TRUE(rules.WindowOpen(0, kStartMs));
  ExpectRefusal(rules.Link(0, kTeammate, false, kStartMs), Refusal::kNone);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kStartMs), kReduction);
}

// A slot taken from a peer whose window had ended gives the new peer none of the old peer's links.
TEST(OverchargeRule, AClaimedSlotGivesTheEvictedPeersLinksNothing) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(1, {kUserHandle, 0, kShortWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(1, kTeammate, false, kNoWindowMs), Refusal::kNone);
  for (std::uint64_t peer = kFirstOtherPeer; peer <= kPeersToFill; ++peer) {
    ASSERT_EQ(rules.Use(peer, {kUserHandle, 0, kLongWindowSeconds, false}, kNoWindowMs), Refusal::kNone) << peer;
  }
  const std::uint64_t newcomer = kPeersToFill + 1;
  ASSERT_EQ(rules.Use(newcomer, {kOtherTeammate, 0, kLongWindowSeconds, false}, kNoWindowMs), Refusal::kNone);
  EXPECT_EQ(rules.LinkCount(newcomer, kNoWindowMs), 0U);
  EXPECT_EQ(rules.DamageReductionPermille(kTeammate, kNoWindowMs), 0U);
}

// ---- POWER BOOST's cheat death, bonus, self-cost and client bonus (overcharge_rules.h, from powerboost.cpp)

constexpr float kNoShield = 0.0f;
constexpr float kShield = 30.0f;
constexpr float kFullHealth = 100.0f;
constexpr float kShieldedHealth = 50.0f;
constexpr float kLethalHit = 150.0f;      // kills a shield-down target at full health
constexpr float kSmallHit = 10.0f;
constexpr float kBreakingHit = 100.0f;    // at least twice the shield, and kills 50 health behind 30 shield
constexpr float kShieldOnlyHit = 40.0f;   // below twice the shield: the shield takes all of it
constexpr float kLowHealth = 3.0f;        // a self-cost tick of kSelfDamagePerTick kills this
constexpr float kExactHealth = 5.0f;      // equal to one self-cost tick, so the tick kills
constexpr float kHitDamage = 20.0f;       // a gun hit before the bonus
constexpr float kBodyAmount = 1.0f;       // the body amount the test expects (the shipped damage_bonus_body)
constexpr float kHeadAmount = 2.0f;       // the head amount the test expects (the shipped damage_bonus_head)
constexpr int kBodyPart = 1;              // any part that is not the head part
constexpr float kNoDamage = 0.0f;
constexpr float kNegativeDamage = -5.0f;
constexpr std::uint64_t kOneMs = 1;
constexpr std::uint64_t kHitchMs = 5000;
constexpr std::uint64_t kMidTickMs = 500;   // half a self-cost tick past the start
// The shipped values the rules' constants name, pinned here so a changed constant fails by name.
constexpr std::uint64_t kShippedCheatDeathSeconds = 5;
constexpr float kShippedBodyBonus = 1.0f;
constexpr float kShippedHeadBonus = 2.0f;
constexpr int kShippedHeadPart = 5;
constexpr float kShippedSelfDamagePerTick = 5.0f;
constexpr std::uint64_t kShippedSelfTickSeconds = 1;
// The three flags of a bonus case, one bit each, and every combination of them.
constexpr int kBoostedBit = 1;
constexpr int kGunBit = 2;
constexpr int kHeadBit = 4;
constexpr int kAllBits = 7;
constexpr float kClientAmount = 10.0f;
// The bonus a settings table names in the fake: the g_damage_bonus start value of powerboost.cpp:145.
constexpr float kNamedSettingsBonus = 0.25f;
constexpr float kSurvivingHealth = 80.0f;   // a breaking hit of kBreakingHit leaves this much health standing
constexpr float kNegativeShield = -5.0f;
constexpr float kTestBonus = 0.5f;          // a nonzero bonus handed to the rule, to show its own arithmetic

// A damageable's state for a case: the shield and health it holds, its dead flag and its shield-down flag.
oc::Vitals MakeVitals(float shield, float health, bool dead, bool shieldDown) {
  oc::Vitals v;
  v.shield = shield;
  v.health = health;
  v.dead = dead;
  v.shieldDown = shieldDown;
  return v;
}

TEST(OverchargePowerBoostPins, TheShippedBuffValuesAreTheBalanceValues) {
  EXPECT_EQ(oc::kCheatDeathSeconds, kShippedCheatDeathSeconds);
  EXPECT_FLOAT_EQ(oc::kBodyBonusDamage, kShippedBodyBonus);
  EXPECT_FLOAT_EQ(oc::kHeadBonusDamage, kShippedHeadBonus);
  EXPECT_EQ(oc::kHeadBodyPart, kShippedHeadPart);
  EXPECT_FLOAT_EQ(oc::kSelfDamagePerTick, kShippedSelfDamagePerTick);
  EXPECT_EQ(oc::kSelfDamageTickSeconds, kShippedSelfTickSeconds);
  EXPECT_FALSE(oc::kSelfDamageLethal);
  EXPECT_FLOAT_EQ(oc::kHealthFloor, 1.0f);
}

TEST(OverchargeCheatDeath, TheWindowHoldsFromTheFirstLinkForTheShippedSeconds) {
  EXPECT_TRUE(oc::CheatDeathHolds(true, kStartMs, kStartMs, oc::kCheatDeathWindowMs));
  EXPECT_TRUE(oc::CheatDeathHolds(true, kStartMs + oc::kCheatDeathWindowMs - kOneMs, kStartMs, oc::kCheatDeathWindowMs));
  EXPECT_FALSE(oc::CheatDeathHolds(true, kStartMs + oc::kCheatDeathWindowMs, kStartMs, oc::kCheatDeathWindowMs));
  EXPECT_FALSE(oc::CheatDeathHolds(false, kStartMs, kStartMs, oc::kCheatDeathWindowMs));
}

TEST(OverchargeCheatDeath, ALethalHitLeavesOneHealthInsideTheWindowAndKillsAfterIt) {
  const oc::Vitals target = MakeVitals(kNoShield, kFullHealth, false, true);
  ASSERT_TRUE(oc::WouldKill(target, kLethalHit));
  const bool inside = oc::CheatDeathHolds(true, kStartMs, kStartMs, oc::kCheatDeathWindowMs);
  const float left = oc::CheatDeathDamage(target, kLethalHit, inside);
  EXPECT_FLOAT_EQ(kFullHealth - left, oc::kHealthFloor);
  const bool after = oc::CheatDeathHolds(true, kStartMs + oc::kCheatDeathWindowMs, kStartMs, oc::kCheatDeathWindowMs);
  EXPECT_FALSE(after);
  const float killed = oc::CheatDeathDamage(target, kLethalHit, after);
  EXPECT_FLOAT_EQ(killed, kLethalHit);
  EXPECT_TRUE(oc::WouldKill(target, killed));
}

TEST(OverchargeCheatDeath, ANonLethalHitIsUnchangedInsideTheWindow) {
  const oc::Vitals target = MakeVitals(kNoShield, kFullHealth, false, true);
  EXPECT_FLOAT_EQ(oc::CheatDeathDamage(target, kSmallHit, true), kSmallHit);
  // A hit that does not reach health is unchanged even when it is above the survivable amount.
  const oc::Vitals standing = MakeVitals(kNoShield, kFullHealth, false, false);
  EXPECT_FLOAT_EQ(oc::CheatDeathDamage(standing, kLethalHit, true), kLethalHit);
}

TEST(OverchargeCheatDeath, ATargetAtNoHealthIsNotKilledAgain) {
  const oc::Vitals spent = MakeVitals(kNoShield, kNoDamage, false, true);
  EXPECT_FALSE(oc::WouldKill(spent, kNoDamage));
}

TEST(OverchargeCheatDeath, AHitOfExactlyTwiceTheShieldReachesHealth) {
  const oc::Vitals target = MakeVitals(kShield, kLowHealth, false, false);
  EXPECT_TRUE(oc::WouldKill(target, kShield + kShield));
}

TEST(OverchargeCheatDeath, ABreakingHitThatLeavesHealthStandingDoesNotKill) {
  const oc::Vitals target = MakeVitals(kShield, kSurvivingHealth, false, false);
  EXPECT_FALSE(oc::WouldKill(target, kBreakingHit));
}

TEST(OverchargeCheatDeath, ASurvivableAmountNeverCountsANegativeShield) {
  const oc::Vitals target = MakeVitals(kNegativeShield, kShieldedHealth, false, true);
  EXPECT_FLOAT_EQ(oc::Survivable(target, kLethalHit), kShieldedHealth - oc::kHealthFloor);
}

TEST(OverchargeCheatDeath, ABreakingHitLeavesTheShieldAndOneHealth) {
  const oc::Vitals target = MakeVitals(kShield, kShieldedHealth, false, false);
  ASSERT_TRUE(oc::WouldKill(target, kBreakingHit));
  const float left = oc::CheatDeathDamage(target, kBreakingHit, true);
  EXPECT_FLOAT_EQ(left, kShield + kShieldedHealth - oc::kHealthFloor);
  EXPECT_FLOAT_EQ((kShieldedHealth) - (left - kShield), oc::kHealthFloor);
}

TEST(OverchargeCheatDeath, AHitTheShieldTakesWholeNeverReachesHealthAndIsUnchanged) {
  const oc::Vitals target = MakeVitals(kShield, kShieldedHealth, false, false);
  EXPECT_FALSE(oc::WouldKill(target, kShieldOnlyHit));
  EXPECT_FLOAT_EQ(oc::CheatDeathDamage(target, kShieldOnlyHit, true), kShieldOnlyHit);
}

TEST(OverchargeCheatDeath, ADeadTargetIsNotKilledByTheWindowsRule) {
  const oc::Vitals dead = MakeVitals(kNoShield, kFullHealth, true, true);
  EXPECT_FLOAT_EQ(oc::CheatDeathDamage(dead, kLethalHit, true), kLethalHit);
}

TEST(OverchargeBonus, ABoostedGunHitAddsTheBodyOrHeadAmountAndNothingElse) {
  for (int mask = 0; mask <= kAllBits; ++mask) {
    SCOPED_TRACE(testing::Message() << "flags mask " << mask);
    const bool boosted = (mask & kBoostedBit) != 0;
    const bool gun = (mask & kGunBit) != 0;
    const bool head = (mask & kHeadBit) != 0;
    const int part = head ? oc::kHeadBodyPart : kBodyPart;
    const float want = boosted && gun ? kHitDamage + (head ? kHeadAmount : kBodyAmount) : kHitDamage;
    EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kHitDamage, boosted, gun, part), want);
  }
}

TEST(OverchargeBonus, NoDamageOrANegativeHitGetsNoBonus) {
  EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kNoDamage, true, true, oc::kHeadBodyPart), kNoDamage);
  EXPECT_FLOAT_EQ(oc::ShooterBonusDamage(kNegativeDamage, true, true, oc::kHeadBodyPart), kNegativeDamage);
}

TEST(OverchargeSelfCost, TheTickTakesTheTickAmountWhileTheUserIsWell) {
  const oc::Vitals user = MakeVitals(kNoShield, kFullHealth, false, true);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(user, oc::kSelfDamagePerTick, oc::kSelfDamageLethal), oc::kSelfDamagePerTick);
}

TEST(OverchargeSelfCost, TheTickNeverTakesTheLastPointUnlessLethal) {
  const oc::Vitals user = MakeVitals(kNoShield, kLowHealth, false, true);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(user, oc::kSelfDamagePerTick, false), kLowHealth - oc::kHealthFloor);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(user, oc::kSelfDamagePerTick, true), oc::kSelfDamagePerTick);
}

TEST(OverchargeSelfCost, ATickThatExactlyKillsIsClampedUnlessLethal) {
  const oc::Vitals user = MakeVitals(kNoShield, kExactHealth, false, true);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(user, oc::kSelfDamagePerTick, false), kExactHealth - oc::kHealthFloor);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(user, oc::kSelfDamagePerTick, true), oc::kSelfDamagePerTick);
}

TEST(OverchargeSelfCost, ADeadUserTakesNoTick) {
  const oc::Vitals dead = MakeVitals(kNoShield, kFullHealth, true, true);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(dead, oc::kSelfDamagePerTick, false), kNoDamage);
  EXPECT_FLOAT_EQ(oc::SelfCostDamage(dead, oc::kSelfDamagePerTick, true), kNoDamage);
}

TEST(OverchargeSelfCost, TicksAreDueFromTheirTimeUntilTheCostEnds) {
  EXPECT_TRUE(oc::SelfCostTickDue(kStartMs, kStartMs, kStartMs + oc::kSelfDamageTickMs));
  EXPECT_FALSE(oc::SelfCostTickDue(kStartMs - kOneMs, kStartMs, kStartMs + oc::kSelfDamageTickMs));
  EXPECT_FALSE(oc::SelfCostTickDue(kStartMs + oc::kSelfDamageTickMs, kStartMs, kStartMs + oc::kSelfDamageTickMs));
}

TEST(OverchargeSelfCost, TheNextTickIsOneTickLaterAndNeverABurstAfterAHitch) {
  EXPECT_EQ(oc::NextSelfCostTickMs(kStartMs, kStartMs, oc::kSelfDamageTickMs), kStartMs + oc::kSelfDamageTickMs);
  EXPECT_EQ(oc::NextSelfCostTickMs(kStartMs + kHitchMs, kStartMs, oc::kSelfDamageTickMs),
            kStartMs + kHitchMs + oc::kSelfDamageTickMs);
  // A tick due a little before now, with the next due time still ahead of now: the next is the due time plus one tick.
  EXPECT_EQ(oc::NextSelfCostTickMs(kStartMs + kMidTickMs, kStartMs, oc::kSelfDamageTickMs), kStartMs + oc::kSelfDamageTickMs);
  // A tick due exactly now is taken, and the next one is a tick after now.
  EXPECT_EQ(oc::NextSelfCostTickMs(kStartMs + oc::kSelfDamageTickMs, kStartMs, oc::kSelfDamageTickMs),
            kStartMs + oc::kSelfDamageTickMs + oc::kSelfDamageTickMs);
}

TEST(OverchargeClient, TheClientBonusStartsAtZeroByConstruction) {
  const oc::ClientBonus client;
  EXPECT_FLOAT_EQ(client.bonus, 0.0f);
  EXPECT_FLOAT_EQ(oc::kClientDamageBonus, 0.0f);
}

TEST(OverchargeClient, ABoostedHitIsMultipliedByTheBonusItIsHandedAndNoOther) {
  const oc::ClientBonus client{kTestBonus};
  EXPECT_FLOAT_EQ(oc::ClientBoostedAmount(kClientAmount, true, client), kClientAmount + kClientAmount * kTestBonus);
  EXPECT_FLOAT_EQ(oc::ClientBoostedAmount(kClientAmount, false, client), kClientAmount);
}

TEST(OverchargeClient, NoSettingsReadLeavesABoostedHitUnchanged) {
  const oc::ClientBonus client;
  EXPECT_FLOAT_EQ(oc::ClientBoostedAmount(kClientAmount, true, client), kClientAmount);
  EXPECT_FLOAT_EQ(oc::ClientBoostedAmount(kNoDamage, true, client), kNoDamage);
}

TEST(OverchargeClient, ASettingsReadNamingABonusStillLeavesTheHitUnchanged) {
  // A fake settings table names a bonus of 0.25 (the value g_damage_bonus starts at); the port's rule takes no settings argument,
  // so the bonus the rule applies stays the port's own zero.
  struct FakeSettings {
    float damageBonus = kNamedSettingsBonus;
  };
  const FakeSettings named;
  const oc::ClientBonus client;
  EXPECT_FLOAT_EQ(named.damageBonus, kNamedSettingsBonus);
  EXPECT_FLOAT_EQ(oc::ClientBoostedAmount(kClientAmount, true, client), kClientAmount);
}

// ---- the rule's cheat death (Cat's AddBuff, FirstLink and EndBuff): a link's rez, the first link in a use, a relink and a new use

constexpr std::uint64_t kCheatLinkMs = kStartMs;
constexpr std::uint64_t kCheatUnlinkMs = kCheatLinkMs + oc::kMsPerSecond;
constexpr std::uint64_t kCheatRelinkMs = kCheatLinkMs + 2 * oc::kMsPerSecond;
constexpr std::uint64_t kCheatShortEndMs = kCheatLinkMs + kShortWindowSeconds * oc::kMsPerSecond;
constexpr std::uint64_t kCheatWindowEndMs = kCheatLinkMs + oc::kCheatDeathWindowMs;
constexpr std::uint64_t kCheatLastHoldMs = kCheatWindowEndMs - kOneMs;
constexpr std::uint64_t kCheatFreshEndMs = kCheatRelinkMs + oc::kCheatDeathWindowMs;
constexpr std::uint32_t kFirstCheatTarget = 100;
constexpr std::uint32_t kCheatTableSize = static_cast<std::uint32_t>(oc::kMaxLinks);

TEST(OverchargeCheatDeathRule, ALinkWithRezHoldsItsTargetFromTheLinkUntilTheWindowEnds) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLinkMs));
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLastHoldMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
}

TEST(OverchargeCheatDeathRule, ALinkWithoutRezNeverHolds) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, true}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatLinkMs), Refusal::kNone);
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatLinkMs));
}

TEST(OverchargeCheatDeathRule, TheUsersOwnHandleNeverHoldsEvenWithARezUse) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, true}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kUserHandle, kCheatLinkMs));
}

TEST(OverchargeCheatDeathRule, AnUnlinkedTargetDoesNotHold) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatUnlinkMs));
}

TEST(OverchargeCheatDeathRule, ARelinkInTheSameUseKeepsTheFirstLinksTime) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatRelinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatRelinkMs));
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLastHoldMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
}

TEST(OverchargeCheatDeathRule, ARelinkWithoutRezDoesNotHold) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatRelinkMs), Refusal::kNone);
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatRelinkMs));
}

// A link of a target that is already linked changes nothing, its first link and its rez (Cat's AddBuff with refresh off).
TEST(OverchargeCheatDeathRule, ALinkOfATargetAlreadyLinkedKeepsItsFirstTimeAndRez) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatRelinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLastHoldMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
}

TEST(OverchargeCheatDeathRule, ANewUseForgetsTheFirstTimeOfAnUnlinkedTarget) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatRelinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatRelinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatFreshEndMs));
}

TEST(OverchargeCheatDeathRule, AnotherPeersUseForgetsTheFirstTimeOfAnUnlinkedTarget) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  ASSERT_EQ(rules.Use(kPeerB, {kOtherTeammate, kSomePermille, kLongWindowSeconds, false}, kCheatRelinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatRelinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatFreshEndMs));
}

// A use that keeps a target linked keeps its first link: the buff runs on, and so does the hold.
TEST(OverchargeCheatDeathRule, ANewUseKeepsTheFirstTimeOfATargetStillLinked) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatUnlinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLastHoldMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
}

// A link made in one use keeps its first time through a later use while it stays linked. An unlink and a relink in that later use start a
// new first time: Cat's FirstLink is keyed to the use (powerboost.cpp FirstLink, the record's use), so the relink's use is not the link's.
TEST(OverchargeCheatDeathRule, ARelinkAfterALaterUseStartsANewFirstTime) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatUnlinkMs), Refusal::kNone);
  rules.Unlink(kPeerA, kTeammate);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatRelinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatWindowEndMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatFreshEndMs));
}

// The window is what the hold needs: once it has ended the hold ends, though the first link's seconds have not run out.
TEST(OverchargeCheatDeathRule, TheHoldEndsWhenTheWindowEndsEvenIfTheFirstLinkRuns) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kTeammate, kCheatLinkMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(kTeammate, kCheatShortEndMs));
}

// A new target, linked while every other remembered link is still linked, takes a free slot; the linked ones keep their first times.
TEST(OverchargeCheatDeathRule, ANewTargetTakesAFreeSlotAndLeavesTheLinkedOnesAlone) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget + 1, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget + 2, true, kCheatUnlinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kFirstCheatTarget, kCheatLastHoldMs));
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kFirstCheatTarget + 2, kCheatWindowEndMs));
}

// Handle zero is a valid damageable (kMinDamageable). A linked handle zero must not make a free slot look taken: a new target takes a free
// slot, and the linked handle zero keeps its first time.
TEST(OverchargeCheatDeathRule, ANewTargetTakesAFreeSlotWhenHandleZeroIsLinked) {
  oc::OverchargeRules rules;
  constexpr std::uint32_t kZeroHandle = 0;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kZeroHandle, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget, true, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget + 1, true, kCheatUnlinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kZeroHandle, kCheatLastHoldMs));
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kFirstCheatTarget, kCheatLastHoldMs));
}

// The table holds kMaxLinks remembered first links. With every slot taken and one target unlinked, a new target takes that slot, and
// every other target keeps its first time (a mutant that takes the first slot instead would drop a linked target's time).
TEST(OverchargeCheatDeathRule, AFullTableTakesTheUnlinkedTargetsSlotAndKeepsTheRest) {
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  for (std::uint32_t i = 0; i < kCheatTableSize; ++i) {
    ASSERT_EQ(rules.Link(kPeerA, kFirstCheatTarget + i, true, kCheatLinkMs), Refusal::kNone);
  }
  const std::uint32_t lastLinked = kFirstCheatTarget + kCheatTableSize - 1;
  rules.Unlink(kPeerA, lastLinked);
  const std::uint32_t newcomer = kFirstCheatTarget + kCheatTableSize;
  ASSERT_EQ(rules.Link(kPeerA, newcomer, true, kCheatUnlinkMs), Refusal::kNone);
  EXPECT_TRUE(rules.CheatDeathHoldsFor(kFirstCheatTarget, kCheatLastHoldMs));
  EXPECT_TRUE(rules.CheatDeathHoldsFor(newcomer, kCheatWindowEndMs));
  EXPECT_FALSE(rules.CheatDeathHoldsFor(lastLinked, kCheatUnlinkMs));
}

// ---- the process-damage pass-through (process_damage_adjust.h and runtime/combat/bindings/process_damage_pass_entry.h), on a fake object

namespace pdc = ::nevr_combat_overcharge;
namespace pdp = nevr_combat::binding_process_damage_pass;

// The handle's index is its low 16 bits, so a handle with bit 16 set must read the row of its low 16 bits. The table covers every handle up to
// that bit, so a read that ignores the mask stays inside it and gives a wrong row instead of a fault.
constexpr std::uint32_t kPdHighHandleBits = 0x10000u;
constexpr std::size_t kPdTableBytes = (static_cast<std::size_t>(kPdHighHandleBits) + kOtherTeammate + 1) * pdc::kHandleStride;
constexpr std::size_t kPdRowCount = 2;
constexpr std::size_t kPdGameBytes = 0x200;  // covers the slot table: value at +0x138, generation at +0x13a, 4 bytes an index
constexpr std::uint16_t kPdRowOfTeammate = 0;
constexpr std::uint16_t kPdRowOfOtherTeammate = 1;
constexpr float kPdHit = 100.0f;           // a hit that would kill a 30-health target after the reduction
constexpr float kPdSmallHit = 20.0f;
constexpr float kPdHealth = 30.0f;
constexpr float kPdNoShield = 0.0f;
constexpr float kPdShieldValue = 25.0f;
constexpr float kPdHealthValue = 60.0f;
constexpr float kPdOtherShield = 7.0f;
constexpr float kPdOtherHealth = 9.0f;
constexpr std::uint8_t kPdNoFlags = 0;
constexpr std::uint64_t kPdDmgType = 0x11;
constexpr std::uint64_t kPdBodyArg = 0x22;
constexpr std::uint8_t kPdFlipMask = 0xffu;  // XOR with this changes every bit of the byte it touches

struct PdStockRecord {
  int calls = 0;
  void* self = nullptr;
  std::uint64_t hdamage = 0;
  float damage = 0.0f;
  std::uint64_t dmgtype = 0;
  std::uint64_t bodypart = 0;
};
PdStockRecord g_pdStock;

void PdFakeStock(void* self, std::uint64_t hdamage, float damage, std::uint64_t dmgtype, std::uint64_t bodypart) {
  ++g_pdStock.calls;
  g_pdStock.self = self;
  g_pdStock.hdamage = hdamage;
  g_pdStock.damage = damage;
  g_pdStock.dmgtype = dmgtype;
  g_pdStock.bodypart = bodypart;
}

// The fake clock: the hit's time. Each test that needs a later hit sets it; the guard resets it.
std::uint64_t g_pdNowMs = kStartMs;
std::uint64_t PdNow() { return g_pdNowMs; }

// Hooks the fake stock function and the clock for one test; clears every hook after it.
struct PdEntryGuard {
  PdEntryGuard() {
    g_pdStock = PdStockRecord{};
    g_pdNowMs = kStartMs;
    pdp::g_stock = &PdFakeStock;
    pdp::g_now_ms = &PdNow;
  }
  ~PdEntryGuard() {
    pdp::g_stock = nullptr;
    pdp::g_rules = nullptr;
    pdp::g_now_ms = nullptr;
    pdp::g_selfCostCall = false;
  }
};

// A fake damageable system: this+0x100 holds the rows' address and this+0xd0 the handle table's. The table maps a handle to a row index,
// 4 bytes a handle (process_damage_server_targets.h, items 3 and 4).
struct PdObject {
  std::array<std::uint8_t, pdc::kThisRows + sizeof(const std::uint8_t*)> object{};
  std::vector<std::uint8_t> table = std::vector<std::uint8_t>(kPdTableBytes, 0);
  std::array<std::uint8_t, kPdRowCount * pdc::kRowStride> rows{};

  // The game object at [this+0xb8]: the slot table (value at +0x138, generation at +0x13a, 4 bytes an index), as the shooter lookup reads it.
  std::array<std::uint8_t, kPdGameBytes> game{};

  PdObject() {
    const std::uint8_t* rowsAt = rows.data();
    const std::uint8_t* tableAt = table.data();
    const std::uint8_t* gameAt = game.data();
    std::memcpy(object.data() + pdc::kThisRows, &rowsAt, sizeof rowsAt);
    std::memcpy(object.data() + pdc::kThisHandleTable, &tableAt, sizeof tableAt);
    std::memcpy(object.data() + pdc::kThisGame, &gameAt, sizeof gameAt);
  }
  void* self() { return object.data(); }
  void MapHandle(std::uint32_t handle, std::uint16_t row) {
    std::memcpy(table.data() + static_cast<std::size_t>(handle) * pdc::kHandleStride, &row, sizeof row);
  }
  void SetRow(std::uint16_t row, float shield, float health, std::uint8_t flags) {
    std::uint8_t* r = rows.data() + static_cast<std::size_t>(row) * pdc::kRowStride;
    std::memcpy(r + pdc::kRowFirstPool, &shield, sizeof shield);
    std::memcpy(r + pdc::kRowSecondPool, &health, sizeof health);
    r[pdc::kRowFlags] = flags;
  }
};

// The reduction the server table gives a window's target, as the adjustment applies it.
float ReducedHit(float hit) {
  return hit * (1.0f - static_cast<float>(oc::kServerDamageReductionPermille) / oc::kPermillePerUnit);
}

TEST(ProcessDamagePass, TheRowIsFoundThroughTheHandleTableAndItsPoolsAreTheFirstAndSecondPool) {
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.MapHandle(kOtherTeammate, kPdRowOfOtherTeammate);
  o.MapHandle(kTeammate | kPdHighHandleBits, kPdRowOfOtherTeammate);  // a trap: the masked lookup must not reach this entry
  o.SetRow(kPdRowOfTeammate, kPdShieldValue, kPdHealthValue, pdc::kFlagFirstPoolSpent);
  o.SetRow(kPdRowOfOtherTeammate, kPdOtherShield, kPdOtherHealth, pdc::kFlagDead);
  EXPECT_EQ(pdp::RowFor(o.rows.data(), o.table.data(), kTeammate), o.rows.data());
  EXPECT_EQ(pdp::RowFor(o.rows.data(), o.table.data(), kOtherTeammate), o.rows.data() + pdc::kRowStride);
  EXPECT_EQ(pdp::RowFor(o.rows.data(), o.table.data(), kTeammate | kPdHighHandleBits), o.rows.data());
  const oc::Vitals first = pdp::RowVitals(o.rows.data());
  EXPECT_FLOAT_EQ(first.shield, kPdShieldValue);
  EXPECT_FLOAT_EQ(first.health, kPdHealthValue);
  EXPECT_FALSE(first.dead);
  EXPECT_TRUE(first.shieldDown);
  const oc::Vitals second = pdp::RowVitals(o.rows.data() + pdc::kRowStride);
  EXPECT_FLOAT_EQ(second.shield, kPdOtherShield);
  EXPECT_FLOAT_EQ(second.health, kPdOtherHealth);
  EXPECT_TRUE(second.dead);
  EXPECT_FALSE(second.shieldDown);
}

TEST(ProcessDamagePass, AHitWithNoWindowReachesTheStockFunctionUnchangedWithItsArguments) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealth, kPdNoFlags);
  oc::OverchargeRules rules;
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_EQ(g_pdStock.calls, 1);
  EXPECT_EQ(g_pdStock.self, o.self());
  EXPECT_EQ(g_pdStock.hdamage, kTeammate);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_pdStock.dmgtype, kPdDmgType);
  EXPECT_EQ(g_pdStock.bodypart, kPdBodyArg);
}

TEST(ProcessDamagePass, ALinkedTeammateTakesTheServersReductionOnItsDamage) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, ReducedHit(kPdHit));
}

TEST(ProcessDamagePass, AnUnlinkedHandleTakesNoReduction) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kOtherTeammate, kPdRowOfOtherTeammate);
  o.SetRow(kPdRowOfOtherTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  oc::OverchargeRules rules;
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kOtherTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdHit);
}

TEST(ProcessDamagePass, ASelfCostHitIsNeverAdjusted) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::g_selfCostCall = true;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdHit);
}

// A hit that would kill a held rez target leaves it at kHealthFloor, after the reduction (Survivable).
TEST(ProcessDamagePass, AHeldRezTargetThatWouldDieStaysAtOneHealth) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  // A zero shield is a shield that is down: the stock sets the first-pool-spent flag when the shield empties (the targets header, item 4),
  // and Cat's WouldKill reaches health only then.
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealth, pdc::kFlagFirstPoolSpent);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdHealth - oc::kHealthFloor);
}

TEST(ProcessDamagePass, AHeldTargetWithoutRezTakesItsReducedHitAndDies) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealth, pdc::kFlagFirstPoolSpent);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, false, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, ReducedHit(kPdHit));
}

TEST(ProcessDamagePass, ADeadTargetIsNotHeldByTheRule) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealth, static_cast<std::uint8_t>(pdc::kFlagDead | pdc::kFlagFirstPoolSpent));
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  ASSERT_EQ(rules.Link(kPeerA, kTeammate, true, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, ReducedHit(kPdHit));
}

TEST(ProcessDamagePass, WithNoRulesTheStockFunctionRunsWithItsDamage) {
  PdEntryGuard guard;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdHit, kPdDmgType, kPdBodyArg);
  EXPECT_EQ(g_pdStock.calls, 1);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdHit);
}

// Cat's Hooked_Damage order: a boosted gun hit adds the body or head bonus first, then the target's reduction (here none, no window).
TEST(ProcessDamageAdjust, ABoostedGunBodyHitAddsTheBodyBonusAndAHeadHitTheHeadBonus) {
  oc::OverchargeRules rules;
  const oc::Vitals none;
  const oc::DamageCall body{kTeammate, kPdSmallHit, false, true, true, kBodyPart};
  const oc::DamageCall head{kTeammate, kPdSmallHit, false, true, true, oc::kHeadBodyPart};
  EXPECT_FLOAT_EQ(oc::AdjustedDamage(rules, body, none, kStartMs), kPdSmallHit + oc::kBodyBonusDamage);
  EXPECT_FLOAT_EQ(oc::AdjustedDamage(rules, head, none, kStartMs), kPdSmallHit + oc::kHeadBonusDamage);
}

TEST(ProcessDamageAdjust, ANonGunHitAndANoDamageHitGetNoBonus) {
  oc::OverchargeRules rules;
  const oc::Vitals none;
  const oc::DamageCall notGun{kTeammate, kPdSmallHit, false, true, false, kBodyPart};
  const oc::DamageCall zero{kTeammate, 0.0f, false, true, true, kBodyPart};
  EXPECT_FLOAT_EQ(oc::AdjustedDamage(rules, notGun, none, kStartMs), kPdSmallHit);
  EXPECT_FLOAT_EQ(oc::AdjustedDamage(rules, zero, none, kStartMs), 0.0f);
}

TEST(ProcessDamagePass, TheFirstDifferenceIsTheFirstChangedByteAndTheLengthWhenNoneChanged) {
  std::array<std::uint8_t, pdc::kPrologueBytes> live{};
  std::memcpy(live.data(), pdc::kProcessDamageServerPrologue.data(), live.size());
  EXPECT_EQ(pdp::FirstPrologueDifference(live.data()), live.size());
  for (std::size_t i = 0; i < live.size(); ++i) {
    SCOPED_TRACE(i);
    live[i] = static_cast<std::uint8_t>(live[i] ^ kPdFlipMask);
    EXPECT_EQ(pdp::FirstPrologueDifference(live.data()), i);
    live[i] = static_cast<std::uint8_t>(live[i] ^ kPdFlipMask);
  }
}

// The install's order (InstallPassThroughInto): the pinned bytes are checked before any attach; the target is published before the attach;
// a refused attach clears the slot. The edges are fakes, each keeping its own record.
struct PdInstallFake {
  std::array<std::uint8_t, pdc::kPrologueBytes> image{};
  bool attachResult = true;
  int attachCalls = 0;
  int refuseCalls = 0;
  std::uintptr_t slotValueAtAttach = 0;
  std::uintptr_t refusedTarget = 0;
};

PdInstallFake PdPinned() {
  PdInstallFake e;
  std::memcpy(e.image.data(), pdc::kProcessDamageServerPrologue.data(), e.image.size());
  return e;
}

bool PdInstall(PdInstallFake& e, void* resolved) {
  return pdp::InstallPassThroughInto(
      [resolved]() -> void* { return resolved; },
      [](void* at) -> bool { return pdp::FirstPrologueDifference(static_cast<const std::uint8_t*>(at)) == pdc::kPrologueBytes; },
      [&e](pdp::StockProcessDamageFn* slot, const char* /*name*/) -> bool {
        ++e.attachCalls;
        e.slotValueAtAttach = reinterpret_cast<std::uintptr_t>(*slot);
        if (!e.attachResult) return false;
        *slot = &PdFakeStock;
        return true;
      },
      [&e](void* at) {
        ++e.refuseCalls;
        e.refusedTarget = reinterpret_cast<std::uintptr_t>(at);
      });
}

TEST(ProcessDamagePassInstall, AChangedPrologueByteRefusesBeforeAnyAttachAndLeavesTheSlotAlone) {
  for (std::size_t i = 0; i < pdc::kPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    pdp::g_stock = nullptr;
    PdInstallFake e = PdPinned();
    e.image[i] = static_cast<std::uint8_t>(e.image[i] ^ kPdFlipMask);
    EXPECT_FALSE(PdInstall(e, e.image.data()));
    EXPECT_EQ(e.attachCalls, 0);
    EXPECT_EQ(e.refuseCalls, 1);
    EXPECT_EQ(e.refusedTarget, reinterpret_cast<std::uintptr_t>(e.image.data()));
    EXPECT_TRUE(pdp::g_stock == nullptr);
  }
  pdp::g_stock = nullptr;
}

TEST(ProcessDamagePassInstall, ThePinnedPrologueIsPublishedBeforeTheAttachAndTheTrampolineIsKept) {
  pdp::g_stock = nullptr;
  PdInstallFake e = PdPinned();
  EXPECT_TRUE(PdInstall(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_EQ(e.refuseCalls, 0);
  EXPECT_EQ(e.slotValueAtAttach, reinterpret_cast<std::uintptr_t>(e.image.data()));
  EXPECT_TRUE(pdp::g_stock == &PdFakeStock);
  pdp::g_stock = nullptr;
}

TEST(ProcessDamagePassInstall, ARefusedAttachClearsTheSlotAndAnUnresolvedTargetAttachesNothing) {
  pdp::g_stock = nullptr;
  PdInstallFake refused = PdPinned();
  refused.attachResult = false;
  EXPECT_FALSE(PdInstall(refused, refused.image.data()));
  EXPECT_EQ(refused.attachCalls, 1);
  EXPECT_TRUE(pdp::g_stock == nullptr);

  PdInstallFake unresolved = PdPinned();
  EXPECT_FALSE(PdInstall(unresolved, nullptr));
  EXPECT_EQ(unresolved.attachCalls, 0);
  EXPECT_EQ(unresolved.refuseCalls, 1);
  EXPECT_EQ(unresolved.refusedTarget, 0u);
  EXPECT_TRUE(pdp::g_stock == nullptr);
}

// ---- the shooter lookup (process_damage_pass_entry.h): the boosted shooter's bonus, through the three edges and the fake object

namespace ab = nevr_combat::binding_apply_damage_pass;

constexpr std::uint64_t kLookupShooter = 0x1234;      // the hit's shooter (the apply context's)
constexpr std::uint64_t kLookupSymbol = 0x5a5a;       // the player symbol's value, read through its pointer
constexpr std::uint64_t kLookupActor = 0x77;          // the slot's actor
constexpr std::uint32_t kLookupOwnSlot = 0x10000u;    // the shooter's slot: index 0, generation 1
constexpr std::uint16_t kLookupValue = 0;             // the slot table's value at index 0
constexpr std::uint16_t kLookupGeneration = 1;        // the slot table's generation at index 0
constexpr std::uint32_t kLookupNoHandle = 0xffffffffu;
constexpr std::uint64_t kLookupGunArg = 0x9;
std::uint64_t g_lookupSymbolWord = kLookupSymbol;

struct PdLookupRecord {
  int slotCalls = 0;
  int actorCalls = 0;
  int findCalls = 0;
  bool shooterResult = true;
  bool actorResult = true;
  bool findResult = true;
  bool guardRunsFn = true;
  bool guardResult = true;
  int guardCalls = 0;
  void* gameSeen = nullptr;
};
PdLookupRecord g_lookupRec;

bool PdFakeShooterSlot(void* game, std::uint32_t* out, std::uint64_t /*shooter*/) {
  ++g_lookupRec.slotCalls;
  g_lookupRec.gameSeen = game;
  *out = kLookupOwnSlot;
  return g_lookupRec.shooterResult;
}

bool PdFakeSlotActor(const std::uint8_t* /*game*/, std::uint16_t /*value*/, std::uint64_t* actorOut) {
  ++g_lookupRec.actorCalls;
  if (!g_lookupRec.actorResult) return false;
  *actorOut = kLookupActor;
  return true;
}

bool PdFakeFindHandle(void* /*self*/, std::uint64_t actor, std::uint64_t symbol, std::uint32_t* out) {
  ++g_lookupRec.findCalls;
  // A refused lookup still writes the handle it would have found, so a caller that ignores the refusal would see the boosted shooter.
  *out = (actor == kLookupActor && symbol == kLookupSymbol) ? kUserHandle : kLookupNoHandle;
  return g_lookupRec.findResult;
}

// The fake guard: runs the lookup when guardRunsFn is set (a normal return), and reports guardResult (false is a contained fault).
bool PdFakeGuardRun(void (*fn)(void*), void* ctx) {
  ++g_lookupRec.guardCalls;
  if (g_lookupRec.guardRunsFn) fn(ctx);
  return g_lookupRec.guardResult;
}

// Installs the three edges and the symbol for one test, and clears them and the apply context after it.
struct PdLookupGuard {
  PdLookupGuard() {
    g_lookupRec = PdLookupRecord{};
    pdp::g_shooter_slot = &PdFakeShooterSlot;
    pdp::g_slot_actor = &PdFakeSlotActor;
    pdp::g_find_handle = &PdFakeFindHandle;
    pdp::g_player_symbol = &g_lookupSymbolWord;
    pdp::g_guard_run = &PdFakeGuardRun;  // by default the guard runs the lookup and reports no fault
    ab::t_apply = ab::ApplyContext{};
  }
  ~PdLookupGuard() {
    pdp::g_shooter_slot = nullptr;
    pdp::g_slot_actor = nullptr;
    pdp::g_find_handle = nullptr;
    pdp::g_player_symbol = nullptr;
    pdp::g_guard_run = nullptr;
    ab::t_apply = ab::ApplyContext{};
  }
};

// The slot table of the fake game object: index 0 holds the value and the generation the shooter's slot names.
void SetLookupSlotTable(PdObject& o) {
  std::memcpy(o.game.data() + nevr_combat::overcharge::kSlotTableValue, &kLookupValue, sizeof kLookupValue);
  std::memcpy(o.game.data() + nevr_combat::overcharge::kSlotTableGen, &kLookupGeneration, sizeof kLookupGeneration);
}

TEST(ShooterLookup, ABoostedShootersGunBodyHitAddsTheBonusBeforeTheStockFunction) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit + oc::kBodyBonusDamage);
  EXPECT_EQ(g_lookupRec.slotCalls, 1);
  EXPECT_EQ(g_lookupRec.actorCalls, 1);
  EXPECT_EQ(g_lookupRec.findCalls, 1);
  EXPECT_EQ(g_lookupRec.gameSeen, static_cast<void*>(o.game.data()));
}

TEST(ShooterLookup, AHeadShotOfABoostedShooterAddsTheHeadBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, oc::kHeadBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit + oc::kHeadBonusDamage);
}

TEST(ShooterLookup, AShooterWithNoOpenUseAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.slotCalls, 1);
}

// Cat looks a shooter up only inside an apply (t_in_apply): a hit outside one makes no game call.
TEST(ShooterLookup, AHitOutsideAnApplyMakesNoLookupAndAddsNothing) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.slotCalls, 0);
  EXPECT_EQ(g_lookupRec.actorCalls, 0);
  EXPECT_EQ(g_lookupRec.findCalls, 0);
}

// A shooter whose use has ended (its window is over at the hit) is not boosted: the bonus is read at the hit's time.
TEST(ShooterLookup, AShooterWhoseUseHasEndedAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kShortWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  constexpr std::uint64_t kAfterUseMs = kCheatLinkMs + kLongWindowSeconds * oc::kMsPerSecond;  // well past the one-second use
  g_pdNowMs = kAfterUseMs;
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  g_pdNowMs = kStartMs;
}

// The bonus is for guns only (Cat's t_gun): a hit with no known gun (zero, or the unknown sentinel) gets none.
TEST(ShooterLookup, ABoostedShooterWithNoKnownGunAddsNothing) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  for (const std::uint64_t gun : {std::uint64_t{0}, nevr_combat::overcharge::kNoShooter}) {
    SCOPED_TRACE(gun);
    ab::t_apply = ab::ApplyContext{true, kLookupShooter, gun, kBodyPart, o.self()};
    pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
    EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  }
}

// The refusal paths of the slot-actor and handle edges: a refused edge ends the lookup with no shooter, so no bonus and no later call.
TEST(ShooterLookup, AnActorLookupThatFailsAddsNoBonusAndMakesNoHandleLookup) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  g_lookupRec.actorResult = false;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.actorCalls, 1);
  EXPECT_EQ(g_lookupRec.findCalls, 0);
}

TEST(ShooterLookup, AHandleLookupThatFailsAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  g_lookupRec.findResult = false;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.actorCalls, 1);
  EXPECT_EQ(g_lookupRec.findCalls, 1);
}

// Cat looks the shooter up only for a hit above zero (Hooked_Damage, damage > 0): a zero hit makes no game call.
TEST(ShooterLookup, AZeroDamageHitMakesNoLookup) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, 0.0f, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, 0.0f);
  EXPECT_EQ(g_lookupRec.slotCalls, 0);
}

// With no guard edge the lookup is not made at all: an install that sets the edges without the guard gets no lookup, not an unguarded one.
TEST(ShooterLookup, ANoGuardEdgeMakesNoLookup) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::g_guard_run = nullptr;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.slotCalls, 0);
  EXPECT_EQ(g_lookupRec.actorCalls, 0);
}

// The guard around the whole lookup (g_guard_run): a fault inside it leaves no shooter; a normal return lets the bonus through.
TEST(ShooterLookup, AFaultInsideTheGuardedLookupAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::g_guard_run = &PdFakeGuardRun;
  g_lookupRec.guardRunsFn = false;
  g_lookupRec.guardResult = false;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.guardCalls, 1);
  EXPECT_EQ(g_lookupRec.slotCalls, 0);
}

TEST(ShooterLookup, AGuardedLookupThatReturnsNormallyAddsTheBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::g_guard_run = &PdFakeGuardRun;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit + oc::kBodyBonusDamage);
  EXPECT_EQ(g_lookupRec.guardCalls, 1);
}

// The lookup ran, then the guard reported a fault: the result is not used, so no bonus (a guard whose result is ignored would add it).
TEST(ShooterLookup, AFaultAfterTheLookupRanStillAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  pdp::g_guard_run = &PdFakeGuardRun;
  g_lookupRec.guardRunsFn = true;
  g_lookupRec.guardResult = false;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.slotCalls, 1);
}

// A context left for another system (an apply that never restored, on a different object) is not the current hit's: no lookup, no bonus.
TEST(ShooterLookup, AContextRecordedForAnotherSystemIsNotTheCurrentHit) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  PdObject other;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, other.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.slotCalls, 0);
}

// A lookup that faulted (its wrapper returned false) yields no shooter, so no bonus; the hit runs stock.
TEST(ShooterLookup, AFaultedShooterLookupAddsNoBonus) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  g_lookupRec.shooterResult = false;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.actorCalls, 0);
}

// With an edge null (the install refused, or not yet run) the lookup is not made, and the bonus is off.
TEST(ShooterLookup, ANullEdgeMakesNoLookupAndTheBonusIsOff) {
  PdEntryGuard guard;
  PdLookupGuard lookup;
  pdp::g_shooter_slot = nullptr;
  PdObject o;
  o.MapHandle(kTeammate, kPdRowOfTeammate);
  o.SetRow(kPdRowOfTeammate, kPdNoShield, kPdHealthValue, kPdNoFlags);
  SetLookupSlotTable(o);
  oc::OverchargeRules rules;
  ASSERT_EQ(rules.Use(kPeerA, {kUserHandle, kSomePermille, kLongWindowSeconds, false}, kCheatLinkMs), Refusal::kNone);
  pdp::g_rules = &rules;
  ab::t_apply = ab::ApplyContext{true, kLookupShooter, kLookupGunArg, kBodyPart, o.self()};
  pdp::ProcessDamageServerPassThroughEntry(o.self(), kTeammate, kPdSmallHit, kPdDmgType, kPdBodyArg);
  EXPECT_FLOAT_EQ(g_pdStock.damage, kPdSmallHit);
  EXPECT_EQ(g_lookupRec.actorCalls, 0);
}

// ---- the apply pass-through (runtime/combat/bindings/apply_damage_pass_entry.h): the hit's context for the stock call, and the install order

struct ApplyRecord {
  int calls = 0;
  void* cs = nullptr;
  std::uint64_t handle = 0;
  float damage = 0.0f;
  std::uint64_t shooter = 0;
  std::uint64_t a5 = 0;
  std::uint64_t a6 = 0;
  std::uint64_t a7 = 0;
  std::uint64_t a8 = 0;
  std::uint64_t a9 = 0;
  std::uint64_t a10 = 0;
  // The thread's context as the stock function sees it, read at its entry.
  bool ctxInApply = false;
  std::uint64_t ctxShooter = 0;
  std::uint64_t ctxGun = 0;
  int ctxPart = 0;
  void* ctxCs = nullptr;
};
ApplyRecord g_applyRec;

void FakeApplyStock(void* cs, std::uint64_t handle, float damage, std::uint64_t shooter, std::uint64_t a5, std::uint64_t a6,
                    std::uint64_t a7, std::uint64_t a8, std::uint64_t a9, std::uint64_t a10) {
  ++g_applyRec.calls;
  g_applyRec.cs = cs;
  g_applyRec.handle = handle;
  g_applyRec.damage = damage;
  g_applyRec.shooter = shooter;
  g_applyRec.a5 = a5;
  g_applyRec.a6 = a6;
  g_applyRec.a7 = a7;
  g_applyRec.a8 = a8;
  g_applyRec.a9 = a9;
  g_applyRec.a10 = a10;
  g_applyRec.ctxInApply = ab::t_apply.inApply;
  g_applyRec.ctxShooter = ab::t_apply.shooter;
  g_applyRec.ctxGun = ab::t_apply.gun;
  g_applyRec.ctxPart = ab::t_apply.part;
  g_applyRec.ctxCs = ab::t_apply.cs;
}

// Hooks the fake stock apply and resets the thread's context, for one test; clears both after it.
struct ApplyGuard {
  ApplyGuard() {
    g_applyRec = ApplyRecord{};
    ab::g_stock_apply = &FakeApplyStock;
    ab::t_apply = ab::ApplyContext{};
  }
  ~ApplyGuard() {
    ab::g_stock_apply = nullptr;
    ab::t_apply = ab::ApplyContext{};
  }
};

constexpr std::uint64_t kApplyHandle = 0x33;
constexpr std::uint64_t kApplyShooter = 0x1234;
constexpr std::uint64_t kApplyA5 = 1;
constexpr std::uint64_t kApplyA6 = 2;
constexpr std::uint64_t kApplyPartWide = 0x105;   // Cat takes the body part as its low byte: 5
constexpr std::uint64_t kApplyGunArg = 0x9;
constexpr std::uint64_t kApplyA9 = 3;
constexpr std::uint64_t kApplyA10 = 4;
constexpr float kApplyDamage = 12.0f;
constexpr int kApplyPartLow = 5;

TEST(ApplyPassThrough, TheContextIsEmptyOutsideAnApplyCall) {
  ApplyGuard guard;
  EXPECT_FALSE(ab::t_apply.inApply);
  EXPECT_EQ(ab::t_apply.shooter, oc::kNoShooter);
  EXPECT_EQ(ab::t_apply.gun, 0u);
  EXPECT_EQ(ab::t_apply.part, -1);
}

TEST(ApplyPassThrough, TheStockCallSeesTheHitsShooterGunAndBodyPartAndEverythingElseUnchanged) {
  ApplyGuard guard;
  int game = 0;
  ab::ApplyDamageAndNotifyPassThroughEntry(&game, kApplyHandle, kApplyDamage, kApplyShooter, kApplyA5, kApplyA6, kApplyPartWide,
                                           kApplyGunArg, kApplyA9, kApplyA10);
  EXPECT_EQ(g_applyRec.calls, 1);
  EXPECT_TRUE(g_applyRec.ctxInApply);
  EXPECT_EQ(g_applyRec.ctxShooter, kApplyShooter);
  EXPECT_EQ(g_applyRec.ctxGun, kApplyGunArg);
  EXPECT_EQ(g_applyRec.ctxPart, kApplyPartLow);
  EXPECT_EQ(g_applyRec.ctxCs, static_cast<void*>(&game));
  EXPECT_EQ(g_applyRec.cs, static_cast<void*>(&game));
  EXPECT_EQ(g_applyRec.handle, kApplyHandle);
  EXPECT_FLOAT_EQ(g_applyRec.damage, kApplyDamage);
  EXPECT_EQ(g_applyRec.shooter, kApplyShooter);
  EXPECT_EQ(g_applyRec.a5, kApplyA5);
  EXPECT_EQ(g_applyRec.a6, kApplyA6);
  EXPECT_EQ(g_applyRec.a7, kApplyPartWide);
  EXPECT_EQ(g_applyRec.a8, kApplyGunArg);
  EXPECT_EQ(g_applyRec.a9, kApplyA9);
  EXPECT_EQ(g_applyRec.a10, kApplyA10);
  EXPECT_FALSE(ab::t_apply.inApply);
  EXPECT_EQ(ab::t_apply.shooter, oc::kNoShooter);
}

// An apply inside another (Cat's outer flag and saved values) leaves the outer hit's context as it was.
constexpr std::uint64_t kOuterShooter = 0x11;
constexpr std::uint64_t kOuterGun = 0x2;
constexpr int kOuterPart = 3;

TEST(ApplyPassThrough, AnApplyCallRestoresTheContextItReplaced) {
  ApplyGuard guard;
  ab::t_apply = ab::ApplyContext{true, kOuterShooter, kOuterGun, kOuterPart};
  int game = 0;
  ab::ApplyDamageAndNotifyPassThroughEntry(&game, kApplyHandle, kApplyDamage, kApplyShooter, kApplyA5, kApplyA6, kApplyPartWide,
                                           kApplyGunArg, kApplyA9, kApplyA10);
  EXPECT_TRUE(ab::t_apply.inApply);
  EXPECT_EQ(ab::t_apply.shooter, kOuterShooter);
  EXPECT_EQ(ab::t_apply.gun, kOuterGun);
  EXPECT_EQ(ab::t_apply.part, kOuterPart);
}

struct ApplyInstallFake {
  std::array<std::uint8_t, pdc::kApplyPrologueBytes> image{};
  bool attachResult = true;
  int attachCalls = 0;
  int refuseCalls = 0;
  std::uintptr_t slotValueAtAttach = 0;
  std::uintptr_t refusedTarget = 0;
};

ApplyInstallFake ApplyPinned() {
  ApplyInstallFake e;
  std::memcpy(e.image.data(), pdc::kApplyDamageAndNotifyPrologue.data(), e.image.size());
  return e;
}

bool ApplyInstall(ApplyInstallFake& e, void* resolved) {
  return ::nevr_combat::binding_pass_through::InstallPassThroughSlot(
      ab::g_stock_apply,
      [resolved]() -> void* { return resolved; },
      [](void* at) -> bool { return ab::FirstApplyPrologueDifference(static_cast<const std::uint8_t*>(at)) == pdc::kApplyPrologueBytes; },
      [&e](ab::StockApplyFn* slot, const char* /*name*/) -> bool {
        ++e.attachCalls;
        e.slotValueAtAttach = reinterpret_cast<std::uintptr_t>(*slot);
        if (!e.attachResult) return false;
        *slot = &FakeApplyStock;
        return true;
      },
      [&e](void* at) {
        ++e.refuseCalls;
        e.refusedTarget = reinterpret_cast<std::uintptr_t>(at);
      },
      ab::kApplyHookName);
}

TEST(ApplyPassThroughInstall, AChangedPrologueByteRefusesBeforeAnyAttach) {
  for (std::size_t i = 0; i < pdc::kApplyPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    ab::g_stock_apply = nullptr;
    ApplyInstallFake e = ApplyPinned();
    e.image[i] = static_cast<std::uint8_t>(e.image[i] ^ kPdFlipMask);
    EXPECT_FALSE(ApplyInstall(e, e.image.data()));
    EXPECT_EQ(e.attachCalls, 0);
    EXPECT_EQ(e.refuseCalls, 1);
    EXPECT_EQ(e.refusedTarget, reinterpret_cast<std::uintptr_t>(e.image.data()));
    EXPECT_TRUE(ab::g_stock_apply == nullptr);
  }
  ab::g_stock_apply = nullptr;
}

TEST(ApplyPassThroughInstall, ThePinnedPrologueIsPublishedBeforeTheAttachAndTheTrampolineIsKept) {
  ab::g_stock_apply = nullptr;
  ApplyInstallFake e = ApplyPinned();
  EXPECT_TRUE(ApplyInstall(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_EQ(e.refuseCalls, 0);
  EXPECT_EQ(e.slotValueAtAttach, reinterpret_cast<std::uintptr_t>(e.image.data()));
  EXPECT_TRUE(ab::g_stock_apply == &FakeApplyStock);
  ab::g_stock_apply = nullptr;
}

TEST(ApplyPassThroughInstall, ARefusedAttachClearsTheSlot) {
  ab::g_stock_apply = nullptr;
  ApplyInstallFake e = ApplyPinned();
  e.attachResult = false;
  EXPECT_FALSE(ApplyInstall(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_TRUE(ab::g_stock_apply == nullptr);
}

}  // namespace

// The OVERCHARGE cutover's wire step (overcharge.h WireStepFor, overcharge_cutover::OnFrame in runtime/combat/combat.cpp): the rules are wired only
// once the edge has registered the messages, and a refusal the edge reports for good wins over a registration.
TEST(OverchargeWire, AWireStepWiresOnlyAfterRegistrationAndARefusalWinsOverIt) {
  using nevr_combat::overcharge::WireStep;
  using nevr_combat::overcharge::WireStepFor;
  EXPECT_EQ(WireStepFor(false, false), WireStep::kWait);   // no edge host yet: nothing is asked, nothing is wired
  EXPECT_EQ(WireStepFor(true, false), WireStep::kWire);    // registered: the rules are wired now
  EXPECT_EQ(WireStepFor(false, true), WireStep::kRefuse);  // refused for good, and not registered: OVERCHARGE is turned off
  EXPECT_EQ(WireStepFor(true, true), WireStep::kRefuse);   // refused and registered: a refusal wins, the rules are never wired
}

// The held OVERCHARGE use (overcharge.h PendingUse, combat.cpp SendHeldUse): a use is sent only when the authority takes it, a use the
// authority is not ready for stays held with the same fields until it is taken or it is too old, a newer use replaces a held one, and a
// held use can be discarded.
TEST(OverchargePending, AHeldUseIsSentOnlyWhenTheAuthorityTakesItAndKeepsItsFieldsUntilThen) {
  using nevr_combat::overcharge::PendingOutcome;
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  EXPECT_EQ(held.Offer(0, [](const nevr_combat::overcharge::OverchargeUse&) { return true; }), PendingOutcome::kNone);
  nevr_combat::overcharge::OverchargeUse use{};
  use.damageable = 7;
  use.drPermille = 500;
  use.seconds = 12;
  use.rez = true;
  EXPECT_FALSE(held.Hold(use, 0));
  std::uint32_t seenDamageable = 0;
  std::uint32_t seenDrPermille = 0;
  int offers = 0;
  const auto notReadyThenReady = [&](const nevr_combat::overcharge::OverchargeUse& offered) {
    ++offers;
    seenDamageable = offered.damageable;
    seenDrPermille = offered.drPermille;
    return offers >= 2;
  };
  EXPECT_EQ(held.Offer(1, notReadyThenReady), PendingOutcome::kWaiting);
  EXPECT_TRUE(held.Held()) << "a use the authority was not ready for was released";
  EXPECT_EQ(held.Offer(2, notReadyThenReady), PendingOutcome::kSent);
  EXPECT_FALSE(held.Held());
  EXPECT_EQ(seenDamageable, 7u);
  EXPECT_EQ(seenDrPermille, 500u);
  EXPECT_EQ(held.Offer(3, notReadyThenReady), PendingOutcome::kNone);
  EXPECT_EQ(offers, 2) << "a sent use was offered again";
}

TEST(OverchargePending, ANewerUseReplacesAHeldOneAndSaysSo) {
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  nevr_combat::overcharge::OverchargeUse older{};
  older.damageable = 3;
  nevr_combat::overcharge::OverchargeUse newer{};
  newer.damageable = 9;
  EXPECT_FALSE(held.Hold(older, 0));
  EXPECT_TRUE(held.Hold(newer, 0)) << "a use still held was not reported as replaced";
  std::uint32_t sent = 0;
  held.Offer(0, [&](const nevr_combat::overcharge::OverchargeUse& offered) {
    sent = offered.damageable;
    return true;
  });
  EXPECT_EQ(sent, 9u) << "the older use was sent instead of the newer one";
}

TEST(OverchargePending, AUseHeldLongerThanTheLimitIsDroppedWithoutAnOffer) {
  using nevr_combat::overcharge::kHeldUseMaxMs;
  using nevr_combat::overcharge::PendingOutcome;
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  nevr_combat::overcharge::OverchargeUse use{};
  use.damageable = 5;
  EXPECT_FALSE(held.Hold(use, 1000));
  int offers = 0;
  const auto takeIt = [&](const nevr_combat::overcharge::OverchargeUse&) {
    ++offers;
    return true;
  };
  EXPECT_EQ(held.Offer(1000 + kHeldUseMaxMs, takeIt), PendingOutcome::kSent) << "a use exactly at the limit was dropped";
  EXPECT_FALSE(held.Hold(use, 1000));
  EXPECT_EQ(held.Offer(1000 + kHeldUseMaxMs + 1, takeIt), PendingOutcome::kExpired) << "a use past the limit was sent";
  EXPECT_FALSE(held.Held());
  EXPECT_EQ(offers, 1) << "an expired use was offered to the authority";
}

TEST(OverchargePending, ADiscardReleasesTheHeldUseAndSaysWhetherOneWasHeld) {
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  EXPECT_FALSE(held.Discard());
  nevr_combat::overcharge::OverchargeUse use{};
  EXPECT_FALSE(held.Hold(use, 0));
  EXPECT_TRUE(held.Discard()) << "a held use was not reported as discarded";
  EXPECT_FALSE(held.Held());
  EXPECT_FALSE(held.Discard());
}

// After the authority refuses the message type for good (combat.cpp RefuseUses), no use is held: a use held at the refusal is released,
// and a later hold is refused, so the sink can log every dropped use.
TEST(OverchargePending, AfterARefusalNoUseIsHeldAndTheHeldOneIsReleased) {
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  nevr_combat::overcharge::OverchargeUse use{};
  use.damageable = 4;
  EXPECT_FALSE(held.Hold(use, 0));
  EXPECT_FALSE(held.Refused());
  EXPECT_TRUE(held.Refuse()) << "a use held at the refusal was not released";
  EXPECT_TRUE(held.Refused());
  EXPECT_FALSE(held.Held());
  EXPECT_FALSE(held.Hold(use, 0)) << "a use was held after the authority refused the message type";
  EXPECT_FALSE(held.Held());
  EXPECT_FALSE(held.Refuse()) << "a second refusal reported a use that was held";
}

// The edge's release (combat.cpp DropHeldUse) closes the use path the same way a refusal does: the use held at the release is released, and
// a use after the release is not held. Without this, the heal route would keep holding uses that nothing sends.
TEST(OverchargePending, AUseAfterTheEdgeIsReleasedIsNotHeldAndTheHeldOneIsReleased) {
  using nevr_combat::overcharge::PendingUse;
  PendingUse held;
  nevr_combat::overcharge::OverchargeUse use{};
  use.damageable = 6;
  EXPECT_FALSE(held.Hold(use, 0));
  EXPECT_TRUE(held.Refuse()) << "a use held at the release was not released";
  EXPECT_FALSE(held.Hold(use, 1)) << "a use was held after the edge was released";
  EXPECT_FALSE(held.Held());
  EXPECT_TRUE(held.Refused()) << "the release did not record that the use path is closed";
}
