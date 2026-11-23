#include "runtime/server/upnp_announce.h"

#include <exception>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace nevr_upnp_announce {

void UpnpAnnounce::Start(OpenFn open, uint16_t internalPort, uint16_t externalPort,
                         const std::string& externalIpOverride, Clock::time_point now,
                         std::chrono::milliseconds bound) {
  // A previous worker, if one is still attached, is abandoned by BoundedThread::Start. Its state is
  // shared, so the late result lands in a Shared nobody reads any more.
  auto shared = std::make_shared<Shared>();
  shared_ = shared;
  started_ = true;
  resolved_ = Outcome::kPending;
  externalIp_.clear();
  error_.clear();
  deadline_ = now + bound;
  // The override is the address when no mapping result replaces it, including a thread that never started.
  shared->externalIp = externalIpOverride;

  try {
    thread_.Start([shared, open = std::move(open), internalPort, externalPort, ip = externalIpOverride]() {
      std::string outExternalIp = ip;
      bool mapped = false;
      std::string error;
      try {
        mapped = open(internalPort, externalPort, outExternalIp);
      } catch (const std::exception& e) {
        // The mapping call reports failure by its return value. A throw is a refused mapping, and its
        // what() is kept for the log: it is text from our own code and the C++ runtime, never from a peer.
        mapped = false;
        error = std::string(e.what()).substr(0, kErrorTextMax);
      }
      std::lock_guard<std::mutex> lock(shared->mutex);
      shared->mapped = mapped;
      shared->externalIp = std::move(outExternalIp);
      shared->error = std::move(error);
      shared->done = true;
    });
  } catch (const std::system_error& e) {
    // The worker thread could not be created (resource exhaustion). No mapping is attempted; the result is
    // a failed one, so the caller registers on the raw port and logs the cause.
    std::lock_guard<std::mutex> lock(shared->mutex);
    shared->mapped = false;
    shared->error = std::string(e.what()).substr(0, kErrorTextMax);
    shared->done = true;
  }
}

SendDecision DecideSend(bool mappingStarted, Outcome outcome, bool cancelled) {
  if (cancelled) return SendDecision::kCancel;
  if (mappingStarted && outcome == Outcome::kPending) return SendDecision::kWait;
  return SendDecision::kSendNow;
}

void InFlightGate::Enter() {
  std::lock_guard<std::mutex> lock(mutex_);
  ++inFlight_;
}

void InFlightGate::Exit() {
  bool idle = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    --inFlight_;
    idle = (inFlight_ == 0);
  }
  if (idle) idle_.notify_all();
}

bool InFlightGate::WaitIdle(std::chrono::milliseconds timeout) {
  std::unique_lock<std::mutex> lock(mutex_);
  return idle_.wait_for(lock, timeout, [this]() { return inFlight_ == 0; });
}

Outcome UpnpAnnounce::Poll(Clock::time_point now) {
  if (resolved_ != Outcome::kPending || !started_) return resolved_;
  {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    if (shared_->done) {
      externalIp_ = shared_->externalIp;
      error_ = shared_->error;
      resolved_ = shared_->mapped ? Outcome::kMapped : Outcome::kFailed;
      return resolved_;
    }
  }
  if (now >= deadline_) resolved_ = Outcome::kTimedOut;
  return resolved_;
}

bool UpnpAnnounce::Join(std::chrono::milliseconds timeout) { return thread_.JoinFor(timeout); }

}  // namespace nevr_upnp_announce
