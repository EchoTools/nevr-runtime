// plugin_broadcast.cpp: the host's side of plugin API v10's broadcast calls (plugin_broadcast.h).
#include "runtime/ext/plugin_broadcast.h"

#include <cstdint>
#include <exception>
#include <string_view>
#include <type_traits>

#include "core/pch.h"
#include "abi/echovr.h"
#include "core/logging.h"
#include "runtime/compat/peer_dispatch_rules.h"
#include "runtime/ext/plugin_log.h"

namespace nevr_plugin_broadcast {

namespace pm = nevr_peer_message;

// A handler the plugin hands over is the table's handler type, so it is stored as given.
static_assert(std::is_same_v<NevrBroadcastHandlerFn, pm::HandlerFn>, "the ABI's handler type is the table's");

int32_t StatusOf(pm::RegisterResult result) {
  switch (result) {
    case pm::RegisterResult::kOk: return NEVR_BROADCAST_OK;
    case pm::RegisterResult::kEmptyOwner: return NEVR_BROADCAST_BAD_ARGUMENT;
    case pm::RegisterResult::kZeroType: return NEVR_BROADCAST_BAD_ARGUMENT;
    case pm::RegisterResult::kNullHandler: return NEVR_BROADCAST_BAD_ARGUMENT;
    case pm::RegisterResult::kReservedType: return NEVR_BROADCAST_RESERVED_TYPE;
    case pm::RegisterResult::kDuplicateType: return NEVR_BROADCAST_DUPLICATE_TYPE;
  }
  return NEVR_BROADCAST_BAD_ARGUMENT;
}

int32_t StatusOf(pm::SendStatus status) {
  switch (status) {
    case pm::SendStatus::kOk: return NEVR_BROADCAST_OK;
    case pm::SendStatus::kNotReady: return NEVR_BROADCAST_NOT_READY;
    case pm::SendStatus::kBadArgument: return NEVR_BROADCAST_BAD_ARGUMENT;
    case pm::SendStatus::kReservedType: return NEVR_BROADCAST_RESERVED_TYPE;
    case pm::SendStatus::kSendFailed: return NEVR_BROADCAST_SEND_FAILED;
    case pm::SendStatus::kNotOffered: return NEVR_BROADCAST_NOT_OFFERED;
  }
  return NEVR_BROADCAST_SEND_FAILED;
}

namespace detail {

void ReportThrown(const char* pluginId, const char* call, int32_t result) {
  try {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PLUGIN] plugin=%s broadcast %s threw reason=exception result=%d (the call answers that result and the plugin "
        "keeps running)",
        nevr_plugin_log::Identity(pluginId).c_str(), call, static_cast<int>(result));
  } catch (const std::exception&) {
    // Building the line failed too (an allocation): the status the call answers is the only report left.
  }
}

}  // namespace detail

int32_t HostBroadcastListen(const char* pluginId, uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
  return detail::Guarded(pluginId, "listen", kListenThrown, [&]() -> int32_t {
    const std::string_view owner = pluginId != nullptr ? pluginId : "";
    const pm::RegisterResult result = pm::Dispatch().Register(owner, type, handler, user, pm::ListenRate(owner, type));
    Log(EchoVR::LogLevel::Info, "[NEVR.PLUGIN] plugin=%s broadcast listen type=0x%016llx result=%s",
        nevr_plugin_log::Identity(pluginId).c_str(), static_cast<unsigned long long>(type), pm::RegisterResultName(result));
    return StatusOf(result);
  });
}

int32_t HostBroadcastSend(const char* pluginId, uint64_t peer, uint64_t type, const void* body, uint64_t size) {
  if (pluginId == nullptr) return NEVR_BROADCAST_BAD_ARGUMENT;
  return detail::Guarded(pluginId, "send", kSendThrown,
                         [&]() -> int32_t { return StatusOf(pm::SendTyped(peer, type, body, size)); });
}

int32_t HostBroadcastAuthorityPeer(uint64_t* peer) {
  return detail::Guarded(nullptr, "authority_peer", kAuthorityPeerThrown,
                         [&]() -> int32_t { return StatusOf(pm::AuthorityPeer(peer)); });
}

void Offer(NevrGameContext& ctx) {
  ctx.broadcast_listen = HostBroadcastListen;
  ctx.broadcast_send = HostBroadcastSend;
  ctx.broadcast_authority_peer = HostBroadcastAuthorityPeer;
}

std::size_t RemoveListeners(const char* pluginId) {
  try {
    const std::size_t removed = pm::Dispatch().RemoveOwner(pluginId != nullptr ? pluginId : "");
    Log(EchoVR::LogLevel::Info, "[NEVR.PLUGIN] plugin=%s broadcast listeners removed count=%zu",
        nevr_plugin_log::Identity(pluginId).c_str(), removed);
    return removed;
  } catch (const std::exception&) {
    detail::ReportThrown(pluginId, "remove_listeners", 0);
    return 0;
  }
}

}  // namespace nevr_plugin_broadcast
