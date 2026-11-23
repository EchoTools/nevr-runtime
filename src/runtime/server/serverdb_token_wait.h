#pragma once

// The ServerDB access token that a dedicated server's registration waits for, minted off the game thread.
//
// RequestRegistration runs on the game thread (gameserver_serverdb.cpp). Its token step called
// AcquireServerDbToken inline, and that mint is a refresh-token exchange and a password call, each bounded by a
// 10 s curl timeout (src/core/auth_token_refresh.h, AuthenticateServer in gameserver_serverdb.cpp), so the game
// thread could be held for that long. This type runs the mint on a worker thread. The game thread polls for the
// result from its tick and continues the registration when the token is in, or when kTokenBound has passed.
// It has the shape of upnp_announce.h, the UPnP mapping that a registration waits for the same way.

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "core/bounded_thread.h"

namespace nevr_serverdb_token_wait {

/// How long a registration waits for the token before it stops the server with that cause. Basis: one mint is at
/// most about 20 s (its refresh and its password call are each bounded by a 10 s curl timeout), and the bound is
/// three times that, so a mint queued behind the other two callers of the process-wide mint lock
/// (src/runtime/server/serialized_mint.h) still finishes inside it. A chosen bound: no run measured the wait.
inline constexpr std::chrono::milliseconds kTokenBound{60000};

/// The reason kept when the mint throws. The exception's own text is not kept: it is not a field of a log record
/// (docs/standards/logging.md, Rule 4).
inline constexpr const char* kThrownReason = "token mint threw an exception";

/// The reason kept when the worker thread cannot be started. No mint runs in that case.
inline constexpr const char* kThreadReason = "token mint thread could not start";

/// The cause given to the registration when the bound passes with no result (the registration continues with no token).
inline constexpr const char* kTimedOutReason = "token mint did not finish within the bound";

/// What the mint produced: a token, or no token and the cause words the mint gave (AcquireServerDbToken's reason).
struct MintResult {
  std::string token;
  std::string reason;
};

enum class Outcome {
  kPending,   // no result yet and the bound has not passed
  kReady,     // the mint returned (with a token or without one), or threw
  kTimedOut,  // the bound passed with no result
};

/// What the game-thread tick does with a registration that is held for its token.
enum class Decision {
  kWait,      // the mint has no result yet and the bound has not passed: keep the registration held
  kContinue,  // continue the registration: the token is in, or the bound passed (no token then)
  kCancel,    // the server is unregistering or shutting down: drop the held registration, connect nothing
};

/// The mint call, AcquireServerDbToken's shape. A test passes a fake.
using MintFn = std::function<MintResult()>;

/// Pure decision used by GameServerLib::PollPendingToken. `cancelled` is set by the unregister and graceful-shutdown
/// paths and wins over everything. Otherwise a pending mint keeps the registration held, and a ready or timed-out
/// one lets it continue.
Decision DecideContinue(bool cancelled, Outcome outcome);

/// Runs one mint on a worker thread. Game-thread side is Start, Poll and Join; the worker touches only its own
/// shared state, never the caller.
class TokenWait {
 public:
  using Clock = std::chrono::steady_clock;

  TokenWait() = default;
  TokenWait(const TokenWait&) = delete;
  TokenWait& operator=(const TokenWait&) = delete;

  /// Starts the mint and returns without waiting for it. A previous mint that is still attached is abandoned.
  void Start(MintFn mint, Clock::time_point now, std::chrono::milliseconds bound = kTokenBound);

  /// Game-thread side. Returns kPending until the mint has a result or the bound has passed. A result that is in
  /// wins even at the bound. Once the result is not kPending it does not change: a late result is not kept after
  /// a timeout.
  Outcome Poll(Clock::time_point now);

  /// Waits up to `timeout` for the worker to finish. True when it finished, or when there is no worker.
  bool Join(std::chrono::milliseconds timeout);

  /// The token of a kReady result (empty when the mint produced none or threw).
  const std::string& Token() const { return token_; }
  /// The reason of a kReady result without a token, or the thrown and thread-start reasons above.
  const std::string& Reason() const { return reason_; }

 private:
  struct Shared {
    std::mutex mutex;
    bool done = false;
    MintResult result;
  };

  nevr::BoundedThread thread_;
  std::shared_ptr<Shared> shared_;
  Clock::time_point deadline_{};
  bool started_ = false;
  Outcome resolved_ = Outcome::kPending;
  std::string token_;
  std::string reason_;
};

// The log lines of the registration's token wait. Each names the server (server_id) and says what follows from it.
// The caller writes each one with Log(); the text is returned here so a test reads what the code writes.
std::string FormatStarted(long long serverId, long long boundMs);
std::string FormatObtained(long long serverId, long long waitedMs);
std::string FormatNoToken(long long serverId, long long waitedMs);
std::string FormatTimedOut(long long serverId, long long boundMs);
std::string FormatDropped(long long serverId);

}  // namespace nevr_serverdb_token_wait
