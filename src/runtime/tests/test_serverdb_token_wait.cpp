#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>

#include "runtime/server/serverdb_token_wait.h"

using nevr_serverdb_token_wait::DecideContinue;
using nevr_serverdb_token_wait::Decision;
using nevr_serverdb_token_wait::MintResult;
using nevr_serverdb_token_wait::Outcome;
using nevr_serverdb_token_wait::TokenWait;

namespace {

// Distinct values: a mutant that swaps two of them fails a named case.
constexpr long long kServerIdA = -6258038509894416072LL;
constexpr long long kServerIdB = 77LL;
constexpr long long kBoundA = 60000LL;
constexpr long long kBoundB = 4321LL;
constexpr long long kWaitedA = 1234LL;
constexpr long long kWaitedB = 9876LL;
constexpr std::chrono::milliseconds kShortBound{100};
constexpr std::chrono::milliseconds kJustBeforeShortBound{99};
constexpr std::chrono::milliseconds kLateBy{1000};
// Bounds the test's own waits. A wrong implementation fails a case by name instead of hanging.
constexpr std::chrono::milliseconds kTestWait{5000};
constexpr const char* kTokenA = "tok-A-token";
constexpr const char* kTokenB = "tok-B-token";
constexpr const char* kReasonA = "refresh-token exchange failed; ";
constexpr const char* kSecretText = "secret-marker-xyz";

const char* OutcomeName(Outcome outcome) {
  switch (outcome) {
    case Outcome::kPending: return "kPending";
    case Outcome::kReady: return "kReady";
    case Outcome::kTimedOut: return "kTimedOut";
  }
  return "unknown";
}

// A mint that blocks until the test opens its gate. It records that it was entered, and it keeps the
// test's waits bounded so that a wrong implementation fails a named case.
class GatedMint {
 public:
  explicit GatedMint(MintResult result) : result_(std::move(result)) {}

  MintResult operator()() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      entered_ = true;
    }
    enteredCv_.notify_all();
    std::unique_lock<std::mutex> lock(mutex_);
    gateCv_.wait_for(lock, kTestWait, [this] { return open_; });
    return result_;
  }

  bool WaitEntered() {
    std::unique_lock<std::mutex> lock(mutex_);
    return enteredCv_.wait_for(lock, kTestWait, [this] { return entered_; });
  }

  void Open() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      open_ = true;
    }
    gateCv_.notify_all();
  }

 private:
  std::mutex mutex_;
  std::condition_variable enteredCv_;
  std::condition_variable gateCv_;
  bool entered_ = false;
  bool open_ = false;
  MintResult result_;
};

// Opens the gate of the mint it holds when the test ends, so no worker is left blocked.
struct GateOpener {
  std::shared_ptr<GatedMint> mint;
  ~GateOpener() {
    if (mint) mint->Open();
  }
};

}  // namespace

// --- The decision: what the tick does with a held registration ---

TEST(ServerDbTokenDecide, CancelWinsOverEveryOutcome) {
  for (const Outcome outcome : {Outcome::kPending, Outcome::kReady, Outcome::kTimedOut}) {
    SCOPED_TRACE(OutcomeName(outcome));
    EXPECT_EQ(DecideContinue(true, outcome), Decision::kCancel);
  }
}

TEST(ServerDbTokenDecide, APendingMintKeepsTheRegistrationHeld) {
  EXPECT_EQ(DecideContinue(false, Outcome::kPending), Decision::kWait);
}

TEST(ServerDbTokenDecide, AReadyMintContinuesTheRegistration) {
  EXPECT_EQ(DecideContinue(false, Outcome::kReady), Decision::kContinue);
}

TEST(ServerDbTokenDecide, ATimedOutMintContinuesTheRegistrationWithNoToken) {
  EXPECT_EQ(DecideContinue(false, Outcome::kTimedOut), Decision::kContinue);
}

// --- The worker: the call returns at once, the result is polled, the bound is honoured ---

TEST(ServerDbTokenWait, StartReturnsWhileTheMintIsStillBlocked) {
  auto gate = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{gate};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([gate]() { return (*gate)(); }, t0, kShortBound);
  // Start has returned, and the mint is held by the gate: the game thread was not kept waiting for it.
  EXPECT_TRUE(gate->WaitEntered());
  EXPECT_EQ(wait.Poll(t0), Outcome::kPending);
  EXPECT_TRUE(wait.Token().empty());
}

TEST(ServerDbTokenWait, AReadyMintYieldsItsTokenAfterJoin) {
  auto gate = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{gate};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([gate]() { return (*gate)(); }, t0, kShortBound);
  ASSERT_TRUE(gate->WaitEntered());
  gate->Open();
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0), Outcome::kReady);
  EXPECT_EQ(wait.Token(), kTokenA);
  EXPECT_EQ(wait.Reason(), "");
}

TEST(ServerDbTokenWait, AFailedMintYieldsNoTokenAndItsReason) {
  auto gate = std::make_shared<GatedMint>(MintResult{"", kReasonA});
  GateOpener opener{gate};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([gate]() { return (*gate)(); }, t0, kShortBound);
  ASSERT_TRUE(gate->WaitEntered());
  gate->Open();
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0), Outcome::kReady);
  EXPECT_TRUE(wait.Token().empty());
  EXPECT_EQ(wait.Reason(), kReasonA);
}

TEST(ServerDbTokenWait, AThrownMintIsAFailedResultThatDoesNotKeepTheExceptionText) {
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([]() -> MintResult { throw std::runtime_error(kSecretText); }, t0, kShortBound);
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0), Outcome::kReady);
  EXPECT_TRUE(wait.Token().empty());
  EXPECT_EQ(wait.Reason(), nevr_serverdb_token_wait::kThrownReason);
  EXPECT_EQ(wait.Reason().find(kSecretText), std::string::npos);
}

TEST(ServerDbTokenWait, TimesOutExactlyAtTheBound) {
  auto gate = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{gate};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([gate]() { return (*gate)(); }, t0, kShortBound);
  ASSERT_TRUE(gate->WaitEntered());
  EXPECT_EQ(wait.Poll(t0 + kJustBeforeShortBound), Outcome::kPending) << "one millisecond before the bound";
  EXPECT_EQ(wait.Poll(t0 + kShortBound), Outcome::kTimedOut) << "at the bound";
}

TEST(ServerDbTokenWait, ALateResultIsNotKeptAfterTheBound) {
  auto gate = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{gate};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([gate]() { return (*gate)(); }, t0, kShortBound);
  ASSERT_TRUE(gate->WaitEntered());
  ASSERT_EQ(wait.Poll(t0 + kShortBound), Outcome::kTimedOut);
  gate->Open();
  ASSERT_TRUE(wait.Join(kTestWait));
  // The mint has a token now, and the poll still reports the timeout: the late token is not announced.
  EXPECT_EQ(wait.Poll(t0 + kShortBound + kLateBy), Outcome::kTimedOut);
  EXPECT_TRUE(wait.Token().empty());
}

TEST(ServerDbTokenWait, AResultThatIsInAtTheBoundIsReadyNotTimedOut) {
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([]() { return MintResult{kTokenB, ""}; }, t0, kShortBound);
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0 + kShortBound), Outcome::kReady);
  EXPECT_EQ(wait.Token(), kTokenB);
}

TEST(ServerDbTokenWait, APollBeforeAnyStartIsPendingAndJoinIsTrue) {
  TokenWait wait;
  EXPECT_EQ(wait.Poll(TokenWait::Clock::now()), Outcome::kPending);
  EXPECT_TRUE(wait.Join(kTestWait));
}

TEST(ServerDbTokenWait, ASecondStartReplacesTheFirstMint) {
  auto first = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{first};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([first]() { return (*first)(); }, t0, kShortBound);
  ASSERT_TRUE(first->WaitEntered());
  wait.Start([]() { return MintResult{kTokenB, ""}; }, t0, kShortBound);
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0), Outcome::kReady);
  EXPECT_EQ(wait.Token(), kTokenB) << "the first mint's token must not be the one kept";
}

TEST(ServerDbTokenWait, AStartAfterATimeoutIsPendingAgain) {
  auto first = std::make_shared<GatedMint>(MintResult{kTokenA, ""});
  GateOpener opener{first};
  TokenWait wait;
  const TokenWait::Clock::time_point t0 = TokenWait::Clock::now();

  wait.Start([first]() { return (*first)(); }, t0, kShortBound);
  ASSERT_TRUE(first->WaitEntered());
  ASSERT_EQ(wait.Poll(t0 + kShortBound), Outcome::kTimedOut);
  // A new registration's mint starts with a fresh outcome: the earlier timeout does not carry over.
  wait.Start([]() { return MintResult{kTokenB, ""}; }, t0 + kShortBound, kShortBound);
  ASSERT_TRUE(wait.Join(kTestWait));
  EXPECT_EQ(wait.Poll(t0 + kShortBound), Outcome::kReady);
  EXPECT_EQ(wait.Token(), kTokenB);
}

// --- The log lines: each names the server, and its outcome or its consequence ---

TEST(ServerDbTokenLog, StartedNamesTheServerAndTheBound) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatStarted(kServerIdA, kBoundA),
            "[NEVR.GAMESERVER] serverdb token mint started off the game thread server_id=-6258038509894416072 "
            "bound_ms=60000; the registration waits for the token and the game thread is not held");
}

TEST(ServerDbTokenLog, StartedTakesItsIdentifiersFromItsArguments) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatStarted(kServerIdB, kBoundB),
            "[NEVR.GAMESERVER] serverdb token mint started off the game thread server_id=77 "
            "bound_ms=4321; the registration waits for the token and the game thread is not held");
}

TEST(ServerDbTokenLog, ObtainedNamesTheServerAndTheWait) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatObtained(kServerIdA, kWaitedA),
            "[NEVR.GAMESERVER] serverdb token obtained server_id=-6258038509894416072 waited_ms=1234; "
            "the registration connects to ServerDB with it");
}

TEST(ServerDbTokenLog, NoTokenNamesTheServerAndSaysTheServerStops) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatNoToken(kServerIdB, kWaitedB),
            "[NEVR.GAMESERVER] serverdb token mint finished without a token server_id=77 waited_ms=9876; "
            "the registration cannot connect to ServerDB, so the server stops (N102)");
}

TEST(ServerDbTokenLog, TimedOutNamesTheServerAndTheBoundAndSaysTheServerStops) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatTimedOut(kServerIdB, kBoundB),
            "[NEVR.GAMESERVER] serverdb token mint timed out server_id=77 bound_ms=4321; "
            "the registration cannot connect to ServerDB, so the server stops (N102)");
}

TEST(ServerDbTokenLog, DroppedNamesTheServerAndSaysNothingIsSent) {
  EXPECT_EQ(nevr_serverdb_token_wait::FormatDropped(kServerIdA),
            "[NEVR.GAMESERVER] held registration dropped server_id=-6258038509894416072: the server is unregistering "
            "or shutting down; the token is not used and nothing is sent");
}
