// cooldown_node_enter.h: the body of R15NetAbilityCooldownNode::Enter (echovr.exe 0x140dd8f40, 424 bytes), reconstructed from its
// instruction listing (ReVault revault node 100895198, grade M; parent: the raw decompilation 100087544). The platform half,
// cooldown_node_use.cpp, installs this body as the one full replacement of the game function through PatchDetour (ADR 0034); the
// body makes the game's calls through EnterOps, which the platform binds to their VAs (cooldown_node_use_targets.h) and a test binds
// to fakes.
//
// Grade M, not H, because: the callees are the game's own functions, called at their VAs and not reconstructed here; the log text
// (0x141cbb978) and the send global (0x141ccfb90) are passed as the game's own addresses, and their contents are not read. The
// CScriptResource and CNodeRef calls are taken as the callgraph names give them.
//
// The layout, FACT (each offset is the instruction that reads or writes it; the listing is 0x140dd8f40..0x140dd90e7):
//   node+0x00  the object's vtable pointer; the wait state reads the word at vtable+0x58 as data (0x140dd908b)
//   node+0x18  state (qword): 0 init, 1 send, 2 wait
//   node+0x38  limit (qword): the wait state returns -1 while the word at vtable+0x58 is below it
//   node+0xb0  node data pointer
//   node+0xd9  flag (byte): the wait state returns 0 while it is nonzero
//   data+0x00  handle (u32): {u16 slot, u16 generation}; init writes 0xffffffff
//   data+0x04  cooldown (u8): init writes 0; the cooldown send carries it
//   data+0x05  mode (u8): 0 takes the activate path
//   data+0x06  activated (u8): the activate send carries it
//   data+0x07  flag (u8): init clears it
//   data+0x08  the bound reference: CScriptResource::Init and CNodeRef::Bind initialise it
//   the net-game chain: P = [data+8], Q = [P], R = [Q+0x30], V = [R], S = [V+0x80], and the argument of GetNetGameFromContext is [S+8] (0x140dd8f88..0x140dd8f9d)
//
// The body, in the listing's order (each function below names its addresses):
//   state 0 (init): clear data+7, write data+0 = 0xffffffff and data+4 = 0, bind data+8, state := 1, return -1.
//   state 1 (send): net = GetNetGameFromContext(chain); when net is non-null, mode 0 sends SR15NetAbilityActivate
//                   {handle, activated} after WriteLog(2, 0, text); mode non-zero sends SR15NetAbilityCooldown {handle, cooldown}.
//                   Either way state := 2, and the call falls through to the wait state.
//   state 2 (wait): return 0 while data flag is set or limit <= 0; else -1 while vtable word < limit; else 0.
//   any other state: return 0, nothing changed.
//
// Each send takes its peer from GetAuthorityPeer(net, out), which writes the peer through `out` and returns it, so the peer is *out.
#pragma once

#include <cstddef>
#include <cstdint>

#include "combat/item_use/cooldown_node_use_targets.h"

namespace nevr_combat_item_use::cooldown_node {

inline constexpr std::uint64_t kStateInit = 0;  // TEST RAX,RAX / JZ 0x140dd90a6 (init)
inline constexpr std::uint64_t kStateWait = 2;  // CMP RAX,1 / JZ 0x140dd9079 with RAX = state - 1 (wait)
inline constexpr std::uint32_t kNoHandle = 0xffffffffu;  // MOV dword [RBX],0xffffffff (0x140dd90ae)
inline constexpr std::int64_t kKeepInFrame = -1;         // MOV RAX,-1 (0x140dd90d6): the node stays in the frame loop
inline constexpr std::int32_t kActivateLogLevel = 2;     // LEA ECX,[RDX+2] with RDX = 0 (0x140dd9016)
inline constexpr std::int32_t kActivateLogCategory = 0;  // XOR EDX,EDX (0x140dd900d)

inline constexpr std::size_t kNodeFlagOffset = 0xd9;       // CMP byte [RDI+0xd9],0 (0x140dd9079)
inline constexpr std::size_t kNodeLimitOffset = 0x38;      // MOV RCX,[RDI+0x38] (0x140dd9082)
inline constexpr std::size_t kVtableWordOffset = 0x58;     // CMP qword [RAX+0x58],RCX (0x140dd908e), RAX = [node]
inline constexpr std::size_t kDataCooldownOffset = 4;      // MOVZX EAX,byte [RBX+4] (0x140dd8fbf)
inline constexpr std::size_t kDataFlagOffset = 7;          // MOV byte [RBX+7],0 (0x140dd90a6)
inline constexpr std::size_t kDataRefOffset = 8;           // LEA RCX,[RBX+8] (0x140dd90aa)
inline constexpr std::size_t kChainFromQOffset = 0x30;     // MOV RAX,[RCX+0x30] (0x140dd8f8f)
inline constexpr std::size_t kChainToSOffset = 0x80;       // MOV RCX,[RCX+0x80] (0x140dd8f96)
inline constexpr std::size_t kChainContextOffset = 0x8;    // MOV RCX,[RCX+0x8] (0x140dd8f9d)

// The game's calls, in the listing's order. Each method is one call; the platform half binds each to its VA (cooldown_node_use_targets.h),
// and a test binds fakes. Nothing here is a claim about the call's result beyond what the body reads from it.
class EnterOps {
 public:
  virtual ~EnterOps() = default;
  /// CScriptResource::Init(at): 0x140dd90b8, with at = data + 8.
  virtual void ScriptResourceInit(std::uint8_t* at) = 0;
  /// CNodeRef::Bind(at, owner): 0x140dd90c4, with at = data + 8 and owner = the node.
  virtual void NodeRefBind(std::uint8_t* at, std::uint8_t* owner) = 0;
  /// GetNetGameFromContext(context): 0x140dd8fa1, with the chain value of the node data.
  virtual std::uint8_t* GetNetGameFromContext(std::uint64_t context) = 0;
  /// GetAuthorityPeer(net, out): 0x140dd8fe6 and 0x140dd904c. It stores the peer through `out` and returns `out`.
  virtual std::uint64_t* GetAuthorityPeer(std::uint8_t* net, std::uint64_t* out) = 0;
  /// WriteLog(level, category, text): 0x140dd9019, with the level and category of kActivateLog*.
  virtual void WriteLog(std::int32_t level, std::int32_t category, const char* text) = 0;
  /// The WriteLog text: the game's own string at kLogTextVa.
  virtual const char* ActivateText() = 0;
  /// The qword at kSendGlobalVa, the send's sixth argument, read before GetAuthorityPeer (0x140dd8fc3, 0x140dd9041).
  virtual std::uint64_t SendGlobal() = 0;
  /// SR15NetAbilityActivate: 0x140dd906c, with (net, payload {handle, activated}, peer, global). Its R8 and R9 are zero; the binding passes them.
  virtual void SendActivate(std::uint8_t* net, const std::uint32_t* payload, std::uint64_t peer, std::uint64_t global) = 0;
  /// SR15NetAbilityCooldown: 0x140dd9006, with (net, payload {handle, cooldown}, peer, global). Its R8 and R9 are zero; the binding passes them.
  virtual void SendCooldown(std::uint8_t* net, const std::uint32_t* payload, std::uint64_t peer, std::uint64_t global) = 0;
};

/// The body of Enter(node): returns the status the game reads (-1 keeps the node in the frame loop, 0 otherwise). The node is the
/// game's object; its state and data are read and written in place, in the listing's order.
std::int64_t Enter(std::uint8_t* node, EnterOps& ops);

}  // namespace nevr_combat_item_use::cooldown_node
