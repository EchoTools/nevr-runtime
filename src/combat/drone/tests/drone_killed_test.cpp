// Tests for combat/drone/drone_killed.h: the sender and the listener of the drone_killed message on the fake edge
// (docs/adr/0050-combat-message-schema.md section 1, section 3's refusals and "Idempotent", section 4 row 6, section 8's records).
//
// The sender: a server announces each kill once, to the peer that means every peer of its match, with its own kill count (low 16
// bits) and the drone's index (low 16 bits); a client sends nothing. The listener: a client applies a kill from its authority once
// and hands the drone to the apply function; every refusal token has a case, a server refuses what it takes, and the refusal lines
// are bounded. A server's sent bytes delivered to a client are applied there: the round trip.
#include "combat/drone/drone_killed.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/tests/combat_host_fake.h"

namespace nc = nevr_combat;
namespace dk = nevr_drone_killed;

namespace {

static_assert(nc::CombatHost<nc::FakeHost>);

// ADR 0050 section 4, row 6: the message's id as the ADR records it (combat_messages_test holds the same literal).
constexpr std::uint64_t kAdrDroneKilledId = 0x183e8372dfe2e8beULL;
// ADR 0050 section 5: `kill` and `drone` are 0 to 65535; the count past it starts again at 0.
constexpr std::uint32_t kAdrMaxValue = 65535;
constexpr std::uint32_t kAdrValues = kAdrMaxValue + 1;
// ADR 0050 section 8: at most 10 refusal lines in 10 s.
constexpr std::size_t kAdrRefusalLines = 10;
constexpr std::uint64_t kAdrRefusalWindowMs = 10000;
// ADR 0050 section 1: the typed body bound.
constexpr std::size_t kAdrBodyBytes = 1007;

// Peers: the server as a client sees it, another peer, and the all-peers peer the edge hands a server (EchoVR::Peer_AllPeers on PC).
// Each differs from the others, so a swapped peer shows.
constexpr std::uint64_t kServerPeer = 0x5a17;
constexpr std::uint64_t kOtherPeer = 0x9c42;
constexpr std::uint64_t kAllPeers = 0xFFFFFFFFFFFFFFFDULL;
// A second server, the one a client moves to.
constexpr std::uint64_t kNextServerPeer = 0x6b28;
// The kill bound of KillQueue: one 16-bit kill number range.
constexpr std::size_t kAdrPendingKills = 65536;

// Drone indexes. kDroneWide carries bits above the 16 a message holds: its low 16 bits are kDroneLow.
constexpr std::uint32_t kDrone = 5;
constexpr std::uint32_t kSecondDrone = 9;
constexpr std::uint32_t kDroneWide = 0x30007;
constexpr std::uint32_t kDroneLow = 7;
// Kill numbers a client case is sent. Kill and drone differ, so a swap of the two shows.
constexpr std::uint32_t kKill = 3;
constexpr std::uint32_t kSecondKill = 4;
// The first kill a server announces is its count after one kill.
constexpr std::uint32_t kFirstKill = 1;
constexpr std::uint32_t kSecondKillNumber = 2;
// Two messages or two applied kills, and the distance from the end of the sent list to the second-to-last message.
constexpr std::size_t kTwoKills = 2;

// What the apply function was given, in its own variables (nevr-builder trap 23 (c)).
struct Applied {
  std::vector<std::uint32_t> drones;
  bool answer = true;
};
Applied g_applied;

bool Apply(std::uint32_t drone) noexcept {
  g_applied.drones.push_back(drone);
  return g_applied.answer;
}

std::string Body(std::uint32_t kill, std::uint32_t drone) { return dk::EncodeDroneKilled(kill, drone); }

nc::Bytes AsBytes(const std::string& text) {
  return nc::Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
}

std::string SentText(const nc::SentMessage& sent) {
  return std::string(reinterpret_cast<const char*>(sent.body.data()), sent.body.size());
}

// The value of `key` in a record, or "<absent>".
std::string Field(const nc::LoggedRecord& record, std::string_view key) {
  for (const auto& [k, v] : record.fields) {
    if (k == key) return v;
  }
  return "<absent>";
}

// The records whose event is `event`.
std::vector<nc::LoggedRecord> Records(const nc::FakeHost& host, std::string_view event) {
  std::vector<nc::LoggedRecord> out;
  for (const nc::LoggedRecord& r : host.logged) {
    if (r.event == event) out.push_back(r);
  }
  return out;
}

class DroneKilledMessagesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    g_applied = Applied{};
    client.authority = nc::PeerResult{nc::HostStatus::kOk, kServerPeer};
    server.authority = nc::PeerResult{nc::HostStatus::kNotOffered, 0};
    ASSERT_EQ(clientMessages.Install(), nc::HostStatus::kOk);
    ASSERT_EQ(serverMessages.Install(), nc::HostStatus::kOk);
  }

  // Delivers `body` to the client from `sender`.
  void ToClient(std::uint64_t sender, const std::string& body) {
    ASSERT_EQ(client.Deliver(sender, kAdrDroneKilledId, AsBytes(body)), nc::DeliverResult::kDelivered);
  }

  nc::FakeHost client;
  nc::FakeHost server;
  dk::Messages<nc::FakeHost> clientMessages{client, dk::Role::kClient, kAllPeers, &Apply};
  dk::Messages<nc::FakeHost> serverMessages{server, dk::Role::kServer, kAllPeers, &Apply};
};

}  // namespace

// ---- the listener's registration ---------------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, EachRoleListensForTheDroneKilledTypeOnce) {
  EXPECT_EQ(client.Deliver(kServerPeer, kAdrDroneKilledId, AsBytes(Body(kKill, kDrone))), nc::DeliverResult::kDelivered);
  EXPECT_EQ(server.Deliver(kOtherPeer, kAdrDroneKilledId, AsBytes(Body(kKill, kDrone))), nc::DeliverResult::kDelivered);
  EXPECT_EQ(clientMessages.Install(), nc::HostStatus::kDuplicateType);
}

// ---- the sender (a server) ---------------------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, AServerAnnouncesAKillOnceToEveryPeer) {
  EXPECT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), 1u);
  EXPECT_EQ(server.sent[0].peer, kAllPeers);
  EXPECT_EQ(server.sent[0].type, kAdrDroneKilledId);
  const nlohmann::json json = nlohmann::json::parse(SentText(server.sent[0]), nullptr, false);
  ASSERT_TRUE(json.is_object());
  EXPECT_EQ(json.at("kill").get<std::uint32_t>(), kFirstKill);
  EXPECT_EQ(json.at("drone").get<std::uint32_t>(), kDrone);
}

TEST_F(DroneKilledMessagesTest, EachKillTakesTheNextKillNumber) {
  ASSERT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kOk);
  ASSERT_EQ(serverMessages.Killed(kSecondDrone), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), kTwoKills);
  const dk::DroneKilledDecoded second = dk::DecodeDroneKilled(SentText(server.sent[1]));
  ASSERT_EQ(second.refusal, dk::Refusal::kNone);
  EXPECT_EQ(second.message.kill, kSecondKillNumber);
  EXPECT_EQ(second.message.drone, kSecondDrone);
  EXPECT_EQ(serverMessages.Kills(), kSecondKillNumber);
}

TEST_F(DroneKilledMessagesTest, ADroneIndexIsSentAsItsLowSixteenBits) {
  ASSERT_EQ(serverMessages.Killed(kDroneWide), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), 1u);
  const dk::DroneKilledDecoded got = dk::DecodeDroneKilled(SentText(server.sent[0]));
  ASSERT_EQ(got.refusal, dk::Refusal::kNone);
  EXPECT_EQ(got.message.drone, kDroneLow);
}

TEST_F(DroneKilledMessagesTest, TheKillNumberAfter65535IsZero) {
  for (std::uint32_t i = 0; i < kAdrValues; ++i) ASSERT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), static_cast<std::size_t>(kAdrValues));
  const dk::DroneKilledDecoded last = dk::DecodeDroneKilled(SentText(server.sent.back()));
  ASSERT_EQ(last.refusal, dk::Refusal::kNone);
  EXPECT_EQ(last.message.kill, 0u);  // kill number 65536 is 0 in 16 bits
  const dk::DroneKilledDecoded before = dk::DecodeDroneKilled(SentText(server.sent[server.sent.size() - kTwoKills]));
  EXPECT_EQ(before.message.kill, kAdrMaxValue);
}

TEST_F(DroneKilledMessagesTest, AnAnnouncedKillWritesOneInfoRecordWithItsFields) {
  ASSERT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kOk);
  const std::vector<nc::LoggedRecord> lines = Records(server, dk::kEventAnnounced);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(lines[0], "kind"), "drone_killed");
  EXPECT_EQ(Field(lines[0], "peer"), std::to_string(kAllPeers));
  EXPECT_EQ(Field(lines[0], "kill"), std::to_string(kFirstKill));
  EXPECT_EQ(Field(lines[0], "drone"), std::to_string(kDrone));
}

TEST_F(DroneKilledMessagesTest, ASendTheEdgeRefusesIsAWarningAndNoAnnouncement) {
  server.sendStatus = nc::HostStatus::kSendFailed;
  EXPECT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kSendFailed);
  EXPECT_TRUE(server.sent.empty());
  EXPECT_TRUE(Records(server, dk::kEventAnnounced).empty());
  const std::vector<nc::LoggedRecord> lines = Records(server, dk::kEventNotSent);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(lines[0], "reason"), "send_failed");
  EXPECT_EQ(Field(lines[0], "peer"), std::to_string(kAllPeers));
}

TEST_F(DroneKilledMessagesTest, AClientSendsNothing) {
  EXPECT_EQ(clientMessages.Killed(kDrone), nc::HostStatus::kNotOffered);
  EXPECT_TRUE(client.sent.empty());
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventNotSent);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(Field(lines[0], "reason"), "not_offered");
  EXPECT_EQ(clientMessages.Kills(), 0u);
}

// ---- the listener (a client) -------------------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, AKillFromTheAuthorityShutsTheDroneDownHere) {
  ToClient(kServerPeer, Body(kKill, kDrone));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  EXPECT_EQ(g_applied.drones[0], kDrone);
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventApplied);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kInfo);
  EXPECT_EQ(Field(lines[0], "kind"), "drone_killed");
  EXPECT_EQ(Field(lines[0], "peer"), std::to_string(kServerPeer));
  EXPECT_EQ(Field(lines[0], "kill"), std::to_string(kKill));
  EXPECT_EQ(Field(lines[0], "drone"), std::to_string(kDrone));
}

TEST_F(DroneKilledMessagesTest, ARepeatedKillNumberHasNoSecondEffect) {
  ToClient(kServerPeer, Body(kKill, kDrone));
  ToClient(kServerPeer, Body(kKill, kSecondDrone));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventDuplicate);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kDebug);
  EXPECT_EQ(Field(lines[0], "kill"), std::to_string(kKill));
  ToClient(kServerPeer, Body(kSecondKill, kSecondDrone));
  ASSERT_EQ(g_applied.drones.size(), kTwoKills);
  EXPECT_EQ(g_applied.drones[1], kSecondDrone);
}

TEST_F(DroneKilledMessagesTest, AKillFromAnotherPeerIsRefusedAsWrongSender) {
  ToClient(kOtherPeer, Body(kKill, kDrone));
  EXPECT_TRUE(g_applied.drones.empty());
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventRefused);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(lines[0], "reason"), "wrong_sender");
  EXPECT_EQ(Field(lines[0], "peer"), std::to_string(kOtherPeer));
}

TEST_F(DroneKilledMessagesTest, AKillWithNoAuthorityYetIsRefusedAsWrongSender) {
  client.authority = nc::PeerResult{nc::HostStatus::kNotReady, kServerPeer};
  ToClient(kServerPeer, Body(kKill, kDrone));
  EXPECT_TRUE(g_applied.drones.empty());
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventRefused);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(Field(lines[0], "reason"), "wrong_sender");
}

TEST_F(DroneKilledMessagesTest, AServerRefusesWhatItTakesAsNotForServer) {
  ASSERT_EQ(server.Deliver(kOtherPeer, kAdrDroneKilledId, AsBytes(Body(kKill, kDrone))), nc::DeliverResult::kDelivered);
  EXPECT_TRUE(g_applied.drones.empty());
  const std::vector<nc::LoggedRecord> lines = Records(server, dk::kEventRefused);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(Field(lines[0], "reason"), "not_for_server");
}

TEST_F(DroneKilledMessagesTest, AServerRefusesWithoutReadingTheBody) {
  ASSERT_EQ(server.Deliver(kOtherPeer, kAdrDroneKilledId, AsBytes("not json")), nc::DeliverResult::kDelivered);
  const std::vector<nc::LoggedRecord> lines = Records(server, dk::kEventRefused);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(Field(lines[0], "reason"), "not_for_server");
}

TEST_F(DroneKilledMessagesTest, EachBrokenBodyIsRefusedWithItsToken) {
  struct Case {
    std::string body;
    const char* token;
  };
  const std::vector<Case> cases = {
      {"", "empty"},
      {std::string(kAdrBodyBytes + 1, ' '), "oversize"},
      {"[1,2]", "bad_body"},
      {R"({"kill":1,"drone":2,"x":3})", "unknown_field"},
      {R"({"kill":1})", "missing_field"},
      {R"({"kill":"1","drone":2})", "wrong_type"},
      {R"({"kill":1,"drone":65536})", "out_of_range"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.token);
    client.logged.clear();
    ToClient(kServerPeer, c.body);
    const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventRefused);
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(Field(lines[0], "reason"), c.token);
    EXPECT_EQ(Field(lines[0], "bytes"), std::to_string(c.body.size()));
  }
  EXPECT_TRUE(g_applied.drones.empty());
}

TEST_F(DroneKilledMessagesTest, AKillTheObserversCannotApplyIsAWarningAndStillTaken) {
  g_applied.answer = false;
  ToClient(kServerPeer, Body(kKill, kDrone));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  EXPECT_TRUE(Records(client, dk::kEventApplied).empty());
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventNotApplied);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(Field(lines[0], "reason"), "drone_observers_not_installed");
  // The kill number was taken: its repeat is a duplicate, as Cat's ring marked an id before it acted on it.
  ToClient(kServerPeer, Body(kKill, kDrone));
  EXPECT_EQ(g_applied.drones.size(), 1u);
}

TEST(DroneKilledMessages, NoApplyFunctionLeavesTheDroneShown) {
  nc::FakeHost host;
  host.authority = nc::PeerResult{nc::HostStatus::kOk, kServerPeer};
  dk::Messages<nc::FakeHost> messages(host, dk::Role::kClient, kAllPeers, nullptr);
  ASSERT_EQ(messages.Install(), nc::HostStatus::kOk);
  const std::string body = Body(kKill, kDrone);
  ASSERT_EQ(host.Deliver(kServerPeer, kAdrDroneKilledId, AsBytes(body)), nc::DeliverResult::kDelivered);
  const std::vector<nc::LoggedRecord> lines = Records(host, dk::kEventNotApplied);
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(Field(lines[0], "reason"), "drone_observers_not_installed");
}

TEST_F(DroneKilledMessagesTest, TheRefusalLinesAreBoundedAndTheNextOneCountsTheRest) {
  for (std::size_t i = 0; i <= kAdrRefusalLines; ++i) ToClient(kOtherPeer, Body(kKill, kDrone));
  EXPECT_EQ(Records(client, dk::kEventRefused).size(), kAdrRefusalLines);
  client.nowMs += kAdrRefusalWindowMs;
  ToClient(kOtherPeer, Body(kKill, kDrone));
  const std::vector<nc::LoggedRecord> lines = Records(client, dk::kEventRefused);
  ASSERT_EQ(lines.size(), kAdrRefusalLines + 1);
  EXPECT_EQ(Field(lines.back(), "suppressed"), "1");
}

// ---- the round trip ----------------------------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, AServersAnnouncementIsAppliedOnAClient) {
  ASSERT_EQ(serverMessages.Killed(kDroneWide), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), 1u);
  ToClient(kServerPeer, SentText(server.sent[0]));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  EXPECT_EQ(g_applied.drones[0], kDroneLow);
}

// ---- a change of server ------------------------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, ANewServersFirstKillIsAppliedEvenWhenTheLastServerUsedItsNumber) {
  ToClient(kServerPeer, Body(kKill, kDrone));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  client.authority = nc::PeerResult{nc::HostStatus::kOk, kNextServerPeer};
  ToClient(kNextServerPeer, Body(kKill, kSecondDrone));
  ASSERT_EQ(g_applied.drones.size(), kTwoKills);
  EXPECT_EQ(g_applied.drones[1], kSecondDrone);
  EXPECT_TRUE(Records(client, dk::kEventDuplicate).empty());
}

TEST_F(DroneKilledMessagesTest, AFrameWithNoServerForgetsTheKillNumbers) {
  ToClient(kServerPeer, Body(kKill, kDrone));
  ASSERT_EQ(g_applied.drones.size(), 1u);
  // The client left the session: no authority this frame. The stale peer in the answer is not read (the status says none).
  client.authority = nc::PeerResult{nc::HostStatus::kNotReady, kServerPeer};
  clientMessages.Tick();
  client.authority = nc::PeerResult{nc::HostStatus::kOk, kServerPeer};
  clientMessages.Tick();  // the same peer id again: a restarted server, counting from 1
  ToClient(kServerPeer, Body(kKill, kSecondDrone));
  ASSERT_EQ(g_applied.drones.size(), kTwoKills);
  EXPECT_EQ(g_applied.drones[1], kSecondDrone);
}

TEST_F(DroneKilledMessagesTest, FramesWithTheSameServerKeepTheKillNumbers) {
  ToClient(kServerPeer, Body(kKill, kDrone));
  clientMessages.Tick();
  clientMessages.Tick();
  ToClient(kServerPeer, Body(kKill, kSecondDrone));
  EXPECT_EQ(g_applied.drones.size(), 1u);
  EXPECT_EQ(Records(client, dk::kEventDuplicate).size(), 1u);
}

// ---- the records carry the body's size ---------------------------------------------------------------------------------------

TEST_F(DroneKilledMessagesTest, EachRecordCarriesTheBodysSize) {
  ASSERT_EQ(serverMessages.Killed(kDrone), nc::HostStatus::kOk);
  ASSERT_EQ(server.sent.size(), 1u);
  const std::vector<nc::LoggedRecord> announced = Records(server, dk::kEventAnnounced);
  ASSERT_EQ(announced.size(), 1u);
  EXPECT_EQ(Field(announced[0], "bytes"), std::to_string(server.sent[0].body.size()));
  const std::string body = Body(kKill, kDroneLow);
  ToClient(kServerPeer, body);
  ToClient(kServerPeer, body);
  const std::vector<nc::LoggedRecord> applied = Records(client, dk::kEventApplied);
  const std::vector<nc::LoggedRecord> duplicate = Records(client, dk::kEventDuplicate);
  ASSERT_EQ(applied.size(), 1u);
  ASSERT_EQ(duplicate.size(), 1u);
  EXPECT_EQ(Field(applied[0], "bytes"), std::to_string(body.size()));
  EXPECT_EQ(Field(duplicate[0], "bytes"), std::to_string(body.size()));
}

// ---- the server's kill queue -------------------------------------------------------------------------------------------------

TEST(DroneKilledQueue, TheBoundIsOneKillNumberRange) { EXPECT_EQ(dk::kMaxPendingKills, kAdrPendingKills); }

TEST(DroneKilledQueue, AKillPastTheBoundIsDroppedAndCounted) {
  dk::KillQueue queue;
  for (std::size_t i = 0; i < kAdrPendingKills; ++i) ASSERT_TRUE(queue.Push(kDrone));
  EXPECT_FALSE(queue.Push(kSecondDrone));
  EXPECT_FALSE(queue.Push(kSecondDrone));
  const std::vector<std::uint32_t> kills = queue.Take();
  EXPECT_EQ(kills.size(), kAdrPendingKills);
  EXPECT_EQ(kills.back(), kDrone);
  EXPECT_EQ(queue.TakeDropped(), static_cast<std::uint64_t>(kTwoKills));
  EXPECT_EQ(queue.TakeDropped(), 0u);
  EXPECT_TRUE(queue.Push(kSecondDrone));  // taken: there is room again
  const std::vector<std::uint32_t> again = queue.Take();
  ASSERT_EQ(again.size(), 1u);
  EXPECT_EQ(again[0], kSecondDrone);
}

TEST(DroneKilledQueue, KillsComeOutInTheOrderTheyWentIn) {
  dk::KillQueue queue;
  ASSERT_TRUE(queue.Push(kDrone));
  ASSERT_TRUE(queue.Push(kSecondDrone));
  const std::vector<std::uint32_t> kills = queue.Take();
  ASSERT_EQ(kills.size(), kTwoKills);
  EXPECT_EQ(kills[0], kDrone);
  EXPECT_EQ(kills[1], kSecondDrone);
  EXPECT_TRUE(queue.Take().empty());
}

TEST(DroneKilledQueue, ClearEmptiesTheQueueAndTheCount) {
  dk::KillQueue queue;
  for (std::size_t i = 0; i <= kAdrPendingKills; ++i) queue.Push(kDrone);
  queue.Clear();
  EXPECT_TRUE(queue.Take().empty());
  EXPECT_EQ(queue.TakeDropped(), 0u);
}
