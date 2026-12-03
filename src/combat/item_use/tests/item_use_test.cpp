// Tests for combat/item_use/item_use.h: the item-use relay's core, driven through the combat core's fake edge
// (combat/tests/combat_host_fake.h). docs/adr/0050-combat-message-schema.md sections 3, 4, 5, 7 and 8, rows 1 to 5.
//
// A server takes a request from a peer of its match and answers one outcome to every other peer; a client takes an outcome from its
// authority, reads its teleport counter, takes the veil and point uses it is told of, and sends the server one request for each use once the server states EchoCombat. Every
// refusal token the five types can meet has its own case, the idempotence rule has its own, and every record is read from the line
// the code wrote.
#include "combat/item_use/item_use.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "combat/combat_host_windows.h"
#include "combat/tests/combat_host_fake.h"

namespace iu = nevr_combat::item_use;
using iu::Item;
using nevr_combat::Bytes;
using nevr_combat::FakeHost;
using nevr_combat::HostStatus;
using nevr_combat::LogLevel;

namespace {

// The game's cells and facts, as the relay sees them (the concept ItemGame).
struct FakeGame {
  iu::UseCounters counters{};
  std::vector<Item> tokens;
  bool statesEchoCombat = true;
  std::vector<std::uint64_t> peers;
  bool matchThrows = false;
  std::uint32_t pid = 0;

  std::uint32_t UseCounter(Item item) const noexcept { return counters[static_cast<std::size_t>(item)]; }
  void AddToken(Item item) noexcept { tokens.push_back(item); }
  bool ServerStatesEchoCombat() const noexcept { return statesEchoCombat; }
  std::vector<std::uint64_t> MatchPeers() const {
    if (matchThrows) throw std::bad_alloc();
    return peers;
  }
  std::uint32_t ProcessId() const noexcept { return pid; }
};

static_assert(iu::ItemGame<FakeGame>);
static_assert(nevr_combat::CombatHost<FakeHost>);

constexpr std::uint64_t kServerPeer = 0x5e05;
constexpr std::uint64_t kPeerA = 0x1a01;
constexpr std::uint64_t kPeerB = 0x2b02;
constexpr std::uint64_t kPeerC = 0x3c03;
constexpr std::uint64_t kOutsider = 0x4d04;
// The largest peer id and its decimal text: twenty digits, which the record must carry whole.
constexpr std::uint64_t kLargestPeer = std::numeric_limits<std::uint64_t>::max();
constexpr const char* kLargestPeerText = "18446744073709551615";
constexpr std::uint32_t kPid = 0x1c4;
constexpr std::uint32_t kTickA = 1000;
constexpr std::uint32_t kTickB = 1010;
constexpr std::uint32_t kCountA = 7;
constexpr std::uint32_t kCountB = 8;
constexpr std::uint32_t kFirstLocalUse = 1;  // the first local use a relay counts
constexpr std::uint32_t kIdOne = 1;
constexpr std::uint32_t kIdTwo = 2;
constexpr std::uint32_t kIdBig = 0xabcd1234U;
constexpr std::uint64_t kPastWindowMs = 10000;
constexpr std::size_t kInstalledTypes = 5;  // ADR 0050 section 4, rows 1 to 5
constexpr std::size_t kTwo = 2;
constexpr std::size_t kThree = 3;
constexpr std::size_t kFour = 4;
constexpr std::size_t kThirdSent = 2;  // the index of the third message sent
constexpr std::size_t kRefusalsPastTheBound = 12;
constexpr std::size_t kLinesInABound = 10;
constexpr std::size_t kOversizeBody = 1008;

constexpr std::uint64_t kItemUseType = 0x901a325648d9e307ULL;
constexpr std::uint64_t kVeilType = 0xc20415287cb531f8ULL;
constexpr std::uint64_t kPointType = 0x287dd9a66033b320ULL;
constexpr std::uint64_t kTeleportType = 0x8d0b3b5e67c3e216ULL;
constexpr std::uint64_t kOverchargeType = 0x4dc76acdb0cd3281ULL;
constexpr std::uint64_t kDroneKilledType = 0x183e8372dfe2e8beULL;

struct Row {
  Item item;
  std::uint64_t outcome;
  const char* word;
};
constexpr std::array<Row, 4> kRows{{{Item::kVeil, kVeilType, "veil"},
                                    {Item::kPoint, kPointType, "point"},
                                    {Item::kTeleport, kTeleportType, "teleport"},
                                    {Item::kOvercharge, kOverchargeType, "overcharge"}}};

Bytes AsBytes(const std::string& s) { return Bytes(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()); }

std::string BodyOf(const nevr_combat::SentMessage& m) { return std::string(m.body.begin(), m.body.end()); }

std::string UseBody(Item item, std::uint32_t id) { return iu::EncodeItemUse(iu::ItemUse{item, id}); }
std::string OutcomeBody(std::uint32_t id) { return iu::EncodeItemOutcome(iu::ItemOutcome{id}); }

std::string FieldOf(const nevr_combat::LoggedRecord& r, const std::string& key) {
  for (const auto& [k, v] : r.fields) {
    if (k == key) return v;
  }
  return "<absent>";
}

std::vector<const nevr_combat::LoggedRecord*> RecordsOf(const FakeHost& host, const std::string& event) {
  std::vector<const nevr_combat::LoggedRecord*> out;
  for (const nevr_combat::LoggedRecord& r : host.logged) {
    if (r.event == event) out.push_back(&r);
  }
  return out;
}

// One role's relay on a fake edge, installed.
template <iu::Role R>
struct Rig {
  FakeHost host;
  FakeGame game;
  iu::ItemUseRelay<FakeHost, FakeGame> relay{host, game, R};
  Rig() {
    game.pid = kPid;
    game.peers = {kPeerA, kPeerB, kPeerC};
    host.authority = nevr_combat::PeerResult{HostStatus::kOk, kServerPeer};
    host.nowMs = kTickA;
    EXPECT_EQ(relay.Install(), HostStatus::kOk);
  }
};
using ServerRig = Rig<iu::Role::kServer>;
using ClientRig = Rig<iu::Role::kClient>;

}  // namespace

// ---- install

TEST(ItemUseInstall, RegistersTheFiveTypesOnBothRolesAndNoOther) {
  ServerRig server;
  ClientRig client;
  for (const std::uint64_t type : {kItemUseType, kVeilType, kPointType, kTeleportType, kOverchargeType}) {
    SCOPED_TRACE(type);
    EXPECT_EQ(server.host.Deliver(kPeerA, type, Bytes()), nevr_combat::DeliverResult::kDelivered);
    EXPECT_EQ(client.host.Deliver(kServerPeer, type, Bytes()), nevr_combat::DeliverResult::kDelivered);
  }
  EXPECT_EQ(server.host.Deliver(kPeerA, kDroneKilledType, Bytes()), nevr_combat::DeliverResult::kNoHandler);
  EXPECT_EQ(client.host.Deliver(kServerPeer, kDroneKilledType, Bytes()), nevr_combat::DeliverResult::kNoHandler);
}

TEST(ItemUseInstall, WritesOneInfoRecordWithTheCounts) {
  ServerRig rig;
  const auto records = RecordsOf(rig.host, "item_use relay installed");
  ASSERT_EQ(records.size(), 1u);
  EXPECT_EQ(records[0]->level, LogLevel::kInfo);
  EXPECT_EQ(FieldOf(*records[0], "types"), std::to_string(kInstalledTypes));
  EXPECT_EQ(FieldOf(*records[0], "bound"), std::to_string(kInstalledTypes));
  EXPECT_EQ(FieldOf(*records[0], "pending"), "0");
  EXPECT_EQ(FieldOf(*records[0], "failed"), "0");
}

TEST(ItemUseInstall, ATypeTheEdgeRefusesIsCountedFailedAndTheFirstStatusIsAnswered) {
  ServerRig rig;
  // A second install asks for the same five types: the edge answers duplicate_type for each, and the relay answers the first of them.
  EXPECT_EQ(rig.relay.Install(), HostStatus::kDuplicateType);
  const auto records = RecordsOf(rig.host, "item_use relay installed");
  ASSERT_EQ(records.size(), kTwo);
  EXPECT_EQ(FieldOf(*records[1], "bound"), "0");
  EXPECT_EQ(FieldOf(*records[1], "failed"), std::to_string(kInstalledTypes));
}

// ---- the server

TEST(ItemUseServer, ARequestFromAMatchPeerIsAnsweredToEveryOtherPeerAndNeverTheSender) {
  for (const Row& row : kRows) {
    SCOPED_TRACE(row.word);
    ServerRig rig;
    const std::string body = UseBody(row.item, kIdBig);
    ASSERT_EQ(rig.host.Deliver(kPeerB, kItemUseType, AsBytes(body)), nevr_combat::DeliverResult::kDelivered);
    ASSERT_EQ(rig.host.sent.size(), kTwo);
    EXPECT_EQ(rig.host.sent[0].peer, kPeerA);
    EXPECT_EQ(rig.host.sent[1].peer, kPeerC);
    for (const nevr_combat::SentMessage& m : rig.host.sent) {
      EXPECT_EQ(m.type, row.outcome);
      const iu::Parsed<iu::ItemOutcome> parsed = iu::DecodeItemOutcome(BodyOf(m));
      ASSERT_EQ(parsed.refusal, iu::Refusal::kNone);
      EXPECT_EQ(parsed.value.id, kIdBig);
    }
  }
}

TEST(ItemUseServer, TheServersOwnBlockTakesATokenForEveryItemButTheTeleport) {
  for (const Row& row : kRows) {
    SCOPED_TRACE(row.word);
    ServerRig rig;
    ASSERT_EQ(rig.host.Deliver(kPeerA, kItemUseType, AsBytes(UseBody(row.item, kIdOne))), nevr_combat::DeliverResult::kDelivered);
    if (row.item == Item::kTeleport) {
      EXPECT_TRUE(rig.game.tokens.empty());
    } else {
      ASSERT_EQ(rig.game.tokens.size(), 1u);
      EXPECT_EQ(rig.game.tokens[0], row.item);
    }
  }
}

TEST(ItemUseServer, ARepeatedIdFromTheSamePeerHasNoSecondEffectAndIsDebugOnly) {
  ServerRig rig;
  const std::string body = UseBody(Item::kVeil, kIdOne);
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes(body));
  const std::size_t sentBefore = rig.host.sent.size();
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes(body));
  EXPECT_EQ(rig.host.sent.size(), sentBefore);
  EXPECT_EQ(rig.game.tokens.size(), 1u);
  EXPECT_TRUE(RecordsOf(rig.host, "message refused").empty());
  const auto repeated = RecordsOf(rig.host, "message repeated");
  ASSERT_EQ(repeated.size(), 1u);
  EXPECT_EQ(repeated[0]->level, LogLevel::kDebug);
  EXPECT_EQ(FieldOf(*repeated[0], "kind"), "item_use");
  EXPECT_EQ(FieldOf(*repeated[0], "id"), std::to_string(kIdOne));
  EXPECT_EQ(FieldOf(*repeated[0], "peer"), std::to_string(kPeerA));
}

TEST(ItemUseServer, TheSameIdFromAnotherPeerIsAnotherRequest) {
  ServerRig rig;
  const std::string body = UseBody(Item::kPoint, kIdOne);
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes(body));
  rig.host.Deliver(kPeerB, kItemUseType, AsBytes(body));
  EXPECT_EQ(rig.host.sent.size(), kFour);
  EXPECT_EQ(rig.game.tokens.size(), kTwo);
}

TEST(ItemUseServer, ARequestFromAPeerOutsideTheMatchIsRefusedWrongSenderAndNothingHappens) {
  ServerRig rig;
  rig.host.Deliver(kOutsider, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne)));
  EXPECT_TRUE(rig.host.sent.empty());
  EXPECT_TRUE(rig.game.tokens.empty());
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(refused[0]->level, LogLevel::kWarning);
  EXPECT_EQ(FieldOf(*refused[0], "reason"), "wrong_sender");
  EXPECT_EQ(FieldOf(*refused[0], "kind"), "item_use");
  EXPECT_EQ(FieldOf(*refused[0], "peer"), std::to_string(kOutsider));
  EXPECT_EQ(FieldOf(*refused[0], "bytes"), std::to_string(UseBody(Item::kVeil, kIdOne).size()));
}

TEST(ItemUseServer, AnOutcomeReachingAServerIsRefusedNotForServer) {
  for (const Row& row : kRows) {
    SCOPED_TRACE(row.word);
    ServerRig rig;
    rig.host.Deliver(kPeerA, row.outcome, AsBytes(OutcomeBody(kIdOne)));
    EXPECT_TRUE(rig.host.sent.empty());
    EXPECT_TRUE(rig.game.tokens.empty());
    const auto refused = RecordsOf(rig.host, "message refused");
    ASSERT_EQ(refused.size(), 1u);
    EXPECT_EQ(FieldOf(*refused[0], "reason"), "not_for_server");
    EXPECT_EQ(FieldOf(*refused[0], "kind"), row.word);
  }
}

namespace {

struct BodyCase {
  const char* name;
  std::string body;
  const char* reason;
};

std::vector<BodyCase> BadBodies() {
  return {
      {"empty", "", "empty"},
      {"oversize", std::string(kOversizeBody, 'x'), "oversize"},
      {"not_json", "veil", "bad_body"},
      {"json_array", "[1]", "bad_body"},
      {"missing_id", R"({"item":"veil"})", "missing_field"},
      {"missing_item", R"({"id":5})", "missing_field"},
      {"id_negative", R"({"item":"veil","id":-1})", "wrong_type"},
      {"id_fraction", R"({"item":"veil","id":1.5})", "wrong_type"},
      {"id_string", R"({"item":"veil","id":"5"})", "wrong_type"},
      {"item_number", R"({"item":1,"id":5})", "wrong_type"},
      {"id_zero", R"({"item":"veil","id":0})", "out_of_range"},
      {"id_past_max", R"({"item":"veil","id":4294967296})", "out_of_range"},
      {"unknown_item", R"({"item":"smoke","id":5})", "unknown_word"},
      {"extra_key", R"({"item":"veil","id":5,"extra":1})", "unknown_field"},
  };
}

}  // namespace

TEST(ItemUseServer, EveryBodyTheCodecRefusesIsRefusedWithItsTokenAndNothingHappens) {
  for (const BodyCase& c : BadBodies()) {
    SCOPED_TRACE(c.name);
    ServerRig rig;
    rig.host.Deliver(kPeerA, kItemUseType, AsBytes(c.body));
    EXPECT_TRUE(rig.host.sent.empty());
    EXPECT_TRUE(rig.game.tokens.empty());
    const auto refused = RecordsOf(rig.host, "message refused");
    ASSERT_EQ(refused.size(), 1u);
    EXPECT_EQ(FieldOf(*refused[0], "reason"), c.reason);
    EXPECT_EQ(FieldOf(*refused[0], "bytes"), std::to_string(c.body.size()));
  }
}

TEST(ItemUseServer, ARefusedRequestIsNotRemembered) {
  ServerRig rig;
  rig.host.Deliver(kOutsider, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne)));  // refused: not in the match
  rig.game.peers.push_back(kOutsider);
  rig.host.Deliver(kOutsider, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne)));  // now in it: the same id is taken
  EXPECT_EQ(rig.game.tokens.size(), 1u);
}

TEST(ItemUseServer, ASendTheEdgeRefusesIsAWarningWithItsStatusAndTheTokenStaysAdded) {
  ServerRig rig;
  rig.host.sendStatus = HostStatus::kSendFailed;
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne)));
  EXPECT_EQ(rig.game.tokens.size(), 1u);
  const auto notSent = RecordsOf(rig.host, "message not sent");
  ASSERT_EQ(notSent.size(), kTwo);  // peers B and C: one line for each
  EXPECT_EQ(notSent[0]->level, LogLevel::kWarning);
  EXPECT_EQ(FieldOf(*notSent[0], "reason"), "send_failed");
  EXPECT_EQ(FieldOf(*notSent[0], "kind"), "veil");
  EXPECT_EQ(FieldOf(*notSent[0], "peer"), std::to_string(kPeerB));
  EXPECT_EQ(FieldOf(*notSent[1], "peer"), std::to_string(kPeerC));
  EXPECT_EQ(FieldOf(*notSent[0], "id"), std::to_string(kIdOne));
  EXPECT_NE(FieldOf(*notSent[0], "consequence"), "<absent>");
}

TEST(ItemUseServer, ATakenRequestWritesOneInfoRecordWithItsFields) {
  ServerRig rig;
  rig.host.Deliver(kPeerB, kItemUseType, AsBytes(UseBody(Item::kTeleport, kIdBig)));
  const auto taken = RecordsOf(rig.host, "item_use taken");
  ASSERT_EQ(taken.size(), 1u);
  EXPECT_EQ(taken[0]->level, LogLevel::kInfo);
  EXPECT_EQ(FieldOf(*taken[0], "item"), "teleport");
  EXPECT_EQ(FieldOf(*taken[0], "id"), std::to_string(kIdBig));
  EXPECT_EQ(FieldOf(*taken[0], "peer"), std::to_string(kPeerB));
  EXPECT_EQ(FieldOf(*taken[0], "recipients"), "2");
  EXPECT_EQ(FieldOf(*taken[0], "server_token"), "false");
  EXPECT_EQ(FieldOf(*taken[0], "consequence"),
            "each recipient peer was sent the outcome (a failed send is reported by the message not sent record); the server adds its own token when server_token is true");
}

TEST(ItemUseServer, AMatchOfOneAnswersNoOneAndStillTakesItsOwnToken) {
  ServerRig rig;
  rig.game.peers = {kPeerA};
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes(UseBody(Item::kOvercharge, kIdOne)));
  EXPECT_TRUE(rig.host.sent.empty());
  EXPECT_EQ(rig.game.tokens.size(), 1u);
}

TEST(ItemUseServer, AnExceptionInTheGamesPeerListIsAWarningAndTheCallReturns) {
  ServerRig rig;
  rig.game.matchThrows = true;
  EXPECT_EQ(rig.host.Deliver(kPeerA, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne))), nevr_combat::DeliverResult::kDelivered);
  EXPECT_TRUE(rig.host.sent.empty());
  const auto failed = RecordsOf(rig.host, "item_use call failed");
  ASSERT_EQ(failed.size(), 1u);
  EXPECT_EQ(failed[0]->level, LogLevel::kWarning);
  EXPECT_EQ(FieldOf(*failed[0], "where"), "on_message");
}

TEST(ItemUseServer, TheFrameCallDoesNothingOnAServerWhateverTheCountersDo) {
  ServerRig rig;
  rig.game.counters = {kCountA, kCountA, kCountA, kCountA};
  rig.relay.OnFrame();
  EXPECT_TRUE(rig.host.sent.empty());
  EXPECT_TRUE(rig.game.tokens.empty());
}

// ---- refusal lines are bounded (ADR section 8)

TEST(ItemUseRefusals, TheLinesAreBoundedTenInTenSecondsAndTheRestAreCountedInTheNextLine) {
  ServerRig rig;
  for (std::size_t i = 0; i < kRefusalsPastTheBound; ++i) rig.host.Deliver(kPeerA, kItemUseType, AsBytes("[1]"));
  EXPECT_EQ(RecordsOf(rig.host, "message refused").size(), kLinesInABound);
  rig.host.nowMs += kPastWindowMs;
  rig.host.Deliver(kPeerA, kItemUseType, AsBytes("[1]"));
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), kLinesInABound + 1);
  EXPECT_EQ(FieldOf(*refused[0], "suppressed"), "0");
  EXPECT_EQ(FieldOf(*refused[kLinesInABound], "suppressed"), std::to_string(kRefusalsPastTheBound - kLinesInABound));
}

TEST(ItemUseRefusals, APeerIdOfTwentyDigitsIsWrittenWhole) {
  ServerRig rig;
  rig.host.Deliver(kLargestPeer, kItemUseType, AsBytes("[1]"));
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(FieldOf(*refused[0], "peer"), kLargestPeerText);
}

TEST(ItemUseRefusals, TheRelaysBoundIsTheEdgesBound) {
  EXPECT_EQ(iu::kLogLinesPerWindow, nevr_combat::kLogLinesPerWindow);
  EXPECT_EQ(iu::kLogWindowMs, nevr_combat::kLogWindowMs);
}

TEST(ItemUseRefusals, EachHostStatusHasTheEdgesWordForIt) {
  EXPECT_STREQ(iu::StatusToken(HostStatus::kOk), "ok");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kNotReady), "not_ready");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kBadArgument), "bad_argument");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kReservedType), "reserved_type");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kDuplicateType), "duplicate_type");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kSendFailed), "send_failed");
  EXPECT_STREQ(iu::StatusToken(HostStatus::kNotOffered), "not_offered");
}

// ---- the client: its own use

TEST(ItemUseClient, ATeleportCounterThatMovedSendsOneRequestToTheAuthorityAndAddsNoLocalToken) {
  ClientRig rig;
  rig.game.counters[static_cast<std::size_t>(Item::kTeleport)] = kCountA;
  rig.relay.OnFrame();
  EXPECT_TRUE(rig.game.tokens.empty());  // the teleporting machine shows its own effect and holds no token
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(rig.host.sent[0].peer, kServerPeer);
  EXPECT_EQ(rig.host.sent[0].type, kItemUseType);
  const iu::Parsed<iu::ItemUse> parsed = iu::DecodeItemUse(BodyOf(rig.host.sent[0]));
  ASSERT_EQ(parsed.refusal, iu::Refusal::kNone);
  EXPECT_EQ(parsed.value.item, Item::kTeleport);
  EXPECT_EQ(parsed.value.id, iu::DrawRequestId(kTickA, kPid, kCountA, Item::kTeleport));
}

// The veil, point and overcharge counters have no writer that moves them in the game (docs/adr/0039): a use of the first two comes from the
// game's cooldown node (OnLocalUse), the third travels as its own typed message. The relay no longer reads them.
TEST(ItemUseClient, TheVeilPointAndOverchargeCountersAreNotWatched) {
  for (const Item item : {Item::kVeil, Item::kPoint, Item::kOvercharge}) {
    SCOPED_TRACE(iu::ItemWord(item));
    ClientRig rig;
    rig.game.counters[static_cast<std::size_t>(item)] = kCountA;
    rig.relay.OnFrame();
    EXPECT_TRUE(rig.host.sent.empty());
    EXPECT_TRUE(rig.game.tokens.empty());
  }
}

TEST(ItemUseClient, ALocalUseOfTheVeilOrThePointAddsTheLocalTokenAndSendsOneRequestToTheAuthority) {
  for (const Item item : {Item::kVeil, Item::kPoint}) {
    SCOPED_TRACE(iu::ItemWord(item));
    ClientRig rig;
    EXPECT_TRUE(rig.relay.OnLocalUse(item));
    ASSERT_EQ(rig.game.tokens.size(), 1u);
    EXPECT_EQ(rig.game.tokens[0], item);
    ASSERT_EQ(rig.host.sent.size(), 1u);
    EXPECT_EQ(rig.host.sent[0].peer, kServerPeer);
    EXPECT_EQ(rig.host.sent[0].type, kItemUseType);
    const iu::Parsed<iu::ItemUse> parsed = iu::DecodeItemUse(BodyOf(rig.host.sent[0]));
    ASSERT_EQ(parsed.refusal, iu::Refusal::kNone);
    EXPECT_EQ(parsed.value.item, item);
    EXPECT_EQ(parsed.value.id, iu::DrawRequestId(kTickA, kPid, kFirstLocalUse, item));
  }
}

TEST(ItemUseClient, EachLocalUseDrawsItsOwnIdSoTwoUsesInOneMillisecondAreTwoRequests) {
  ClientRig rig;
  EXPECT_TRUE(rig.relay.OnLocalUse(Item::kVeil));
  EXPECT_TRUE(rig.relay.OnLocalUse(Item::kVeil));
  ASSERT_EQ(rig.host.sent.size(), kTwo);
  EXPECT_NE(iu::DecodeItemUse(BodyOf(rig.host.sent[0])).value.id, iu::DecodeItemUse(BodyOf(rig.host.sent[1])).value.id);
  EXPECT_EQ(iu::DecodeItemUse(BodyOf(rig.host.sent[1])).value.id, iu::DrawRequestId(kTickA, kPid, kFirstLocalUse + 1, Item::kVeil));
}

TEST(ItemUseClient, OnlyTheVeilAndThePointComeFromTheNodeSoALocalUseOfAnyOtherItemIsRefusedAndDoesNothing) {
  for (const Item item : {Item::kTeleport, Item::kOvercharge}) {
    SCOPED_TRACE(iu::ItemWord(item));
    ClientRig rig;
    EXPECT_FALSE(rig.relay.OnLocalUse(item));
    EXPECT_TRUE(rig.game.tokens.empty());
    EXPECT_TRUE(rig.host.sent.empty());
  }
}

TEST(ItemUseServer, ALocalUseOnAServerDoesNothing) {
  ServerRig rig;
  EXPECT_FALSE(rig.relay.OnLocalUse(Item::kVeil));
  EXPECT_TRUE(rig.game.tokens.empty());
  EXPECT_TRUE(rig.host.sent.empty());
}

TEST(ItemUseClient, TheFirstFrameSendsNothingForCountersThatWereAlreadyThere) {
  FakeHost host;
  FakeGame game;
  game.counters = {kCountA, kCountB, kCountA, kCountB};
  game.pid = kPid;
  host.authority = nevr_combat::PeerResult{HostStatus::kOk, kServerPeer};
  iu::ItemUseRelay<FakeHost, FakeGame> relay(host, game, iu::Role::kClient);
  ASSERT_EQ(relay.Install(), HostStatus::kOk);
  relay.OnFrame();
  EXPECT_TRUE(host.sent.empty());
  EXPECT_TRUE(game.tokens.empty());
}

TEST(ItemUseClient, OnlyTheTeleportCounterIsReadSoAllFourMovingIsOneRequestAndAnUnmovedCounterSendsNothing) {
  ClientRig rig;
  rig.game.counters = {kCountA, kCountB, kCountA, kCountB};
  rig.relay.OnFrame();
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(iu::DecodeItemUse(BodyOf(rig.host.sent[0])).value.item, Item::kTeleport);
  rig.host.nowMs = kTickB;
  rig.relay.OnFrame();
  EXPECT_EQ(rig.host.sent.size(), 1u);  // nothing moved since
}

TEST(ItemUseClient, ThePassUsesTheEdgesClockForTheIdsTick) {
  ClientRig rig;
  rig.host.nowMs = kTickB;
  rig.game.counters[static_cast<std::size_t>(Item::kTeleport)] = kCountB;
  rig.relay.OnFrame();
  ASSERT_EQ(rig.host.sent.size(), 1u);
  EXPECT_EQ(iu::DecodeItemUse(BodyOf(rig.host.sent[0])).value.id, iu::DrawRequestId(kTickB, kPid, kCountB, Item::kTeleport));
}

TEST(ItemUseClient, AServerThatStatesNoEchoCombatGetsNoRequestButTheLocalTokenStays) {
  ClientRig rig;
  rig.game.statesEchoCombat = false;
  EXPECT_TRUE(rig.relay.OnLocalUse(Item::kVeil));
  EXPECT_TRUE(rig.host.sent.empty());
  EXPECT_EQ(rig.game.tokens.size(), 1u);
  const auto notSent = RecordsOf(rig.host, "message not sent");
  ASSERT_EQ(notSent.size(), 1u);
  EXPECT_EQ(FieldOf(*notSent[0], "reason"), "server_states_no_echocombat");
  EXPECT_EQ(FieldOf(*notSent[0], "kind"), "item_use");
  EXPECT_EQ(FieldOf(*notSent[0], "id"), std::to_string(iu::DrawRequestId(kTickA, kPid, kFirstLocalUse, Item::kVeil)));
}

TEST(ItemUseClient, WithNoAuthorityPeerYetTheRequestIsNotSentAndSaysSo) {
  ClientRig rig;
  rig.host.authority = nevr_combat::PeerResult{HostStatus::kNotReady, 0};
  EXPECT_TRUE(rig.relay.OnLocalUse(Item::kPoint));
  EXPECT_TRUE(rig.host.sent.empty());
  const auto notSent = RecordsOf(rig.host, "message not sent");
  ASSERT_EQ(notSent.size(), 1u);
  EXPECT_EQ(FieldOf(*notSent[0], "reason"), "no_authority");
}

TEST(ItemUseClient, ASendTheEdgeRefusesIsAWarningWithItsStatus) {
  ClientRig rig;
  rig.host.sendStatus = HostStatus::kNotReady;
  EXPECT_TRUE(rig.relay.OnLocalUse(Item::kPoint));
  const auto notSent = RecordsOf(rig.host, "message not sent");
  ASSERT_EQ(notSent.size(), 1u);
  EXPECT_EQ(notSent[0]->level, LogLevel::kWarning);
  EXPECT_EQ(FieldOf(*notSent[0], "reason"), "not_ready");
  EXPECT_EQ(FieldOf(*notSent[0], "peer"), std::to_string(kServerPeer));
}

// ---- the client: an outcome

TEST(ItemUseClient, AnOutcomeFromTheAuthorityAddsOneTokenToItsItemsBlockForEachItem) {
  for (const Row& row : kRows) {
    SCOPED_TRACE(row.word);
    ClientRig rig;
    rig.host.Deliver(kServerPeer, row.outcome, AsBytes(OutcomeBody(kIdBig)));
    ASSERT_EQ(rig.game.tokens.size(), 1u);
    EXPECT_EQ(rig.game.tokens[0], row.item);  // the teleport's outcome adds a token too: only its own use does not
    EXPECT_TRUE(rig.host.sent.empty());
    const auto added = RecordsOf(rig.host, "token added");
    ASSERT_EQ(added.size(), 1u);
    EXPECT_EQ(added[0]->level, LogLevel::kDebug);
    EXPECT_EQ(FieldOf(*added[0], "kind"), row.word);
    EXPECT_EQ(FieldOf(*added[0], "id"), std::to_string(kIdBig));
  }
}

TEST(ItemUseClient, ARepeatedOutcomeIdHasNoSecondEffectAndIsDebugOnly) {
  ClientRig rig;
  const std::string body = OutcomeBody(kIdOne);
  rig.host.Deliver(kServerPeer, kVeilType, AsBytes(body));
  rig.host.Deliver(kServerPeer, kVeilType, AsBytes(body));
  EXPECT_EQ(rig.game.tokens.size(), 1u);
  const auto repeated = RecordsOf(rig.host, "message repeated");
  ASSERT_EQ(repeated.size(), 1u);
  EXPECT_EQ(repeated[0]->level, LogLevel::kDebug);
  EXPECT_EQ(FieldOf(*repeated[0], "kind"), "veil");
  EXPECT_TRUE(RecordsOf(rig.host, "message refused").empty());
  rig.host.Deliver(kServerPeer, kVeilType, AsBytes(OutcomeBody(kIdTwo)));  // another id is taken
  EXPECT_EQ(rig.game.tokens.size(), kTwo);
}

TEST(ItemUseClient, AnOutcomeFromAnyoneButTheAuthorityIsRefusedWrongSender) {
  ClientRig rig;
  rig.host.Deliver(kOutsider, kVeilType, AsBytes(OutcomeBody(kIdOne)));
  EXPECT_TRUE(rig.game.tokens.empty());
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(FieldOf(*refused[0], "reason"), "wrong_sender");
  EXPECT_EQ(FieldOf(*refused[0], "peer"), std::to_string(kOutsider));
}

TEST(ItemUseClient, WithNoAuthorityPeerNoOutcomeIsTaken) {
  ClientRig rig;
  // The edge answers a peer only with kOk; a peer beside any other status is the sender's own id here, so only the status refuses it.
  rig.host.authority = nevr_combat::PeerResult{HostStatus::kNotReady, kServerPeer};
  rig.host.Deliver(kServerPeer, kPointType, AsBytes(OutcomeBody(kIdOne)));
  EXPECT_TRUE(rig.game.tokens.empty());
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(FieldOf(*refused[0], "reason"), "wrong_sender");
}

TEST(ItemUseClient, ARequestReachingAClientIsRefusedNotForClient) {
  ClientRig rig;
  rig.host.Deliver(kServerPeer, kItemUseType, AsBytes(UseBody(Item::kVeil, kIdOne)));
  EXPECT_TRUE(rig.game.tokens.empty());
  EXPECT_TRUE(rig.host.sent.empty());
  const auto refused = RecordsOf(rig.host, "message refused");
  ASSERT_EQ(refused.size(), 1u);
  EXPECT_EQ(FieldOf(*refused[0], "reason"), "not_for_client");
  EXPECT_EQ(FieldOf(*refused[0], "kind"), "item_use");
}

TEST(ItemUseClient, EveryOutcomeBodyTheCodecRefusesIsRefusedWithItsTokenAndAddsNoToken) {
  const std::vector<BodyCase> cases = {
      {"empty", "", "empty"},
      {"oversize", std::string(kOversizeBody, 'x'), "oversize"},
      {"not_json", "veil", "bad_body"},
      {"missing_id", "{}", "missing_field"},
      {"id_negative", R"({"id":-3})", "wrong_type"},
      {"id_zero", R"({"id":0})", "out_of_range"},
      {"id_past_max", R"({"id":4294967296})", "out_of_range"},
      {"extra_key", R"({"id":5,"item":"veil"})", "unknown_field"},
  };
  for (const BodyCase& c : cases) {
    SCOPED_TRACE(c.name);
    ClientRig rig;
    rig.host.Deliver(kServerPeer, kVeilType, AsBytes(c.body));
    EXPECT_TRUE(rig.game.tokens.empty());
    const auto refused = RecordsOf(rig.host, "message refused");
    ASSERT_EQ(refused.size(), 1u);
    EXPECT_EQ(FieldOf(*refused[0], "reason"), c.reason);
  }
}

// ---- the two sides together

TEST(ItemUseRoundTrip, AClientsUseReachesTheServerWhichAnswersAnotherClientWhichTakesAToken) {
  ClientRig user;
  ServerRig server;
  ClientRig other;
  EXPECT_TRUE(user.relay.OnLocalUse(Item::kPoint));
  ASSERT_EQ(user.host.sent.size(), 1u);
  server.host.Deliver(kPeerA, kItemUseType, AsBytes(BodyOf(user.host.sent[0])));
  ASSERT_EQ(server.host.sent.size(), kTwo);
  const nevr_combat::SentMessage& answer = server.host.sent[1];
  EXPECT_EQ(answer.peer, kPeerC);
  other.host.Deliver(kServerPeer, answer.type, AsBytes(BodyOf(answer)));
  ASSERT_EQ(other.game.tokens.size(), 1u);
  EXPECT_EQ(other.game.tokens[0], Item::kPoint);
}
