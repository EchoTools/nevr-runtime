// plugin_broadcast_stub.cpp: a stand-in for ext/plugin_broadcast.cpp in the test targets that link the plugin loader
// (test_behavioral, test_token_auth). The real file reaches the typed-message half and its protobuf; the loader's side of
// the seam is two calls (Offer on every plugin context, RemoveListeners when a plugin ends), and this records them so a
// test reads what the loader did. The real file's own behaviour is test_plugin_broadcast's.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nevr/plugin_interface.h"
#include "runtime/ext/plugin_broadcast.h"

namespace {

std::vector<std::string> g_events;
int g_offers = 0;

int32_t StubListen(const char*, uint64_t, NevrBroadcastHandlerFn, void*) { return NEVR_BROADCAST_OK; }
int32_t StubSend(const char*, uint64_t, uint64_t, const void*, uint64_t) { return NEVR_BROADCAST_OK; }
int32_t StubAuthority(uint64_t*) { return NEVR_BROADCAST_OK; }

}  // namespace

namespace nevr_plugin_broadcast {

void Offer(NevrGameContext& ctx) {
  ++g_offers;
  ctx.broadcast_listen = StubListen;
  ctx.broadcast_send = StubSend;
  ctx.broadcast_authority_peer = StubAuthority;
}

std::size_t RemoveListeners(const char* pluginId) {
  g_events.push_back(std::string("remove:") + (pluginId != nullptr ? pluginId : "<null>"));
  return 0;
}

}  // namespace nevr_plugin_broadcast

namespace plugin_broadcast_stub {

void Reset() {
  g_events.clear();
  g_offers = 0;
}
const std::vector<std::string>& Events() { return g_events; }
void Note(const std::string& event) { g_events.push_back(event); }
int OfferCalls() { return g_offers; }

// True when every broadcast field of `ctx` is the one Offer set.
bool IsOffered(const NevrGameContext& ctx) {
  return ctx.broadcast_listen == StubListen && ctx.broadcast_send == StubSend && ctx.broadcast_authority_peer == StubAuthority;
}

}  // namespace plugin_broadcast_stub
