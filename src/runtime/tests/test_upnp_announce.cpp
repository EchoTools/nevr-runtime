#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>

#include "runtime/server/upnp_announce.h"

namespace {

using nevr_upnp_announce::OpenFn;
using nevr_upnp_announce::Outcome;
using nevr_upnp_announce::UpnpAnnounce;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr uint16_t kInternalPort = 7001;
constexpr uint16_t kExternalPort = 7002;
// TEST-NET-3 (RFC 5737): a documentation address, not a real WAN IP.
constexpr char kWanIp[] = "203.0.113.7";
// How long the fake mapping call takes. Long enough that an inline call is clearly visible.
constexpr milliseconds kFakeMappingDelay{300};
// Start() must return well under the fake's delay; an inline call returns after it.
constexpr milliseconds kStartBudget{150};
// A bound short enough to test with, and the tick used to step the fake clock.
constexpr milliseconds kShortBound{50};
constexpr milliseconds kTick{10};
// Test-side wait for the worker. Not on any game thread.
constexpr milliseconds kWaitLimit{5000};

// A stand-in for UPnPHelper::OpenPort: sleeps for `delay`, then reports `mapped`.
OpenFn FakeOpen(milliseconds delay, bool mapped) {
  return [delay, mapped](uint16_t, uint16_t, std::string& outExternalIp) {
    std::this_thread::sleep_for(delay);
    if (mapped) outExternalIp = kWanIp;
    return mapped;
  };
}

// Polls with the real clock until the outcome is no longer kPending, or the test-side limit passes.
Outcome WaitResolved(UpnpAnnounce& announce) {
  const auto stop = Clock::now() + kWaitLimit;
  while (Clock::now() < stop) {
    const Outcome outcome = announce.Poll(Clock::now());
    if (outcome != Outcome::kPending) return outcome;
    std::this_thread::sleep_for(kTick);
  }
  return Outcome::kPending;
}

// (a) The caller is not held for the mapping.
TEST(UpnpAnnounce, StartReturnsBeforeTheMappingFinishes) {
  UpnpAnnounce announce;
  const auto before = Clock::now();
  announce.Start(FakeOpen(kFakeMappingDelay, true), kInternalPort, kExternalPort, "", before);
  EXPECT_LT(Clock::now() - before, kStartBudget);
  EXPECT_EQ(WaitResolved(announce), Outcome::kMapped);
  EXPECT_TRUE(announce.Join(kWaitLimit));
}

// (b) The result is not acted on before it exists; once it exists it carries the WAN address.
TEST(UpnpAnnounce, NothingIsDecidedBeforeTheMappingResult) {
  UpnpAnnounce announce;
  announce.Start(FakeOpen(kFakeMappingDelay, true), kInternalPort, kExternalPort, "", Clock::now());
  EXPECT_EQ(announce.Poll(Clock::now()), Outcome::kPending);
  EXPECT_EQ(WaitResolved(announce), Outcome::kMapped);
  EXPECT_EQ(announce.ExternalIp(), kWanIp);
  EXPECT_TRUE(announce.Join(kWaitLimit));
}

// (b) A refused mapping is a result as well: the caller then announces the raw port.
TEST(UpnpAnnounce, RefusedMappingIsAResult) {
  UpnpAnnounce announce;
  announce.Start(FakeOpen(kFakeMappingDelay, false), kInternalPort, kExternalPort, "", Clock::now());
  EXPECT_EQ(WaitResolved(announce), Outcome::kFailed);
  EXPECT_TRUE(announce.Join(kWaitLimit));
}

// (c) No result by the bound: the caller is told so, and a result that comes later is not announced.
TEST(UpnpAnnounce, TimesOutAtTheBoundAndStaysTimedOut) {
  UpnpAnnounce announce;
  const auto start = Clock::now();
  announce.Start(FakeOpen(kFakeMappingDelay, true), kInternalPort, kExternalPort, "", start, kShortBound);
  EXPECT_EQ(announce.Poll(start + kShortBound - kTick), Outcome::kPending);
  EXPECT_EQ(announce.Poll(start + kShortBound), Outcome::kTimedOut);
  EXPECT_TRUE(announce.Join(kWaitLimit));
  EXPECT_EQ(announce.Poll(Clock::now()), Outcome::kTimedOut);
}

// The send decision. The game-side send is held while the mapping is pending and sent once it is not.
using nevr_upnp_announce::DecideSend;
using nevr_upnp_announce::SendDecision;

TEST(UpnpAnnounceDecision, HeldWhileTheMappingIsPending) {
  EXPECT_EQ(DecideSend(true, Outcome::kPending, false), SendDecision::kWait);
}

TEST(UpnpAnnounceDecision, SentOnceTheMappingHasAResultOrTheBoundPassed) {
  EXPECT_EQ(DecideSend(true, Outcome::kMapped, false), SendDecision::kSendNow);
  EXPECT_EQ(DecideSend(true, Outcome::kFailed, false), SendDecision::kSendNow);
  EXPECT_EQ(DecideSend(true, Outcome::kTimedOut, false), SendDecision::kSendNow);
}

// UPnP off: no mapping is started, so nothing is held and the registration is sent at once.
TEST(UpnpAnnounceDecision, UpnpOffIsSentNow) {
  EXPECT_EQ(DecideSend(false, Outcome::kPending, false), SendDecision::kSendNow);
}

// An unregister or a graceful shutdown cancels a held registration: nothing is sent, whatever the mapping's state.
TEST(UpnpAnnounceDecision, CancelledRegistrationIsDroppedNotSent) {
  EXPECT_EQ(DecideSend(true, Outcome::kPending, true), SendDecision::kCancel);
  EXPECT_EQ(DecideSend(true, Outcome::kMapped, true), SendDecision::kCancel);
  EXPECT_EQ(DecideSend(false, Outcome::kPending, true), SendDecision::kCancel);
}

// The in-flight gate that ClosePort waits on before it reads the mapping state.
TEST(UpnpAnnounceGate, IdleGateReturnsAtOnce) {
  nevr_upnp_announce::InFlightGate gate;
  EXPECT_TRUE(gate.WaitIdle(kShortBound));
}

TEST(UpnpAnnounceGate, WaitTimesOutWhileACallIsInFlight) {
  nevr_upnp_announce::InFlightGate gate;
  gate.Enter();
  EXPECT_FALSE(gate.WaitIdle(kShortBound));
  gate.Exit();
}

TEST(UpnpAnnounceGate, WaitEndsWhenTheCallLeaves) {
  nevr_upnp_announce::InFlightGate gate;
  gate.Enter();
  std::thread leaver([&gate]() {
    std::this_thread::sleep_for(kTick);
    gate.Exit();
  });
  EXPECT_TRUE(gate.WaitIdle(kWaitLimit));
  leaver.join();
}

// A mapping call that throws is a failed result that carries the exception's text, cut to the limit.
TEST(UpnpAnnounce, ThrownMappingCarriesItsCause) {
  UpnpAnnounce announce;
  announce.Start(
      [](uint16_t, uint16_t, std::string&) -> bool { throw std::runtime_error("mapping blew up"); }, kInternalPort,
      kExternalPort, "", Clock::now());
  EXPECT_EQ(WaitResolved(announce), Outcome::kFailed);
  EXPECT_EQ(announce.Error(), "mapping blew up");
  EXPECT_TRUE(announce.Join(kWaitLimit));
}

}  // namespace
