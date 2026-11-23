#pragma once
#include <atomic>
#include <cstdint>
#include <string>

/// UPnP port forwarding helper for the broadcaster UDP port.
/// Static class — manages a single active port mapping.
/// OpenPort runs on a worker thread during a registration (upnp_announce.h), so the state is atomic.
/// The mapping itself is not serialised: a worker that is still running when ClosePort runs can add a
/// mapping after ClosePort has checked for one.
class UPnPHelper {
 public:
  /// Discover the IGD and map internalPort -> externalPort (UDP).
  /// If externalPort is 0, uses internalPort for both.
  /// On success, populates outExternalIp with the router's WAN IP.
  /// If outExternalIp is already non-empty (caller-provided override), preserves it.
  /// Logs a warning and returns false on failure — callers should continue.
  static bool OpenPort(uint16_t internalPort, uint16_t externalPort,
                       std::string& outExternalIp);

  /// Remove the active port mapping. No-op if none is active.
  static void ClosePort();

 private:
  static std::atomic<bool>     s_active;
  static std::atomic<uint16_t> s_mappedExternalPort;
};
