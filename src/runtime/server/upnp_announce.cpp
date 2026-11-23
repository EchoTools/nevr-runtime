#include "runtime/server/upnp_announce.h"

namespace nevr_upnp_announce {

// RED (test(server) commit): this is the shape the game thread had before the fix. The mapping runs
// inline on the calling thread, so Start() returns only after the mapping has finished.
void UpnpAnnounce::Start(OpenFn open, uint16_t internalPort, uint16_t externalPort,
                         const std::string& externalIpOverride, Clock::time_point now,
                         std::chrono::milliseconds bound) {
  shared_ = std::make_shared<Shared>();
  std::string ip = externalIpOverride;
  const bool mapped = open(internalPort, externalPort, ip);
  {
    std::lock_guard<std::mutex> lock(shared_->mutex);
    shared_->done = true;
    shared_->mapped = mapped;
    shared_->externalIp = ip;
  }
  started_ = true;
  deadline_ = now + bound;
}

Outcome UpnpAnnounce::Poll(Clock::time_point now) {
  if (resolved_ != Outcome::kPending) return resolved_;
  if (!started_) return Outcome::kPending;
  std::lock_guard<std::mutex> lock(shared_->mutex);
  if (shared_->done) {
    externalIp_ = shared_->externalIp;
    resolved_ = shared_->mapped ? Outcome::kMapped : Outcome::kFailed;
  } else if (now >= deadline_) {
    resolved_ = Outcome::kTimedOut;
  }
  return resolved_;
}

bool UpnpAnnounce::Join(std::chrono::milliseconds timeout) { return thread_.JoinFor(timeout); }


}  // namespace nevr_upnp_announce
