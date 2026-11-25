// Tests for combat/match_control/match_control_messages.h on the fake edge (combat/tests/combat_host_fake.h): a client's podium PAUSE press
// is one rules_ask to its server; the server decides it, steps its PAUSE state and sends one rules message to every peer of its match;
// a client applies what it takes from its authority. Every refusal token of ADR 0050 section 3 that applies to the two types has a case,
// and every record of section 8 is read back from the line the core wrote (docs/quest/combat/match_control_messages.md).
#include "combat/match_control/match_control_messages.h"

#include <gtest/gtest.h>

#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "combat/combat_messages.h"
#include "combat/tests/combat_host_fake.h"

namespace mc = nevr_combat::match_control;
namespace nc = nevr_combat;

namespace {

using Core = mc::MatchControl<nc::FakeHost>;
static_assert(nc::CombatHost<nc::FakeHost>, "the fake is a combat host");

constexpr std::uint64_t kPeerA = 11;
constexpr std::uint64_t kPeerB = 12;
constexpr std::uint64_t kPeerC = 13;
constexpr std::uint64_t kOutsider = 99;
constexpr std::uint64_t kAuthority = 7;
constexpr std::uint64_t kStartMs = 1000;
constexpr std::uint64_t kBeforeResumeMs = mc::kResumeMs - 1;
constexpr std::uint64_t kWindowMs = 10000;
constexpr std::uint64_t kSessionOne = 1;
constexpr std::uint64_t kSessionTwo = 2;
constexpr std::uint8_t kFirstRequest = 1;
constexpr std::uint8_t kSecondRequest = 2;
constexpr std::uint8_t kLastCount = 0xff;
constexpr std::uint8_t kPauseOn = mc::kPodiumWantPause | mc::kPodiumValueBit;
constexpr std::uint8_t kPauseOff = mc::kPodiumWantPause;
constexpr std::uint8_t kChassisOn = mc::kPodiumWantChassis | mc::kPodiumValueBit;
constexpr std::uint8_t kRateUp = mc::kPodiumWantRate | mc::kPodiumValueBit;
constexpr std::uint8_t kLoadoutNewAsk = 2;
constexpr std::uint8_t kCheckpointAsk = 0x10;
constexpr float kRoundSeconds = 90.0f;
constexpr std::size_t kThreePeers = 3;
constexpr std::size_t kRefusalCount = 12;
constexpr std::size_t kBoundedLines = 10;
constexpr std::uint64_t kExtraLines = 2;
constexpr std::size_t kAskedPastTheBound = 12;
constexpr std::size_t kOversizeBytes = 1008;
constexpr std::size_t kBodyLimit = 1007;
constexpr std::uint8_t kPointRateAskQuarters = 6;

struct Inputs : mc::ServerInputs {
  std::vector<std::uint64_t> peers{kPeerA, kPeerB, kPeerC};
  mc::AskContext context;
  std::uint64_t generation = 0;
  bool throwsPeers = false;
  bool throwsContext = false;
  std::span<const std::uint64_t> Peers() override {
    if (throwsPeers) throw std::runtime_error("peers");
    return peers;
  }
  mc::AskContext Context() override {
    if (throwsContext) throw std::runtime_error("context");
    return context;
  }
  std::uint64_t SessionGeneration() override { return generation; }
};

struct Sink : mc::RulesSink {
  std::vector<std::string> calls;
  std::vector<mc::RulesMessage> shown;
  std::vector<float> totals;
  void ApplyShown(const mc::RulesMessage& rules) override {
    calls.push_back("shown");
    shown.push_back(rules);
  }
  void ApplyRoundTotal(float seconds) override {
    calls.push_back("total");
    totals.push_back(seconds);
  }
  void NewSession() override { calls.push_back("new_session"); }
};

// A host that refuses the send to one peer, as a broadcaster that has lost a peer would.
struct FlakyHost : nc::FakeHost {
  std::map<std::uint64_t, nc::HostStatus> refused;  // the status each refused peer's send answers
  nc::HostStatus Send(std::uint64_t peer, std::uint64_t type, nc::Bytes body) noexcept {
    const auto it = refused.find(peer);
    if (it != refused.end()) return it->second;
    return nc::FakeHost::Send(peer, type, body);
  }
};
static_assert(nc::CombatHost<FlakyHost>);

// Runs `fn` and reports whether it aborted (std::terminate, as an exception out of a noexcept handler ends in), so a handler that lets an
// exception escape fails a named case instead of ending the binary. The edge's own test does the same (combat_host_windows_test.cpp).
std::jmp_buf g_abortJump;
void OnAbort(int) { std::longjmp(g_abortJump, 1); }
template <class Fn>
bool Aborts(Fn fn) {
  const auto previous = std::signal(SIGABRT, &OnAbort);
  volatile bool aborted = false;
  if (setjmp(g_abortJump) == 0) {
    fn();
  } else {
    aborted = true;
  }
  std::signal(SIGABRT, previous);
  return aborted;
}

nc::Bytes AsBytes(const std::string& text) {
  return nc::Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::string BodyOf(const nc::SentMessage& message) { return std::string(message.body.begin(), message.body.end()); }

std::string AskBody(mc::AskRule rule, bool on = false) {
  mc::RulesAsk ask;
  ask.rule = rule;
  ask.on = on;
  const mc::AskResult<std::string> body = mc::EncodeRulesAsk(ask);
  return body ? *body : std::string();
}

mc::RulesMessage PauseOnRules() {
  mc::RulesMessage rules;
  rules.pause = mc::PauseState::kOn;
  rules.pointRate = mc::kRateDefault;
  rules.payloadSpeed = mc::kRateDefault;
  rules.roundTotalS = kRoundSeconds;
  return rules;
}

std::vector<nc::LoggedRecord> Records(const nc::FakeHost& host, const std::string& event) {
  std::vector<nc::LoggedRecord> out;
  for (const nc::LoggedRecord& r : host.logged) {
    if (r.event == event) out.push_back(r);
  }
  return out;
}

// The last element, or a thrown std::out_of_range (which gtest reports as a failure) when there is none: a case against a core that wrote
// nothing fails by name and the binary goes on.
template <class V>
const typename V::value_type& Last(const V& values) {
  return values.at(values.size() - 1);
}

std::string Field(const nc::LoggedRecord& record, const std::string& key) {
  for (const auto& [name, value] : record.fields) {
    if (name == key) return value;
  }
  return "<absent>";
}

std::vector<nc::SentMessage> SentOfType(const nc::FakeHost& host, std::uint64_t type) {
  std::vector<nc::SentMessage> out;
  for (const nc::SentMessage& m : host.sent) {
    if (m.type == type) out.push_back(m);
  }
  return out;
}

// ---- the server

class ServerCase : public ::testing::Test {
 protected:
  ServerCase() : core_(host_, mc::Role::kServer, /*matchControlOn=*/true, &inputs_, &sink_, 0) {
    host_.nowMs = kStartMs;
    inputs_.context.privacy = mc::PrivacyState::kPrivate;
    inputs_.context.roundTotalS = kRoundSeconds;
  }
  void SetUp() override { ASSERT_EQ(core_.Register(), nc::HostStatus::kOk); }

  nc::DeliverResult Ask(std::uint64_t sender, const std::string& body) { return host_.Deliver(sender, nc::kRulesAskType, AsBytes(body)); }
  void AskPause(bool on, std::uint64_t sender = kPeerA) { ASSERT_EQ(Ask(sender, AskBody(mc::AskRule::kPause, on)), nc::DeliverResult::kDelivered); }
  std::vector<nc::SentMessage> RulesSent() const { return SentOfType(host_, nc::kRulesType); }
  // The one refusal a case expects: its reason, and nothing else happened (nothing sent, the mailbox untouched, the state as it was).
  void ExpectRefused(const std::string& reason, mc::PauseState pause = mc::PauseState::kOff) {
    const auto refused = Records(host_, "message refused");
    ASSERT_EQ(refused.size(), 1U) << reason;
    EXPECT_EQ(Field(refused[0], "reason"), reason);
    EXPECT_EQ(Field(refused[0], "kind"), "rules_ask");
    EXPECT_EQ(refused[0].level, nc::LogLevel::kWarning);
    EXPECT_TRUE(host_.sent.empty()) << reason;
    EXPECT_TRUE(sink_.calls.empty()) << reason;
    EXPECT_EQ(core_.State().Pause(), pause) << reason;
  }

  nc::FakeHost host_;
  Inputs inputs_;
  Sink sink_;
  Core core_;
};

TEST_F(ServerCase, AServerNeverAsksAndReadsNoPodium) {
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kOff);
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_TRUE(host_.logged.empty());
}

TEST_F(ServerCase, ListensForBothTypes) {
  EXPECT_EQ(host_.Deliver(kPeerA, nc::kRulesAskType, AsBytes("")), nc::DeliverResult::kDelivered);
  EXPECT_EQ(host_.Deliver(kPeerA, nc::kRulesType, AsBytes("")), nc::DeliverResult::kDelivered);
  EXPECT_EQ(host_.Deliver(kPeerA, nc::kMapAskType, AsBytes("")), nc::DeliverResult::kNoHandler) << "the map messages are not this piece's";
}

TEST_F(ServerCase, RegisteringAgainAnswersTheFirstStatusThatIsNotOk) {
  Sink otherSink;
  Core second(host_, mc::Role::kServer, true, &inputs_, &otherSink, 0);
  EXPECT_EQ(second.Register(), nc::HostStatus::kDuplicateType);
}

void IgnoreMessage(void*, std::uint64_t, std::uint64_t, nc::Bytes) {}

TEST(MatchControlRegistration, ATypeAnotherOwnerHoldsIsTheStatusAnsweredAndTheOtherTypeIsStillListenedFor) {
  for (const std::uint64_t held : {nc::kRulesAskType, nc::kRulesType}) {
    SCOPED_TRACE(held);
    nc::FakeHost host;
    Inputs inputs;
    Sink sink;
    ASSERT_EQ(host.Listen(held, &IgnoreMessage, nullptr), nc::HostStatus::kOk);
    Core core(host, mc::Role::kServer, true, &inputs, &sink, 0);
    EXPECT_EQ(core.Register(), nc::HostStatus::kDuplicateType);
    const std::uint64_t other = held == nc::kRulesAskType ? nc::kRulesType : nc::kRulesAskType;
    host.Deliver(kPeerA, other, AsBytes(""));
    EXPECT_FALSE(Records(host, "message refused").empty()) << "the other type reached the core's handler";
  }
}

TEST_F(ServerCase, APauseAskFromAPeerOfTheMatchIsSentToEveryPeerOnce) {
  AskPause(true);
  const auto rules = RulesSent();
  ASSERT_EQ(rules.size(), kThreePeers);
  EXPECT_EQ(rules[0].peer, kPeerA);
  EXPECT_EQ(rules[1].peer, kPeerB);
  EXPECT_EQ(rules[2].peer, kPeerC);
  EXPECT_EQ(host_.sent.size(), kThreePeers) << "nothing else is sent";
  for (const nc::SentMessage& m : rules) EXPECT_EQ(BodyOf(m), BodyOf(rules[0])) << "one body, sent to each";
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOn);
}

TEST_F(ServerCase, TheRulesSentCarryTheServersWholeState) {
  inputs_.context.payloadMap = true;
  inputs_.context.drivingToCheckpoint = true;
  AskPause(true);
  const mc::Decoded<mc::RulesMessage> decoded = mc::DecodeRules(BodyOf(RulesSent().at(0)));
  ASSERT_TRUE(decoded.Ok()) << mc::RefusalName(decoded.refusal);
  EXPECT_EQ(decoded.value.pause, mc::PauseState::kOn);
  EXPECT_EQ(decoded.value.loadout, mc::Loadout::kAll);
  EXPECT_FALSE(decoded.value.series10Only);
  EXPECT_TRUE(decoded.value.payloadMap);
  EXPECT_TRUE(decoded.value.drivingToCheckpoint);
  EXPECT_FALSE(decoded.value.pauseQueued);
  EXPECT_EQ(decoded.value.pointRate, mc::kRateDefault);
  EXPECT_EQ(decoded.value.payloadSpeed, mc::kRateDefault);
  EXPECT_EQ(decoded.value.roundTotalS, kRoundSeconds);
}

TEST_F(ServerCase, TheServersOwnMailboxIsToldTheShownRulesAndItsRoundTotalIsLeftAlone) {
  AskPause(true);
  ASSERT_EQ(sink_.shown.size(), 1U);
  EXPECT_EQ(sink_.shown[0].pause, mc::PauseState::kOn);
  EXPECT_EQ(sink_.calls, std::vector<std::string>({"shown"})) << "a server never writes T back: the time page hooks own it";
}

TEST_F(ServerCase, ATakenAskIsOneInfoRecordWithItsValidatedFields) {
  AskPause(true, kPeerB);
  const auto taken = Records(host_, "rules_ask taken");
  ASSERT_EQ(taken.size(), 1U);
  EXPECT_EQ(taken[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(taken[0], "kind"), "rules_ask");
  EXPECT_EQ(Field(taken[0], "peer"), "12");
  EXPECT_EQ(Field(taken[0], "bytes"), std::to_string(AskBody(mc::AskRule::kPause, true).size()));
  EXPECT_EQ(Field(taken[0], "rule"), "pause");
  EXPECT_EQ(Field(taken[0], "value"), "on");
  EXPECT_EQ(Field(taken[0], "changed"), "true");
  EXPECT_EQ(Field(taken[0], "unlogged_before"), "0");
}

TEST_F(ServerCase, TheAnnouncementIsOneInfoRecordThatNamesItsReasonAndCount) {
  AskPause(true);
  const auto announced = Records(host_, "rules announced");
  ASSERT_EQ(announced.size(), 1U);
  EXPECT_EQ(announced[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(announced[0], "kind"), "rules");
  EXPECT_EQ(Field(announced[0], "reason"), "ask");
  EXPECT_EQ(Field(announced[0], "peers"), "3");
  EXPECT_EQ(Field(announced[0], "sent"), "3");
  EXPECT_EQ(Field(announced[0], "failed"), "0");
  EXPECT_EQ(Field(announced[0], "bytes"), std::to_string(RulesSent().at(0).body.size()));
  EXPECT_EQ(Field(announced[0], "pause"), "on");
  EXPECT_EQ(Field(announced[0], "pause_queued"), "false");
  EXPECT_EQ(Field(announced[0], "unlogged_before"), "0");
  EXPECT_NE(Field(announced[0], "consequence"), "<absent>");
}

TEST_F(ServerCase, ARepeatedAskHasNoSecondEffectAndIsLoggedAtDebug) {
  AskPause(true);
  const std::size_t sentOnce = host_.sent.size();
  const std::size_t shownOnce = sink_.shown.size();
  AskPause(true);
  EXPECT_EQ(host_.sent.size(), sentOnce);
  EXPECT_EQ(sink_.shown.size(), shownOnce);
  EXPECT_EQ(Records(host_, "rules_ask taken").size(), 1U);
  const auto unchanged = Records(host_, "rules_ask unchanged");
  ASSERT_EQ(unchanged.size(), 1U);
  EXPECT_EQ(unchanged[0].level, nc::LogLevel::kDebug);
  EXPECT_EQ(Field(unchanged[0], "changed"), "false");
  EXPECT_TRUE(Records(host_, "message refused").empty()) << "a repeat is not a refusal";
}

TEST_F(ServerCase, AnAskWithMatchControlOffIsRefused) {
  Sink offSink;
  nc::FakeHost offHost;
  Core off(offHost, mc::Role::kServer, /*matchControlOn=*/false, &inputs_, &offSink, 0);
  ASSERT_EQ(off.Register(), nc::HostStatus::kOk);
  inputs_.context.privacy = mc::PrivacyState::kPrivate;
  ASSERT_EQ(offHost.Deliver(kPeerA, nc::kRulesAskType, AsBytes(AskBody(mc::AskRule::kPause, true))), nc::DeliverResult::kDelivered);
  const auto refused = Records(offHost, "message refused");
  ASSERT_EQ(refused.size(), 1U);
  EXPECT_EQ(Field(refused[0], "reason"), "match_control_off");
  EXPECT_TRUE(offHost.sent.empty());
  EXPECT_TRUE(offSink.calls.empty());
  EXPECT_EQ(off.State().Pause(), mc::PauseState::kOff);
}

TEST_F(ServerCase, AnAskInAPublicMatchIsRefused) {
  inputs_.context.privacy = mc::PrivacyState::kPublic;
  AskPause(true);
  ExpectRefused("not_private");
}

TEST_F(ServerCase, AnAskBeforeAnySessionIsRefusedAsNotPrivate) {
  inputs_.context.privacy = mc::PrivacyState::kUnknown;
  AskPause(true);
  ExpectRefused("not_private");
}

TEST_F(ServerCase, AnAskFromAClientOfAnotherMatchIsRefusedAsWrongSender) {
  AskPause(true, kOutsider);
  ExpectRefused("wrong_sender");
}

TEST_F(ServerCase, AServerWithNoPeersTakesNoAsk) {
  inputs_.peers.clear();
  AskPause(true);
  ExpectRefused("wrong_sender");
}

TEST_F(ServerCase, EachBodyThatTheCodecRefusesIsRefusedWithItsToken) {
  struct Case {
    std::string body;
    std::string token;
  };
  const std::vector<Case> cases{
      {"", "bad_body"},
      {"not json", "bad_body"},
      {"[1,2]", "bad_body"},
      {R"({"on":true})", "missing_field"},
      {R"({"rule":"pause"})", "missing_field"},
      {R"({"rule":"pause","on":1})", "wrong_type"},
      {R"({"rule":7,"on":true})", "wrong_type"},
      {R"({"rule":"rate","quarters":0})", "out_of_range"},
      {R"({"rule":"rate","quarters":11})", "out_of_range"},
      {R"({"rule":"fire","on":true})", "unknown_word"},
      {R"({"rule":"loadout","loadout":"some"})", "unknown_word"},
      {R"({"rule":"pause","on":true,"extra":1})", "unknown_field"},
      {R"({"rule":"pause","on":true,"quarters":4})", "unknown_field"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.body);
    nc::FakeHost host;
    Inputs inputs;
    inputs.context.privacy = mc::PrivacyState::kPrivate;
    Sink sink;
    Core core(host, mc::Role::kServer, true, &inputs, &sink, 0);
    ASSERT_EQ(core.Register(), nc::HostStatus::kOk);
    ASSERT_EQ(host.Deliver(kPeerA, nc::kRulesAskType, AsBytes(c.body)), nc::DeliverResult::kDelivered);
    const auto refused = Records(host, "message refused");
    ASSERT_EQ(refused.size(), 1U);
    EXPECT_EQ(Field(refused[0], "reason"), c.token);
    EXPECT_EQ(Field(refused[0], "bytes"), std::to_string(c.body.size()));
    EXPECT_TRUE(host.sent.empty());
    EXPECT_TRUE(sink.calls.empty());
    EXPECT_EQ(core.State().Pause(), mc::PauseState::kOff);
  }
}

TEST_F(ServerCase, ABodyOverTheLimitIsRefusedAsOversize) {
  std::string body = R"({"rule":"pause","on":true,"pad":")";
  body.append(kOversizeBytes - body.size() - 2, 'x');
  body += "\"}";
  ASSERT_EQ(body.size(), kOversizeBytes);
  Ask(kPeerA, body);
  ExpectRefused("oversize");
}

TEST_F(ServerCase, TheLimitItselfIsNotOversize) {
  std::string body = R"({"rule":"pause","on":true,"pad":")";
  body.append(kBodyLimit - body.size() - 2, 'x');
  body += "\"}";
  ASSERT_EQ(body.size(), kBodyLimit);
  Ask(kPeerA, body);
  ExpectRefused("unknown_field");
}

TEST_F(ServerCase, ARefusalRecordNamesItsKindPeerBytesAndReasonAndNeverTheBody) {
  Ask(kOutsider, R"({"rule":"pause","on":true})");
  const auto refused = Records(host_, "message refused");
  ASSERT_EQ(refused.size(), 1U);
  EXPECT_EQ(Field(refused[0], "kind"), "rules_ask");
  EXPECT_EQ(Field(refused[0], "peer"), "99");
  EXPECT_EQ(Field(refused[0], "bytes"), std::to_string(std::string(R"({"rule":"pause","on":true})").size()));
  EXPECT_EQ(Field(refused[0], "reason"), "wrong_sender");
  EXPECT_EQ(Field(refused[0], "suppressed"), "0");
  EXPECT_NE(Field(refused[0], "consequence"), "<absent>");
  for (const auto& [key, value] : refused[0].fields) EXPECT_EQ(value.find("pause"), std::string::npos) << key << ": the body is never logged";
}

TEST_F(ServerCase, AServerRefusesARulesMessageAsNotForServer) {
  ASSERT_EQ(host_.Deliver(kPeerA, nc::kRulesType, AsBytes(mc::EncodeRules(PauseOnRules()))), nc::DeliverResult::kDelivered);
  const auto refused = Records(host_, "message refused");
  ASSERT_EQ(refused.size(), 1U);
  EXPECT_EQ(Field(refused[0], "reason"), "not_for_server");
  EXPECT_EQ(Field(refused[0], "kind"), "rules");
  EXPECT_TRUE(sink_.calls.empty());
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(ServerCase, ARateAskIsDecidedByTheStateAndAnnounced) {
  ASSERT_EQ(Ask(kPeerA, R"({"rule":"rate","quarters":6})"), nc::DeliverResult::kDelivered);
  const mc::Decoded<mc::RulesMessage> decoded = mc::DecodeRules(BodyOf(RulesSent().at(0)));
  ASSERT_TRUE(decoded.Ok());
  EXPECT_EQ(decoded.value.pointRate, kPointRateAskQuarters);
  const auto taken = Records(host_, "rules_ask taken");
  ASSERT_EQ(taken.size(), 1U);
  EXPECT_EQ(Field(taken[0], "rule"), "rate");
  EXPECT_EQ(Field(taken[0], "value"), "6");
}

TEST_F(ServerCase, ALoadoutAskIsNamedByItsWord) {
  ASSERT_EQ(Ask(kPeerA, R"({"rule":"loadout","loadout":"classic"})"), nc::DeliverResult::kDelivered);
  EXPECT_EQ(Field(Records(host_, "rules_ask taken").at(0), "value"), "classic");
}

TEST_F(ServerCase, ASeries10AskIsNamedByItsFlag) {
  ASSERT_EQ(Ask(kPeerA, R"({"rule":"series10_only","on":true})"), nc::DeliverResult::kDelivered);
  EXPECT_EQ(Field(Records(host_, "rules_ask taken").at(0), "rule"), "series10_only");
  EXPECT_EQ(Field(Records(host_, "rules_ask taken").at(0), "value"), "on");
}

TEST_F(ServerCase, PauseOffFromPausedStartsTheResumeCountdownAndItsEndIsAnnounced) {
  AskPause(true);
  AskPause(false);
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kResuming);
  const auto afterAsks = RulesSent();
  ASSERT_EQ(afterAsks.size(), 2 * kThreePeers);
  EXPECT_EQ(mc::DecodeRules(BodyOf(Last(afterAsks))).value.pause, mc::PauseState::kResuming);
  const auto taken = Records(host_, "rules_ask taken");
  ASSERT_EQ(taken.size(), 2U);
  EXPECT_EQ(Field(taken[0], "value"), "on");
  EXPECT_EQ(Field(taken[1], "value"), "off");

  host_.nowMs = kStartMs + kBeforeResumeMs;
  core_.Tick();
  EXPECT_EQ(RulesSent().size(), 2 * kThreePeers) << "the countdown has 1 ms to run";
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kResuming);

  host_.nowMs = kStartMs + mc::kResumeMs;
  core_.Tick();
  const auto ended = RulesSent();
  ASSERT_EQ(ended.size(), 3 * kThreePeers);
  EXPECT_EQ(mc::DecodeRules(BodyOf(Last(ended))).value.pause, mc::PauseState::kOff);
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
  EXPECT_EQ(Last(sink_.shown).pause, mc::PauseState::kOff) << "the server's own mailbox follows";
  const auto announced = Records(host_, "rules announced");
  EXPECT_EQ(Field(Last(announced), "reason"), "resume_ended");

  core_.Tick();
  EXPECT_EQ(RulesSent().size(), 3 * kThreePeers) << "the end is announced once";
}

TEST_F(ServerCase, AnAskDuringTheCountdownThatPausesAgainCancelsIt) {
  AskPause(true);
  AskPause(false);
  AskPause(true);
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOn);
  const std::size_t sent = host_.sent.size();
  host_.nowMs = kStartMs + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(host_.sent.size(), sent) << "no countdown is running: nothing ends";
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOn);
}

TEST_F(ServerCase, ACountdownThatBeganLaterEndsLaterAndNotAtTheFirstAsksTime) {
  AskPause(true);
  host_.nowMs = kStartMs + kWindowMs;  // the resume ask comes ten seconds in
  AskPause(false);
  host_.nowMs = kStartMs + kWindowMs + kBeforeResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kResuming);
  host_.nowMs = kStartMs + kWindowMs + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
}

TEST_F(ServerCase, ACountdownStartedAfterAnEarlierOneWasCancelledEndsFiveSecondsAfterItsOwnAsk) {
  AskPause(true);
  AskPause(false);  // a countdown that ends at kStartMs + kResumeMs
  AskPause(true);   // paused again: that countdown is cancelled
  host_.nowMs = kStartMs + 1;
  AskPause(false);  // a new countdown that ends at kStartMs + 1 + kResumeMs
  host_.nowMs = kStartMs + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kResuming) << "the cancelled countdown's end must not end the new one";
  host_.nowMs = kStartMs + 1 + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
}

TEST_F(ServerCase, ALoadoutSeriesOrRateAskDuringTheCountdownDoesNotMoveItsEnd) {
  const std::vector<std::string> others{R"({"rule":"loadout","loadout":"new"})", R"({"rule":"series10_only","on":true})",
                                        R"({"rule":"rate","quarters":6})"};
  for (const std::string& other : others) {
    SCOPED_TRACE(other);
    nc::FakeHost host;
    Inputs inputs;
    inputs.context.privacy = mc::PrivacyState::kPrivate;
    Sink sink;
    Core core(host, mc::Role::kServer, true, &inputs, &sink, 0);
    ASSERT_EQ(core.Register(), nc::HostStatus::kOk);
    host.nowMs = kStartMs;
    host.Deliver(kPeerA, nc::kRulesAskType, AsBytes(AskBody(mc::AskRule::kPause, true)));
    host.Deliver(kPeerA, nc::kRulesAskType, AsBytes(AskBody(mc::AskRule::kPause, false)));  // the countdown ends at kStartMs + kResumeMs
    ASSERT_EQ(core.State().Pause(), mc::PauseState::kResuming);
    host.nowMs = kStartMs + 1;
    const std::size_t sentBefore = host.sent.size();
    host.Deliver(kPeerA, nc::kRulesAskType, AsBytes(other));  // changes the state, and the countdown goes on
    ASSERT_GT(host.sent.size(), sentBefore) << "the ask moved the state";
    ASSERT_EQ(core.State().Pause(), mc::PauseState::kResuming);
    host.nowMs = kStartMs + mc::kResumeMs;
    core.Tick();
    EXPECT_EQ(core.State().Pause(), mc::PauseState::kOff) << "the countdown ended where the pause ask put it, not later";
  }
}

TEST_F(ServerCase, ACountdownStartedAfterANewSessionEndsFiveSecondsAfterItsOwnAsk) {
  inputs_.generation = kSessionOne;
  core_.Tick();
  AskPause(true);
  AskPause(false);  // a countdown that ends at kStartMs + kResumeMs
  inputs_.generation = kSessionTwo;
  core_.Tick();  // the new session cancels it
  host_.nowMs = kStartMs + 1;
  AskPause(true);
  AskPause(false);  // a new countdown that ends at kStartMs + 1 + kResumeMs
  host_.nowMs = kStartMs + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kResuming) << "the old session's countdown must not end the new one";
  host_.nowMs = kStartMs + 1 + mc::kResumeMs;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
}

TEST_F(ServerCase, AnAnnouncementIsNotWrittenOffByTheRefusalsThatCameBeforeIt) {
  for (std::size_t i = 0; i < kBoundedLines; ++i) Ask(kOutsider, AskBody(mc::AskRule::kPause, true));
  ASSERT_EQ(Records(host_, "message refused").size(), kBoundedLines);
  AskPause(true);
  EXPECT_EQ(Records(host_, "rules announced").size(), 1U) << "the refusals' bound and the announcements' are two";
}

TEST_F(ServerCase, APauseOnAPayloadMapWaitsForTheCheckpointAndIsAnnouncedQueued) {
  inputs_.context.payloadMap = true;
  inputs_.context.pauseWaitsForCheckpoint = true;
  AskPause(true);
  const mc::Decoded<mc::RulesMessage> decoded = mc::DecodeRules(BodyOf(RulesSent().at(0)));
  ASSERT_TRUE(decoded.Ok());
  EXPECT_EQ(decoded.value.pause, mc::PauseState::kOff);
  EXPECT_TRUE(decoded.value.pauseQueued);
  EXPECT_EQ(Field(Records(host_, "rules announced").at(0), "pause_queued"), "true");
}

TEST_F(ServerCase, ANewSessionPutsTheRulesBackAndTellsEveryPeer) {
  inputs_.generation = kSessionOne;
  core_.Tick();
  EXPECT_TRUE(host_.sent.empty()) << "the first session the process sees is not a new one";
  AskPause(true);
  host_.sent.clear();
  sink_.calls.clear();
  sink_.shown.clear();

  inputs_.generation = kSessionTwo;
  inputs_.context.roundTotalS = 0.0f;
  core_.Tick();
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
  ASSERT_EQ(sink_.calls.size(), 2U);
  EXPECT_EQ(sink_.calls[0], "new_session") << "the defaults are written before the shown rules";
  EXPECT_EQ(sink_.calls[1], "shown");
  EXPECT_EQ(sink_.shown[0].pause, mc::PauseState::kOff);
  const auto rules = RulesSent();
  ASSERT_EQ(rules.size(), kThreePeers);
  EXPECT_EQ(mc::DecodeRules(BodyOf(rules[0])).value.pause, mc::PauseState::kOff);
  EXPECT_EQ(Field(Last(Records(host_, "rules announced")), "reason"), "session_reset");

  core_.Tick();
  EXPECT_EQ(RulesSent().size(), kThreePeers) << "the same session count resets nothing again";
}

TEST_F(ServerCase, NoSessionYetResetsNothing) {
  AskPause(true);
  host_.sent.clear();
  inputs_.generation = 0;
  core_.Tick();
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOn);
}

TEST_F(ServerCase, ANewSessionCancelsTheResumeCountdown) {
  inputs_.generation = kSessionOne;
  core_.Tick();
  AskPause(true);
  AskPause(false);
  ASSERT_EQ(core_.State().Pause(), mc::PauseState::kResuming);
  inputs_.generation = kSessionTwo;
  core_.Tick();
  ASSERT_EQ(core_.State().Pause(), mc::PauseState::kOff);
  host_.sent.clear();
  host_.nowMs = kStartMs + mc::kResumeMs;
  core_.Tick();
  EXPECT_TRUE(host_.sent.empty()) << "the countdown of the old session does not end into the new one";
}

TEST_F(ServerCase, AnAskInTheFrameANewSessionBeginsIsDecidedOnTheResetRules) {
  inputs_.generation = kSessionOne;
  core_.Tick();
  AskPause(true);
  host_.sent.clear();
  inputs_.generation = kSessionTwo;
  AskPause(false);  // from the reset state (off) an off ask changes nothing
  const auto announced = Records(host_, "rules announced");
  EXPECT_EQ(Field(Last(announced), "reason"), "session_reset");
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOff);
}

TEST_F(ServerCase, GreetingAPeerSendsItTheRulesAsTheyStandAndNobodyElse) {
  AskPause(true);
  host_.sent.clear();
  core_.Greet(kPeerB);
  const auto rules = RulesSent();
  ASSERT_EQ(rules.size(), 1U);
  EXPECT_EQ(rules[0].peer, kPeerB);
  EXPECT_EQ(mc::DecodeRules(BodyOf(rules[0])).value.pause, mc::PauseState::kOn);
  const auto announced = Records(host_, "rules announced");
  EXPECT_EQ(Field(Last(announced), "reason"), "greet");
  EXPECT_EQ(Field(Last(announced), "peers"), "1");
}

TEST_F(ServerCase, AGreetingInTheFrameANewSessionBeginsSendsTheResetRules) {
  inputs_.generation = kSessionOne;
  core_.Tick();
  AskPause(true);
  host_.sent.clear();
  inputs_.generation = kSessionTwo;
  core_.Greet(kPeerC);
  const auto rules = RulesSent();
  ASSERT_EQ(rules.size(), kThreePeers + 1) << "the reset goes to every peer, then the greeting to the new one";
  EXPECT_EQ(mc::DecodeRules(BodyOf(Last(rules))).value.pause, mc::PauseState::kOff);
  EXPECT_EQ(Last(rules).peer, kPeerC);
}

TEST_F(ServerCase, ASendThatFailsForEveryPeerIsOneWarning) {
  host_.sendStatus = nc::HostStatus::kSendFailed;
  AskPause(true);
  const auto announced = Records(host_, "rules announced");
  ASSERT_EQ(announced.size(), 1U);
  EXPECT_EQ(announced[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(announced[0], "sent"), "0");
  EXPECT_EQ(Field(announced[0], "failed"), "3");
  EXPECT_EQ(Field(announced[0], "status"), "send_failed");
  EXPECT_EQ(core_.State().Pause(), mc::PauseState::kOn) << "the state moved: a later change or a greeting tells the peers";
}

TEST(ServerPartialFailure, APeerThatCannotBeSentToDoesNotStopTheOthers) {
  FlakyHost host;
  host.refused[kPeerB] = nc::HostStatus::kNotReady;
  host.refused[kPeerC] = nc::HostStatus::kSendFailed;
  Inputs inputs;
  inputs.context.privacy = mc::PrivacyState::kPrivate;
  Sink sink;
  mc::MatchControl<FlakyHost> core(host, mc::Role::kServer, true, &inputs, &sink, 0);
  ASSERT_EQ(core.Register(), nc::HostStatus::kOk);
  ASSERT_EQ(host.Deliver(kPeerA, nc::kRulesAskType, AsBytes(AskBody(mc::AskRule::kPause, true))), nc::DeliverResult::kDelivered);
  const auto rules = SentOfType(host, nc::kRulesType);
  ASSERT_EQ(rules.size(), 1U);
  EXPECT_EQ(rules[0].peer, kPeerA);
  const auto announced = Records(host, "rules announced");
  ASSERT_EQ(announced.size(), 1U);
  EXPECT_EQ(announced[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(announced[0], "peers"), "3");
  EXPECT_EQ(Field(announced[0], "sent"), "1");
  EXPECT_EQ(Field(announced[0], "failed"), "2");
  EXPECT_EQ(Field(announced[0], "status"), "not_ready") << "the status of the first failure, not the last";
}

TEST_F(ServerCase, ASeamThatThrowsInAHandlerIsOneWarningAndTheHandlerReturns) {
  inputs_.throwsPeers = true;
  ASSERT_FALSE(Aborts([&] { Ask(kPeerA, AskBody(mc::AskRule::kPause, true)); })) << "the exception left the handler";
  const auto failed = Records(host_, "message handling failed");
  ASSERT_EQ(failed.size(), 1U);
  EXPECT_EQ(failed[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(failed[0], "kind"), "rules_ask");
  EXPECT_EQ(Field(failed[0], "peer"), "11");
  EXPECT_EQ(Field(failed[0], "bytes"), std::to_string(AskBody(mc::AskRule::kPause, true).size()));
  EXPECT_EQ(Field(failed[0], "suppressed"), "0");
  EXPECT_NE(Field(failed[0], "consequence"), "<absent>");
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(ServerCase, ASeamThatThrowsInAGreetingIsOneWarning) {
  inputs_.throwsContext = true;
  ASSERT_FALSE(Aborts([&] { core_.Greet(kPeerA); })) << "the exception left Greet";
  const auto failed = Records(host_, "message handling failed");
  ASSERT_EQ(failed.size(), 1U);
  EXPECT_EQ(Field(failed[0], "kind"), "rules");
  EXPECT_EQ(Field(failed[0], "peer"), "11");
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(ServerCase, ASeamThatThrowsAtTheEndOfTheCountdownIsOneWarningAndTheCountdownIsOver) {
  AskPause(true);
  AskPause(false);
  host_.sent.clear();
  inputs_.throwsContext = true;
  host_.nowMs = kStartMs + mc::kResumeMs;
  ASSERT_FALSE(Aborts([&] { core_.Tick(); })) << "the exception left Tick";
  EXPECT_EQ(Records(host_, "message handling failed").size(), 1U);
  EXPECT_TRUE(host_.sent.empty());
  inputs_.throwsContext = false;
  core_.Tick();
  EXPECT_TRUE(host_.sent.empty()) << "the end is tried once: the countdown was taken off before the seam threw";
}

TEST_F(ServerCase, ThrowsAreBoundedWithTheRefusalsAtTenInTenSeconds) {
  inputs_.throwsPeers = true;
  for (std::size_t i = 0; i < kRefusalCount; ++i) Ask(kPeerA, AskBody(mc::AskRule::kPause, true));
  EXPECT_EQ(Records(host_, "message handling failed").size(), kBoundedLines);
  host_.nowMs = kStartMs + kWindowMs;
  Ask(kPeerA, AskBody(mc::AskRule::kPause, true));
  EXPECT_EQ(Field(Last(Records(host_, "message handling failed")), "suppressed"), std::to_string(kExtraLines));
}

TEST_F(ServerCase, RefusalRecordsAreBoundedAtTenInTenSecondsAndTheRestAreCounted) {
  for (std::size_t i = 0; i < kRefusalCount; ++i) Ask(kOutsider, AskBody(mc::AskRule::kPause, true));
  EXPECT_EQ(Records(host_, "message refused").size(), kBoundedLines);
  host_.nowMs = kStartMs + kWindowMs;
  Ask(kOutsider, AskBody(mc::AskRule::kPause, true));
  const auto refused = Records(host_, "message refused");
  ASSERT_EQ(refused.size(), kBoundedLines + 1);
  EXPECT_EQ(Field(Last(refused), "suppressed"), std::to_string(kExtraLines));
}

TEST_F(ServerCase, TakenRecordsAreBoundedAtTenInTenSecondsAndTheRestAreCounted) {
  for (std::size_t i = 0; i < kAskedPastTheBound; ++i) AskPause(i % 2 == 0);  // on, off, on, ...: each moves the state
  EXPECT_EQ(Records(host_, "rules_ask taken").size(), kBoundedLines);
  host_.nowMs = kStartMs + kWindowMs;
  AskPause(true);  // the twelfth ask left the state resuming; pausing again moves it
  const auto taken = Records(host_, "rules_ask taken");
  ASSERT_EQ(taken.size(), kBoundedLines + 1);
  EXPECT_EQ(Field(Last(taken), "unlogged_before"), std::to_string(kExtraLines));
}

TEST_F(ServerCase, AsksThatMoveNothingAreLoggedAtDebugAndNeverSpendTheInfoBound) {
  AskPause(true);
  for (std::size_t i = 0; i < kAskedPastTheBound; ++i) AskPause(true);
  AskPause(false);
  const auto taken = Records(host_, "rules_ask taken");
  ASSERT_EQ(taken.size(), 2U) << "twelve repeats between two real asks left the second one its line";
  EXPECT_EQ(Field(taken[1], "unlogged_before"), "0");
  EXPECT_EQ(Records(host_, "rules_ask unchanged").size(), kAskedPastTheBound);
}

TEST_F(ServerCase, AnAnnouncementIsNeverDroppedForTheRecordBound) {
  for (std::size_t i = 0; i < kAskedPastTheBound; ++i) AskPause(i % 2 == 0);
  EXPECT_EQ(RulesSent().size(), kAskedPastTheBound * kThreePeers) << "the bound is on the records, not on the messages";
  EXPECT_EQ(Records(host_, "rules announced").size(), kBoundedLines);
  host_.nowMs = kStartMs + kWindowMs;
  AskPause(true);  // the twelfth ask left the state resuming; pausing again moves it
  EXPECT_EQ(Field(Last(Records(host_, "rules announced")), "unlogged_before"), std::to_string(kExtraLines));
}

// ---- the client

class ClientCase : public ::testing::Test {
 protected:
  ClientCase() : core_(host_, mc::Role::kClient, /*matchControlOn=*/true, nullptr, &sink_, 0) {
    host_.nowMs = kStartMs;
    host_.authority = nc::PeerResult{nc::HostStatus::kOk, kAuthority};
  }
  void SetUp() override { ASSERT_EQ(core_.Register(), nc::HostStatus::kOk); }

  nc::DeliverResult Rules(std::uint64_t sender, const std::string& body) { return host_.Deliver(sender, nc::kRulesType, AsBytes(body)); }
  void ExpectRefused(const std::string& reason) {
    const auto refused = Records(host_, "message refused");
    ASSERT_EQ(refused.size(), 1U) << reason;
    EXPECT_EQ(Field(refused[0], "reason"), reason);
    EXPECT_EQ(Field(refused[0], "kind"), "rules");
    EXPECT_TRUE(sink_.calls.empty()) << reason;
    EXPECT_TRUE(host_.sent.empty()) << reason;
  }

  nc::FakeHost host_;
  Sink sink_;
  Core core_;
};

TEST_F(ClientCase, APodiumPauseOnPressIsOneRulesAskToTheAuthorityPeer) {
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kAsked);
  ASSERT_EQ(host_.sent.size(), 1U);
  EXPECT_EQ(host_.sent[0].peer, kAuthority);
  EXPECT_EQ(host_.sent[0].type, nc::kRulesAskType);
  const mc::AskResult<mc::RulesAsk> ask = mc::DecodeRulesAsk(BodyOf(host_.sent[0]));
  ASSERT_TRUE(ask);
  EXPECT_EQ(ask->rule, mc::AskRule::kPause);
  EXPECT_TRUE(ask->on);
}

TEST_F(ClientCase, APodiumPauseOffPressAsksForOff) {
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOff), mc::PodiumResult::kAsked);
  const mc::AskResult<mc::RulesAsk> ask = mc::DecodeRulesAsk(BodyOf(host_.sent.at(0)));
  ASSERT_TRUE(ask);
  EXPECT_FALSE(ask->on);
}

TEST_F(ClientCase, TheSameRequestCountAsksNothingAndAMovedCountAsksAgain) {
  EXPECT_EQ(core_.PollPodium(0, kPauseOn), mc::PodiumResult::kNothing) << "the count the loop started from";
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kAsked);
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNothing);
  EXPECT_EQ(host_.sent.size(), 1U) << "one press is one ask, however many frames see it";
  EXPECT_EQ(core_.PollPodium(kSecondRequest, kPauseOff), mc::PodiumResult::kAsked);
  EXPECT_EQ(host_.sent.size(), 2U);
}

TEST_F(ClientCase, ARequestCountThatWrapsIsStillAMovedCount) {
  Core wrapped(host_, mc::Role::kClient, true, nullptr, &sink_, kLastCount);
  EXPECT_EQ(wrapped.PollPodium(0, kPauseOn), mc::PodiumResult::kAsked);
}

TEST_F(ClientCase, AnAskThatIsNotPauseIsTakenAsSeenAndNothingIsSent) {
  std::uint8_t request = 0;
  for (const std::uint8_t want : {kChassisOn, kRateUp, kLoadoutNewAsk, kCheckpointAsk}) {
    SCOPED_TRACE(static_cast<int>(want));
    ++request;
    EXPECT_EQ(core_.PollPodium(request, want), mc::PodiumResult::kOtherAsk);
    EXPECT_EQ(core_.PollPodium(request, want), mc::PodiumResult::kNothing) << "consumed";
  }
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_TRUE(host_.logged.empty());
}

TEST_F(ClientCase, AServerThatIsNotThereYetIsAskedAgainOnALaterCall) {
  host_.authority = nc::PeerResult{nc::HostStatus::kNotReady, 0};
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNotReady);
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_TRUE(host_.logged.empty()) << "not ready is no failure";
  host_.authority = nc::PeerResult{nc::HostStatus::kOk, kAuthority};
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kAsked);
  EXPECT_EQ(host_.sent.size(), 1U);
}

TEST_F(ClientCase, ABroadcasterThatIsNotReadyIsAskedAgainOnALaterCall) {
  host_.sendStatus = nc::HostStatus::kNotReady;
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNotReady);
  host_.sendStatus = nc::HostStatus::kOk;
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kAsked);
}

TEST_F(ClientCase, AnAuthorityTheHostWillNeverOfferIsOneWarningAndTheAskIsGivenUp) {
  host_.authority = nc::PeerResult{nc::HostStatus::kNotOffered, 0};
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNotSent);
  const auto warned = Records(host_, "rules_ask not sent");
  ASSERT_EQ(warned.size(), 1U);
  EXPECT_EQ(warned[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(warned[0], "reason"), "no_authority");
  EXPECT_EQ(Field(warned[0], "status"), "not_offered");
  EXPECT_NE(Field(warned[0], "consequence"), "<absent>");
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNothing);
}

TEST_F(ClientCase, ASendTheGameRefusesIsOneWarningAndTheAskIsGivenUp) {
  host_.sendStatus = nc::HostStatus::kSendFailed;
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNotSent);
  const auto warned = Records(host_, "rules_ask not sent");
  ASSERT_EQ(warned.size(), 1U);
  EXPECT_EQ(Field(warned[0], "reason"), "send_refused");
  EXPECT_EQ(Field(warned[0], "status"), "send_failed");
  EXPECT_EQ(Field(warned[0], "peer"), "7");
  EXPECT_EQ(core_.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kNothing);
}

TEST_F(ClientCase, AClientWithMatchControlOffNeverAsks) {
  Core off(host_, mc::Role::kClient, /*matchControlOn=*/false, nullptr, &sink_, 0);
  EXPECT_EQ(off.PollPodium(kFirstRequest, kPauseOn), mc::PodiumResult::kOff);
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(ClientCase, ASentAskIsOneInfoRecordWithItsValidatedFields) {
  core_.PollPodium(kFirstRequest, kPauseOn);
  const auto asked = Records(host_, "rules_ask asked");
  ASSERT_EQ(asked.size(), 1U);
  EXPECT_EQ(asked[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(asked[0], "kind"), "rules_ask");
  EXPECT_EQ(Field(asked[0], "peer"), "7");
  EXPECT_EQ(Field(asked[0], "bytes"), std::to_string(host_.sent.at(0).body.size()));
  EXPECT_EQ(Field(asked[0], "rule"), "pause");
  EXPECT_EQ(Field(asked[0], "value"), "on");
  EXPECT_EQ(Field(asked[0], "unlogged_before"), "0");
}

TEST_F(ClientCase, ATickAndAGreetingAreNoClientsWork) {
  core_.Tick();
  core_.Greet(kPeerA);
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_TRUE(host_.logged.empty());
}

TEST_F(ClientCase, AClientHandedServerInputsStillDoesNoServersWorkInTickOrGreet) {
  Inputs inputs;
  inputs.generation = kSessionOne;
  Core odd(host_, mc::Role::kClient, true, &inputs, &sink_, 0);
  odd.Tick();
  inputs.generation = kSessionTwo;
  odd.Tick();
  odd.Greet(kPeerA);
  EXPECT_TRUE(host_.sent.empty());
  EXPECT_TRUE(sink_.calls.empty());
}

TEST_F(ClientCase, ARulesMessageFromTheAuthorityIsAppliedToTheMailbox) {
  mc::RulesMessage rules = PauseOnRules();
  rules.pauseQueued = true;
  rules.pointRate = kPointRateAskQuarters;
  ASSERT_EQ(Rules(kAuthority, mc::EncodeRules(rules)), nc::DeliverResult::kDelivered);
  ASSERT_EQ(sink_.shown.size(), 1U);
  EXPECT_EQ(sink_.shown[0].pause, mc::PauseState::kOn);
  EXPECT_TRUE(sink_.shown[0].pauseQueued);
  EXPECT_EQ(sink_.shown[0].pointRate, kPointRateAskQuarters);
  ASSERT_EQ(sink_.totals.size(), 1U);
  EXPECT_EQ(sink_.totals[0], kRoundSeconds) << "a client takes its server's T";
  EXPECT_EQ(sink_.calls, std::vector<std::string>({"shown", "total"}));
  EXPECT_TRUE(Records(host_, "message refused").empty());
}

TEST_F(ClientCase, AnAppliedRulesMessageIsOneInfoRecordWithItsValidatedFields) {
  mc::RulesMessage rules = PauseOnRules();
  rules.pauseQueued = true;
  const std::string body = mc::EncodeRules(rules);
  Rules(kAuthority, body);
  const auto applied = Records(host_, "rules applied");
  ASSERT_EQ(applied.size(), 1U);
  EXPECT_EQ(applied[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(applied[0], "kind"), "rules");
  EXPECT_EQ(Field(applied[0], "peer"), "7");
  EXPECT_EQ(Field(applied[0], "bytes"), std::to_string(body.size()));
  EXPECT_EQ(Field(applied[0], "pause"), "on");
  EXPECT_EQ(Field(applied[0], "pause_queued"), "true");
  EXPECT_EQ(Field(applied[0], "round_total_s"), "90");
  EXPECT_EQ(Field(applied[0], "unlogged_before"), "0");
}

TEST_F(ClientCase, ARepeatedRulesMessageIsAppliedAgainAndLoggedAtDebug) {
  const std::string body = mc::EncodeRules(PauseOnRules());
  Rules(kAuthority, body);
  Rules(kAuthority, body);
  EXPECT_EQ(sink_.shown.size(), 2U) << "the mailbox may have been cleared meanwhile: the message is applied each time";
  EXPECT_EQ(Records(host_, "rules applied").size(), 1U);
  const auto repeated = Records(host_, "rules repeated");
  ASSERT_EQ(repeated.size(), 1U);
  EXPECT_EQ(repeated[0].level, nc::LogLevel::kDebug);
}

TEST_F(ClientCase, RepeatsAreLoggedAtDebugAndNeverSpendTheInfoBound) {
  const std::string first = mc::EncodeRules(PauseOnRules());
  Rules(kAuthority, first);
  for (std::size_t i = 0; i < kAskedPastTheBound; ++i) Rules(kAuthority, first);
  mc::RulesMessage next = PauseOnRules();
  next.pause = mc::PauseState::kResuming;
  Rules(kAuthority, mc::EncodeRules(next));
  const auto applied = Records(host_, "rules applied");
  ASSERT_EQ(applied.size(), 2U);
  EXPECT_EQ(Field(applied[1], "unlogged_before"), "0");
  EXPECT_EQ(Records(host_, "rules repeated").size(), kAskedPastTheBound);
}

TEST_F(ClientCase, ARulesMessageThatDiffersFromTheLastIsApplied) {
  Rules(kAuthority, mc::EncodeRules(PauseOnRules()));
  mc::RulesMessage next = PauseOnRules();
  next.pause = mc::PauseState::kResuming;
  Rules(kAuthority, mc::EncodeRules(next));
  EXPECT_EQ(Records(host_, "rules applied").size(), 2U);
  EXPECT_TRUE(Records(host_, "rules repeated").empty());
  EXPECT_EQ(Last(sink_.shown).pause, mc::PauseState::kResuming);
}

TEST_F(ClientCase, ARulesMessageFromAnyoneButTheAuthorityIsWrongSender) {
  Rules(kPeerA, mc::EncodeRules(PauseOnRules()));
  ExpectRefused("wrong_sender");
}

TEST_F(ClientCase, ARulesMessageBeforeTheClientHasAnAuthorityIsWrongSender) {
  host_.authority = nc::PeerResult{nc::HostStatus::kNotReady, 0};
  Rules(kAuthority, mc::EncodeRules(PauseOnRules()));
  ExpectRefused("wrong_sender");
}

TEST_F(ClientCase, ASenderOfZeroIsNotTheAuthorityOfAClientThatHasNone) {
  host_.authority = nc::PeerResult{nc::HostStatus::kNotReady, 0};
  Rules(0, mc::EncodeRules(PauseOnRules()));
  ExpectRefused("wrong_sender");
}

TEST_F(ClientCase, AClientRefusesARulesAskAsNotForClient) {
  ASSERT_EQ(host_.Deliver(kAuthority, nc::kRulesAskType, AsBytes(AskBody(mc::AskRule::kPause, true))), nc::DeliverResult::kDelivered);
  const auto refused = Records(host_, "message refused");
  ASSERT_EQ(refused.size(), 1U);
  EXPECT_EQ(Field(refused[0], "reason"), "not_for_client");
  EXPECT_EQ(Field(refused[0], "kind"), "rules_ask");
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(ClientCase, EachBodyThatTheCodecRefusesIsRefusedWithItsToken) {
  mc::RulesMessage good = PauseOnRules();
  const std::string valid = mc::EncodeRules(good);
  ASSERT_FALSE(valid.empty());
  struct Case {
    std::string body;
    std::string token;
  };
  const auto with = [&](const std::string& from, const std::string& to) {
    std::string body = valid;
    const std::size_t at = body.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    body.replace(at, from.size(), to);
    return body;
  };
  const std::vector<Case> cases{
      {"", "empty"},
      {"not json", "bad_body"},
      {"[]", "bad_body"},
      {with(R"("pause":"on",)", ""), "missing_field"},
      {with(R"("pause":"on")", R"("pause":1)"), "wrong_type"},
      {with(R"("point_rate":4)", R"("point_rate":"4")"), "wrong_type"},
      {with(R"("point_rate":4)", R"("point_rate":0)"), "out_of_range"},
      {with(R"("payload_speed":4)", R"("payload_speed":11)"), "out_of_range"},
      {with(R"("round_total_s":90.0)", R"("round_total_s":0.1)"), "out_of_range"},
      {with(R"("pause":"on")", R"("pause":"paused")"), "unknown_word"},
      {with(R"("loadout":"all")", R"("loadout":"some")"), "unknown_word"},
      {with(R"("pause":"on",)", R"("pause":"on","extra":true,)"), "unknown_field"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.body);
    nc::FakeHost host;
    host.authority = nc::PeerResult{nc::HostStatus::kOk, kAuthority};
    Sink sink;
    Core core(host, mc::Role::kClient, true, nullptr, &sink, 0);
    ASSERT_EQ(core.Register(), nc::HostStatus::kOk);
    ASSERT_EQ(host.Deliver(kAuthority, nc::kRulesType, AsBytes(c.body)), nc::DeliverResult::kDelivered);
    const auto refused = Records(host, "message refused");
    ASSERT_EQ(refused.size(), 1U);
    EXPECT_EQ(Field(refused[0], "reason"), c.token);
    EXPECT_TRUE(sink.calls.empty()) << "a refused message changes no mailbox byte";
  }
}

TEST_F(ClientCase, ARulesBodyOverTheLimitIsRefusedAsOversize) {
  Rules(kAuthority, std::string(kOversizeBytes, 'x'));
  ExpectRefused("oversize");
}

TEST_F(ClientCase, ARulesMessageThatIsRefusedDoesNotBecomeTheLastOne) {
  const std::string valid = mc::EncodeRules(PauseOnRules());
  Rules(kAuthority, "not json");
  Rules(kAuthority, valid);
  EXPECT_EQ(Records(host_, "rules applied").size(), 1U);
  EXPECT_TRUE(Records(host_, "rules repeated").empty());
}

TEST_F(ClientCase, RefusalRecordsAreBoundedAndCounted) {
  for (std::size_t i = 0; i < kRefusalCount; ++i) Rules(kPeerA, mc::EncodeRules(PauseOnRules()));
  EXPECT_EQ(Records(host_, "message refused").size(), kBoundedLines);
  host_.nowMs = kStartMs + kWindowMs;
  Rules(kPeerA, mc::EncodeRules(PauseOnRules()));
  EXPECT_EQ(Field(Last(Records(host_, "message refused")), "suppressed"), std::to_string(kExtraLines));
}

TEST_F(ClientCase, AppliedRecordsAreBoundedAndCountedButEveryMessageIsApplied) {
  for (std::size_t i = 0; i < kAskedPastTheBound; ++i) {
    mc::RulesMessage rules = PauseOnRules();
    rules.pointRate = static_cast<std::uint32_t>(mc::kRateMin + (i % 2));  // each differs from the last
    Rules(kAuthority, mc::EncodeRules(rules));
  }
  EXPECT_EQ(Records(host_, "rules applied").size(), kBoundedLines);
  EXPECT_EQ(sink_.shown.size(), kAskedPastTheBound) << "the bound is on the records, not on the mailbox";
  host_.nowMs = kStartMs + kWindowMs;
  mc::RulesMessage last = PauseOnRules();
  last.pointRate = mc::kRateMax;
  Rules(kAuthority, mc::EncodeRules(last));
  EXPECT_EQ(Field(Last(Records(host_, "rules applied")), "unlogged_before"), std::to_string(kExtraLines));
}

}  // namespace
