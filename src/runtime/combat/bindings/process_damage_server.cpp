// The PC binding of CR15NetDamageableCS::ProcessDamageServer (docs/adr/0050-combat-message-schema.md section 10; ADR 0051 rule 3).
//
// The body is src/combat/overcharge/process_damage_server.cpp, the nevr-giveyouup ACCEPT import, kept byte for byte. This file
// includes it inside a namespace of its own and defines the things the body needs from the PC build: the data the body reads by
// address, the out-of-line functions it calls, and the adapters that turn each call into the call the PC binary makes. The PC
// address and fact that each adapter follows is cited at the adapter. Each was read off-tree from echovr.exe (sha256
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043) at the address it names, outside this tree, and is not
// checked in this tree.
//
// Inert: nothing in the tree installs this binding. The install gate below (CheckInstall) refuses to install while a PC callee
// the body makes is not established (the table kUnestablishedCallees names each one and its reason), and the cutover seam that
// installs the detour is the one that reads them. Until then g_pc is all null, so every adapter does nothing.
//
// This file includes no Windows header: the body must not see windows.h (ADR 0050 section 10), so the PatchDetour call, the
// Rule 6 log of an install and the PC image base live in the cutover seam, which passes the resolved function pointers in g_pc.
#include <array>
#include "nevr/printf_format.h"
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

#include "combat/overcharge/process_damage_server_targets.h"

namespace nevr_combat::binding_process_damage_server {

#include "combat/overcharge/process_damage_server.cpp"

// ---- the PC values the body reads by address (each read off-tree from echovr.exe at the address named, not checked in this tree)
// Each DAT_ array holds, little-endian, the CSymbol64 value the PC binary holds at the address named in its comment. The body
// reads them as `*(CSymbol64*)(addr & ~7)`, so the array's bytes are the value. Bytes below are written from the value; the test
// file reads each back and compares it with the listed value.

// DAT_032cf5c4: EmitOnShieldsDestroyed; PC 0x141ca6278, value 0x056e33d8cedc6a80 (in 0x140ccffa0).
alignas(8) const char DAT_032cf5c4[8] = {'\x80', '\x6a', '\xdc', '\xce', '\xd8', '\x33', '\x6e', '\x05'};
// DAT_032cf5f0: EmitOnDeath; PC 0x141ca62a8, value 0xa4c9beeed373373e (in 0x140ccf3a0).
alignas(8) const char DAT_032cf5f0[8] = {'\x3e', '\x37', '\x73', '\xd3', '\xee', '\xbe', '\xc9', '\xa4'};
// DAT_032cf611: the per-hit event, sent last; PC 0x141ca6250, value 0xd7c8d476f727e09a (in 0x140ccf310).
alignas(8) const char DAT_032cf611[8] = {'\x9a', '\xe0', '\x27', '\xf7', '\x76', '\xd4', '\xc8', '\xd7'};
// DAT_032c9968: the kill event's type; PC 0x141cb3e80, value 0x39e39f1e25f38162 (5th argument of SendEventGlobal, size 0x30).
alignas(8) const char DAT_032c9968[8] = {'\x62', '\x81', '\xf3', '\x25', '\x1e', '\x9f', '\xe3', '\x39'};
// DAT_032c99b5: the damaged event's type; PC 0x141cb3ed8, value 0x4cb6adb3f92330be (5th argument, size 0x20).
alignas(8) const char DAT_032c99b5[8] = {'\xbe', '\x30', '\x23', '\xf9', '\xb3', '\xad', '\xb6', '\x4c'};
// DAT_02cb19b1: the kill event's name; PC 0x1416d9eb8, value 0xafe628092d712412 (2nd argument, size 0x30).
alignas(8) const char DAT_02cb19b1[8] = {'\x12', '\x24', '\x71', '\x2d', '\x09', '\x28', '\xe6', '\xaf'};
// DAT_02cb1987: the damaged event's name; PC 0x1416d9e88, value 0x943402535a6dae4c (2nd argument, size 0x20).
alignas(8) const char DAT_02cb1987[8] = {'\x4c', '\xae', '\x6d', '\x5a', '\x53', '\x02', '\x34', '\x94'};

// DAT_032c997a: the DEATH log format; PC 0x141cb3ea0, the same bytes (WriteLog level 2, 0x140d29bea).
const char DAT_032c997a[] = "[DAMAGEABLE][DEATH][%s][%s][%d][%s][%.2f,%.2f,%.2f]";
// DAT_032c99c8: the table-full log format; PC 0x141cb3f00, the same bytes (WriteLog level 4, 0x140d29d07).
const char DAT_032c99c8[] = "[CR15NetDamageableCS](ProcessDamageServer): Max damage types exceeded";

// DAT_038af970: the "head" body part. PC: a bss global at 0x1420d3618, set at static init from the symbol at 0x1416cef8f; it
// holds 0xc8c33e4832761fb4 (= CSymbol64("head"); read off-tree from echovr.exe at 0x1416cef8f and 0x1420d3618, not checked in
// this tree). The test checks the constant against the hash function and the PC value.
constexpr std::int64_t kHeadSymbolValue = static_cast<std::int64_t>(0xc8c33e4832761fb4ull);
const int64_t DAT_038af970 = kHeadSymbolValue;

// DAT_032c7650: the invalid SActorGUID, 14 bytes of ff then 00 00. PC builds the same 16 bytes by immediates in the out-of-line
// helper 0x1401c76f0 on the failed id-check path (read off-tree from echovr.exe at 0x1401c776c..0x1401c777d, not checked in this
// tree): gameSpace -1, actor index -1, generation 0xffff, uid 0xffff.
constexpr std::uint16_t kPcInvalidActorIndex = 0xffff;
constexpr std::uint16_t kPcInvalidActorGeneration = 0xffff;
constexpr std::uint32_t kPcInvalidActorUid = 0x0000ffff;
alignas(16) const NRadEngine::SActorGUID DAT_032c7650 = {
    ~std::uint64_t{0}, {static_cast<std::int16_t>(kPcInvalidActorIndex), kPcInvalidActorGeneration, kPcInvalidActorUid}};

// SR15NetUserId::kInvalid: the dword at PC 0x141ffcea0, ff ff ff ff, the value UserId writes on a miss (0x1401c937e) and the
// owner check compares against (0x140d09e23). Read off-tree from echovr.exe, not in this tree.
constexpr std::uint32_t kInvalidUserIdValue = 0xffffffffu;

// SPeer::kAllPeers: the qword at PC 0x142025f28, fd ff ff ff ff ff ff ff, the peer the PC passes to Broadcast at 0x140d29ad5 ->
// 0x140d29af4. Read off-tree from echovr.exe, not in this tree, not re-read here. It is not ~0: PC 0x142025f38 holds ~0, the
// invalid peer, and the PC Broadcast returns without sending to it (0x140c566f3..0x140c5670f). src/abi/echovr.h names the same
// four values (Peer_Self, Peer_AllPeers, Peer_SelfAndAllPeers, Peer_InvalidPeer).
constexpr std::uint64_t kPcAllPeers = 0xFFFFFFFFFFFFFFFDull;

// CBroadcaster::kReliable: the qword at PC 0x141ccfb90, ff x8, the flags the PC passes at 0x140d29ae0. Read off-tree from
// echovr.exe, not in this tree.
constexpr std::uint64_t kPcReliable = 0xFFFFFFFFFFFFFFFFull;

// kR15MaxDamageTypes: PC 0x1416cc1c8, a read-only qword of value 0x10 (read off-tree from echovr.exe at 0x1416cc1c8, not checked
// in this tree).
constexpr std::uint64_t kPcMaxDamageTypes = 0x10;

// ---- the PC vtable slots the body's three virtual calls must reach ---------------------------------------------------------
// The body declares CComponentSystem's virtuals in the Quest order, so its calls read vtable offsets 0x1d0 (IsComponentValid),
// 0x1e0 (ComponentID) and 0x1e8 (ComponentOwner). On PC each of the three is 8 bytes lower. Each was read off-tree from echovr.exe
// at a call site, not in this tree:
//   IsComponentValid 0x1c8: MOV RBX,[RAX+0x1c8] at 0x140128b4c, CALL RBX at 0x140128b5e (CComponentHandle::IsValid 0x140128b20),
//     EDX = the handle; the cache refresh calls the same slot at 0x14011caff.
//   ComponentID 0x1d8: CALL [RAX+0x1d8] at 0x140ccffcb (the event wrapper 0x140ccffa0), RDX = the result, R8D = the handle; the
//     result's actor is at +0 and its type at +8.
//   ComponentOwner 0x1e0: MOV R9,[RAX+0x1e0] at 0x140d2981e, CALL R9 at 0x140d29839, RDX = the result, R8D = the handle.
// On PC the two that return a struct return it through a pointer in RDX, with the handle in R8D, and return that pointer in RAX.
inline constexpr std::size_t kPcSlotIsComponentValid = 0x1c8;
inline constexpr std::size_t kPcSlotComponentID = 0x1d8;
inline constexpr std::size_t kPcSlotComponentOwner = 0x1e0;
inline constexpr std::size_t kVtableEntryBytes = sizeof(void*);

// ---- the PC functions the adapters call. Set by the cutover seam; null until then (the binding is inert). ---------------------
// Each member's comment names the listing the call's ABI was read from (the Win64 convention: RCX, RDX, R8, R9, then the stack).
struct PcFunctions {
  // CncaGameSpace::SendEventGlobal, PC 0x1405100a0. Read from the call sites 0x140d29aa5 and 0x140d29c87: RCX = the game space
  // (this), RDX = the event symbol, R8 = the payload, R9 = its size, [RSP+0x20] = the type symbol, [RSP+0x28] = the flags.
  void (*send_event_global)(void* self, std::uint64_t event, const void* data, std::uint64_t size, std::uint64_t type,
                            unsigned int flags);
  // NWriteLog::WriteLog, PC 0x1400ebe50. Read from the call sites 0x140d29bea and 0x140d29d07: ECX = the level, EDX = the channel,
  // R8 = the format, then the variadic arguments, as the body passes them.
  void (*write_log)(unsigned int level, std::uint64_t channel, const char* format, ...) NEVR_PRINTF_CHANNEL;
  // CR15NetGame::UserName, PC 0x1401c9a20. Read from the call sites 0x140d29b0c and 0x140d29b78: RCX = the net game (this),
  // EDX = the user id, RAX = the name.
  const char* (*user_name)(const void* self, std::uint32_t id);
  // CR15NetGame::UserId, PC 0x1401c92d0 (read off-tree from its own listing): RCX = the net game, RDX = the result
  // (`MOV [RSI],EAX` at 0x1401c938e), R8 = a pointer to the SActorGUID; RAX = RDX. Called at 0x140d29863 and, inside the owner
  // check 0x140d09db0, at 0x140d09e13.
  std::uint32_t* (*user_id)(const void* self, std::uint32_t* out, const void* guid);
  // CR15NetGame::Broadcast, PC 0x140c566c0 (read off-tree from its own listing, its one caller is 0x140d29af9): RCX = the net
  // game, RDX = the message, R8 = the extra bytes, R9 = their size, [RSP+0x28 at entry] = the peer, [RSP+0x30 at entry] = the
  // flags. It returns nothing the caller reads.
  void (*broadcast)(void* self, const void* message, const void* extra, std::uint64_t extra_size, std::uint64_t peer,
                    std::uint64_t flags);
  // CncaGameSpace::SendComponentEventGlobal, PC 0x140510060 (read off-tree from its own listing and from the three wrappers
  // 0x140ccffa0, 0x140ccf3a0, 0x140ccf310): RCX = the game space, RDX = the event symbol, R8 = the SActor by value (8 bytes),
  // R9 = the component type symbol, [RSP+0x20] = the flags dword (1 at each wrapper).
  void (*send_component_event_global)(void* self, std::uint64_t event, std::uint64_t actor, std::uint64_t type,
                                      unsigned int flags);
  // CncaGameSpace::GlobalClock, PC 0x1404f3950 (read off-tree): `MOV RAX,[0x1420a00e8]; RET`. It reads no argument; the caller
  // sets RCX = the game space (0x140d29e25), and this binding passes it the same way.
  const void* (*global_clock)(const void* self);
  // CSymbol64::String, PC 0x1400d0a40 (read off-tree from its own listing, called at 0x140d29ba9): RCX = the symbol's address,
  // RAX = the text.
  const char* (*symbol_string)(const void* symbol);
  // The CComponentHandle<CTransformCS> constructor, PC 0x140141e50 (read off-tree, called at 0x140d299bd): RCX = the handle,
  // RDX = the game space, R8 = a pointer to the SActorGUID, R9 = the CSymbol64 by value; RAX = RCX.
  void* (*construct_handle)(void* handle, void* space, const void* guid, std::uint64_t name);
  // CComponentHandle::RefreshCache, PC 0x14011c8a0 (read off-tree, called at 0x140d299d3 and 0x140d299e5): RCX = the handle; it
  // writes the handle's cached system (+0x40), index (+0x48) and stamp (+0x38) and returns nothing the caller reads.
  void (*refresh_cache)(void* handle);
  // CTransformCS::ComputeLocalToWorldTransfQ, PC 0x1403c4470 (read off-tree, called at 0x140d299f6): RCX = the transform system,
  // RDX = the 0x20-byte result, R8W = the handle; RAX = RDX.
  void* (*compute_local_to_world)(const void* self, void* out, std::uint32_t handle);
};
inline PcFunctions g_pc{};

// ---- the PC layouts: the body's structs must have these sizes and offsets (each read off-tree from echovr.exe at the
// instruction named beside it, not checked in this tree) ---------------------------------------------------------------------
// The tests compare the body's structs with these values, so a change to either one fails a named case.
namespace pc_layout {
// Game space and users. [this+0x80] is m_gameSpace and [this+0xb8] m_netGame (read at 0x140d29b0c's RCX); the rest are read in
// the same listing.
constexpr std::size_t kThisGameSpace = 0x80;
constexpr std::size_t kThisNetGame = 0xb8;
constexpr std::size_t kThisProps = 0xc0;
constexpr std::size_t kThisHandleTable = 0xd0;
constexpr std::size_t kThisRows = 0x100;
// The row (CI). Stride 0xb8 (IMUL R14,RDX,0xb8 at 0x140d297b4); flags at +2; the pools; the timestamp; the table and its count.
constexpr std::size_t kRowStride = 0xb8;
constexpr std::size_t kRowFlags = 0x2;
constexpr std::size_t kRowShield = 0x1c;
constexpr std::size_t kRowHealth = 0x20;
constexpr std::size_t kRowTimestamp = 0x24;
constexpr std::size_t kRowDamageTable = 0x70;
constexpr std::size_t kRowDamageTableCount = 0xa0;
constexpr std::size_t kRowLastHitGun = 0xb0;
// The stats record (CD). Stride 0x38 (0x140d297c0); the two caps.
constexpr std::size_t kStatsStride = 0x38;
constexpr std::size_t kStatsMaxShield = 0x20;
constexpr std::size_t kStatsMaxHealth = 0x24;
// The user records. m_users starts at 0x63558; the team slot is at +0x94 of a 0xa8-byte record (0x635ec + slot*0xa8, 0x140d29b57).
constexpr std::size_t kUsersBase = 0x63558;
constexpr std::size_t kUserTeamSlot = 0x94;
constexpr std::size_t kUserRecordBytes = 0xa8;
// The user slots: SUserSlot{slot, generation}[16] at +0x138 of the net game (read off-tree: CMP word [R8+R9*4+0x13a] at
// 0x140d29b3d is the generation, MOVZX EAX, word [R8+R9*4+0x138] at 0x140d29b48 the slot, R8 = m_netGame).
constexpr std::size_t kNetGameUserSlots = 0x138;
// The events. The killed event is 0x30 bytes (MOV R9D,0x30 at 0x140d29a28) and its washeadshot word sits at +0x24 (the store
// at RBP-0x24, 0x140d29a48..0x140d29a6a); the damaged event is 0x20 bytes (0x140d29c3f).
constexpr std::size_t kKilledEventBytes = 0x30;
constexpr std::size_t kKilledWasHeadshot = 0x24;
constexpr std::size_t kDamagedEventBytes = 0x20;
// The broadcast message (read off-tree, the stores before 0x140d29af9): 0x18 bytes, the game space id at +0, the damage type at
// +8, the killed user at +0x10, the killer at +0x14.
constexpr std::size_t kPlayerKilledBytes = 0x18;
constexpr std::size_t kPlayerKilledDamageType = 0x8;
constexpr std::size_t kPlayerKilledKilledId = 0x10;
constexpr std::size_t kPlayerKilledKillerId = 0x14;
// ComponentID's result: the actor at +0 (0x140cd0002) and the type at +8 (0x140ccffdc).
constexpr std::size_t kComponentIdType = 0x8;
// The transform handle: the system at +0x40 and the index at +0x48 (0x140128b38, 0x140128b58); the transform result is 0x20 bytes
// with the position at +0x10 (0x140d299fb).
constexpr std::size_t kHandleSystem = 0x40;
constexpr std::size_t kHandleIndex = 0x48;
constexpr std::size_t kTransformBytes = 0x20;
constexpr std::size_t kTransformPosition = 0x10;
}  // namespace pc_layout

// ---- the slot proxy --------------------------------------------------------------------------------------------------------
// The body calls IsComponentValid, ComponentID and ComponentOwner as C++ virtuals, so GCC reads them at the Quest offsets of
// whatever vtable the object carries. The game's objects carry the PC vtable, where those offsets hold other functions. So the
// body never runs on a game object: it runs on a proxy, an object of the body's own type built by this binding (so its vtable is
// the one GCC made from the body's class, with the body's own numbering), preceded by a pointer to the game object it stands
// for. The body's virtuals are defined below for that vtable: each one finds the game object and calls the function the PC
// vtable holds at the PC slot, in the PC's calling shape. The body's text is not changed.
//
// The damageable proxy is a copy of the game object's fields after its vtable pointer (the detour makes it; the body only reads
// those fields, and writes through the row and table pointers they hold, which are the game's). The transform proxy carries no
// fields: the body reads none of CTransformCS. RefreshCache, which is the only place a transform system pointer enters the body,
// puts it in.
template <typename T>
struct SlotProxy {
  void* real;                                 // the game object this proxy stands for
  alignas(T) unsigned char object[sizeof(T)];  // the body's object, built here by placement new
};

// The game object a proxy stands for. Defined only for a proxy made by this file: `self` is the object member of a SlotProxy.
inline void* RealOf(const void* self) {
  void* real = nullptr;
  std::memcpy(&real, static_cast<const unsigned char*>(self) - sizeof(void*), sizeof(real));
  return real;
}

// The function the PC vtable of `real` holds at `slot`: the game object's first word points at its vtable, an array of code
// addresses.
template <typename Fn>
Fn PcSlot(const void* real, std::size_t slot) {
  void* const* table = nullptr;
  std::memcpy(&table, real, sizeof(table));
  return reinterpret_cast<Fn>(table[slot / kVtableEntryBytes]);
}

using PcIsComponentValid = int (*)(const void* self, std::uint32_t handle);
using PcStructResult = void* (*)(const void* self, void* out, std::uint32_t handle);

// The body's CComponentSystem virtuals other than the three it calls. The body calls none of them, so a call to one is counted
// here and does nothing; the tests read the count.
inline std::atomic<std::uint32_t> g_unexpected_virtual_calls{0};
inline void NoteUnexpectedVirtualCall() { g_unexpected_virtual_calls.fetch_add(1, std::memory_order_relaxed); }

namespace NRadEngine {
void CComponentSystem::v00() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v01() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v02() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v03() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v04() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v05() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v06() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v07() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v08() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v09() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v10() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v11() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v12() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v13() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v14() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v15() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v16() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v17() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v18() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v19() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v20() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v21() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v22() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v23() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v24() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v25() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v26() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v27() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v28() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v29() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v30() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v31() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v32() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v33() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v34() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v35() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v36() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v37() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v38() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v39() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v40() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v41() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v42() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v43() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v44() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v45() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v46() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v47() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v48() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v49() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v50() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v51() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v52() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v53() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v54() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v55() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v56() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::v57() { NoteUnexpectedVirtualCall(); }
void CComponentSystem::ComponentGUID() { NoteUnexpectedVirtualCall(); }

// The three the body calls, each on a proxy: the PC slot of the game object's vtable, in the PC shape.
int CComponentSystem::IsComponentValid(SCompactPoolHandle hdamage) const {
  const void* real = RealOf(this);
  return PcSlot<PcIsComponentValid>(real, kPcSlotIsComponentValid)(real, hdamage.value);
}

SComponentID CComponentSystem::ComponentID(SCompactPoolHandle hdamage) const {
  const void* real = RealOf(this);
  SComponentID out{};
  PcSlot<PcStructResult>(real, kPcSlotComponentID)(real, &out, hdamage.value);
  return out;
}

SActor CComponentSystem::ComponentOwner(SCompactPoolHandle hdamage) const {
  const void* real = RealOf(this);
  SActor out{};
  PcSlot<PcStructResult>(real, kPcSlotComponentOwner)(real, &out, hdamage.value);
  return out;
}
}  // namespace NRadEngine

// The transform proxy of this thread. RefreshCache puts each transform system the body sees behind it.
template <typename T>
SlotProxy<T>& TransformProxy() {
  static_assert(offsetof(SlotProxy<T>, object) == sizeof(void*), "RealOf reads the word just before the object");
  thread_local SlotProxy<T> proxy{};
  return proxy;
}

// ---- the call adapters (the body's calls, mapped to the PC calls) ---------------------------------------------------------

// The body's `NWriteLog::WriteLog` is variadic and the PC WriteLog is too, but C++ cannot forward `...` to another variadic
// function. The body makes exactly two calls, one per format pointer above, so the adapter reads the arguments of each call and
// passes them on in the PC order. A call with any other format is refused: nothing is written, and the binding writes no line
// of its own (the body's log lines are the PC ones).
namespace NRadEngine::NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
  if (g_pc.write_log == nullptr) {
    return;
  }
  va_list args;
  va_start(args, format);
  if (format == DAT_032c99c8) {
    g_pc.write_log(static_cast<unsigned int>(level), channel, format);
  } else if (format == DAT_032c997a) {
    // Order of the body's arguments: killer name, victim name, team slot (uint16, promoted to int), gun name, x, y, z.
    const char* killer = va_arg(args, const char*);
    const char* victim = va_arg(args, const char*);
    const int team = va_arg(args, int);
    const char* gun = va_arg(args, const char*);
    const double x = va_arg(args, double);
    const double y = va_arg(args, double);
    const double z = va_arg(args, double);
    g_pc.write_log(static_cast<unsigned int>(level), channel, format, killer, victim, team, gun, x, y, z);
  }
  va_end(args);
}
}  // namespace NRadEngine::NWriteLog

namespace NRadEngine {

// PC 0x1400d0a40 (see PcFunctions::symbol_string): the symbol's address in RCX, the text in RAX.
const char* CSymbol64::String() const {
  if (g_pc.symbol_string == nullptr) {
    return "";
  }
  return g_pc.symbol_string(this);
}

// The body's CMemory::Fill zeroes the table entry's reserved word. This is the body's own helper; no PC address is involved.
void CMemory::Fill(void* dst, unsigned char value, unsigned long long size) { std::memset(dst, value, size); }

const SPeer SPeer::kAllPeers = {kPcAllPeers};
const uint64_t CBroadcaster::kReliable = kPcReliable;
const uint64_t kR15MaxDamageTypes = kPcMaxDamageTypes;

void CncaGameSpace::SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type,
                                    unsigned int flags) {
  if (g_pc.send_event_global == nullptr) {
    return;
  }
  g_pc.send_event_global(this, static_cast<std::uint64_t>(event.value), data, size, static_cast<std::uint64_t>(type.value),
                         flags);
}

// PC 0x140510060 (see PcFunctions::send_component_event_global). The SActor goes by value in R8, as its 8 bytes.
void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags) {
  if (g_pc.send_component_event_global == nullptr) {
    return;
  }
  static_assert(sizeof(SActor) == sizeof(std::uint64_t), "the PC passes the SActor as one 8-byte register");
  std::uint64_t actor_bits = 0;
  std::memcpy(&actor_bits, &actor, sizeof(actor_bits));
  g_pc.send_component_event_global(this, static_cast<std::uint64_t>(event.value), actor_bits,
                                   static_cast<std::uint64_t>(component.value), flags);
}

// PC 0x1404f3950 (see PcFunctions::global_clock). The body reads the 64-bit counter at +0x28 and scales it by 1e-6, as the PC
// does (MOV RCX,[RAX+0x28] at 0x140d29e46, MULSS by 1.0e-6f from 0x1416cceec, read off-tree). The clock is the game's, read at
// run time; with no PC function set it is a zeroed stand-in.
namespace {
CClock g_unestablished_clock{};
}  // namespace
const CClock* CncaGameSpace::GlobalClock() const {
  if (g_pc.global_clock == nullptr) {
    return &g_unestablished_clock;
  }
  return static_cast<const CClock*>(g_pc.global_clock(this));
}

// PC 0x14011c8a0 (see PcFunctions::refresh_cache). The PC refresh reads and writes the game's own pointer at +0x40, so the
// transform proxy is taken out before it runs and put back after (see SlotProxy).
template <typename T>
void CComponentHandle<T>::RefreshCache() const {
  auto* self = const_cast<CComponentHandle<T>*>(this);
  SlotProxy<T>& proxy = TransformProxy<T>();
  if (static_cast<void*>(self->m_system) == static_cast<void*>(proxy.object)) {
    self->m_system = static_cast<T*>(proxy.real);
  }
  if (g_pc.refresh_cache != nullptr) {
    g_pc.refresh_cache(self);
  }
  if (self->m_system != nullptr) {
    proxy.real = self->m_system;
    self->m_system = new (proxy.object) T;
  }
}

// The body's out-of-line helper for a component handle (asm label: the C2 constructor). PC 0x140141e50 (see
// PcFunctions::construct_handle). With no PC function set, the handle is the PC's invalid one (no space, no system, index 0xffff).
constexpr std::uint32_t kInvalidHandleIndex = 0xffff;
void ConstructHandle(CComponentHandle<CTransformCS>*, CncaGameSpaceMT*, const SActorGUID&, CSymbol64) __asm__(
    "_ZN10NRadEngine16CComponentHandleINS_12CTransformCSEEC2EPNS_15CncaGameSpaceMTERKNS_10SActorGUIDENS_9CSymbol64E");
void ConstructHandle(CComponentHandle<CTransformCS>* self, CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name) {
  if (g_pc.construct_handle == nullptr) {
    self->m_space = nullptr;
    self->m_system = nullptr;
    self->m_handle = SCompactPoolHandle{kInvalidHandleIndex};
    return;
  }
  g_pc.construct_handle(self, space, &guid, static_cast<std::uint64_t>(name.value));
}

// PC 0x1403c4470 (see PcFunctions::compute_local_to_world). `this` is the transform proxy RefreshCache made.
CTransformQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle hdamage) const {
  CTransformQ out{};
  if (g_pc.compute_local_to_world == nullptr) {
    return out;
  }
  g_pc.compute_local_to_world(RealOf(this), &out, hdamage.value);
  return out;
}

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P, unsigned long long, const C&, const Q&) {}  // Not established: see kUnestablishedCallees.

template <typename T>
void CTable<T>::Insert(unsigned long long, const T*, unsigned long long) {}  // Not established: see kUnestablishedCallees.

}  // namespace NRadEngine

namespace NRadEngine::NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid = {kInvalidUserIdValue};

// PC 0x1401c92d0 (see PcFunctions::user_id). With no PC function set, every actor is no user.
SR15NetUserId CR15NetGame::UserId(SActorGUID guid) const {
  if (g_pc.user_id == nullptr) {
    return SR15NetUserId::kInvalid;
  }
  std::uint32_t out = SR15NetUserId::kInvalid.value;
  g_pc.user_id(this, &out, &guid);
  return SR15NetUserId{out};
}

SActorGUID CR15NetGame::UserActor(unsigned short) const { return SActorGUID{}; }  // Not established: see kUnestablishedCallees.

// PC 0x1401c9a20, read at the two UserName call sites (see PcFunctions::user_name).
const char* CR15NetGame::UserName(SR15NetUserId id) const {
  if (g_pc.user_name == nullptr) {
    return "";
  }
  return g_pc.user_name(this, id.value);
}

// PC 0x140c566c0 (see PcFunctions::broadcast), the PlayerKilled instantiation: its one caller is this function, so the body's
// one Broadcast is the only one this adapter takes.
template <typename T>
void CR15NetGame::Broadcast(const T& message, const void* extra, unsigned long long extraSize, SPeer peer,
                            unsigned long long flags) {
  static_assert(std::is_same_v<T, SR15NetDamageablePlayerKilled>, "PC 0x140c566c0 is the PlayerKilled broadcast only");
  if (g_pc.broadcast == nullptr) {
    return;
  }
  g_pc.broadcast(this, &message, extra, extraSize, peer.value, flags);
}

}  // namespace NRadEngine::NRadGame

}  // namespace nevr_combat::binding_process_damage_server

namespace nevr_combat::binding_process_damage_server {

// ---- the entry and the install gate ----------------------------------------------------------------------------------------

// What is still open on PC: a callee whose address, ABI or call shape has not been read, a check or measurement not made, and
// a statement of the body's that is known to be wrong for PC. The install gate refuses while any is listed here. Each reason
// says what would close it. Keep this table in step with the adapters above.
struct UnestablishedCallee {
  const char* what;
  const char* reason;
};
// The number of entries in kUnestablishedCallees below: one for each callee, check, measurement or wrong statement still open.
inline constexpr std::size_t kUnestablishedCalleeCount = 7;
inline constexpr std::array<UnestablishedCallee, kUnestablishedCalleeCount> kUnestablishedCallees = {{
    {"CR15NetGame::UserActor (PC 0x1401c76f0)",
     "the PC helper takes the user id in R8D and checks its slot itself (CMP R8W,0x10 at 0x1401c7701), but the body calls it with "
     "the slot it found. Closed by an adapter that passes the PC the id, or rebuilds the slot path (the copy from net+0x180 + "
     "slot*0x250 and the call 0x140363610, whose ABI is not read), with a test."},
    {"CTable::Insert (inlined on PC at 0x140d29d3d..0x140d29e05)",
     "the PC has no out-of-line insert to call: it grows the table (0x1400d6c50), moves the tail (0x1400d0170) and fills the slot "
     "inline. Closed by an Insert written from that block once its move bounds and direction are read, with a test."},
    {"the Sort template (PC 0x1400d1660)",
     "its address and arguments are read (RCX items, RDX count, R8 and R9 comparator objects), but not the comparison it applies "
     "nor its size (512 is inferred from its frame). Closed by reading its comparison against the body's signed key order, then "
     "an adapter and a test."},
    {"the install's prologue check covers 16 bytes",
     "the targets header's 16 bytes end inside PUSH R15 (41 57); byte 17 is 0x57 (read off-tree). Closed by a 17-byte prologue in "
     "process_damage_server_targets.h and its test."},
    {"calls per frame (ADR 0038 measurement)", "not measured: no echovr.exe on the build machine, and no run. Owed to the cutover seam."},
    {"KNOWN-WRONG #2852: src/combat/overcharge/process_damage_server.cpp:216",
     "the body's comment says the PC kill broadcast is {gamespace, killedid, killerid}; the PC message carries the damage type "
     "at +8 as the Quest one does (the stores before 0x140d29af9, read off-tree). The body's struct is right for PC. Closed by a "
     "re-import of the body whose comment says so."},
    {"KNOWN-WRONG #2852: src/combat/overcharge/process_damage_server.cpp:247",
     "the body's comment says the PC user record is 176 bytes with teamslot at +156; the PC record is 0xa8 bytes with teamslot at "
     "+0x94 (0x635ec + slot*0xa8 at 0x140d29b57, read off-tree). The body's struct is right for PC. Closed by a re-import of the "
     "body whose comment says so."},
}};

inline constexpr std::size_t kPrologueBytesChecked = nevr_combat_overcharge::kPrologueBytes;

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kPrologueBytesChecked when none
};

// The gate, before any write. `live` is the 16 bytes at the resolved target. `unestablished` is how many entries of
// kUnestablishedCallees the cutover has closed (0 means all of them), counted by the caller, which owns the table's state.
inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished) {
  std::size_t first = kPrologueBytesChecked;
  for (std::size_t i = 0; i < kPrologueBytesChecked; ++i) {
    if (live[i] != nevr_combat_overcharge::kProcessDamageServerPrologue[i]) {
      first = i;
      break;
    }
  }
  if (first != kPrologueBytesChecked) {
    return {InstallResult::kPrologueMismatch, first};
  }
  if (unestablished != 0) {
    return {InstallResult::kUnestablished, first};
  }
  return {InstallResult::kInstall, first};
}

// The detour, installed at the cutover in place of ProcessDamageServer. It is a full replacement (ADR 0038 decision 3, ADR 0051
// rule 3): the body runs and the original is never called, so there is no trampoline. The Win64 convention gives the body's
// signature the PC shape. EDX = hdamage (MOVZX EDX,DX at 0x140d297a5) and XMM2 = damage (MOVAPS XMM7,XMM2 at 0x140d297ad) are
// recorded in process_damage_server_targets.h. Read off-tree from echovr.exe, not checked in this tree: RCX = this (MOV R12,RCX at
// 0x140d297a0), R9 = dmgtype (MOV RDI,R9 at 0x140d29796), and the fifth argument on the stack, bodyparthit ([RBP+0x100],
// compared at 0x140d29a4f).
// The body runs on a proxy of `self` (see SlotProxy), so its three virtual calls reach the PC slots of the game's vtable.
inline void ProcessDamageServerDetour(NRadEngine::NRadGame::CR15NetDamageableCS* self, NRadEngine::SCompactPoolHandle hdamage,
                                      float damage, NRadEngine::CSymbol64 dmgtype, NRadEngine::CSymbol64 bodyparthit) {
  using Damageable = NRadEngine::NRadGame::CR15NetDamageableCS;
  static_assert(offsetof(SlotProxy<Damageable>, object) == sizeof(void*), "RealOf reads the word just before the object");
  SlotProxy<Damageable> proxy;
  proxy.real = self;
  Damageable* body_this = new (proxy.object) Damageable;
  std::memcpy(proxy.object + sizeof(void*), reinterpret_cast<const unsigned char*>(self) + sizeof(void*),
              sizeof(Damageable) - sizeof(void*));
  body_this->ProcessDamageServer(hdamage, damage, dmgtype, bodyparthit);
}

}  // namespace nevr_combat::binding_process_damage_server
