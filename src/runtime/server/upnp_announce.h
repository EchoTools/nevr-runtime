#pragma once

// The UPnP mapping that a dedicated server's registration waits for, run off the game thread.
//
// RequestRegistration runs on the game thread (gameserver_serverdb.cpp). Its UPnP step used to call
// UPnPHelper::OpenPort inline, so the game thread was inside discovery and the IGD calls for as long
// as those took. This type runs the mapping on a worker thread and lets the caller poll for the
// result from the game thread's tick, so the caller never waits on the network.

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "core/bounded_thread.h"

namespace nevr_upnp_announce {

/// How long the registration waits for the mapping's result before it announces the raw broadcaster port.
/// Basis: upnpDiscover's search is nominally 2000 ms (src/runtime/server/upnp.cpp, DiscoverIgd), and one
/// run's whole UPnP span on the game thread was 7.9 s (warm-2-server.log: connected 07:03:31.342, "No UPnP
/// devices found" 07:03:39.239). The bound covers that span with margin. It is a chosen bound, not a
/// measured one: the run did not say which step took the time.
inline constexpr std::chrono::milliseconds kAnnounceBound{10000};

enum class Outcome {
  kPending,   // no result yet and the bound has not passed
  kMapped,    // the mapping was added; ExternalIp() is the router's WAN address
  kFailed,    // the mapping was not added (no device, no IGD, or AddPortMapping refused)
  kTimedOut,  // the bound passed with no result; the caller announces the raw port
};

/// The mapping call, UPnPHelper::OpenPort's shape. A test passes a fake.
using OpenFn = std::function<bool(uint16_t internalPort, uint16_t externalPort, std::string& outExternalIp)>;

class UpnpAnnounce {
 public:
  using Clock = std::chrono::steady_clock;

  UpnpAnnounce() = default;
  UpnpAnnounce(const UpnpAnnounce&) = delete;
  UpnpAnnounce& operator=(const UpnpAnnounce&) = delete;

  /// Starts the mapping and returns without waiting for it.
  void Start(OpenFn open, uint16_t internalPort, uint16_t externalPort, const std::string& externalIpOverride,
             Clock::time_point now, std::chrono::milliseconds bound = kAnnounceBound);

  /// Game-thread side. Returns kPending until the mapping has a result or the bound has passed. Once it
  /// returns anything other than kPending it keeps returning that outcome: a late result is not
  /// announced after a timeout.
  Outcome Poll(Clock::time_point now);

  /// Waits up to `timeout` for the worker to finish (test and teardown use). True when it finished.
  bool Join(std::chrono::milliseconds timeout);

  /// The WAN address of a kMapped result, else the override the caller passed to Start.
  const std::string& ExternalIp() const { return externalIp_; }

 private:
  struct Shared {
    std::mutex mutex;
    bool done = false;
    bool mapped = false;
    std::string externalIp;
  };

  nevr::BoundedThread thread_;
  std::shared_ptr<Shared> shared_;
  Clock::time_point deadline_{};
  bool started_ = false;
  Outcome resolved_ = Outcome::kPending;
  std::string externalIp_;
};

}  // namespace nevr_upnp_announce
