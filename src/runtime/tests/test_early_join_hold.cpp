// Early join hold on the PC dedicated server (server/early_join_hold_rules.h): a join that reaches the host before the session start
// is held and given to the stock handler once the start was applied; a join after the start is unchanged; a join held for the game's
// own pending-connection wait is given to the stock handler; a join whose peer the game removed is dropped. Pure: no game image.

#include "runtime/server/early_join_hold_rules.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

using namespace nevr_early_join_hold;

constexpr std::uint64_t kPeerA = 0xA1;
constexpr std::uint64_t kPeerB = 0xB2;
constexpr std::uint64_t kPeerC = 0xC3;
constexpr std::uint64_t kArrivedMs = 1000;
constexpr std::uint64_t kLaterMs = 1500;
constexpr std::uint8_t kEntrantByte = 0x5A;
constexpr std::size_t kEntrantBytes = 0x28;
// The game's wait for a connection's join request: 60.0f, stored at record+0x18 by echovr.exe 0x1406008F0.
constexpr std::uint64_t kGameJoinWaitMs = 60000;
constexpr std::size_t kManyJoins = 500;

Held Join(std::uint64_t peer, std::uint64_t at, std::uint64_t count = 1) {
  Held h;
  h.peer = peer;
  h.count = count;
  h.arrivedMs = at;
  h.entrants.assign(static_cast<std::size_t>(count) * kEntrantBytes, kEntrantByte);
  return h;
}

TEST(EarlyJoinHold, JoinBeforeTheStartIsHeldThenReleasedAfterIt) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  EXPECT_EQ(gate.QueueSize(), 1u);

  Due still = gate.TakeDue(false, kLaterMs);
  EXPECT_TRUE(still.released.empty());
  EXPECT_TRUE(still.expired.empty());
  EXPECT_EQ(gate.QueueSize(), 1u);

  Due due = gate.TakeDue(true, kLaterMs);
  ASSERT_EQ(due.released.size(), 1u);
  EXPECT_TRUE(due.expired.empty());
  EXPECT_EQ(due.released[0].peer, kPeerA);
  EXPECT_EQ(due.released[0].arrivedMs, kArrivedMs);
  EXPECT_EQ(due.released[0].entrants.size(), kEntrantBytes);
  EXPECT_EQ(gate.QueueSize(), 0u);
}

TEST(EarlyJoinHold, JoinAfterTheStartIsUnchanged) {
  Gate gate;
  EXPECT_EQ(gate.Admit(true, Join(kPeerA, kArrivedMs)), Verdict::kPassThrough);
  EXPECT_EQ(gate.QueueSize(), 0u);
}

TEST(EarlyJoinHold, ReleasedJoinsKeepTheirOrderOfArrival) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  EXPECT_EQ(gate.Admit(false, Join(kPeerB, kLaterMs)), Verdict::kHeld);
  Due due = gate.TakeDue(true, kLaterMs);
  ASSERT_EQ(due.released.size(), 2u);
  EXPECT_EQ(due.released[0].peer, kPeerA);
  EXPECT_EQ(due.released[1].peer, kPeerB);
}

TEST(EarlyJoinHold, ANewJoinQueuesBehindOneStillHeldEvenAfterTheStart) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  EXPECT_EQ(gate.Admit(true, Join(kPeerB, kLaterMs)), Verdict::kHeld);  // none overtakes the held one
  Due due = gate.TakeDue(true, kLaterMs);
  ASSERT_EQ(due.released.size(), 2u);
  EXPECT_EQ(due.released[0].peer, kPeerA);
}

TEST(EarlyJoinHold, JoinHeldForTheGamesOwnWaitExpiresForTheStockHandler) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  EXPECT_EQ(gate.Admit(false, Join(kPeerB, kArrivedMs + kGameJoinWaitMs)), Verdict::kHeld);

  Due before = gate.TakeDue(false, kArrivedMs + kGameJoinWaitMs - 1);
  EXPECT_TRUE(before.expired.empty());

  Due due = gate.TakeDue(false, kArrivedMs + kGameJoinWaitMs);
  ASSERT_EQ(due.expired.size(), 1u);
  EXPECT_EQ(due.expired[0].peer, kPeerA);
  EXPECT_TRUE(due.released.empty());
  EXPECT_EQ(gate.QueueSize(), 1u);  // the later join keeps waiting
}

TEST(EarlyJoinHold, TheBoundIsTheGamesPendingConnectionTimeout) {
  EXPECT_EQ(kPendingConnectionTimeoutMs, kGameJoinWaitMs);
}

TEST(EarlyJoinHold, AClockThatWentBackCountsAsNoWait) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kLaterMs)), Verdict::kHeld);
  Due due = gate.TakeDue(false, kArrivedMs);
  EXPECT_TRUE(due.expired.empty());
  EXPECT_EQ(gate.QueueSize(), 1u);
}

TEST(EarlyJoinHold, ADropOfAPeerTheGameRemovedKeepsItsJoinFromTheHandler) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  EXPECT_EQ(gate.Admit(false, Join(kPeerB, kLaterMs)), Verdict::kHeld);

  std::vector<Held> dropped = gate.DropPeer(kPeerA);
  ASSERT_EQ(dropped.size(), 1u);
  EXPECT_EQ(dropped[0].peer, kPeerA);
  EXPECT_EQ(dropped[0].arrivedMs, kArrivedMs);
  EXPECT_EQ(gate.QueueSize(), 1u);
  EXPECT_TRUE(gate.DropPeer(kPeerC).empty());  // a peer with nothing held drops nothing

  Due due = gate.TakeDue(true, kLaterMs);
  ASSERT_EQ(due.released.size(), 1u);
  EXPECT_EQ(due.released[0].peer, kPeerB);
}

TEST(EarlyJoinHold, ASecondJoinFromAHeldPeerTakesTheStockPathAndNothingGrowsTheQueue) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs)), Verdict::kHeld);
  for (std::size_t i = 0; i < kManyJoins; ++i) EXPECT_EQ(gate.Admit(false, Join(kPeerA, kLaterMs)), Verdict::kPassThrough);
  EXPECT_EQ(gate.QueueSize(), 1u);
}

TEST(EarlyJoinHold, AJoinNamingNoEntrantsTakesTheStockPath) {
  Gate gate;
  EXPECT_EQ(gate.Admit(false, Join(kPeerA, kArrivedMs, 0)), Verdict::kPassThrough);
  EXPECT_EQ(gate.QueueSize(), 0u);
}

}  // namespace
