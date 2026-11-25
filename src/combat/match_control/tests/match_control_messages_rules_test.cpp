// Tests for combat/match_control/match_control_messages_rules.h: who a role takes a match-control message from, the podium's PAUSE ask
// read from the mailbox's ask byte, the rate each type registers with and the bound of the records the core writes
// (docs/adr/0050-combat-message-schema.md sections 3, 4, 7 and 8).
#include "combat/match_control/match_control_messages_rules.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "runtime/combat/rules_state.h"

namespace mc = nevr_combat::match_control;

namespace {

constexpr std::uint64_t kPeerA = 11;
constexpr std::uint64_t kPeerB = 12;
constexpr std::uint64_t kOutsider = 99;
constexpr std::uint64_t kAuthority = 7;
constexpr std::uint64_t kOtherAuthority = 8;

// ADR 0050 section 7 and 8, as literals, so a drifted constant fails here.
constexpr std::uint32_t kAdrTypePerWindow = 10;
constexpr std::uint64_t kAdrWindowMs = 10000;
constexpr std::uint32_t kAdrRecordsPerWindow = 10;

// The podium's ask byte (veilnet.cpp: WANT_CHASSIS, WANT_RATE, WANT_PAUSE; the first two are local to that file, so they are literals here).
constexpr std::uint8_t kVeilnetWantChassis = 0x80;
constexpr std::uint8_t kVeilnetWantRate = 0x40;
constexpr std::uint8_t kVeilnetWantPause = 0x20;
constexpr unsigned kByteValues = 256;

constexpr std::uint64_t kStartMs = 4000;
constexpr std::uint64_t kLastMsOfWindow = kStartMs + kAdrWindowMs - 1;
constexpr std::uint64_t kFirstMsOfNextWindow = kStartMs + kAdrWindowMs;
constexpr std::uint64_t kThree = 3;
constexpr std::uint64_t kExtraRecords = 4;

// ---- admission

TEST(MatchControlMessagesAdmission, AServerTakesARulesAskFromAPeerOfItsMatchOnly) {
  const std::array<std::uint64_t, 2> peers{kPeerA, kPeerB};
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kServer, kPeerA, peers), mc::Admission::kTaken);
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kServer, kPeerB, peers), mc::Admission::kTaken);
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kServer, kOutsider, peers), mc::Admission::kWrongSender);
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kServer, 0, peers), mc::Admission::kWrongSender) << "a peer of 0 is no peer of this match";
}

TEST(MatchControlMessagesAdmission, AServerWithNoMatchTakesNothing) {
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kServer, kPeerA, {}), mc::Admission::kWrongSender);
}

TEST(MatchControlMessagesAdmission, AClientRefusesARulesAskWhoeverSendsIt) {
  const std::array<std::uint64_t, 1> peers{kPeerA};
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kClient, kPeerA, peers), mc::Admission::kNotForClient);
  EXPECT_EQ(mc::AdmitRulesAsk(mc::Role::kClient, kOutsider, {}), mc::Admission::kNotForClient);
}

TEST(MatchControlMessagesAdmission, AClientTakesRulesFromItsAuthorityPeerOnly) {
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, kAuthority, kAuthority), mc::Admission::kTaken);
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, kPeerA, kAuthority), mc::Admission::kWrongSender);
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, kAuthority, kOtherAuthority), mc::Admission::kWrongSender);
}

TEST(MatchControlMessagesAdmission, AClientWithNoAuthorityCannotSayTheRulesCameFromItsServer) {
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, kAuthority, std::nullopt), mc::Admission::kWrongSender);
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, 0, std::nullopt), mc::Admission::kWrongSender) << "a sender of 0 is not 'no authority'";
  EXPECT_EQ(mc::AdmitRules(mc::Role::kClient, 0, std::optional<std::uint64_t>(0)), mc::Admission::kTaken) << "an authority of 0 is one";
}

TEST(MatchControlMessagesAdmission, AServerRefusesRulesWhoeverSendsThem) {
  EXPECT_EQ(mc::AdmitRules(mc::Role::kServer, kPeerA, kPeerA), mc::Admission::kNotForServer);
  EXPECT_EQ(mc::AdmitRules(mc::Role::kServer, kOutsider, std::nullopt), mc::Admission::kNotForServer);
}

TEST(MatchControlMessagesAdmission, EachAdmissionHasItsAdrToken) {
  EXPECT_STREQ(mc::AdmissionName(mc::Admission::kTaken), "taken");
  EXPECT_STREQ(mc::AdmissionName(mc::Admission::kNotForServer), "not_for_server");
  EXPECT_STREQ(mc::AdmissionName(mc::Admission::kNotForClient), "not_for_client");
  EXPECT_STREQ(mc::AdmissionName(mc::Admission::kWrongSender), "wrong_sender");
}

// ---- the podium's ask byte

TEST(MatchControlMessagesPodium, TheAskBitsAreVeilnetsAndTheRuntimesRulesState) {
  EXPECT_EQ(mc::kPodiumWantPause, kVeilnetWantPause);
  EXPECT_EQ(mc::kPodiumWantPause, nevr_combat::rules::kWantPause) << "rules_state.h names the PAUSE ask";
  EXPECT_EQ(mc::kPodiumWantRate, kVeilnetWantRate);
  EXPECT_EQ(mc::kPodiumWantChassis, kVeilnetWantChassis);
  EXPECT_EQ(mc::kPodiumValueBit, 1);
}

// Every value of the byte: a PAUSE ask is a byte with the PAUSE bit set and neither of the two kinds the podium tells apart first.
TEST(MatchControlMessagesPodium, EveryByteIsAPauseAskOnlyWhenItIsOneAndItsValueIsBitZero) {
  for (unsigned value = 0; value < kByteValues; ++value) {
    SCOPED_TRACE(value);
    const auto want = static_cast<std::uint8_t>(value);
    const bool pause = (value & kVeilnetWantPause) != 0 && (value & (kVeilnetWantChassis | kVeilnetWantRate)) == 0;
    const std::optional<mc::RulesAsk> ask = mc::PodiumPauseAsk(want);
    ASSERT_EQ(ask.has_value(), pause);
    if (!ask) continue;
    EXPECT_EQ(ask->rule, mc::AskRule::kPause);
    EXPECT_EQ(ask->on, (value & 1) != 0);
  }
}

TEST(MatchControlMessagesPodium, ARateAskIsNotAPauseAskEvenWithThePauseBitSet) {
  // The podium's byte holds WANT_RATE | up (veilnet.cpp turns it into the step it sends); a rate ask is no PAUSE ask, even with the
  // PAUSE bit also set.
  EXPECT_FALSE(mc::PodiumPauseAsk(static_cast<std::uint8_t>(kVeilnetWantRate | 1)).has_value());
  EXPECT_FALSE(mc::PodiumPauseAsk(static_cast<std::uint8_t>(kVeilnetWantRate | kVeilnetWantPause)).has_value());
}

// ---- the rate each type registers with

TEST(MatchControlMessagesRate, BothTypesAreBoundedAtTheAdrsTenPerTypeInTenSeconds) {
  EXPECT_EQ(mc::kTypePerWindow, kAdrTypePerWindow);
  EXPECT_EQ(mc::kTypeWindowMs, kAdrWindowMs);
  EXPECT_EQ(mc::kRulesAskRate.perWindow, kAdrTypePerWindow);
  EXPECT_EQ(mc::kRulesAskRate.windowMs, kAdrWindowMs);
  EXPECT_EQ(mc::kRulesRate.perWindow, kAdrTypePerWindow);
  EXPECT_EQ(mc::kRulesRate.windowMs, kAdrWindowMs);
}

// ---- the records' bound

TEST(MatchControlMessagesRecordBound, TheBoundIsTheAdrsTenInTenSeconds) {
  EXPECT_EQ(mc::kRecordsPerWindow, kAdrRecordsPerWindow);
  EXPECT_EQ(mc::kRecordWindowMs, kAdrWindowMs);
}

TEST(MatchControlMessagesRecordBound, TenRecordsAreWrittenAndTheRestAreCountedInTheNextWindowsFirst) {
  mc::RecordBound bound;
  std::uint64_t unlogged = 0;
  for (std::uint32_t i = 0; i < kAdrRecordsPerWindow; ++i) {
    SCOPED_TRACE(i);
    ASSERT_TRUE(bound.Take(kStartMs, &unlogged));
    EXPECT_EQ(unlogged, 0U);
  }
  for (std::uint64_t i = 0; i < kExtraRecords; ++i) EXPECT_FALSE(bound.Take(kStartMs, &unlogged)) << i;
  ASSERT_TRUE(bound.Take(kFirstMsOfNextWindow, &unlogged));
  EXPECT_EQ(unlogged, kExtraRecords) << "the records the window did not write are counted in the next written one";
  ASSERT_TRUE(bound.Take(kFirstMsOfNextWindow, &unlogged));
  EXPECT_EQ(unlogged, 0U) << "a count is reported once";
}

TEST(MatchControlMessagesRecordBound, TheWindowEndsAtTenSecondsAndNotBefore) {
  mc::RecordBound bound;
  std::uint64_t unlogged = 0;
  for (std::uint32_t i = 0; i < kAdrRecordsPerWindow; ++i) ASSERT_TRUE(bound.Take(kStartMs, &unlogged));
  EXPECT_FALSE(bound.Take(kLastMsOfWindow, &unlogged)) << "9999 ms after the window began is still the window";
  EXPECT_TRUE(bound.Take(kFirstMsOfNextWindow, &unlogged)) << "10000 ms after is the next";
}

TEST(MatchControlMessagesRecordBound, TheFirstRecordOfAProcessStartingAtZeroIsWritten) {
  mc::RecordBound bound;
  std::uint64_t unlogged = kThree;
  EXPECT_TRUE(bound.Take(0, &unlogged));
  EXPECT_EQ(unlogged, 0U);
}

// ---- two rules messages

TEST(MatchControlMessagesSameRules, EachOfTheNineFieldsTellsTwoMessagesApart) {
  const mc::RulesMessage base;
  EXPECT_TRUE(mc::SameRules(base, base));
  std::vector<mc::RulesMessage> others(9, base);
  others[0].loadout = mc::Loadout::kNew;
  others[1].series10Only = true;
  others[2].pause = mc::PauseState::kOn;
  others[3].payloadMap = true;
  others[4].drivingToCheckpoint = true;
  others[5].pauseQueued = true;
  others[6].pointRate = mc::kRateMax;
  others[7].payloadSpeed = mc::kRateMax;
  others[8].roundTotalS = 1.0f;
  for (std::size_t i = 0; i < others.size(); ++i) {
    SCOPED_TRACE(i);
    EXPECT_FALSE(mc::SameRules(base, others[i]));
    EXPECT_FALSE(mc::SameRules(others[i], base));
  }
}

}  // namespace
