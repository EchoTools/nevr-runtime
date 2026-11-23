#include "runtime/server/serverdb_token_wait.h"

#include <exception>
#include <system_error>
#include <utility>

namespace nevr_serverdb_token_wait {

Decision DecideContinue(bool cancelled, Outcome outcome) {
  if (cancelled) return Decision::kCancel;
  if (outcome == Outcome::kPending) return Decision::kWait;
  return Decision::kContinue;
}

void TokenWait::Start(MintFn mint, Clock::time_point now, std::chrono::milliseconds bound) {
  // A previous worker, if one is still attached, is abandoned by BoundedThread::Start. Its state is shared, so a
  // late result lands in a Shared that nobody reads any more.
  auto shared = std::make_shared<Shared>();
  shared_ = shared;
  started_ = true;
  resolved_ = Outcome::kPending;
  token_.clear();
  reason_.clear();
  deadline_ = now + bound;

  try {
    // The closure holds only `shared` and the mint: it never touches the game object, so a worker that outlives a
    // timeout or a replaced registration writes nothing the game thread reads.
    thread_.Start([shared, mint = std::move(mint)]() {
      MintResult result;
      try {
        result = mint();
      } catch (const std::exception&) {
        // The mint reports failure by its return value. A throw is a failed mint; its text is not kept (Rule 4).
        result = MintResult{std::string(), kThrownReason};
      }
      std::lock_guard<std::mutex> lock(shared->mutex);
      shared->result = std::move(result);
      shared->done = true;
    });
  } catch (const std::system_error&) {
    // The worker thread could not be created. No mint runs; the result is a failed one, so the registration stops
    // with that cause rather than the game thread running the mint itself.
    std::lock_guard<std::mutex> lock(shared->mutex);
    shared->result = MintResult{std::string(), kThreadReason};
    shared->done = true;
  }
}

Outcome TokenWait::Poll(Clock::time_point now) {
  if (resolved_ != Outcome::kPending || !started_) return resolved_;
  {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (shared_->done) {
      token_ = shared_->result.token;
      reason_ = shared_->result.reason;
      resolved_ = Outcome::kReady;
      return resolved_;
    }
  }
  if (now >= deadline_) resolved_ = Outcome::kTimedOut;
  return resolved_;
}

bool TokenWait::Join(std::chrono::milliseconds timeout) { return thread_.JoinFor(timeout); }

std::string FormatStarted(long long serverId, long long boundMs) {
  return "[NEVR.GAMESERVER] serverdb token mint started off the game thread server_id=" + std::to_string(serverId) +
         " bound_ms=" + std::to_string(boundMs) +
         "; the registration waits for the token and the game thread is not held";
}

std::string FormatObtained(long long serverId, long long waitedMs) {
  return "[NEVR.GAMESERVER] serverdb token obtained server_id=" + std::to_string(serverId) +
         " waited_ms=" + std::to_string(waitedMs) + "; the registration connects to ServerDB with it";
}

std::string FormatNoToken(long long serverId, long long waitedMs) {
  return "[NEVR.GAMESERVER] serverdb token mint finished without a token server_id=" + std::to_string(serverId) +
         " waited_ms=" + std::to_string(waitedMs) +
         "; the registration cannot connect to ServerDB, so the server stops (N102)";
}

std::string FormatTimedOut(long long serverId, long long boundMs) {
  return "[NEVR.GAMESERVER] serverdb token mint timed out server_id=" + std::to_string(serverId) +
         " bound_ms=" + std::to_string(boundMs) +
         "; the registration cannot connect to ServerDB, so the server stops (N102)";
}

std::string FormatDropped(long long serverId) {
  return "[NEVR.GAMESERVER] held registration dropped server_id=" + std::to_string(serverId) +
         ": the server is unregistering or shutting down; the token is not used and nothing is sent";
}

}  // namespace nevr_serverdb_token_wait
