// cooldown_node_enter.cpp: the body of R15NetAbilityCooldownNode::Enter (cooldown_node_enter.h), proven against the listing at
// 0x140dd8f40..0x140dd90e7 (ReVault revault node 100895198, grade M). Every load, store and call below is one instruction or call of
// that listing, in the listing's order. The game's calls go through EnterOps; the platform half binds them to the game's VAs.
#include "combat/item_use/cooldown_node_enter.h"

#include <cstring>

namespace nevr_combat_item_use::cooldown_node {

namespace {

template <typename T>
T Load(const std::uint8_t* base, std::size_t offset) {
  T value{};
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

template <typename T>
void Store(std::uint8_t* base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

// A qword that the body then uses as an address (MOV RAX,[RBX+off] followed by a use of RAX as a base).
std::uint8_t* LoadPointer(const std::uint8_t* base, std::size_t offset) {
  return reinterpret_cast<std::uint8_t*>(Load<std::uintptr_t>(base, offset));
}

// The argument of GetNetGameFromContext (0x140dd8f88..0x140dd8fa1): P = [data+8], Q = [P], R = [Q+0x30], V = [R], S = [V+0x80],
// and the context value is [S+8].
std::uint64_t NetGameContext(const std::uint8_t* data) {
  const std::uint8_t* p = LoadPointer(data, kDataRefOffset);
  const std::uint8_t* q = LoadPointer(p, 0);
  const std::uint8_t* r = LoadPointer(q, kChainFromQOffset);
  const std::uint8_t* v = LoadPointer(r, 0);
  const std::uint8_t* s = LoadPointer(v, kChainToSOffset);
  return Load<std::uint64_t>(s, kChainContextOffset);
}

// The state-1 send (0x140dd8f88..0x140dd9071). With no net game nothing is sent. Mode 0 logs, then sends SR15NetAbilityActivate
// {handle, activated}; any other mode sends SR15NetAbilityCooldown {handle, cooldown}. Each send's peer is *GetAuthorityPeer(net, out),
// and its R8 and R9 are zero in the listing (0x140dd8ff5, 0x140dd8ff8, 0x140dd905b, 0x140dd905e), which the platform binding passes.
void SendOnce(std::uint8_t* data, EnterOps& ops) {
  std::uint8_t* const net = ops.GetNetGameFromContext(NetGameContext(data));
  if (net == nullptr) {
    return;
  }
  if (Load<std::uint8_t>(data, kNodeDataModeOffset) == kModeActivate) {
    ops.WriteLog(kActivateLogLevel, kActivateLogCategory, ops.ActivateText());
    const std::uint32_t payload[2] = {Load<std::uint32_t>(data, kNodeDataHandleOffset),
                                      Load<std::uint8_t>(data, kNodeDataActivatedOffset)};
    const std::uint64_t global = ops.SendGlobal();
    std::uint64_t peerOut = 0;  // GetAuthorityPeer writes its result through this on every path and never reads its old content.
    const std::uint64_t peer = *ops.GetAuthorityPeer(net, &peerOut);
    ops.SendActivate(net, payload, peer, global);
    return;
  }
  const std::uint32_t payload[2] = {Load<std::uint32_t>(data, kNodeDataHandleOffset),
                                    Load<std::uint8_t>(data, kDataCooldownOffset)};
  const std::uint64_t global = ops.SendGlobal();
  std::uint64_t peerOut = 0;  // as above
  const std::uint64_t peer = *ops.GetAuthorityPeer(net, &peerOut);
  ops.SendCooldown(net, payload, peer, global);
}

// The state-2 wait (0x140dd9079..0x140dd90d1): 0 while the flag is set or the limit is not positive; otherwise -1 while the vtable
// word is below the limit (a signed compare), and 0 once it is not.
std::int64_t Wait(std::uint8_t* node) {
  if (Load<std::uint8_t>(node, kNodeFlagOffset) != 0) {
    return 0;
  }
  const std::int64_t limit = Load<std::int64_t>(node, kNodeLimitOffset);
  if (limit <= 0) {
    return 0;
  }
  const std::uint8_t* vtable = LoadPointer(node, 0);
  const std::int64_t word = Load<std::int64_t>(vtable, kVtableWordOffset);
  return word < limit ? kKeepInFrame : 0;
}

}  // namespace

std::int64_t Enter(std::uint8_t* node, EnterOps& ops) {
  const std::uint64_t state = Load<std::uint64_t>(node, kNodeStateOffset);
  std::uint8_t* const data = LoadPointer(node, kNodeDataPointer);
  if (state == kStateInit) {
    // 0x140dd90a6..0x140dd90c9: clear the flag, the handle and the cooldown, bind the reference, state := 1, status -1.
    Store<std::uint8_t>(data, kDataFlagOffset, 0);
    Store<std::uint32_t>(data, kNodeDataHandleOffset, kNoHandle);
    Store<std::uint8_t>(data, kDataCooldownOffset, 0);
    ops.ScriptResourceInit(data + kDataRefOffset);
    ops.NodeRefBind(data + kDataRefOffset, node);
    Store<std::uint64_t>(node, kNodeStateOffset, kStateSend);
    return kKeepInFrame;
  }
  if (state == kStateSend) {
    SendOnce(data, ops);
    Store<std::uint64_t>(node, kNodeStateOffset, kStateWait);
    return Wait(node);
  }
  if (state == kStateWait) {
    return Wait(node);
  }
  return 0;
}

}  // namespace nevr_combat_item_use::cooldown_node
