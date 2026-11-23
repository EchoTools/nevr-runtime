// Tests for combat/combat_host.h (the combat core's port) and its fake edge, combat/tests/combat_host_fake.h: the concept
// holds for the fake and refuses a type that lacks a member, the statuses are the plugin ABI's, a send is recorded, a
// message reaches the listener registered for its type, and a type with no listener is reported as such.
#include "combat/combat_host.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "combat/tests/combat_host_fake.h"
#include "core/log_level.h"
#include "nevr/plugin_interface.h"

namespace nc = nevr_combat;

namespace {

// The fake with one member deleted: the concept must refuse each, so a member dropped from an edge is a compile error on that edge.
struct NoSendHost : nc::FakeHost {
  nc::HostStatus Send(std::uint64_t, std::uint64_t, nc::Bytes) = delete;
};
struct NoListenHost : nc::FakeHost {
  nc::HostStatus Listen(std::uint64_t, nc::Handler, void*) = delete;
};
struct NoAuthorityPeerHost : nc::FakeHost {
  nc::PeerResult AuthorityPeer() = delete;
};
struct NoNowMsHost : nc::FakeHost {
  std::uint64_t NowMs() const = delete;
};
struct NoLogHost : nc::FakeHost {
  void Log(const nc::LogRecord&) = delete;
};

// The fake with one member answering the wrong type: the concept names each answer, not only the call.
struct BoolSendHost : nc::FakeHost {
  bool Send(std::uint64_t, std::uint64_t, nc::Bytes) noexcept { return true; }
};
struct BoolListenHost : nc::FakeHost {
  bool Listen(std::uint64_t, nc::Handler, void*) noexcept { return true; }
};
struct StatusAuthorityPeerHost : nc::FakeHost {
  nc::HostStatus AuthorityPeer() noexcept { return nc::HostStatus::kOk; }
};
struct SignedNowMsHost : nc::FakeHost {
  std::int64_t NowMs() const noexcept { return 0; }
};
struct BoolLogHost : nc::FakeHost {
  bool Log(const nc::LogRecord&) noexcept { return true; }
};

// The fake with one member that can throw (not noexcept): the concept refuses each, so the port's "nothing throws" is enforced.
struct ThrowingSendHost : nc::FakeHost {
  nc::HostStatus Send(std::uint64_t, std::uint64_t, nc::Bytes) { return nc::HostStatus::kOk; }
};
struct ThrowingListenHost : nc::FakeHost {
  nc::HostStatus Listen(std::uint64_t, nc::Handler, void*) { return nc::HostStatus::kOk; }
};
struct ThrowingAuthorityPeerHost : nc::FakeHost {
  nc::PeerResult AuthorityPeer() { return {}; }
};
struct ThrowingNowMsHost : nc::FakeHost {
  std::uint64_t NowMs() const { return 0; }
};
struct ThrowingLogHost : nc::FakeHost {
  void Log(const nc::LogRecord&) {}
};

static_assert(nc::CombatHost<nc::FakeHost>, "the fake edge is a combat host");
static_assert(!nc::CombatHost<ThrowingSendHost>, "an edge whose Send can throw is not a combat host");
static_assert(!nc::CombatHost<ThrowingListenHost>, "an edge whose Listen can throw is not a combat host");
static_assert(!nc::CombatHost<ThrowingAuthorityPeerHost>, "an edge whose AuthorityPeer can throw is not a combat host");
static_assert(!nc::CombatHost<ThrowingNowMsHost>, "an edge whose NowMs can throw is not a combat host");
static_assert(!nc::CombatHost<ThrowingLogHost>, "an edge whose Log can throw is not a combat host");
static_assert(!nc::CombatHost<NoSendHost>, "an edge with no Send is not a combat host");
static_assert(!nc::CombatHost<NoListenHost>, "an edge with no Listen is not a combat host");
static_assert(!nc::CombatHost<NoAuthorityPeerHost>, "an edge with no AuthorityPeer is not a combat host");
static_assert(!nc::CombatHost<NoNowMsHost>, "an edge with no NowMs is not a combat host");
static_assert(!nc::CombatHost<NoLogHost>, "an edge with no Log is not a combat host");
static_assert(!nc::CombatHost<BoolSendHost>, "an edge whose Send does not answer a HostStatus is not a combat host");
static_assert(!nc::CombatHost<BoolListenHost>, "an edge whose Listen does not answer a HostStatus is not a combat host");
static_assert(!nc::CombatHost<StatusAuthorityPeerHost>, "an edge whose AuthorityPeer does not answer a PeerResult is not a combat host");
static_assert(!nc::CombatHost<SignedNowMsHost>, "an edge whose NowMs does not answer a std::uint64_t is not a combat host");
static_assert(!nc::CombatHost<BoolLogHost>, "an edge whose Log does not answer void is not a combat host");

// The statuses are the plugin ABI's NevrBroadcastStatus, one pair per word: the PC edge converts by value.
static_assert(static_cast<std::int32_t>(nc::HostStatus::kOk) == NEVR_BROADCAST_OK);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kNotReady) == NEVR_BROADCAST_NOT_READY);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kBadArgument) == NEVR_BROADCAST_BAD_ARGUMENT);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kReservedType) == NEVR_BROADCAST_RESERVED_TYPE);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kDuplicateType) == NEVR_BROADCAST_DUPLICATE_TYPE);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kSendFailed) == NEVR_BROADCAST_SEND_FAILED);
static_assert(static_cast<std::int32_t>(nc::HostStatus::kNotOffered) == NEVR_BROADCAST_NOT_OFFERED);

// A record's level has the number the runtime's own logger gives the same word (src/core/log_level.h): the PC edge maps by value.
static_assert(static_cast<std::uint32_t>(nc::LogLevel::kDebug) == nevr_log_level::kDebug);
static_assert(static_cast<std::uint32_t>(nc::LogLevel::kInfo) == nevr_log_level::kInfo);
static_assert(static_cast<std::uint32_t>(nc::LogLevel::kWarning) == nevr_log_level::kWarning);
static_assert(static_cast<std::uint32_t>(nc::LogLevel::kError) == nevr_log_level::kError);

constexpr std::uint64_t kPeer = 0x00000000000000A1ULL;
constexpr std::uint64_t kOtherPeer = 0x00000000000000B2ULL;
constexpr std::uint64_t kTypeA = 0x0123456789ABCDEFULL;
constexpr std::uint64_t kTypeB = 0xFEDCBA9876543210ULL;
constexpr std::uint64_t kNoType = 0;
constexpr std::uint64_t kClockStartMs = 1000;
constexpr std::string_view kEvent = "item_use_sent";
constexpr std::string_view kKey = "kind";
constexpr std::string_view kValue = "veil";

const std::vector<std::uint8_t> kBody = {'{', '}'};

// What a listener saw, so a case can read it back.
struct Seen {
  int calls = 0;
  std::uint64_t sender = 0;
  std::uint64_t type = 0;
  std::vector<std::uint8_t> body;
};

void Record(void* user, std::uint64_t sender, std::uint64_t type, nc::Bytes body) {
  auto* seen = static_cast<Seen*>(user);
  ++seen->calls;
  seen->sender = sender;
  seen->type = type;
  seen->body.assign(body.begin(), body.end());
}

// The shape the core takes: a function constrained on the concept, calling the edge only through it.
template <nc::CombatHost H>
nc::HostStatus SendToAuthority(H& host, std::uint64_t type, nc::Bytes body) {
  const nc::PeerResult authority = host.AuthorityPeer();
  if (authority.status != nc::HostStatus::kOk) return authority.status;
  return host.Send(authority.peer, type, body);
}

}  // namespace

TEST(CombatHostFake, ASendIsRecordedWithItsPeerTypeAndBody) {
  nc::FakeHost host;
  EXPECT_EQ(host.Send(kPeer, kTypeA, kBody), nc::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), 1u);
  EXPECT_EQ(host.sent[0].peer, kPeer);
  EXPECT_EQ(host.sent[0].type, kTypeA);
  EXPECT_EQ(host.sent[0].body, kBody);
}

TEST(CombatHostFake, ASendTheEdgeRefusesIsReportedAndRecordsNothing) {
  nc::FakeHost host;
  host.sendStatus = nc::HostStatus::kNotReady;
  EXPECT_EQ(host.Send(kPeer, kTypeA, kBody), nc::HostStatus::kNotReady);
  EXPECT_TRUE(host.sent.empty());
}

TEST(CombatHostFake, AMessageReachesTheListenerOfItsTypeWithItsSender) {
  nc::FakeHost host;
  Seen seen;
  ASSERT_EQ(host.Listen(kTypeA, &Record, &seen), nc::HostStatus::kOk);
  EXPECT_EQ(host.Deliver(kOtherPeer, kTypeA, kBody), nc::DeliverResult::kDelivered);
  EXPECT_EQ(seen.calls, 1);
  EXPECT_EQ(seen.sender, kOtherPeer);
  EXPECT_EQ(seen.type, kTypeA);
  EXPECT_EQ(seen.body, kBody);
}

TEST(CombatHostFake, ATypeWithNoListenerIsReportedAsSuchAndNoOtherListenerIsCalled) {
  nc::FakeHost host;
  Seen seen;
  ASSERT_EQ(host.Listen(kTypeA, &Record, &seen), nc::HostStatus::kOk);
  EXPECT_EQ(host.Deliver(kPeer, kTypeB, kBody), nc::DeliverResult::kNoHandler);
  EXPECT_EQ(seen.calls, 0);
}

TEST(CombatHostFake, ASecondListenerForATypeIsDuplicateAndTheFirstStays) {
  nc::FakeHost host;
  Seen first;
  Seen second;
  ASSERT_EQ(host.Listen(kTypeA, &Record, &first), nc::HostStatus::kOk);
  EXPECT_EQ(host.Listen(kTypeA, &Record, &second), nc::HostStatus::kDuplicateType);
  EXPECT_EQ(host.Deliver(kPeer, kTypeA, kBody), nc::DeliverResult::kDelivered);
  EXPECT_EQ(first.calls, 1);
  EXPECT_EQ(second.calls, 0);
}

TEST(CombatHostFake, AListenWithNoTypeOrNoHandlerIsABadArgument) {
  nc::FakeHost host;
  Seen seen;
  EXPECT_EQ(host.Listen(kNoType, &Record, &seen), nc::HostStatus::kBadArgument);
  EXPECT_EQ(host.Listen(kTypeA, nullptr, &seen), nc::HostStatus::kBadArgument);
  EXPECT_EQ(host.Deliver(kPeer, kTypeA, kBody), nc::DeliverResult::kNoHandler);
}

TEST(CombatHostFake, TheAuthorityPeerIsNotReadyUntilSetAndThenIsAnswered) {
  nc::FakeHost host;
  EXPECT_EQ(host.AuthorityPeer().status, nc::HostStatus::kNotReady);
  host.authority = nc::PeerResult{nc::HostStatus::kOk, kPeer};
  const nc::PeerResult answer = host.AuthorityPeer();
  EXPECT_EQ(answer.status, nc::HostStatus::kOk);
  EXPECT_EQ(answer.peer, kPeer);
}

TEST(CombatHostFake, TheClockIsTheOneATestSets) {
  nc::FakeHost host;
  host.nowMs = kClockStartMs;
  EXPECT_EQ(host.NowMs(), kClockStartMs);
}

TEST(CombatHostFake, ARecordIsKeptWithItsLevelEventAndFields) {
  nc::FakeHost host;
  const nc::LogField fields[] = {{kKey, kValue}};
  host.Log(nc::LogRecord{nc::LogLevel::kWarning, kEvent, fields});
  ASSERT_EQ(host.logged.size(), 1u);
  EXPECT_EQ(host.logged[0].level, nc::LogLevel::kWarning);
  EXPECT_EQ(host.logged[0].event, kEvent);
  ASSERT_EQ(host.logged[0].fields.size(), 1u);
  EXPECT_EQ(host.logged[0].fields[0].first, kKey);
  EXPECT_EQ(host.logged[0].fields[0].second, kValue);
}

TEST(CombatHostConcept, ACoreFunctionConstrainedOnTheConceptSendsToTheAuthorityOnTheFake) {
  nc::FakeHost host;
  EXPECT_EQ(SendToAuthority(host, kTypeA, kBody), nc::HostStatus::kNotReady);
  EXPECT_TRUE(host.sent.empty());
  host.authority = nc::PeerResult{nc::HostStatus::kOk, kPeer};
  EXPECT_EQ(SendToAuthority(host, kTypeA, kBody), nc::HostStatus::kOk);
  ASSERT_EQ(host.sent.size(), 1u);
  EXPECT_EQ(host.sent[0].peer, kPeer);
}
