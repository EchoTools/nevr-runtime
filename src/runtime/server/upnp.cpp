#include "runtime/server/upnp.h"
#include "nevr/printf_format.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// miniupnpc headers (included after windows.h to avoid conflicts)
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/upnpcommands.h>
#include <miniupnpc/upnperrors.h>

#include <chrono>
#include <cstdio>
#include <cstring>

#include "abi/echovr.h"
#include "runtime/server/upnp_announce.h"

// Forward-declare Log from gameserver.cpp (same DLL, no extra header needed)
extern void Log(EchoVR::LogLevel level, const char* format, ...) NEVR_PRINTF_LOG;

namespace {

// upnpDiscover's search wait, in ms (miniupnpc's delay argument). upnpDiscover returns when the wait is over.
constexpr int kDiscoverWaitMs = 2000;
// upnpDiscover's multicast TTL (miniupnpc's ttl argument).
constexpr int kDiscoverTtl = 2;
// A step that did not run is reported as this, never as 0 (a measured 0 ms step is a real value).
constexpr long long kNotMeasured = -1;
// How long ClosePort waits for a mapping call still in flight (OpenPort on the announce worker) before it
// reads the mapping state. Basis: the same observed span as kAnnounceBound (upnp_announce.h): one run's whole
// UPnP span was 7.9 s. A call still running after this is closed without, and the warning says so. It is
// a chosen bound. ClosePort runs on the unregister path, so this is the most that path can add to a shutdown.
constexpr std::chrono::milliseconds kClosePortWaitMs{10000};
// Every OpenPort call is inside this gate, so ClosePort can wait for one that is still adding a mapping.
nevr_upnp_announce::InFlightGate g_openGate;

// Holds the gate for the life of one OpenPort call.
struct OpenCallScope {
  OpenCallScope() { g_openGate.Enter(); }
  ~OpenCallScope() { g_openGate.Exit(); }
  OpenCallScope(const OpenCallScope&) = delete;
  OpenCallScope& operator=(const OpenCallScope&) = delete;
};

using Clock = std::chrono::steady_clock;

// Whole milliseconds since `since`, as the log's integer fields carry it.
long long ElapsedMs(Clock::time_point since) {
  return static_cast<long long>(
      std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count());
}

// What one discovery pass found. `igd` is UPNP_GetValidIGD's result (1 or 2 = a valid IGD); `urls`
// is only meaningful then and the caller frees it. `devicesFound` false means no UPnP device answered.
struct IgdDiscovery {
  bool devicesFound = false;
  int error = 0;
  int igd = 0;
  UPNPUrls urls = {};
  IGDdatas data = {};
  char lanIp[64] = {};
  char wanIp[64] = {};
  long long discoverMs = kNotMeasured;  // upnpDiscover, the search and its wait
  long long igdMs = kNotMeasured;       // UPNP_GetValidIGD, the device description fetches
};

IgdDiscovery DiscoverIgd() {
  IgdDiscovery found;
  const Clock::time_point discoverStart = Clock::now();
  UPNPDev* devlist = upnpDiscover(kDiscoverWaitMs, nullptr, nullptr, UPNP_LOCAL_PORT_ANY, 0, kDiscoverTtl,
                                  &found.error);
  found.discoverMs = ElapsedMs(discoverStart);
  if (!devlist) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.UPNP] step=discover ms=%lld devices=0 error=%d", found.discoverMs,
        found.error);
    return found;
  }
  found.devicesFound = true;
  Log(EchoVR::LogLevel::Debug, "[NEVR.UPNP] step=discover ms=%lld devices=1", found.discoverMs);
  // UPNP_GetValidIGD signature (miniupnpc 2.x):
  // int UPNP_GetValidIGD(UPNPDev*, UPNPUrls*, IGDdatas*,
  //                      char* lanaddr, int lanaddrlen,
  //                      char* wanaddr, int wanaddrlen)
  const Clock::time_point igdStart = Clock::now();
  found.igd = UPNP_GetValidIGD(devlist, &found.urls, &found.data, found.lanIp, sizeof(found.lanIp),
                               found.wanIp, sizeof(found.wanIp));
  found.igdMs = ElapsedMs(igdStart);
  Log(EchoVR::LogLevel::Debug, "[NEVR.UPNP] step=igd ms=%lld result=%d", found.igdMs, found.igd);
  freeUPNPDevlist(devlist);
  return found;
}

}  // namespace

std::atomic<bool> UPnPHelper::s_active{false};
std::atomic<uint16_t> UPnPHelper::s_mappedExternalPort{0};

bool UPnPHelper::OpenPort(uint16_t internalPort, uint16_t externalPort,
                          std::string& outExternalIp) {
  if (externalPort == 0) externalPort = internalPort;
  const OpenCallScope inFlight;

  const Clock::time_point started = Clock::now();
  IgdDiscovery found = DiscoverIgd();
  long long wanMs = kNotMeasured;
  long long mapMs = kNotMeasured;
  // The one summary line of a mapping attempt: where its time went, and whether the port was mapped.
  // The announce that follows carries the mapped port or the raw one, so `consequence` says which.
  const auto finish = [&found, &wanMs, &mapMs, started](bool mapped) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.UPNP] mapping timing discover_ms=%lld igd_ms=%lld wan_ms=%lld map_ms=%lld total_ms=%lld "
        "result=%s",
        found.discoverMs, found.igdMs, wanMs, mapMs, ElapsedMs(started), mapped ? "mapped" : "failed");
  };

  if (!found.devicesFound) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.UPNP] No UPnP devices found (error=%d) — continues without automatic port mapping;"
        " forward the port manually if NAT requires it", found.error);
    finish(false);
    return false;
  }
  UPNPUrls& urls = found.urls;
  IGDdatas& data = found.data;
  const char* lanIp = found.lanIp;
  const char* wanIp = found.wanIp;
  const int igd = found.igd;

  if (igd != 1 && igd != 2) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.UPNP] No valid IGD found (result=%d) — continues without automatic port mapping;"
        " forward the port manually if NAT requires it", igd);
    FreeUPNPUrls(&urls);
    finish(false);
    return false;
  }

  // Only populate outExternalIp if the caller hasn't already provided an override.
  // Preserves config.json "external_ip" when UPnP is also enabled.
  if (outExternalIp.empty()) {
    if (wanIp[0] != '\0') {
      outExternalIp = wanIp;
    } else {
      char externalIpBuf[64] = {};
      const Clock::time_point wanStart = Clock::now();
      const int wanResult = UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, externalIpBuf);
      wanMs = ElapsedMs(wanStart);
      Log(EchoVR::LogLevel::Debug, "[NEVR.UPNP] step=wan ms=%lld code=%d", wanMs, wanResult);
      if (wanResult == UPNPCOMMAND_SUCCESS) {
        outExternalIp = externalIpBuf;
      }
    }
  }

  char internalPortStr[8], externalPortStr[8];
  snprintf(internalPortStr, sizeof(internalPortStr), "%u", internalPort);
  snprintf(externalPortStr, sizeof(externalPortStr), "%u", externalPort);

  const Clock::time_point mapStart = Clock::now();
  int r = UPNP_AddPortMapping(
      urls.controlURL, data.first.servicetype,
      externalPortStr, internalPortStr, lanIp,
      "EchoVR Game Server", "UDP",
      nullptr, "0");  // remoteHost=any, leaseDuration=0 (permanent)
  mapMs = ElapsedMs(mapStart);
  Log(EchoVR::LogLevel::Debug, "[NEVR.UPNP] step=map ms=%lld code=%d", mapMs, r);

  FreeUPNPUrls(&urls);

  if (r != UPNPCOMMAND_SUCCESS) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.UPNP] AddPortMapping failed: %s (code=%d) ext_port=%u int_port=%u",
        strupnperror(r), r, externalPort, internalPort);
    finish(false);
    return false;
  }

  // The port first: ClosePort reads s_active, then the port, so a set s_active always has its port.
  s_mappedExternalPort = externalPort;
  s_active = true;
  // N122. This was Debug — off in production — while EVERY failure path here logs
  // at Warning. So a working UPnP mapping and a UPnP that never ran produced
  // byte-identical output: nothing. Four captured runs were read as "UPnP never
  // fired" when it had in fact discovered an IGD and added the mapping every time.
  // Whether this server's port is actually forwarded is exactly what an operator
  // needs during an incident, which is the standard's definition of Info.
  Log(EchoVR::LogLevel::Info,
      "[NEVR.UPNP] Port mapping added: %u (ext) -> %u (int) UDP, WAN IP: %s",
      externalPort, internalPort, outExternalIp.c_str());
  finish(true);
  return true;
}

void UPnPHelper::ClosePort() {
  // A mapping call still in flight can add the mapping after this reads the state. Wait (bounded) for it first.
  if (!g_openGate.WaitIdle(kClosePortWaitMs)) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.UPNP] ClosePort: a mapping was still being added after %lld ms; closing without it — the "
        "mapping may persist, and the next run re-adds it",
        static_cast<long long>(kClosePortWaitMs.count()));
  }
  if (!s_active) return;

  IgdDiscovery found = DiscoverIgd();
  if (!found.devicesFound) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.UPNP] ClosePort: no UPnP devices found — mapping may persist");
    s_active = false;
    return;
  }
  UPNPUrls& urls = found.urls;
  IGDdatas& data = found.data;
  const int igd = found.igd;

  if (igd == 1 || igd == 2) {
    char portStr[8];
    const uint16_t mappedPort = s_mappedExternalPort;
    snprintf(portStr, sizeof(portStr), "%u", mappedPort);
    int r = UPNP_DeletePortMapping(urls.controlURL,
                                   data.first.servicetype,
                                   portStr, "UDP", nullptr);
    if (r != UPNPCOMMAND_SUCCESS) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.UPNP] DeletePortMapping failed: %s (code=%d) port=%u",
          strupnperror(r), r, mappedPort);
    } else {
      Log(EchoVR::LogLevel::Debug,
          "[NEVR.UPNP] Port mapping removed: %u UDP",
          mappedPort);
    }
    FreeUPNPUrls(&urls);
  }

  s_active = false;
  s_mappedExternalPort = 0;
}
