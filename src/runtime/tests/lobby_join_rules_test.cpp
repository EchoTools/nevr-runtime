// Tests of the lobby join rules (src/runtime/server/lobby_join_rules.h): what CNSLobby::JoinRequestCBHost and
// CNSLobby::StartSessionCBHost decide, one case per branch read in the disassembly (echovr.exe sha256
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, read in ReVault). The two behaviours recorded from the game
// are the ones issue #2965 and the ReVault comments on 0x14060A920 give: a join dispatched before the session start is refused
// with reason 5 and its peer disconnected (EarlyJoin* below), and eight joins dispatched after it take slots 0 to 7 in dispatch
// order (EightJoinsTake*, the run recorded in issue #2965). The rest are decisions read from the listing; the rules are unproven against the
// original (no x86-64 checker exists), so each case says which instructions its expectation comes from.

#include <gtest/gtest.h>

#include <cstdint>
#include <utility>

#include "runtime/server/lobby_join_rules.h"
#include "runtime/server/lobby_join_targets.h"

namespace nevr_lobby_join {
namespace {

constexpr std::uint8_t kFillSessionA = 0xA1;
constexpr std::uint8_t kFillSessionB = 0xB2;
constexpr std::uint8_t kFillSessionC = 0xC3;
constexpr std::uint8_t kFillUnset = 0xEE;
constexpr std::uint8_t kFillLobby = 0x7A;
constexpr std::uint64_t kPeerA = 0x500;
constexpr std::uint64_t kPeerB = 0x501;
constexpr std::uint64_t kPeerC = 0x502;
constexpr std::uint64_t kPlayerPlatform = 2;       // a platform nibble with a symbol
constexpr std::uint64_t kOtherPlayerPlatform = 3;  // another platform nibble with a symbol
constexpr std::uint64_t kInvalidPlatformFive = 5;  // no symbol in the table at 0x14014FADC
constexpr std::uint64_t kInvalidPlatformZero = 0;  // no symbol either
constexpr std::uint64_t kSpecialPlatformA = 0x12;  // bit 4 set
constexpr std::uint64_t kSpecialPlatformB = 0x13;  // bit 4 set, other nibble
constexpr std::uint64_t kAccountA = 0x1111;
constexpr std::uint64_t kAccountB = 0x2222;
constexpr std::uint64_t kAccountC = 0x3333;
constexpr std::size_t kLimit = 8;
constexpr std::size_t kTwo = 2;
constexpr std::size_t kThree = 3;
constexpr std::size_t kNine = 9;
constexpr std::uint16_t kTeamZero = 0;
constexpr std::uint16_t kTeamOne = 1;
constexpr std::uint64_t kTwoTeams = 2;
constexpr std::uint64_t kOnePerTeam = 1;
constexpr float kNotTheDefaultTimeout = 5.0F;
constexpr std::uint8_t kStartFlagByte = 1;  // the message byte at +0x29
constexpr std::uint64_t kGameLocalPeer = 0xFFFFFFFFFFFFFFFCULL;  // the u64 at 0x142025F20
constexpr std::uint64_t kGameFreePeer = 0xFFFFFFFFFFFFFFFFULL;   // the u64 at 0x142025F38
constexpr std::uint64_t kGameNoOwnerSlot = 0xFFFFFFFFFFFFFFFFULL;  // stored at lobby+0x1F0 by 0x140616C40
constexpr float kGameSlotTimeoutSeconds = 60.0F;                // 60,000,000 (0x1416CA3B8) times 1e-6f (0x1416CCEEC)
constexpr std::uint16_t kGameTeamUnset = 0xFFFF;                // the record team word the constructor stores (0x1406006F2)
constexpr std::size_t kPayloadTail = 4;  // the reason byte and its three zero bytes

Guid FilledGuid(std::uint8_t fill) {
  Guid guid{};
  guid.fill(fill);
  return guid;
}

JoinEntrant Entrant(std::uint64_t platform, std::uint64_t account, std::uint8_t sessionFill, std::uint16_t team = kTeamZero) {
  JoinEntrant entrant;
  entrant.id.platform = platform;
  entrant.id.account = account;
  entrant.playerSession = FilledGuid(sessionFill);
  entrant.team = team;
  return entrant;
}

JoinRequest RequestFrom(std::uint64_t peer, std::vector<JoinEntrant> entrants) {
  JoinRequest request;
  request.peer = peer;
  request.entrants = std::move(entrants);
  return request;
}

// A dedicated server's lobby after its session start: the fleet limb (bit 0 clear, a service), every peer a candidate.
Lobby StartedLobby(std::size_t limit) {
  Lobby lobby;
  lobby.hasServerService = true;
  lobby.unsetGuid = FilledGuid(kFillUnset);
  lobby.sessionId = FilledGuid(kFillLobby);
  StartSession start;
  start.playerLimit = static_cast<std::uint8_t>(limit);
  start.sessionId = FilledGuid(kFillLobby);
  ApplyStartSession(lobby, start);
  lobby.pendingConnections = {kPeerA, kPeerB, kPeerC};
  return lobby;
}

// A lobby no session start has reached: both tables are empty (lobby+0xD0 and lobby+0x368 are 0).
Lobby UnstartedLobby() {
  Lobby lobby;
  lobby.hasServerService = true;
  lobby.unsetGuid = FilledGuid(kFillUnset);
  lobby.pendingConnections = {kPeerA, kPeerB, kPeerC};
  return lobby;
}

std::vector<EventKind> Kinds(const std::vector<Event>& events) {
  std::vector<EventKind> kinds;
  for (const Event& event : events) kinds.push_back(event.kind);
  return kinds;
}

std::vector<EventKind> Kinds(const Outcome& outcome) { return Kinds(outcome.events); }

// ---- The recorded behaviour: a join before the start is refused full -------------------------------------------------------

// 0x14060AD76-0x14060AE3F with an empty table: the scan finds no slot, the granted count (0) differs from the request's, R15D is 0,
// so the reason is 5, the entries are refused to the service (bit 0 clear, service present), the reject is sent and the peer
// disconnected. The pending record was erased by the sender gate (0x14060A96F) and stays erased.
TEST(LobbyJoinRules, EarlyJoinBeforeTheStartIsRefusedFullAndDisconnected) {
  Lobby lobby = UnstartedLobby();
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kRejected);
  EXPECT_EQ(outcome.reason, kRejectFull);
  ASSERT_EQ(outcome.events.size(), kThree + 1);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogRejected, EventKind::kRefuseToService, EventKind::kSendJoinRejected, EventKind::kDisconnect}));
  EXPECT_EQ(outcome.events[kThree - 1].peer, kPeerA);
  EXPECT_EQ(outcome.events[kThree - 1].reason, kRejectFull);
  EXPECT_EQ(outcome.events[kThree].peer, kPeerA);
  EXPECT_TRUE(lobby.slots.empty());
  EXPECT_EQ(lobby.pendingConnections.count(kPeerA), 0U);
}

// The same request after StartSessionCBHost has built the table: slot 0 is taken (state 1, the peer, the entry's session), the
// record takes the entry's id and team, and the accept goes to the service (0x14060AE44-0x14060AFBF).
TEST(LobbyJoinRules, TheSameJoinAfterTheStartIsGrantedTheLowestSlot) {
  Lobby lobby = StartedLobby(kLimit);
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, kTeamOne)}));
  ASSERT_EQ(outcome.verdict, Verdict::kAccepted);
  EXPECT_EQ(outcome.grantedSlots, (std::vector<std::size_t>{0}));
  EXPECT_EQ(lobby.slots[0].peer, kPeerA);
  EXPECT_EQ(lobby.slots[0].state, JoinState::kJoinPending);
  EXPECT_EQ(lobby.slots[0].playerSession, FilledGuid(kFillSessionA));
  EXPECT_EQ(lobby.records[0].id.account, kAccountA);
  EXPECT_EQ(lobby.records[0].team, kTeamOne);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogAccepting, EventKind::kAcceptViaService}));
}

// 0x14060AD16-0x14060AD70: the lowest free index is taken each time, so eight joins dispatched in order take slots 0 to 7.
TEST(LobbyJoinRules, EightJoinsTakeSlotsZeroToSevenInDispatchOrder) {
  Lobby lobby = StartedLobby(kLimit);
  for (std::size_t joiner = 0; joiner < kLimit; ++joiner) {
    const std::uint64_t peer = kPeerA + joiner;
    lobby.pendingConnections.insert(peer);
    const Outcome outcome = DecideJoin(lobby, RequestFrom(peer, {Entrant(kPlayerPlatform, kAccountA + joiner, kFillSessionA)}));
    ASSERT_EQ(outcome.verdict, Verdict::kAccepted);
    EXPECT_EQ(outcome.grantedSlots, (std::vector<std::size_t>{joiner}));
    EXPECT_EQ(lobby.slots[joiner].peer, peer);
  }
  lobby.pendingConnections.insert(kPeerA + kLimit);
  const Outcome ninth = DecideJoin(lobby, RequestFrom(kPeerA + kLimit, {Entrant(kPlayerPlatform, kAccountA + kLimit, kFillSessionA)}));
  EXPECT_EQ(ninth.verdict, Verdict::kRejected);
  EXPECT_EQ(ninth.reason, kRejectFull);
  EXPECT_EQ(lobby.slots.size(), kLimit);
}

// ---- The branches of JoinRequestCBHost ---------------------------------------------------------------------------------------

// 0x14060A97C-0x14060AA35: a sender that is not a pending connection gets reason 2 after the service is told, then disconnect.
TEST(LobbyJoinRules, NonCandidateSenderIsRefusedReasonTwo) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.pendingConnections.clear();
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kRejected);
  EXPECT_EQ(outcome.reason, kRejectNonCandidate);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogNonCandidate, EventKind::kRefuseToService, EventKind::kSendJoinRejected, EventKind::kDisconnect}));
  EXPECT_EQ(lobby.slots[0].peer, kPeerNone);
}

// 0x14060A940-0x14060A95D: a request from the local peer skips the gate and needs no pending connection.
TEST(LobbyJoinRules, LocalPeerSkipsTheSenderGate) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.pendingConnections.clear();
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerLocal, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kAccepted);
}

// 0x14060AA3A-0x14060AA67: no entries is reason 1, and the service is not told.
TEST(LobbyJoinRules, NoEntriesIsRefusedReasonOneWithoutTellingTheService) {
  Lobby lobby = StartedLobby(kLimit);
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {}));
  EXPECT_EQ(outcome.reason, kRejectNoEntrants);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogNoEntrants, EventKind::kSendJoinRejected, EventKind::kDisconnect}));
}

// 0x14060AB5E-0x14060AB6B: the lock gate needs hostingFlags bit 3 AND lobby+0x1EC != 0; it forces R15D to 1 and the reason to 4.
TEST(LobbyJoinRules, LockedLobbyIsRefusedReasonFourEvenWithFreeSlots) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.hostingFlags = kHostingLockGate;
  lobby.entrantsLocked = 1;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.reason, kRejectLocked);
  EXPECT_EQ(lobby.slots[0].peer, kPeerNone);
}

TEST(LobbyJoinRules, TheLockGateNeedsBothTheFlagAndTheLockWord) {
  Lobby flagOnly = StartedLobby(kLimit);
  flagOnly.hostingFlags = kHostingLockGate;
  EXPECT_EQ(DecideJoin(flagOnly, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).verdict, Verdict::kAccepted);
  Lobby lockOnly = StartedLobby(kLimit);
  lockOnly.entrantsLocked = 1;
  EXPECT_EQ(DecideJoin(lockOnly, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).verdict, Verdict::kAccepted);
}

// 0x14060AD76-0x14060ADF9: fewer free slots than entries refuses the whole request, reason 5, and writes nothing.
TEST(LobbyJoinRules, PartialGrantIsAllOrNothing) {
  Lobby lobby = StartedLobby(kLimit);
  for (std::size_t index = 0; index + 1 < kLimit; ++index) lobby.slots[index].peer = kPeerB;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA), Entrant(kPlayerPlatform, kAccountB, kFillSessionB)}));
  EXPECT_EQ(outcome.reason, kRejectFull);
  EXPECT_EQ(lobby.slots[kLimit - 1].peer, kPeerNone);
  EXPECT_TRUE(outcome.grantedSlots.empty());
}

// 0x14060AA6C-0x14060AB15 and 0x140610ABF-0x140610B19: a returning player's record matches, the old slot is removed with reason 3
// and reset to free, and the lowest free slot is then that slot.
TEST(LobbyJoinRules, DuplicateEntrantIsRemovedFirstAndItsSlotIsReused) {
  Lobby lobby = StartedLobby(kLimit);
  ASSERT_EQ(DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).verdict, Verdict::kAccepted);
  ASSERT_EQ(DecideJoin(lobby, RequestFrom(kPeerB, {Entrant(kPlayerPlatform, kAccountB, kFillSessionB)})).verdict, Verdict::kAccepted);
  lobby.slots[1].timeoutSeconds = kNotTheDefaultTimeout;
  lobby.pendingConnections.insert(kPeerC);
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerC, {Entrant(kPlayerPlatform, kAccountB, kFillSessionC)}));
  ASSERT_EQ(outcome.verdict, Verdict::kAccepted);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogDuplicate, EventKind::kRemoveEntrant, EventKind::kLogAccepting, EventKind::kAcceptViaService}));
  EXPECT_EQ(outcome.events[1].slot, 1U);
  EXPECT_EQ(outcome.events[1].reason, kRejectRemovedAsDuplicate);
  EXPECT_EQ(outcome.grantedSlots, (std::vector<std::size_t>{1}));
  EXPECT_EQ(lobby.slots[1].peer, kPeerC);
  EXPECT_EQ(lobby.slots[0].peer, kPeerA);
}

// The comparison is by platform symbol and account (0x14015D7BE-0x14015D7FB, 0x14014FA00): two nibbles without a symbol compare
// equal, a different symbol does not, and bit 4 selects one symbol whatever the nibble.
TEST(LobbyJoinRules, PlayerIdentityIsThePlatformSymbolAndTheAccount) {
  EXPECT_TRUE(SamePlayer({kPlayerPlatform, kAccountA}, {kPlayerPlatform, kAccountA}));
  EXPECT_FALSE(SamePlayer({kPlayerPlatform, kAccountA}, {kOtherPlayerPlatform, kAccountA}));
  EXPECT_FALSE(SamePlayer({kPlayerPlatform, kAccountA}, {kPlayerPlatform, kAccountB}));
  EXPECT_TRUE(SamePlayer({kInvalidPlatformFive, kAccountA}, {kInvalidPlatformZero, kAccountA}));
  EXPECT_TRUE(SamePlayer({kSpecialPlatformA, kAccountA}, {kSpecialPlatformB, kAccountA}));
  EXPECT_FALSE(SamePlayer({kSpecialPlatformA, kAccountA}, {kPlayerPlatform, kAccountA}));
}

// 0x14060ACBF-0x14060ACD2: a team already at players_per_team ends the call with no reply: no reject, no disconnect. The record
// is counted by its team word whatever its slot's state, so a free slot's record still counts.
TEST(LobbyJoinRules, TeamLimitEndsTheCallWithNoReply) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.numTeams = kTwoTeams;
  lobby.playersPerTeam = kOnePerTeam;
  lobby.records[0].team = kTeamZero;  // slot 0 is still free
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, kTeamZero)}));
  EXPECT_EQ(outcome.verdict, Verdict::kDropped);
  EXPECT_TRUE(outcome.events.empty());
  EXPECT_EQ(lobby.pendingConnections.count(kPeerA), 0U);
  EXPECT_EQ(lobby.slots[0].peer, kPeerNone);
}

// 0x14060ABB0-0x14060ABB4: the pre-check is skipped when hostingFlags bit 0 is set, and for an entry whose team is not below numteams.
TEST(LobbyJoinRules, TeamLimitIsSkippedForTheLocalAcceptAndForUnlistedTeams) {
  Lobby local = StartedLobby(kLimit);
  local.hostingFlags = kHostingLocalAccept;
  local.numTeams = kTwoTeams;
  local.playersPerTeam = kOnePerTeam;
  local.records[0].team = kTeamZero;
  EXPECT_EQ(DecideJoin(local, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, kTeamZero)})).verdict, Verdict::kAccepted);
  Lobby unlisted = StartedLobby(kLimit);
  unlisted.numTeams = kTwoTeams;
  unlisted.playersPerTeam = kOnePerTeam;
  unlisted.records[0].team = kTeamZero;
  EXPECT_EQ(DecideJoin(unlisted, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, kTeamUnset)})).verdict, Verdict::kAccepted);
}

// 0x14060ABF0-0x14060ACBA: the per-team counts have numteams entries. A record or an entry whose team word equals numteams is
// outside them and is neither counted nor checked (the boundary of the two `below numteams` tests).
TEST(LobbyJoinRules, ATeamWordEqualToNumTeamsIsOutsideTheCounts) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.numTeams = kTwoTeams;
  lobby.playersPerTeam = kOnePerTeam;
  lobby.records[0].team = static_cast<std::uint16_t>(kTwoTeams);
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, static_cast<std::uint16_t>(kTwoTeams))}));
  EXPECT_EQ(outcome.verdict, Verdict::kAccepted);
}

// 0x14060AC70-0x14060ACBA: an accepted entry counts toward its team for the entries after it in the same request, so two entries
// for a team with one place end the call, and with two places both are granted.
TEST(LobbyJoinRules, EntriesOfOneRequestCountAgainstTheirTeamLimit) {
  const std::vector<JoinEntrant> pair = {Entrant(kPlayerPlatform, kAccountA, kFillSessionA, kTeamZero), Entrant(kPlayerPlatform, kAccountB, kFillSessionB, kTeamZero)};
  Lobby tight = StartedLobby(kLimit);
  tight.numTeams = kTwoTeams;
  tight.playersPerTeam = kOnePerTeam;
  EXPECT_EQ(DecideJoin(tight, RequestFrom(kPeerA, pair)).verdict, Verdict::kDropped);
  Lobby roomy = StartedLobby(kLimit);
  roomy.numTeams = kTwoTeams;
  roomy.playersPerTeam = kTwo;
  EXPECT_EQ(DecideJoin(roomy, RequestFrom(kPeerA, pair)).verdict, Verdict::kAccepted);
}

// 0x14060AD16-0x14060AD70: a record index past the slot table is not a slot. A table of two slots with four records and both slots
// taken refuses full; it never reaches a slot the table does not have.
TEST(LobbyJoinRules, ARecordWithoutASlotIsNotGranted) {
  Lobby lobby = StartedLobby(kTwo);
  lobby.records.resize(kTwo + kTwo);
  for (Slot& slot : lobby.slots) slot.peer = kPeerB;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kRejected);
  EXPECT_EQ(outcome.reason, kRejectFull);
}

// 0x14060AE44-0x14060AE60: the granted slot takes the entry's player session, and a refused entry's session goes to the service.
TEST(LobbyJoinRules, TheServiceIsToldEachEntrysPlayerSession) {
  Lobby lobby = StartedLobby(kLimit);
  const Outcome joined = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA), Entrant(kPlayerPlatform, kAccountB, kFillSessionB)}));
  ASSERT_EQ(joined.verdict, Verdict::kAccepted);
  EXPECT_EQ(lobby.slots[0].playerSession, FilledGuid(kFillSessionA));
  EXPECT_EQ(lobby.slots[1].playerSession, FilledGuid(kFillSessionB));
  Lobby unstarted = UnstartedLobby();
  const Outcome refused = DecideJoin(unstarted, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA), Entrant(kPlayerPlatform, kAccountB, kFillSessionB)}));
  ASSERT_EQ(refused.events[1].kind, EventKind::kRefuseToService);
  EXPECT_EQ(refused.events[1].sessions, (std::vector<Guid>{FilledGuid(kFillSessionA)}));
  ASSERT_EQ(refused.events[kTwo].kind, EventKind::kRefuseToService);
  EXPECT_EQ(refused.events[kTwo].sessions, (std::vector<Guid>{FilledGuid(kFillSessionB)}));
}

// 0x14015D7BE-0x14015D7E4 and the table at 0x14014FADC: each of the nibbles 1, 2, 3, 4, 6 and 7 has a symbol of its own, every other
// nibble has none, the bits above the nibble and bit 4 aside are ignored, and a symbol never equals "no symbol".
TEST(LobbyJoinRules, EachPlatformNibbleWithASymbolDiffersFromOneWithout) {
  constexpr std::uint64_t kValidNibbles[] = {1, 2, 3, 4, 6, 7};
  constexpr std::uint64_t kInvalidNibbles[] = {0, 5, 8, 9, 10, 11, 12, 13, 14, 15};
  constexpr std::uint64_t kAboveTheNibble = 0x20;
  for (const std::uint64_t valid : kValidNibbles) {
    for (const std::uint64_t invalid : kInvalidNibbles) EXPECT_FALSE(SamePlayer({valid, kAccountA}, {invalid, kAccountA})) << valid << " " << invalid;
    for (const std::uint64_t other : kValidNibbles) EXPECT_EQ(SamePlayer({valid, kAccountA}, {other, kAccountA}), valid == other) << valid << " " << other;
    EXPECT_TRUE(SamePlayer({valid, kAccountA}, {valid | kAboveTheNibble, kAccountA})) << valid;
  }
  for (const std::uint64_t invalid : kInvalidNibbles) EXPECT_TRUE(SamePlayer({invalid, kAccountA}, {kInvalidPlatformZero, kAccountA})) << invalid;
}

// 0x140610ABF-0x140610B19: the slot a duplicate frees is reset in full (peer none, the unset GUID, state 0, timeout 60.0f), also when
// it is not the slot the new join takes. The duplicate sits at slot 3 and slots 0 to 2 are free, so the join takes slot 0.
TEST(LobbyJoinRules, ADuplicatesSlotIsResetInFullWhenAnotherSlotIsTaken) {
  Lobby lobby = StartedLobby(kLimit);
  constexpr std::size_t kDuplicateSlot = 3;
  lobby.slots[kDuplicateSlot].peer = kPeerB;
  lobby.slots[kDuplicateSlot].playerSession = FilledGuid(kFillSessionB);
  lobby.slots[kDuplicateSlot].state = JoinState::kAccepted;
  lobby.slots[kDuplicateSlot].timeoutSeconds = kNotTheDefaultTimeout;
  lobby.records[kDuplicateSlot].id.platform = kPlayerPlatform;
  lobby.records[kDuplicateSlot].id.account = kAccountB;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountB, kFillSessionC)}));
  ASSERT_EQ(outcome.verdict, Verdict::kAccepted);
  EXPECT_EQ(outcome.grantedSlots, (std::vector<std::size_t>{0}));
  EXPECT_EQ(lobby.slots[kDuplicateSlot].peer, kPeerNone);
  EXPECT_EQ(lobby.slots[kDuplicateSlot].playerSession, FilledGuid(kFillUnset));
  EXPECT_EQ(lobby.slots[kDuplicateSlot].state, JoinState::kNotJoined);
  EXPECT_EQ(lobby.slots[kDuplicateSlot].timeoutSeconds, kGameSlotTimeoutSeconds);
}

// 0x14060AAF6: the duplicate loop runs to the slot count. A record past the slot table that matches an entry is not removed.
TEST(LobbyJoinRules, TheDuplicateLoopStopsAtTheSlotCount) {
  Lobby lobby = StartedLobby(kTwo);
  lobby.records.resize(kTwo + kTwo);
  lobby.records[kTwo + 1].id.platform = kPlayerPlatform;
  lobby.records[kTwo + 1].id.account = kAccountB;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountB, kFillSessionC)}));
  EXPECT_EQ(outcome.verdict, Verdict::kAccepted);
  for (const Event& event : outcome.events) EXPECT_NE(event.kind, EventKind::kRemoveEntrant);
}

// 0x14060AD6D: the scan runs to the record count (lobby+0x368, [RBP+0x50]). A free slot past the record count is not granted.
TEST(LobbyJoinRules, TheSlotScanStopsAtTheRecordCount) {
  Lobby lobby = StartedLobby(kTwo);
  lobby.slots.resize(kTwo + kTwo, lobby.slots[0]);
  lobby.slots[0].peer = kPeerB;
  lobby.slots[1].peer = kPeerB;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kRejected);
  EXPECT_EQ(outcome.reason, kRejectFull);
}

// 0x14060AB5E-0x14060AB84: the lock gate is tested before the slot chooser, so a locked lobby with a chooser still answers reason 4.
TEST(LobbyJoinRules, TheLockGateComesBeforeTheSlotChooser) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.hostingFlags = kHostingLockGate;
  lobby.entrantsLocked = 1;
  lobby.hasSlotChooser = true;
  const Outcome outcome = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kRejected);
  EXPECT_EQ(outcome.reason, kRejectLocked);
}

// The values the rules take from the game, written here from the reads and not from the rules' own constants, so a change to one
// of them fails: 0x142025F20 and 0x142025F38 (the peer sentinels), 0x140616C40 (the owner slot -1), 0x1416CA3B8 times 0x1416CCEEC
// (60,000,000 times 1e-6f, 60.0f) and the record team word 0xFFFF (0x1406006F2).
TEST(LobbyJoinRules, TheValuesReadFromTheGameAreTheRulesValues) {
  EXPECT_EQ(kPeerLocal, kGameLocalPeer);
  EXPECT_EQ(kPeerNone, kGameFreePeer);
  EXPECT_EQ(kNoOwnerSlot, kGameNoOwnerSlot);
  EXPECT_EQ(kSlotTimeoutSeconds, kGameSlotTimeoutSeconds);
  EXPECT_EQ(kTeamUnset, kGameTeamUnset);
}

// 0x14060AFA1-0x14060AFDD: bit 0 set takes the local accept; bit 0 clear with no service grants the slot and sends no accept.
TEST(LobbyJoinRules, TheAcceptGoesToTheServiceOrTheLocalHandlerOrNowhere) {
  Lobby local = StartedLobby(kLimit);
  local.hostingFlags = kHostingLocalAccept;
  EXPECT_EQ(Kinds(DecideJoin(local, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}))), (std::vector<EventKind>{EventKind::kLogAccepting, EventKind::kAcceptLocal}));
  Lobby none = StartedLobby(kLimit);
  none.hasServerService = false;
  const Outcome outcome = DecideJoin(none, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(outcome.verdict, Verdict::kAccepted);
  EXPECT_EQ(Kinds(outcome), (std::vector<EventKind>{EventKind::kLogAccepting}));
}

// 0x14060AB80-0x14060AB99: a slot chooser decides the slots; the rules do not reproduce it.
TEST(LobbyJoinRules, ASlotChooserIsNotModelled) {
  Lobby lobby = StartedLobby(kLimit);
  lobby.hasSlotChooser = true;
  EXPECT_EQ(DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).verdict, Verdict::kUnmodeled);
}

// ---- StartSessionCBHost -------------------------------------------------------------------------------------------------------

// 0x140616B35-0x140616D87: N fresh free slots and N records, the session fields copied, the lock and the owner reset; the old
// tables are dropped with no RemoveEntrant.
TEST(LobbyStartSessionRules, BuildsFreshTablesAndResetsTheSessionFields) {
  Lobby lobby = StartedLobby(kThree);
  lobby.pendingConnections.insert(kPeerA);
  ASSERT_EQ(DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).verdict, Verdict::kAccepted);
  lobby.entrantsLocked = 1;
  lobby.ownerSlot = 0;
  lobby.ownerChanged = 1;
  StartSession start;
  start.playerLimit = static_cast<std::uint8_t>(kLimit);
  start.flag = kStartFlagByte;
  start.sessionId = FilledGuid(kFillSessionB);
  start.groupId = FilledGuid(kFillSessionC);
  const StartOutcome outcome = ApplyStartSession(lobby, start);
  ASSERT_EQ(lobby.slots.size(), kLimit);
  ASSERT_EQ(lobby.records.size(), kLimit);
  for (const Slot& slot : lobby.slots) {
    EXPECT_EQ(slot.peer, kPeerNone);
    EXPECT_EQ(slot.playerSession, FilledGuid(kFillUnset));
    EXPECT_EQ(slot.state, JoinState::kNotJoined);
    EXPECT_EQ(slot.timeoutSeconds, kSlotTimeoutSeconds);
  }
  EXPECT_EQ(lobby.sessionId, FilledGuid(kFillSessionB));
  EXPECT_EQ(lobby.groupId, FilledGuid(kFillSessionC));
  EXPECT_EQ(lobby.entrantsLocked, 0U);
  EXPECT_EQ(lobby.ownerSlot, kNoOwnerSlot);
  EXPECT_EQ(lobby.ownerChanged, 0U);
  EXPECT_EQ(lobby.startSessionFlag, kStartFlagByte);
  for (const Event& event : outcome.events) EXPECT_NE(event.kind, EventKind::kRemoveEntrant);
  EXPECT_EQ(Kinds(outcome.events), (std::vector<EventKind>{EventKind::kAcceptLocal, EventKind::kLogStartSession, EventKind::kSessionStarting}));
}

// A player limit of 0 leaves no tables: the next join is refused full (the early-join case seen from the start side).
TEST(LobbyStartSessionRules, AZeroPlayerLimitLeavesNoTablesSoAJoinIsRefusedFull) {
  Lobby lobby = StartedLobby(kLimit);
  StartSession start;
  ApplyStartSession(lobby, start);
  EXPECT_TRUE(lobby.slots.empty());
  EXPECT_TRUE(lobby.records.empty());
  lobby.pendingConnections.insert(kPeerA);
  EXPECT_EQ(DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)})).reason, kRejectFull);
}

// 0x140616E90-0x140616ED2: an entry whose platform nibble is 6 takes the next slot: the local peer, its session, state 2; the
// record takes its id and team. A join then takes the first slot that is still free.
TEST(LobbyStartSessionRules, BotRowsTakeTheLeadingSlotsAsTheLocalPeerInStateTwo) {
  Lobby lobby = UnstartedLobby();
  StartSession start;
  start.playerLimit = static_cast<std::uint8_t>(kLimit);
  StartEntrant bot;
  bot.id.platform = kBotPlatformNibble;
  bot.id.account = kAccountC;
  bot.playerSession = FilledGuid(kFillSessionC);
  bot.team = kTeamOne;
  StartEntrant person;
  person.id.platform = kPlayerPlatform;
  start.entrants = {bot, person, bot};
  const StartOutcome outcome = ApplyStartSession(lobby, start);
  EXPECT_EQ(outcome.bots, kTwo);
  EXPECT_FALSE(outcome.botsOverrunTables);
  for (std::size_t index = 0; index < kTwo; ++index) {
    EXPECT_EQ(lobby.slots[index].peer, kPeerLocal);
    EXPECT_EQ(lobby.slots[index].state, JoinState::kAddPending);
    EXPECT_EQ(lobby.slots[index].playerSession, FilledGuid(kFillSessionC));
    EXPECT_EQ(lobby.records[index].id.account, kAccountC);
    EXPECT_EQ(lobby.records[index].team, kTeamOne);
    EXPECT_EQ(lobby.records[index].flags, 1U);
  }
  EXPECT_EQ(lobby.slots[kTwo].peer, kPeerNone);
  ASSERT_EQ(outcome.events.front().kind, EventKind::kAcceptLocal);
  EXPECT_EQ(outcome.events.front().sessions, (std::vector<Guid>{FilledGuid(kFillSessionC), FilledGuid(kFillSessionC)}));
  lobby.pendingConnections.insert(kPeerA);
  const Outcome join = DecideJoin(lobby, RequestFrom(kPeerA, {Entrant(kPlayerPlatform, kAccountA, kFillSessionA)}));
  EXPECT_EQ(join.grantedSlots, (std::vector<std::size_t>{kTwo}));
}

// 0x140616E9E-0x140617064: the bot loop has no bound against the player limit; more bots than slots overrun both tables in the game.
TEST(LobbyStartSessionRules, MoreBotsThanSlotsIsReportedAsAnOverrun) {
  Lobby lobby = UnstartedLobby();
  StartSession start;
  start.playerLimit = static_cast<std::uint8_t>(kTwo);
  StartEntrant bot;
  bot.id.platform = kBotPlatformNibble;
  start.entrants = {bot, bot, bot};
  const StartOutcome outcome = ApplyStartSession(lobby, start);
  EXPECT_EQ(outcome.bots, kThree);
  EXPECT_TRUE(outcome.botsOverrunTables);
  EXPECT_EQ(lobby.slots.size(), kTwo);
}

// 0x140616DBF-0x140616DCB: settings that do not decode end the session after the tables are built and no bot is seeded.
TEST(LobbyStartSessionRules, UndecodableSettingsEndTheSessionAfterTheTablesAreBuilt) {
  Lobby lobby = UnstartedLobby();
  StartSession start;
  start.playerLimit = static_cast<std::uint8_t>(kLimit);
  start.settingsDecoded = false;
  StartEntrant bot;
  bot.id.platform = kBotPlatformNibble;
  start.entrants = {bot};
  const StartOutcome outcome = ApplyStartSession(lobby, start);
  EXPECT_TRUE(outcome.endedSession);
  ASSERT_EQ(outcome.events.size(), 1U);
  EXPECT_EQ(outcome.events[0].kind, EventKind::kEndSession);
  EXPECT_EQ(lobby.slots.size(), kLimit);
  EXPECT_EQ(lobby.slots[0].peer, kPeerNone);
}

// ---- The pins ----------------------------------------------------------------------------------------------------------------

// The pins tie the rules' structure to the game: the reject payload is the session id, the reason byte and three zero bytes; the
// two functions start where the registrations load them and their prologues are the bytes read from echovr.exe.
TEST(LobbyJoinTargets, PinsAgreeWithTheRules) {
  EXPECT_EQ(reject_payload::kSize, kGuidBytes + kPayloadTail);
  EXPECT_EQ(reject_payload::kReason, kGuidBytes);
  EXPECT_EQ(slot::kPlayerSessionId + kGuidBytes, slot::kJoinState);
  EXPECT_EQ(join_request::kEntryPlayerSessionId, join_request::kEntryPlayerId + kGuidBytes);
  EXPECT_EQ(start_session::kEntryPlayerId, start_session::kEntryPlayerSessionId + kGuidBytes);
  EXPECT_NE(kJoinRequestCBHost.va, kStartSessionCBHost.va);
  EXPECT_NE(kJoinRequestCBHost.prologue, kStartSessionCBHost.prologue);
}

}  // namespace
}  // namespace nevr_lobby_join
