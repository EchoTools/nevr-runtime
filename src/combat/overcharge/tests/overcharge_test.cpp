// Tests for combat/overcharge/overcharge.h: the sender and the listener of the three OVERCHARGE requests, on the fake edge
// (docs/adr/0050-combat-message-schema.md sections 3 to 5, 7 and 8).
//
// The sender: each request is encoded as the ADR's JSON, parsed back and sent once to the authority peer; a value out of its bound
// (damageable 4294967295 included) is refused before anything is sent; a server sends nothing, an authority peer that is not ready
// is a wait and one that is not offered is final. The listener: each type is registered once, a server hands a body to the rule
// and writes the record, a client refuses it as not_for_client, and every refusal token of the codec and of the rule has a case. The
// refusal lines are bounded.
#include "combat/overcharge/overcharge.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/tests/combat_host_fake.h"

namespace nc = nevr_combat;
namespace oc = nevr_combat::overcharge;
using oc::Refusal;

namespace {

static_assert(nc::CombatHost<nc::FakeHost>);

// The ids the cases use: a peer is a 64-bit id, a damageable a 32-bit handle (ADR section 5).
constexpr std::uint64_t kServerPeer = 77;
constexpr std::uint64_t kClientPeerA = 7;
constexpr std::uint64_t kClientPeerB = 9;
constexpr std::uint32_t kUserHandle = 1234;
constexpr std::uint32_t kTeammate = 42;
constexpr std::uint32_t kOtherTeammate = 43;
constexpr std::uint32_t kPermille = 500;
constexpr std::uint32_t kUseSeconds = 12;
constexpr std::uint32_t kLinkSeconds = 7;
constexpr std::uint64_t kStartMs = 1000;
constexpr std::uint64_t kHalfSecondMs = 500;

// ADR section 5: damageable 4294967295 is refused, 4294967294 is the largest taken.
constexpr std::uint32_t kNoPlayerHandle = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t kLargestHandle = kNoPlayerHandle - 1;

// The host's wire bound for the body, and the ADR's largest bodies (section 4).
constexpr std::size_t kOversizeBodyBytes = oc::kMaxBodyBytes + 1;

// ADR section 8: the refusal bound. The line past it is counted; the window then turns over.
constexpr std::size_t kLinesPerWindow = oc::kRefusalLinesPerWindow;
constexpr std::uint64_t kJustPastWindowMs = oc::kRefusalWindowMs;
constexpr std::uint64_t kJustInsideWindowMs = oc::kRefusalWindowMs - 1;
constexpr std::size_t kExtraRefusals = 3;
// Lines written beyond the full window by the third turnover: the one that reports the suppressed count and the one after it.
constexpr std::size_t kLinesAfterTwoTurnovers = 2;

// ADR section 5: a use body has four fields; the three requests are the three types a listener takes.
constexpr std::size_t kUseBodyFields = 4;
constexpr std::size_t kRequestTypeCount = 3;

nc::Bytes AsBytes(const std::string& text) {
  return nc::Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::string AsText(const std::vector<std::uint8_t>& body) { return std::string(body.begin(), body.end()); }

std::string FieldOf(const nc::LoggedRecord& record, std::string_view key) {
  for (const auto& [name, value] : record.fields) {
    if (name == key) return value;
  }
  return "<absent>";
}

// A client over the fake: the authority is the server, the clock is set.
struct ClientRig {
  nc::FakeHost host;
  oc::Messages<nc::FakeHost> messages{host, oc::Role::kClient};
  ClientRig() {
    host.authority = {nc::HostStatus::kOk, kServerPeer};
    host.nowMs = kStartMs;
  }
};

// A server over the fake, with the three listeners registered.
struct ServerRig {
  nc::FakeHost host;
  oc::Messages<nc::FakeHost> messages{host, oc::Role::kServer};
  ServerRig() {
    host.nowMs = kStartMs;
    EXPECT_TRUE(messages.Install().Ok());
  }
  nc::DeliverResult Deliver(std::uint64_t sender, std::uint64_t type, const std::string& body) {
    return host.Deliver(sender, type, AsBytes(body));
  }
};

oc::OverchargeUse AUse() { return oc::OverchargeUse{kUserHandle, kPermille, kUseSeconds, true}; }
oc::OverchargeLink ALink(std::uint32_t target) { return oc::OverchargeLink{target, kPermille, kLinkSeconds, false}; }

std::string UseBody() { return oc::EncodeOverchargeUse(AUse()); }
std::string LinkBody(std::uint32_t target) { return oc::EncodeOverchargeLink(ALink(target)); }
std::string UnlinkBody(std::uint32_t target) { return oc::EncodeOverchargeUnlink(oc::OverchargeUnlink{target}); }

}  // namespace

// ---- the sender

TEST(OverchargeSend, UseGoesOnceToTheAuthorityPeerAsTheAdrBody) {
  ClientRig rig;
  const oc::Sent sent = rig.messages.SendUse(AUse());
  ASSERT_TRUE(sent.Ok());
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(rig.host.sent[0].peer, kServerPeer);
  EXPECT_EQ(rig.host.sent[0].type, nc::kOverchargeUseType);
  const nlohmann::json body = nlohmann::json::parse(AsText(rig.host.sent[0].body), nullptr, false);
  ASSERT_TRUE(body.is_object());
  EXPECT_EQ(body.size(), kUseBodyFields);
  EXPECT_EQ(body.at("damageable").get<std::uint32_t>(), kUserHandle);
  EXPECT_EQ(body.at("dr_permille").get<std::uint32_t>(), kPermille);
  EXPECT_EQ(body.at("seconds").get<std::uint32_t>(), kUseSeconds);
  EXPECT_EQ(body.at("rez").get<bool>(), true);
  const oc::Parsed<oc::OverchargeUse> decoded = oc::DecodeOverchargeUse(AsText(rig.host.sent[0].body));
  EXPECT_EQ(decoded.refusal, Refusal::kNone);
  EXPECT_EQ(decoded.value.damageable, kUserHandle);
}

TEST(OverchargeSend, LinkCarriesTheTargetAndTheUsesSecondsLeft) {
  ClientRig rig;
  ASSERT_TRUE(rig.messages.SendLink(ALink(kTeammate)).Ok());
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(rig.host.sent[0].peer, kServerPeer);
  EXPECT_EQ(rig.host.sent[0].type, nc::kOverchargeLinkType);
  const nlohmann::json body = nlohmann::json::parse(AsText(rig.host.sent[0].body), nullptr, false);
  ASSERT_TRUE(body.is_object());
  EXPECT_EQ(body.at("damageable").get<std::uint32_t>(), kTeammate);
  EXPECT_EQ(body.at("seconds").get<std::uint32_t>(), kLinkSeconds);
  EXPECT_EQ(body.at("rez").get<bool>(), false);
}

TEST(OverchargeSend, UnlinkCarriesTheTargetAlone) {
  ClientRig rig;
  ASSERT_TRUE(rig.messages.SendUnlink(oc::OverchargeUnlink{kTeammate}).Ok());
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(rig.host.sent[0].type, nc::kOverchargeUnlinkType);
  const nlohmann::json body = nlohmann::json::parse(AsText(rig.host.sent[0].body), nullptr, false);
  ASSERT_TRUE(body.is_object());
  EXPECT_EQ(body.size(), 1u);
  EXPECT_EQ(body.at("damageable").get<std::uint32_t>(), kTeammate);
}

TEST(OverchargeSend, TheLargestHandleIsSentAndNoPlayerIsRefusedBeforeAnythingIsSent) {
  ClientRig rig;
  oc::OverchargeUse use = AUse();
  use.damageable = kLargestHandle;
  EXPECT_TRUE(rig.messages.SendUse(use).Ok());
  EXPECT_EQ(rig.host.sent.size(), 1u);
  rig.host.sent.clear();

  use.damageable = kNoPlayerHandle;
  const oc::Sent useSent = rig.messages.SendUse(use);
  EXPECT_EQ(useSent.refusal, Refusal::kOutOfRange);
  EXPECT_FALSE(useSent.Ok()) << "a refused value is not a send";
  oc::OverchargeLink link = ALink(kNoPlayerHandle);
  EXPECT_EQ(rig.messages.SendLink(link).refusal, Refusal::kOutOfRange);
  EXPECT_EQ(rig.messages.SendUnlink(oc::OverchargeUnlink{kNoPlayerHandle}).refusal, Refusal::kOutOfRange);
  EXPECT_TRUE(rig.host.sent.empty()) << "a refused value reached the broadcaster";
}

TEST(OverchargeSend, ALinkWithZeroSecondsLeftIsRefused) {
  ClientRig rig;
  oc::OverchargeLink link = ALink(kTeammate);
  link.seconds = 0;
  EXPECT_EQ(rig.messages.SendLink(link).refusal, Refusal::kOutOfRange);
  EXPECT_TRUE(rig.host.sent.empty());
}

TEST(OverchargeSend, AnAuthorityPeerThatIsNotReadyIsAWaitAndNothingIsLogged) {
  ClientRig rig;
  rig.host.authority = {nc::HostStatus::kNotReady, 0};
  const oc::Sent sent = rig.messages.SendUse(AUse());
  EXPECT_EQ(sent.status, nc::HostStatus::kNotReady);
  EXPECT_EQ(sent.refusal, Refusal::kNone);
  EXPECT_FALSE(sent.Ok());
  EXPECT_TRUE(rig.host.sent.empty());
  EXPECT_TRUE(rig.host.logged.empty()) << "a wait is not a failure";
}

TEST(OverchargeSend, AnAuthorityPeerThatIsNotOfferedIsFinalAndIsLogged) {
  ClientRig rig;
  rig.host.authority = {nc::HostStatus::kNotOffered, 0};
  const oc::Sent sent = rig.messages.SendUse(AUse());
  EXPECT_EQ(sent.status, nc::HostStatus::kNotOffered);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].event, "message not sent");
  EXPECT_EQ(rig.host.logged[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_use");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "not_offered");
}

TEST(OverchargeSend, AServerSendsNothing) {
  nc::FakeHost host;
  host.authority = {nc::HostStatus::kOk, kServerPeer};
  oc::Messages<nc::FakeHost> server(host, oc::Role::kServer);
  const oc::Sent sent = server.SendUse(AUse());
  EXPECT_EQ(sent.status, nc::HostStatus::kNotOffered);
  EXPECT_TRUE(host.sent.empty());
}

TEST(OverchargeSend, ASendTheHostRefusesIsReportedAndLogged) {
  ClientRig rig;
  rig.host.sendStatus = nc::HostStatus::kSendFailed;
  const oc::Sent sent = rig.messages.SendLink(ALink(kTeammate));
  EXPECT_EQ(sent.status, nc::HostStatus::kSendFailed);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].event, "message not sent");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_link");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "peer"), std::to_string(kServerPeer));
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "send_failed");
}

TEST(OverchargeSend, EachFinalStatusIsNamedInTheLineAndNothingIsSentForIt) {
  const std::vector<std::pair<nc::HostStatus, std::string>> finals = {{nc::HostStatus::kBadArgument, "bad_argument"},
                                                                      {nc::HostStatus::kReservedType, "reserved_type"},
                                                                      {nc::HostStatus::kDuplicateType, "duplicate_type"},
                                                                      {nc::HostStatus::kSendFailed, "send_failed"},
                                                                      {nc::HostStatus::kNotOffered, "not_offered"}};
  for (const auto& [status, name] : finals) {
    SCOPED_TRACE(name);
    ClientRig rig;
    rig.host.sendStatus = status;
    EXPECT_EQ(rig.messages.SendUnlink(oc::OverchargeUnlink{kTeammate}).status, status);
    ASSERT_EQ(rig.host.logged.size(), 1u);
    EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), name);
    EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_unlink");
  }
}

TEST(OverchargeSend, ASendThatIsNotReadyIsAWaitAndNothingIsLogged) {
  ClientRig rig;
  rig.host.sendStatus = nc::HostStatus::kNotReady;
  EXPECT_EQ(rig.messages.SendUse(AUse()).status, nc::HostStatus::kNotReady);
  EXPECT_TRUE(rig.host.logged.empty());
}

// ---- the registration

TEST(OverchargeInstall, EachOfTheThreeTypesGetsOneListenerInBothRoles) {
  for (const oc::Role role : {oc::Role::kServer, oc::Role::kClient}) {
    nc::FakeHost host;
    oc::Messages<nc::FakeHost> messages(host, role);
    EXPECT_TRUE(messages.Install().Ok());
    for (const std::uint64_t type : {nc::kOverchargeUseType, nc::kOverchargeLinkType, nc::kOverchargeUnlinkType}) {
      EXPECT_EQ(host.Deliver(kClientPeerA, type, nc::Bytes()), nc::DeliverResult::kDelivered);
    }
    EXPECT_EQ(host.Deliver(kClientPeerA, nc::kOverchargeType, nc::Bytes()), nc::DeliverResult::kNoHandler)
        << "the server's outcome type is not one of the three";
  }
}

void NoHandler(void*, std::uint64_t, std::uint64_t, nc::Bytes) {}

TEST(OverchargeInstall, OneTypeAnotherOwnerHoldsFailsOnlyThatTypeAndOnlyThatStatusIsReported) {
  const std::vector<std::uint64_t> types = {nc::kOverchargeUseType, nc::kOverchargeLinkType, nc::kOverchargeUnlinkType};
  for (std::size_t held = 0; held < types.size(); ++held) {
    SCOPED_TRACE(held);
    nc::FakeHost host;
    ASSERT_EQ(host.Listen(types[held], &NoHandler, nullptr), nc::HostStatus::kOk);
    oc::Messages<nc::FakeHost> messages(host, oc::Role::kServer);
    const oc::Installed installed = messages.Install();
    EXPECT_FALSE(installed.Ok());
    const std::vector<nc::HostStatus> got = {installed.use, installed.link, installed.unlink};
    for (std::size_t i = 0; i < types.size(); ++i) {
      EXPECT_EQ(got[i], i == held ? nc::HostStatus::kDuplicateType : nc::HostStatus::kOk) << "type " << i;
    }
  }
}

TEST(OverchargeInstall, ATypeAnotherOwnerHoldsIsReportedPerType) {
  nc::FakeHost host;
  oc::Messages<nc::FakeHost> first(host, oc::Role::kServer);
  ASSERT_TRUE(first.Install().Ok());
  oc::Messages<nc::FakeHost> second(host, oc::Role::kServer);
  const oc::Installed again = second.Install();
  EXPECT_FALSE(again.Ok());
  EXPECT_EQ(again.use, nc::HostStatus::kDuplicateType);
  EXPECT_EQ(again.link, nc::HostStatus::kDuplicateType);
  EXPECT_EQ(again.unlink, nc::HostStatus::kDuplicateType);
}

// ---- the server's listener

TEST(OverchargeListen, AUseOpensTheSendersWindowAndWritesOneInfoRecord) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  EXPECT_TRUE(rig.messages.Rules().WindowOpen(kClientPeerA, kStartMs));
  EXPECT_FALSE(rig.messages.Rules().WindowOpen(kClientPeerB, kStartMs));
  ASSERT_EQ(rig.host.logged.size(), 1u);
  const nc::LoggedRecord& record = rig.host.logged[0];
  EXPECT_EQ(record.level, nc::LogLevel::kInfo);
  EXPECT_EQ(record.event, "overcharge_use accepted");
  EXPECT_EQ(FieldOf(record, "kind"), "overcharge_use");
  EXPECT_EQ(FieldOf(record, "peer"), std::to_string(kClientPeerA));
  EXPECT_EQ(FieldOf(record, "damageable"), std::to_string(kUserHandle));
  EXPECT_EQ(FieldOf(record, "dr_permille"), std::to_string(kPermille));
  EXPECT_EQ(FieldOf(record, "seconds"), std::to_string(kUseSeconds));
  EXPECT_EQ(FieldOf(record, "rez"), "true");
}

TEST(OverchargeListen, AUseWithoutTheRezFlagLogsItFalse) {
  ServerRig rig;
  oc::OverchargeUse use = AUse();
  use.rez = false;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, oc::EncodeOverchargeUse(use)), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(FieldOf(rig.host.logged[0], "rez"), "false");
}

TEST(OverchargeListen, TheServersReductionComesFromItsTableNotFromTheClaim) {
  ServerRig rig;
  oc::OverchargeUse use = AUse();
  use.drPermille = oc::kMaxPermille;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, oc::EncodeOverchargeUse(use)), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.messages.Rules().DamageReductionPermille(kUserHandle, kStartMs), oc::kServerDamageReductionPermille);
}

TEST(OverchargeListen, ALinkInsideTheWindowReducesDamageToTheTargetAndIsADebugRecord) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  rig.host.logged.clear();
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerA, kStartMs), 1u);
  EXPECT_EQ(rig.messages.Rules().DamageReductionPermille(kTeammate, kStartMs), oc::kServerDamageReductionPermille);
  EXPECT_EQ(rig.messages.Rules().DamageReductionPermille(kOtherTeammate, kStartMs), 0u);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].level, nc::LogLevel::kDebug);
  EXPECT_EQ(rig.host.logged[0].event, "overcharge_link accepted");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_link");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "damageable"), std::to_string(kTeammate));
  EXPECT_EQ(FieldOf(rig.host.logged[0], "links"), "1");
}

TEST(OverchargeListen, ALinkWithNoOpenWindowIsRefusedNotActive) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerB, nc::kOverchargeLinkType, LinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerB, kStartMs), 0u);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(rig.host.logged[0].event, "message refused");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "not_active");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_link");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "peer"), std::to_string(kClientPeerB));
}

// A link's rez is the cheat death of the target it links (Cat's AddBuff with the link marker's rez): a rez link holds for its target, and an
// un-rez link does not.
TEST(OverchargeListen, ALinkWithRezHoldsCheatDeathForItsTargetAndAnUnRezLinkDoesNot) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  const std::string rezLink = oc::EncodeOverchargeLink(oc::OverchargeLink{kTeammate, kPermille, kLinkSeconds, true});
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, rezLink), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kOtherTeammate)), nc::DeliverResult::kDelivered);
  EXPECT_TRUE(rig.messages.Rules().CheatDeathHoldsFor(kTeammate, kStartMs));
  EXPECT_FALSE(rig.messages.Rules().CheatDeathHoldsFor(kOtherTeammate, kStartMs));
}

TEST(OverchargeListen, AWindowThatHasEndedTakesNoLink) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  rig.host.nowMs = kStartMs + static_cast<std::uint64_t>(kUseSeconds) * oc::kMsPerSecond;
  rig.host.logged.clear();
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "not_active");
}

TEST(OverchargeListen, ASixtyFifthDistinctTargetIsRefusedTableFull) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  for (std::uint32_t i = 0; i < oc::kMaxLinks; ++i) {
    ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(i)), nc::DeliverResult::kDelivered);
  }
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerA, kStartMs), oc::kMaxLinks);
  rig.host.logged.clear();
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(static_cast<std::uint32_t>(oc::kMaxLinks))),
            nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "table_full");
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerA, kStartMs), oc::kMaxLinks);
}

TEST(OverchargeListen, AnUnlinkRemovesTheTargetAndAnOtherPeersLinkIsKept) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kOtherTeammate)), nc::DeliverResult::kDelivered);
  rig.host.logged.clear();
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUnlinkType, UnlinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerA, kStartMs), 1u);
  EXPECT_EQ(rig.messages.Rules().DamageReductionPermille(kTeammate, kStartMs), 0u);
  EXPECT_EQ(rig.messages.Rules().DamageReductionPermille(kOtherTeammate, kStartMs), oc::kServerDamageReductionPermille);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].level, nc::LogLevel::kDebug);
  EXPECT_EQ(rig.host.logged[0].event, "overcharge_unlink accepted");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "kind"), "overcharge_unlink");
  EXPECT_EQ(FieldOf(rig.host.logged[0], "links"), "1");
}

TEST(OverchargeListen, TickEndsTheWindowAndForgetsItsLinks) {
  ServerRig rig;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, UseBody()), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, LinkBody(kTeammate)), nc::DeliverResult::kDelivered);
  rig.host.nowMs = kStartMs + kHalfSecondMs;
  rig.messages.Tick();
  EXPECT_TRUE(rig.messages.Rules().WindowOpen(kClientPeerA, rig.host.nowMs)) << "a tick inside the window ends nothing";
  rig.host.nowMs = kStartMs + static_cast<std::uint64_t>(kUseSeconds) * oc::kMsPerSecond;
  rig.messages.Tick();
  EXPECT_FALSE(rig.messages.Rules().WindowOpen(kClientPeerA, rig.host.nowMs));
  // Once a tick has run the window's end is kept, so a query at an earlier time also finds it closed; without the tick the window
  // is still held and an earlier time is inside it.
  EXPECT_FALSE(rig.messages.Rules().WindowOpen(kClientPeerA, kStartMs + kHalfSecondMs)) << "the tick did not close the window";
  EXPECT_EQ(rig.messages.Rules().LinkCount(kClientPeerA, kStartMs), 0u) << "the links of a closed window are forgotten";
}

// Every refusal token of the codec, each from a body the listener reads, for each of the three types.
TEST(OverchargeListen, EachBodyRefusalHasItsTokenForEachType) {
  struct Case {
    std::string label;
    std::string useBody;
    std::string unlinkBody;
    std::string reason;
  };
  const std::string oversize(kOversizeBodyBytes, 'x');
  const std::vector<Case> cases = {
      {"empty", "", "", "empty"},
      {"oversize", oversize, oversize, "oversize"},
      {"not json", "not json", "not json", "bad_body"},
      {"not an object", "[1]", "[1]", "bad_body"},
      {"missing damageable", R"({"dr_permille":1,"seconds":1,"rez":false})", "{}", "missing_field"},
      {"wrong type", R"({"damageable":"1","dr_permille":1,"seconds":1,"rez":false})", R"({"damageable":-1})", "wrong_type"},
      {"flag as a number", R"({"damageable":1,"dr_permille":1,"seconds":1,"rez":1})", R"({"damageable":1.5})", "wrong_type"},
      {"no player", R"({"damageable":4294967295,"dr_permille":1,"seconds":1,"rez":false})", R"({"damageable":4294967295})",
       "out_of_range"},
      {"permille over", R"({"damageable":1,"dr_permille":1000,"seconds":1,"rez":false})", R"({"damageable":4294967296})",
       "out_of_range"},
      {"unknown key", R"({"damageable":1,"dr_permille":1,"seconds":1,"rez":false,"extra":0})", R"({"damageable":1,"extra":0})",
       "unknown_field"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.label);
    ServerRig rig;
    ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, c.useBody), nc::DeliverResult::kDelivered);
    ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, c.useBody), nc::DeliverResult::kDelivered);
    ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUnlinkType, c.unlinkBody), nc::DeliverResult::kDelivered);
    ASSERT_EQ(rig.host.logged.size(), kRequestTypeCount);
    const std::vector<std::string> kinds = {"overcharge_use", "overcharge_link", "overcharge_unlink"};
    for (std::size_t i = 0; i < rig.host.logged.size(); ++i) {
      EXPECT_EQ(rig.host.logged[i].level, nc::LogLevel::kWarning);
      EXPECT_EQ(rig.host.logged[i].event, "message refused");
      EXPECT_EQ(FieldOf(rig.host.logged[i], "kind"), kinds[i]);
      EXPECT_EQ(FieldOf(rig.host.logged[i], "reason"), c.reason);
      EXPECT_EQ(FieldOf(rig.host.logged[i], "peer"), std::to_string(kClientPeerA));
    }
    EXPECT_EQ(FieldOf(rig.host.logged[0], "bytes"), std::to_string(c.useBody.size()));
    EXPECT_FALSE(rig.messages.Rules().WindowOpen(kClientPeerA, kStartMs)) << "a refused body opened a window";
  }
}

TEST(OverchargeListen, ALinkWithZeroSecondsIsRefusedOutOfRangeAndAUseWithZeroSecondsIsTaken) {
  ServerRig rig;
  const std::string zeroUse = R"({"damageable":1234,"dr_permille":0,"seconds":0,"rez":false})";
  const std::string zeroLink = R"({"damageable":42,"dr_permille":0,"seconds":0,"rez":false})";
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, zeroUse), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(rig.host.logged[0].event, "overcharge_use accepted");
  rig.host.logged.clear();
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeLinkType, zeroLink), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), 1u);
  EXPECT_EQ(FieldOf(rig.host.logged[0], "reason"), "out_of_range");
}

TEST(OverchargeListen, AClientRefusesEachOfTheThreeAsNotForClientAndActsOnNone) {
  ClientRig rig;
  ASSERT_TRUE(rig.messages.Install().Ok());
  const std::vector<std::pair<std::uint64_t, std::string>> messages = {{nc::kOverchargeUseType, UseBody()},
                                                                       {nc::kOverchargeLinkType, LinkBody(kTeammate)},
                                                                       {nc::kOverchargeUnlinkType, UnlinkBody(kTeammate)}};
  const std::vector<std::string> kinds = {"overcharge_use", "overcharge_link", "overcharge_unlink"};
  for (std::size_t i = 0; i < messages.size(); ++i) {
    ASSERT_EQ(rig.host.Deliver(kServerPeer, messages[i].first, AsBytes(messages[i].second)), nc::DeliverResult::kDelivered);
  }
  ASSERT_EQ(rig.host.logged.size(), messages.size());
  for (std::size_t i = 0; i < messages.size(); ++i) {
    EXPECT_EQ(rig.host.logged[i].level, nc::LogLevel::kWarning);
    EXPECT_EQ(rig.host.logged[i].event, "message refused");
    EXPECT_EQ(FieldOf(rig.host.logged[i], "reason"), "not_for_client");
    EXPECT_EQ(FieldOf(rig.host.logged[i], "kind"), kinds[i]);
    EXPECT_EQ(FieldOf(rig.host.logged[i], "bytes"), std::to_string(messages[i].second.size()));
  }
  EXPECT_FALSE(rig.messages.Rules().WindowOpen(kServerPeer, kStartMs));
  EXPECT_EQ(rig.messages.Rules().LinkCount(kServerPeer, kStartMs), 0u);
}

TEST(OverchargeListen, ARefusalLineIsBoundedAndTheNextWindowCountsTheOnesItDropped) {
  ServerRig rig;
  const std::string bad = "not json";
  for (std::size_t i = 0; i < kLinesPerWindow + kExtraRefusals; ++i) {
    ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, bad), nc::DeliverResult::kDelivered);
  }
  ASSERT_EQ(rig.host.logged.size(), kLinesPerWindow) << "the lines past the bound were written";
  EXPECT_EQ(FieldOf(rig.host.logged.back(), "suppressed"), "0");

  rig.host.nowMs = kStartMs + kJustInsideWindowMs;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, bad), nc::DeliverResult::kDelivered);
  EXPECT_EQ(rig.host.logged.size(), kLinesPerWindow) << "the window turned over a tick early";

  rig.host.nowMs = kStartMs + kJustPastWindowMs;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, bad), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), kLinesPerWindow + 1);
  EXPECT_EQ(FieldOf(rig.host.logged.back(), "suppressed"), std::to_string(kExtraRefusals + 1));

  // The count was reported once: the next written line starts from zero.
  rig.host.nowMs = kStartMs + kJustPastWindowMs + kJustPastWindowMs;
  ASSERT_EQ(rig.Deliver(kClientPeerA, nc::kOverchargeUseType, bad), nc::DeliverResult::kDelivered);
  ASSERT_EQ(rig.host.logged.size(), kLinesPerWindow + kLinesAfterTwoTurnovers);
  EXPECT_EQ(FieldOf(rig.host.logged.back(), "suppressed"), "0");
}
