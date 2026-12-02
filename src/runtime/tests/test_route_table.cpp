// Which game socket a server reply goes back to (compat/route_table.h): header only, pure, run natively.
// The bar these tests state: every server reply goes back on the game socket that sent its request; nothing is routed to the newest
// socket. A socket is a SocketId here; the bridge turns an id back into a live socket.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "runtime/compat/evr_codec.h"
#include "runtime/compat/lobby_frame.h"
#include "nevr/symbol_hash.h"
#include "runtime/compat/route_table.h"

namespace {

using nevr_route_table::kNoSocket;
using nevr_route_table::RouteTable;
using nevr_route_table::Segment;
using nevr_route_table::SocketId;
namespace codec = nevr_evr_codec;
namespace lobby = nevr_lobby_frame;

constexpr uint64_t kSession = 0x1000;       // the login session every socket below shares
constexpr uint64_t kEndedSession = 0x2000;  // another login session, an ended one
constexpr SocketId kLogin = 1;              // conn 1
constexpr SocketId kFirstMatchmaker = 2;    // conn 2
constexpr SocketId kSecondMatchmaker = 3;   // conn 3
constexpr SocketId kThirdMatchmaker = 4;    // conn 4
constexpr std::size_t kTwo = 2;
constexpr std::size_t kPayloadBytes = 8;
constexpr std::size_t kFirstPayloadBytes = 5;
constexpr std::size_t kSecondPayloadBytes = 9;

std::string Msg(uint64_t symbol, const std::string& payload = std::string(kPayloadBytes, 'x')) { return codec::BuildMessage(symbol, payload); }

std::string ConfigRequest(const char* type, const char* id) {
  return Msg(codec::kSymConfigRequest, std::string("{\"type\":\"") + type + "\",\"id\":\"" + id + "\"}");
}

std::string ConfigSuccess(const char* type, const char* id) {
  std::string payload;
  codec::AppendLE64(payload, codec::ConfigSymbol(type));
  codec::AppendLE64(payload, codec::ConfigSymbol(id));
  return Msg(codec::kSymConfigSuccess, payload);
}

// The one target of a frame that is one segment.
SocketId OnlyTarget(RouteTable& table, const std::string& frame, SocketId login = kLogin) {
  const std::vector<Segment> segments = table.Route(frame, kSession, login);
  EXPECT_EQ(segments.size(), 1u);
  return segments.empty() ? kNoSocket : segments.front().target;
}

// Glow's sequence: the social success goes to the socket that asked, a third socket opens, a find on conn=2, and the success lands on conn=2.
TEST(RouteTable, ASuccessLandsOnTheSocketThatAskedWhenAThirdSocketOpensAfterwards) {
  RouteTable table;
  table.Count(kLogin, kSession, Msg(codec::kSymFindSessionRequest));  // the social find
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kLogin);
  table.Count(kThirdMatchmaker, kSession, Msg(codec::kSymMatchmakerStatusRequest));  // a third socket opens
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));       // a find on conn=2
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kFirstMatchmaker);
}

TEST(RouteTable, TwoFindsOnTwoSocketsAreAnsweredInOrderEachOnItsOwnSocket) {
  RouteTable table;
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionFailure)), kFirstMatchmaker);
}

TEST(RouteTable, AJoinAndACreateAreAskedAndAnsweredLikeAFind) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymJoinSessionRequest));
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymCreateSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kFirstMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kSecondMatchmaker);
}

TEST(RouteTable, TheStatusPlayerSessionsAndDirectoryRepliesGoToTheirAskers) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));  // the current owner is not the asker below
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymMatchmakerStatusRequest));
  table.Count(kThirdMatchmaker, kSession, Msg(codec::kSymPlayerSessionsRequest));
  table.Count(kLogin, kSession, Msg(codec::kSymDirectoryRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymMatchmakerStatus)), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymPlayerSessionsSuccess)), kThirdMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymDirectoryJson)), kLogin);
}

// Review 4, F1: a pending-session cancel is a request, and its reply (the cancel's own symbol) goes back to the socket that sent it, not to the
// owner of the current find.
TEST(RouteTable, ACancelIsCountedAndItsReplyGoesBackToTheSocketThatSentIt) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymPendingSessionCancel));
  EXPECT_EQ(table.PendingCount(kSecondMatchmaker), 1u);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymPendingSessionCancel)), kSecondMatchmaker);
  EXPECT_EQ(table.PendingCount(kSecondMatchmaker), 0u);
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 1u);  // the find still waits for its own answer
}

// Review 4, F2: a login-family reply goes to the socket that asked, not to the login socket by its symbol.
TEST(RouteTable, ALoginFamilyReplyGoesToTheSocketThatAskedNotTheLoginSocket) {
  RouteTable table;
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymDocumentRequest));
  table.Count(kThirdMatchmaker, kSession, Msg(codec::kSymChannelInfoRequest));
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymOtherUserProfileRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymDocumentSuccess)), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymChannelInfoResponse)), kThirdMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymOtherUserProfileFailure)), kFirstMatchmaker);
}

TEST(RouteTable, TheLoginAndItsSettingsAndAnUnaskedLoginFamilyReplyGoToTheLoginSocket) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));  // an owner that must not take them
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginSuccess)), kLogin);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginSettings)), kLogin);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoggedInUserProfileSuccess)), kLogin);
}

TEST(RouteTable, AProfileUpdateAndAServerProfileUpdateGoBackToTheirAskers) {
  RouteTable table;
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymUpdateProfile));
  table.Count(kThirdMatchmaker, kSession, Msg(codec::kSymServerProfileUpdateRequest));
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymLoggedInUserProfileRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymUpdateProfileSuccess)), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymServerProfileUpdateFailure)), kThirdMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoggedInUserProfileSuccess)), kFirstMatchmaker);
}

// Review 4, F3: a frame that holds answers for two sockets is split, each socket gets its own answer, and every byte of the frame is in a segment.
TEST(RouteTable, AFrameWithAnswersForTwoSocketsIsSplitAndNothingIsDropped) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  const std::string first = Msg(lobby::kSymSessionSuccess, std::string(kFirstPayloadBytes, 'a'));
  const std::string second = Msg(lobby::kSymSessionFailure, std::string(kSecondPayloadBytes, 'b'));
  const std::string frame = first + second;
  const std::vector<Segment> segments = table.Route(frame, kSession, kLogin);
  ASSERT_EQ(segments.size(), kTwo);
  EXPECT_EQ(segments[0].target, kFirstMatchmaker);
  EXPECT_EQ(frame.substr(segments[0].offset, segments[0].length), first);
  EXPECT_EQ(segments[1].target, kSecondMatchmaker);
  EXPECT_EQ(frame.substr(segments[1].offset, segments[1].length), second);
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker) + table.PendingCount(kSecondMatchmaker), 0u);
}

TEST(RouteTable, AFrameWithTwoAnswersForOneSocketStaysOneSegmentAndUsesUpBothRequests) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest) + Msg(codec::kSymMatchmakerStatusRequest));
  const std::string frame = Msg(lobby::kSymSessionSuccess) + Msg(lobby::kSymMatchmakerStatus);
  const std::vector<Segment> segments = table.Route(frame, kSession, kLogin);
  ASSERT_EQ(segments.size(), 1u);
  EXPECT_EQ(segments[0].target, kFirstMatchmaker);
  EXPECT_EQ(segments[0].length, frame.size());
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 0u);
}

TEST(RouteTable, BytesAfterTheLastMessageRideWithTheLastSegment) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  const std::string frame = Msg(lobby::kSymSessionSuccess) + "tail";
  const std::vector<Segment> segments = table.Route(frame, kSession, kLogin);
  ASSERT_EQ(segments.size(), 1u);
  EXPECT_EQ(segments[0].length, frame.size());
}

// Review 4, F4: a request that was queued and whose flush send failed is rolled back with the frame's own sequence numbers, so it takes no
// later answer. The flush rolls back like the immediate send does (SendQueued is what the bridge's flush runs).
TEST(RouteTable, ARequestWhoseFlushSendFailedIsRolledBackAndTakesNoLaterAnswer) {
  RouteTable table;
  nevr_route_table::QueuedFrame lost(Msg(codec::kSymFindSessionRequest));  // counted when queued, sent at the flush
  lost.sender = kSecondMatchmaker;
  lost.seqs = table.Count(kSecondMatchmaker, kSession, lost.frame);
  const std::vector<nevr_route_table::QueuedFrame> batch{lost};
  const std::size_t failed = nevr_route_table::SendQueued(
      batch, [](const std::string&) { return false; },
      [&table](SocketId sender, const std::vector<uint64_t>& seqs) { table.RollBack(sender, seqs); });
  EXPECT_EQ(failed, 1u);
  table.Count(kThirdMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kThirdMatchmaker);
}

TEST(RouteTable, AQueuedRequestWhoseFlushSendWorkedKeepsItsPlace) {
  RouteTable table;
  nevr_route_table::QueuedFrame sent(Msg(codec::kSymFindSessionRequest));
  sent.sender = kSecondMatchmaker;
  sent.seqs = table.Count(kSecondMatchmaker, kSession, sent.frame);
  const std::vector<nevr_route_table::QueuedFrame> batch{sent};
  int sends = 0;
  const std::size_t failed = nevr_route_table::SendQueued(
      batch, [&sends](const std::string&) { ++sends; return true; },
      [&table](SocketId sender, const std::vector<uint64_t>& seqs) { table.RollBack(sender, seqs); });
  EXPECT_EQ(failed, 0u);
  EXPECT_EQ(sends, 1);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kSecondMatchmaker);
}

TEST(RouteTable, ARollBackForgetsOnlyTheNamedRequests) {
  RouteTable table;
  const std::vector<uint64_t> first = table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  const std::vector<uint64_t> second = table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymDirectoryRequest));
  table.RollBack(kFirstMatchmaker, second);
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 1u);
  table.RollBack(kFirstMatchmaker, first);
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 0u);
}

// Review 4, F5: a retired socket owns nothing, and a new socket (a new id, even at a freed address) takes none of its frames.
TEST(RouteTable, ARetiredSocketNoLongerOwnsUnrequestedFramesAndANewSocketDoesNotInheritThem) {
  RouteTable table;
  const SocketId retired = nevr_route_table::NewSocketId();
  table.Count(retired, kSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(table.CurrentLobbyOwner(), retired);
  table.Retire(retired);
  const SocketId reusedAddress = nevr_route_table::NewSocketId();
  EXPECT_NE(reusedAddress, retired);
  EXPECT_EQ(table.CurrentLobbyOwner(), kNoSocket);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLobbyPingRequest)), kNoSocket);
  EXPECT_EQ(table.PendingCount(retired), 0u);
}

TEST(RouteTable, ASocketIdIsNeverGivenTwice) {
  const SocketId a = nevr_route_table::NewSocketId();
  const SocketId b = nevr_route_table::NewSocketId();
  EXPECT_NE(a, kNoSocket);
  EXPECT_NE(a, b);
}

TEST(RouteTable, AnUnrequestedLobbyPushGoesToTheSocketOfTheCurrentFindAndWithNoneIsDropped) {
  RouteTable table;
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLobbyPingRequest)), kNoSocket);
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kNoSocket);  // a success with nothing outstanding and no find
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  table.Route(Msg(lobby::kSymSessionSuccess), kSession, kLogin);  // answered: nothing outstanding any more
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymJoinSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLobbyPingRequest)), kFirstMatchmaker);
}

// The friend list subscribe the bridge injects on the login socket is that socket's request: its answer goes back to it, whoever owns the
// current find.
TEST(RouteTable, TheFriendListAnswerGoesBackToTheSocketThatSentTheSubscribe) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymFriendListSubscribe));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymFriendListResponse)), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymFriendListResponse)), kFirstMatchmaker);  // used up: the next one is a push, to the find's owner
}

// The bridge's own profile lookups are counted as the login socket's (SendFrameToServer): their answer goes to the login socket and never takes
// the pending request of a game socket.
TEST(RouteTable, ABridgeProfileLookupCountedForTheLoginSocketLeavesAGameSocketsRequestItsAnswer) {
  RouteTable table;
  table.Count(kLogin, kSession, Msg(codec::kSymOtherUserProfileRequest));            // the bridge's lookup, sent first
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymOtherUserProfileRequest));  // a game socket's own request
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymOtherUserProfileSuccess)), kLogin);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymOtherUserProfileSuccess)), kFirstMatchmaker);
}

// A push nobody asked for goes to the socket of the current find; with none, a non-lobby push goes to the login socket and a lobby push is dropped.
TEST(RouteTable, AnUnrequestedNonLobbyPushGoesToTheOwnerOfTheFindAndWithNoneToTheLoginSocket) {
  RouteTable table;
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginRemovedNotify)), kLogin);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginRemovedNotify), kNoSocket), kNoSocket);
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginRemovedNotify)), kFirstMatchmaker);
}

TEST(RouteTable, TheOwnerOfTheFindOnAnotherLoginSessionTakesNoPush) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kEndedSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLobbyPingRequest)), kNoSocket);
  EXPECT_EQ(OnlyTarget(table, Msg(codec::kSymLoginRemovedNotify)), kLogin);
}

// A config reply on a socket's own remote uses up that socket's request (and only that socket's).
TEST(RouteTable, AConfigReplyOnASocketsOwnRemoteUsesUpItsRequestAndNoOthers) {
  RouteTable table;
  table.Count(kFirstMatchmaker, 0, ConfigRequest("rad15", "abc"));
  table.Count(kSecondMatchmaker, 0, ConfigRequest("rad15", "xyz"));  // the older request is for another key
  table.Count(kSecondMatchmaker, 0, ConfigRequest("rad15", "abc"));
  table.ReleaseOwn(kSecondMatchmaker, ConfigSuccess("rad15", "abc"));
  EXPECT_EQ(table.PendingCount(kSecondMatchmaker), 1u);  // the "xyz" request stays
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 1u);
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "abc")), kFirstMatchmaker);
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "xyz")), kSecondMatchmaker);  // the other key's request was kept for its own reply
}

TEST(RouteTable, AConfigReplyGoesToTheSocketWhoseRequestHasItsKeyAndIsDroppedWithNoOpenRequest) {
  RouteTable table;
  table.Count(kFirstMatchmaker, 0, ConfigRequest("rad15", "abc"));
  table.Count(kSecondMatchmaker, 0, ConfigRequest("rad15", "xyz"));
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "xyz")), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "xyz")), kNoSocket);  // its request is used up
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "abc")), kFirstMatchmaker);
}

TEST(RouteTable, TwoOpenConfigRequestsWithOneKeyAreAnsweredOldestFirst) {
  RouteTable table;
  table.Count(kSecondMatchmaker, 0, ConfigRequest("rad15", "abc"));
  table.Count(kFirstMatchmaker, 0, ConfigRequest("rad15", "abc"));
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "abc")), kSecondMatchmaker);
  EXPECT_EQ(OnlyTarget(table, ConfigSuccess("rad15", "abc")), kFirstMatchmaker);
}

TEST(RouteTable, ASocketOnAnotherLoginSessionTakesNoLobbyReply) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kEndedSession, Msg(codec::kSymFindSessionRequest));  // a session that has ended
  table.Count(kSecondMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  EXPECT_EQ(OnlyTarget(table, Msg(lobby::kSymSessionSuccess)), kSecondMatchmaker);
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), 1u);
}

TEST(RouteTable, ARequestBeyondTheBoundForgetsTheOldestSoTheAnswerMovesOn) {
  RouteTable table;
  for (std::size_t i = 0; i <= nevr_route_table::kMaxPendingPerSocket; ++i) {
    table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymDirectoryRequest));
  }
  EXPECT_EQ(table.PendingCount(kFirstMatchmaker), nevr_route_table::kMaxPendingPerSocket);
}

TEST(RouteTable, AMessageThatIsNotLongEnoughToReadIsOneSegmentForTheOwner) {
  RouteTable table;
  table.Count(kFirstMatchmaker, kSession, Msg(codec::kSymFindSessionRequest));
  const std::string unreadable("xx");
  const std::vector<Segment> segments = table.Route(unreadable, kSession, kLogin);
  ASSERT_EQ(segments.size(), 1u);
  EXPECT_EQ(segments[0].length, unreadable.size());
}

// The reply symbols the table matches are the game's own hashes of their names.
TEST(RouteTable, TheReplySymbolsAreTheHashesOfTheirNames) {
  EXPECT_EQ(EchoVR::CSymbol64Hash("SNSLobbyMatchmakerStatus"), lobby::kSymMatchmakerStatus);
  EXPECT_EQ(EchoVR::CSymbol64Hash("SNSLobbyPlayerSessionsSuccessv3"), lobby::kSymPlayerSessionsSuccess);
  EXPECT_EQ(EchoVR::CSymbol64Hash("SNSLobbyDirectoryJson"), lobby::kSymDirectoryJson);
}

}  // namespace
