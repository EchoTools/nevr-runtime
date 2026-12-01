// The PC binding of CR15NetHealBubbleCS::UpdateActiveHealBubble (docs/adr/0050-combat-message-schema.md section 10; ADR 0051 rule 3).
//
// Debt (ADR 0051 rule 5):
//   Debt: the body is REVIEW grade, not proven (src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp: strict 0.685,
//     masked 0.7077).
//   Rule departed from: ADR 0038 and ADR 0050 section 10: a hot path is fully reconstructed, and a reconstruction is proven before it
//     is kept.
//   Why: B008 row 7z. UpdateActiveHealBubble is a hot path (1110 instructions); OVERCHARGE needs its radius test, which a code cave at PC
//     RVA 0xd6dcc6 inside it served before this reconstruction (the body's header records the cave, and no code in this tree writes it),
//     and the full reconstruction is the way off that patch. The reconstruction is the only one the loop has, at REVIEW grade, until its
//     checker proves it.
//   Owner: nevr-pm.
//   What ends it: checker #518 holds R4 ACCEPT (B008 7z, v6.21.0).
//   Debt: a heal the body queues on the game space's deferred method queue is dropped. The body's queue is the Quest layout's (at +0x170
//     of the game space); the PC game space keeps its own queue at +0x338/+0x358 with its registration at +0x180, and the queue's Add
//     (0x140198b20) record layout is not read (the drone disable-component binding's gate names the same open item). The binding's
//     QueueFunctor stand-in answers a static functor and counts the drop, which the cutover logs (TakeDeferredDrops). The branch is taken
//     only when the game space's main-thread word (+0x368) is 0, and that word's value at this call is not established.
//   Rule departed from: ADR 0038 and ADR 0050 section 10: the replacement does what the game's function does.
//   Why: the queue's PC ABI is not read, and whether the branch is reachable needs a live run, which no recorded run has taken.
//   Owner: nevr-pm.
//   What ends it: the queue's Add ABI is read and QueueFunctor queues through it, or a live run shows the branch is never taken; then the
//     drops line and its counter go.
//   Debt: the ADR 0038 calls-per-frame measurement of 0x140d6d1d0 is not taken. The replacement installs under ADR 0051 rule 3 as the one
//     full replacement; ADR 0038 decision 4's measured cost of it is owed.
//   Rule departed from: ADR 0038 decision 4.
//   Why: the measurement needs a live game run, which no run recorded in this tree has taken.
//   Owner: nevr-pm.
//   What ends it: a live run's measurement (a 60 s window, calls per frame) recorded in docs/reference/overcharge-heal-bubble-pc-body.md,
//     within decision 3's thresholds. The row's scope also covers the install's Windows-only lines (the once-per-process latch, the
//     unresolved refusal, the live stacking-switch read and the refusal texts): no native test compiles heal_server_install.cpp, so the
//     build compiles them and that same live run's install line (`heal bubble update replaced`) is what shows them running.
//
// The body is src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp, kept byte for byte except at the cone seam this
// file supplies (ConeAllows, a departure written as debt under ADR 0051 rule 5 in that commit). This file includes it inside
// a namespace of its own and defines what the body needs from the PC build: the out-of-line functions it calls and the data it reads
// by address, each from the reads in docs/reference/overcharge-heal-bubble-pc-body.md. The install gate (CheckInstall) passes: no entry
// is open (the table it listed is closed). The install (heal_server_install.cpp) resolves the pinned VA, checks the live prologue and the
// stacking switch's word, attaches the detour and turns the component-virtual adapter on (SetPcVirtuals). No byte patch at 0xd6dcc6
// exists in this tree: that RVA is the cave the body's header records, kept here as a PC fact.
//
// This file includes no Windows header (ADR 0050 section 10), so the PatchDetour call and the resolution of the image base live in the
// install; the Rule 6 text of a refused install is built here (PrologueMismatchWarning) and logged there.
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

#include "combat/overcharge/cone_edge.h"
#include "runtime/combat/bindings/heal_server_entry.h"

namespace nevr_combat::binding_update_active_heal_bubble {

#include "combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp"

// ---- the OVERCHARGE link cone (combat/overcharge/cone_edge.h): the seam the body's radius test calls --------------------------
// The decision and its messages are cone_edge.h (kept, tested natively); this file supplies the game's data (the body passes the
// bubble, the owner's frame and the target) and the two sends. The axis is the shipped +z (the ini's [cone] axis, aim=head): the
// shipped build sets no aim=gun, so the aim is the owner's head. The client's own use, which gives a link its dr/seconds/rez, is
// the same ClientUse the heal entry fills (heal_marker.h); the cutover sets it (SetConeRoute). Until then no link marker is sent,
// which is what LinkMarker answers for a client with no use: the decision still holds the target out of the cone.
namespace {
// The component virtuals the body calls: IsComponentValid is PC slot 0x1c8 (FACT, heal_bubble_update_targets.h: CALL [RAX+0x1c8] at
// 0x140d664e9); ComponentOwner and ComponentOwnerGUID are at 0x1e0 and 0x1e8, the Quest numbering's (fire_bullet_local.cpp) eight bytes
// lower, and those two are NOT checked on PC: the install reads them before SetPcVirtuals(true). The binding reaches the object's PC slot
// itself; the flag is the install's, so a test or an uninstalled binding keeps the neutral stand-ins and never indirects through a
// reconstructed object's vtable.
// The net game's offset in CR15Game on PC (0x140113a90: MOV RAX,[RCX+0x8518]; RET).
constexpr std::size_t kPcNetGameOffset = 0x8518;
constexpr std::size_t kPcSlotBytes = sizeof(void*);
constexpr std::size_t kPcIsComponentValidSlot = 0x1c8 / kPcSlotBytes;
constexpr std::size_t kPcComponentGuidSlot = 0x1d0 / kPcSlotBytes;
constexpr std::size_t kPcComponentOwnerSlot = 0x1e0 / kPcSlotBytes;
constexpr std::size_t kPcComponentOwnerGuidSlot = 0x1e8 / kPcSlotBytes;
bool g_pc_virtuals = false;
// SetTargetInsideBubble's record layout (the packet's CONFIRMED rows): the bubble entry's target list at +0x58, 0x60-byte targets,
// the position at the target's +0x50 and the self flag at +0x5c.
constexpr std::size_t kPcTargetListOffset = 0x58;
constexpr std::size_t kPcTargetEntryStride = 0x60;
constexpr std::size_t kPcTargetPositionOffset = 0x50;
constexpr std::size_t kPcTargetSelfOffset = 0x5c;
constexpr std::size_t kPcHandleSystemOffset = 0x40;
constexpr std::size_t kPcHandleValueOffset = 0x48;

template <typename Fn>
Fn PcVirtual(const void* object, std::size_t slot) {
  const void* const* const vtable = *reinterpret_cast<const void* const* const*>(object);
  return reinterpret_cast<Fn>(const_cast<void*>(vtable[slot]));
}

std::uint32_t PackedHandle(const NRadEngine::SCompactPoolHandle& h) {
  std::uint32_t packed = 0;
  std::memcpy(&packed, &h, sizeof packed);
  return packed;
}

nevr_combat::overcharge::ConeLinks g_cones;
nevr_combat::overcharge::ClientUse g_no_use{};
nevr_combat::overcharge::ClientUse* g_client_use = nullptr;
void (*g_send_link)(const nevr_combat::overcharge::OverchargeLink&) = nullptr;
void (*g_send_unlink)(const nevr_combat::overcharge::OverchargeUnlink&) = nullptr;

std::uint64_t ConeNowMs() {
  using Clock = std::chrono::steady_clock;
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
}

// The heals the body queued on the game space's deferred method queue and the queue stand-in dropped (the debt row at the top). Atomic: the
// body runs on whatever thread the game calls it on, and the cutover reads and clears it on the game loop.
std::atomic<std::uint64_t> g_deferred_drops{0};
}  // namespace

// The install's seam for the component virtuals: on only when the body's gate has passed and the objects are the game's. Off, the neutrals
// above answer and no reconstructed vtable is indirected through. The slots: 0x1c8 is FACT (heal_bubble_update_targets.h:131,250); 0x1e0
// (ComponentOwner) and 0x1e8 (ComponentOwnerGUID) are the Quest numbering's (0x1e8 fire_bullet_local.cpp:5,108-109; 0x1f0 the body's own
// class) eight bytes lower, and the install reads them on PC before this is called.
void SetPcVirtuals(bool on) { g_pc_virtuals = on; }


// The cutover's seam: the two message sends and this client's use (the heal entry's ClientUse), set before the body installs.
void SetConeRoute(void (*sendLink)(const nevr_combat::overcharge::OverchargeLink&),
                  void (*sendUnlink)(const nevr_combat::overcharge::OverchargeUnlink&),
                  nevr_combat::overcharge::ClientUse* const clientUse) {
  g_send_link = sendLink;
  g_send_unlink = sendUnlink;
  g_client_use = clientUse;
}

namespace NRadEngine {
namespace NRadGame {

// True keeps the target in the bubble; false puts it outside, where the body's radius test drops it. A change of the target's sent
// state is the one message cone_edge.h names, sent through the cutover's sinks.
bool ConeAllows(const SR15NetHealBubbleCI& ci, const CTransfQ& owner, CR15NetDamageableCS* target, std::uint32_t targetHandle,
                const C3Vector& targetPosition) {
  nevr_combat::overcharge::ConeInput in;
  in.bubble = reinterpret_cast<std::uintptr_t>(&ci);
  in.radius = ci.healradius;
  in.head[0] = owner.position.x;
  in.head[1] = owner.position.y;
  in.head[2] = owner.position.z;
  in.orient[0] = owner.rotation.x;
  in.orient[1] = owner.rotation.y;
  in.orient[2] = owner.rotation.z;
  in.orient[3] = owner.rotation.w;
  in.target[0] = targetPosition.x;
  in.target[1] = targetPosition.y;
  in.target[2] = targetPosition.z;
  in.dcs = reinterpret_cast<std::uintptr_t>(target);
  in.index = targetHandle;
  nevr_combat::overcharge::ClientUse& use = g_client_use != nullptr ? *g_client_use : g_no_use;
  const nevr_combat::overcharge::ConeStep step = g_cones.Check(in, use, ConeNowMs());
  if (step.link.has_value() && g_send_link != nullptr) g_send_link(*step.link);
  if (step.unlink.has_value() && g_send_unlink != nullptr) g_send_unlink(*step.unlink);
  return step.ok;
}

}  // namespace NRadGame
}  // namespace NRadEngine

// ---- the pin: where the function is and the bytes the install checks -----------------------------------------------------------
// Read from the PC binary (not in the tree): echovr.exe, 35397120 bytes, sha256
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043 (the file the process-damage binding's listings were read from).
// Read with python3 and the struct module from the PE section table: the section holding RVA 0xd6d1d0 is `.text` (VirtualAddress
// 0x1000, PointerToRawData 0x400), so the file offset is 0xd6d1d0 - 0x1000 + 0x400 = 0xd6c5d0, and the 16 bytes there are the pin below.
// The instruction boundary: the 64 bytes at that offset, decoded with objdump -D -b binary -mi386:x86-64 -M intel, start instructions at
// +0x0 (mov rax,rsp), +0x3 (mov [rax+0x18],rbx), +0x7 (mov [rax+0x8],rcx), +0xb (push rbp), +0xc (push rsi), +0xd (push rdi),
// +0xe (push r12), +0x10 (push r13): the 16 bytes end on an instruction boundary and hold no RIP-relative operand or relative branch,
// so a trampoline copies them unchanged. The size is the length of the .pdata RUNTIME_FUNCTION entry for RVA 0xd6d1d0: it ends at
// RVA 0xd6e653, so 0xd6e653 - 0xd6d1d0 = 5251 bytes (the body's header says 5251 too).
inline constexpr std::uint64_t kImageBase = 0x140000000;
inline constexpr std::uint64_t kUpdateActiveHealBubbleRva = 0xd6d1d0;
inline constexpr std::uint64_t kUpdateActiveHealBubbleVa = kImageBase + kUpdateActiveHealBubbleRva;
inline constexpr std::uint32_t kUpdateActiveHealBubbleSize = 5251;
// The code cave at RVA 0xd6dcc6, inside the function, that the radius test served through before this reconstruction (the body's header
// records it; no code in this tree writes it).
inline constexpr std::uint64_t kRadiusTestCaveRva = 0xd6dcc6;
// The stacking switch the body reads as 0 (docs/reference/overcharge-heal-bubble-pc-body.md: 0x1416cbda0, file value 0; a runtime write
// is not established). The install reads this word and refuses the body when it is not the file's value.
inline constexpr std::uint64_t kStackingSwitchVa = 0x1416cbda0;
inline constexpr std::size_t kPrologueBytes = 16;
using Prologue = std::array<std::uint8_t, kPrologueBytes>;
inline constexpr Prologue kPrologue = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x18, 0x48, 0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54};
inline constexpr std::size_t kPrologueInstructionCount = 8;
// Offsets of the instruction starts within the function; the last is the first byte after the pin, so the pin ends on a boundary.
inline constexpr std::array<std::size_t, kPrologueInstructionCount> kPrologueInstructionStarts = {0x0, 0x3, 0x7, 0xb, 0xc, 0xd, 0xe, 0x10};
static_assert(kPrologueInstructionStarts.back() == kPrologueBytes, "the pin ends on an instruction boundary");
// The address the body's own constant names for UpdateActiveHealBubble.
inline constexpr std::uint64_t kBodyUpdateActiveHealBubbleVa = 0x140d6d1d0;
static_assert(kUpdateActiveHealBubbleVa == kBodyUpdateActiveHealBubbleVa, "R4: address");
static_assert(kRadiusTestCaveRva > kUpdateActiveHealBubbleRva && kRadiusTestCaveRva < kUpdateActiveHealBubbleRva + kUpdateActiveHealBubbleSize,
              "the radius-test cave is inside the function");

inline constexpr const char* kHookName = "CR15NetHealBubbleCS::UpdateActiveHealBubble";

// ---- the stand-ins the body links against ---------------------------------------------------------------------------------------
// None of these is read from the PC binary: each says what it does in place of the game's function.

// The two event names the body sends, with the PC values (docs/reference/overcharge-heal-bubble-pc-body.md: the healed event
// 0x9fe9183334399f50 at 0x1416d9ee8, the stopped-healing event 0xcbc52c1745f0d32a at 0x1416d9f18). Symbol() reads the aligned qword.
constexpr std::size_t kDataBlockBytes = 8;
constexpr std::size_t kDataAlign = 8;
alignas(kDataAlign) extern constexpr char DAT_02cb19da[kDataBlockBytes] = {
    static_cast<char>(0x50), static_cast<char>(0x9f), static_cast<char>(0x39), static_cast<char>(0x34),
    static_cast<char>(0x33), static_cast<char>(0x18), static_cast<char>(0xe9), static_cast<char>(0x9f)};
alignas(kDataAlign) extern constexpr char DAT_02cb1a03[kDataBlockBytes] = {
    static_cast<char>(0x2a), static_cast<char>(0xd3), static_cast<char>(0xf0), static_cast<char>(0x45),
    static_cast<char>(0x17), static_cast<char>(0x2c), static_cast<char>(0xc5), static_cast<char>(0xcb)};
// The merged statics (balance lock, table, settings key, occlusion flag names), with the PC values from
// docs/reference/overcharge-heal-bubble-pc-body.md: the settings key 0x11a8523ed4724ca7 (0x1420d3768) and the four occlusion flags
// (0x1420d3a30, 0x1420d3828, 0x1420d37a0, 0x1420d3960). The lock and table stay zero: the body's own walk finds no entry and asks
// CJsonConfigCS::Json, which answers the sentinel that calls the PC wrapper.
constexpr std::int64_t kPcBalanceSettingsKey = 0x11a8523ed4724ca7;
SHealBubbleStatics DAT_038af764 = {
    0, {}, nullptr, {}, {static_cast<std::int64_t>(0x11a8523ed4724ca7ULL)},
    {{static_cast<std::int64_t>(0xb63a88f5022867baULL)}, {static_cast<std::int64_t>(0xb63a88f5082262a7ULL)},
     {static_cast<std::int64_t>(0x6275f7f360d5455cULL)}, {static_cast<std::int64_t>(0x6275f7f36adf4041ULL)}}};

// The seams the cutover (and the test) set. Null means the stand-in answers neutrally.
struct PcFunctions {
  // CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam, PC 0x140cde8d0 (the body's header). The signature is the body's call shape; the
  // PC ABI of this callee was not read. Null: the table comes back empty, so the body visits no target.
  void (*find_all_targets_of_team)(NRadEngine::CTable<NRadEngine::SComponentGUID>& targets, unsigned short teamid,
                                   NRadEngine::CncaGameSpaceMT* gs, NRadEngine::CSymbol64 component);
  // The body's out-of-line callees, PC shapes from docs/reference/overcharge-heal-bubble-pc-body.md. The handle arguments are the packed
  // u32 the game's Win64 call passes (EDX/R8D); the return-pointer shapes pass the out pointer in RDX. Null: the neutral stand-in.
  NRadEngine::CncaGameSpaceMT* (*gamespace_mt)(const NRadEngine::CncaGameSpace* gs, std::int64_t id);
  int (*static_raycast_occluded)(const NRadEngine::CncaGameSpace* gs, const NRadEngine::C3Vector* a, const NRadEngine::C3Vector* b);
  void (*send_event_global)(const NRadEngine::CncaGameSpace* gs, std::int64_t symbol, const void* data, std::uint64_t size,
                            std::int64_t a4, std::uint64_t a5);
  NRadEngine::NRadGame::SR15NetUserId* (*user_id_from_net_id)(const NRadEngine::NRadGame::CR15NetGame* net,
                                                             NRadEngine::NRadGame::SR15NetUserId* out, std::uint64_t netid);
  NRadEngine::CPhTarget* (*primary_body)(const NRadEngine::CPhysicsCS* cs, NRadEngine::CPhTarget* out,
                                                   std::uint32_t handle);
  NRadEngine::CPhBody* (*resolve_body)(const NRadEngine::CPhTarget* target);
  NRadEngine::CTransfQ* (*local_to_world)(const NRadEngine::CTransformCS* cs, NRadEngine::CTransfQ* out, std::uint32_t hxform);
  float (*value)(const NRadEngine::NRadGame::CR15NetPropertyModifiersCS* cs, std::uint32_t handle, std::int64_t symbol, float def);
  void (*add_current_shield)(NRadEngine::NRadGame::CR15NetDamageableCS* cs, std::uint32_t handle, float amount, std::uint32_t healer);
  void (*set_target_outside_bubble)(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, std::uint32_t handle,
                                    const NRadEngine::CComponentHandle<NRadEngine::NRadGame::CR15NetHealBubbleTargetCS>* target);
  // The balance Boolean wrapper, PC 0x140ce4350: RCX = the settings key, RDX = the flag symbol, R8D = the default; ret EAX.
  int (*balance_boolean)(std::int64_t settings_key, std::int64_t flag, unsigned int def);
  // SetTargetInsideBubble's two game helpers (the body inlines the sequence; docs/reference/overcharge-heal-bubble-pc-body.md):
  // 0x140ce13b0 (entry, key)->index|-1 searches the entry's 0x60-byte targets at +0x58 over +0x658, and 0x140d46330
  // (CR15NetHealBubbleTargetCS's inside setter) walks the 0x20-byte slots at the target's +0x10 with the count at +0x140.
  std::int64_t (*find_target_entry)(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, std::uint32_t bubble_handle,
                                    const NRadEngine::CComponentHandle<NRadEngine::NRadGame::CR15NetHealBubbleTargetCS>* target);
  void (*set_inside_bubble)(void* target_system, std::uint32_t target_handle, const void* identity, std::uint32_t inside);
  // The component handle Find entry points (the six types, docs/reference/overcharge-heal-bubble-pc-body.md) and RefreshCache.
  // The by-actor variants take the SActor in R8; the by-GUID variants take the SActorGUID pointer.
  void (*find_team)(void* handle, NRadEngine::CncaGameSpaceMT* gs, NRadEngine::SActor actor, NRadEngine::CSymbol64 name);
  void (*find_actor)(void* handle, NRadEngine::CncaGameSpaceMT* gs, NRadEngine::SActor actor, NRadEngine::CSymbol64 name);
  void (*find_damageable)(void* handle, NRadEngine::CncaGameSpaceMT* gs, const NRadEngine::SActorGUID* guid, NRadEngine::CSymbol64 name);
  void (*find_target)(void* handle, NRadEngine::CncaGameSpaceMT* gs, NRadEngine::SActor actor, NRadEngine::CSymbol64 name);
  void (*find_modifiers)(void* handle, NRadEngine::CncaGameSpaceMT* gs, NRadEngine::SActor actor, NRadEngine::CSymbol64 name);
  void (*find_bubble)(void* handle, NRadEngine::CncaGameSpaceMT* gs, const NRadEngine::SActorGUID* guid, NRadEngine::CSymbol64 name);
  void (*refresh_cache)(const void* handle);
};
inline PcFunctions g_pc{};

// ---- the PC callees' pins --------------------------------------------------------------------------------------------------------
// Each function the body calls, its VA and the first 16 bytes at that address (read with ReVault's read_memory against echovr.exe,
// project echovr; docs/reference/overcharge-heal-bubble-pc-body.md carries the same VAs and shapes). The install resolves each and
// compares the live bytes with the pin before it keeps the address (ResolvePcCallees): a build whose bytes differ leaves the body off
// rather than calling an address whose content it has not seen. Two pins are equal byte for byte (Find<CR15NetActorCS> and
// Find<CR15NetPropertyModifiersCS>), so a prefix identifies a function's entry, not which of two twins it is; the VA is the identity.
inline constexpr std::size_t kCalleePrologueBytes = 16;
struct PcCalleePin {
  const char* name;
  std::uint64_t va;
  std::array<std::uint8_t, kCalleePrologueBytes> prologue;
  void (*set)(PcFunctions& functions, void* address);
};

inline void SetFindTeam(PcFunctions& f, void* p) { f.find_team = reinterpret_cast<decltype(f.find_team)>(p); }
inline void SetFindActor(PcFunctions& f, void* p) { f.find_actor = reinterpret_cast<decltype(f.find_actor)>(p); }
inline void SetFindDamageable(PcFunctions& f, void* p) { f.find_damageable = reinterpret_cast<decltype(f.find_damageable)>(p); }
inline void SetFindTarget(PcFunctions& f, void* p) { f.find_target = reinterpret_cast<decltype(f.find_target)>(p); }
inline void SetFindModifiers(PcFunctions& f, void* p) { f.find_modifiers = reinterpret_cast<decltype(f.find_modifiers)>(p); }
inline void SetFindBubble(PcFunctions& f, void* p) { f.find_bubble = reinterpret_cast<decltype(f.find_bubble)>(p); }
inline void SetRefreshCache(PcFunctions& f, void* p) { f.refresh_cache = reinterpret_cast<decltype(f.refresh_cache)>(p); }
inline void SetFindAllTargetsOfTeam(PcFunctions& f, void* p) {
  f.find_all_targets_of_team = reinterpret_cast<decltype(f.find_all_targets_of_team)>(p);
}
inline void SetGamespaceMt(PcFunctions& f, void* p) { f.gamespace_mt = reinterpret_cast<decltype(f.gamespace_mt)>(p); }
inline void SetStaticRaycastOccluded(PcFunctions& f, void* p) {
  f.static_raycast_occluded = reinterpret_cast<decltype(f.static_raycast_occluded)>(p);
}
inline void SetSendEventGlobal(PcFunctions& f, void* p) { f.send_event_global = reinterpret_cast<decltype(f.send_event_global)>(p); }
inline void SetUserIdFromNetId(PcFunctions& f, void* p) { f.user_id_from_net_id = reinterpret_cast<decltype(f.user_id_from_net_id)>(p); }
inline void SetPrimaryBody(PcFunctions& f, void* p) { f.primary_body = reinterpret_cast<decltype(f.primary_body)>(p); }
inline void SetResolveBody(PcFunctions& f, void* p) { f.resolve_body = reinterpret_cast<decltype(f.resolve_body)>(p); }
inline void SetLocalToWorld(PcFunctions& f, void* p) { f.local_to_world = reinterpret_cast<decltype(f.local_to_world)>(p); }
inline void SetValue(PcFunctions& f, void* p) { f.value = reinterpret_cast<decltype(f.value)>(p); }
inline void SetAddCurrentShield(PcFunctions& f, void* p) {
  f.add_current_shield = reinterpret_cast<decltype(f.add_current_shield)>(p);
}
inline void SetSetTargetOutsideBubble(PcFunctions& f, void* p) {
  f.set_target_outside_bubble = reinterpret_cast<decltype(f.set_target_outside_bubble)>(p);
}
inline void SetBalanceBoolean(PcFunctions& f, void* p) { f.balance_boolean = reinterpret_cast<decltype(f.balance_boolean)>(p); }
inline void SetFindTargetEntry(PcFunctions& f, void* p) { f.find_target_entry = reinterpret_cast<decltype(f.find_target_entry)>(p); }
inline void SetSetInsideBubble(PcFunctions& f, void* p) { f.set_inside_bubble = reinterpret_cast<decltype(f.set_inside_bubble)>(p); }

inline constexpr std::size_t kPcCalleeCount = 21;
inline constexpr std::array<PcCalleePin, kPcCalleeCount> kPcCallees = {{
    {"CComponentHandle<CTeamCS>::Find", 0x14016a830, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x48}, &SetFindTeam},
    {"CComponentHandle<CR15NetActorCS>::Find", 0x140cdd760, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}, &SetFindActor},
    {"CComponentHandle<CR15NetDamageableCS>::Find", 0x140cdd810, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x49}, &SetFindDamageable},
    {"CComponentHandle<CR15NetHealBubbleTargetCS>::Find", 0x140ce0090, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x48}, &SetFindTarget},
    {"CComponentHandle<CR15NetPropertyModifiersCS>::Find", 0x140cdd940, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}, &SetFindModifiers},
    {"CComponentHandle<CR15NetHealBubbleCS>::Find", 0x140c8e290, {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48}, &SetFindBubble},
    {"CComponentHandle::RefreshCache", 0x14011c8a0, {0x4c, 0x8b, 0xdc, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x58, 0x48}, &SetRefreshCache},
    {"CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam", 0x140cde8d0, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}, &SetFindAllTargetsOfTeam},
    {"CncaGameSpace::GameSpaceMT", 0x1404f3700, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x79, 0x08, 0x48, 0x8b}, &SetGamespaceMt},
    {"CncaGameSpace::StaticRaycastOccluded", 0x1405139d0, {0x48, 0x8b, 0x49, 0x08, 0x48, 0x8b, 0x01, 0x48, 0xff, 0xa0, 0x70, 0x02, 0x00, 0x00, 0xcc, 0xcc}, &SetStaticRaycastOccluded},
    {"CncaGameSpace::SendEventGlobal", 0x1405100a0, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x4c, 0x89, 0x4c, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x55}, &SetSendEventGlobal},
    {"CR15NetGame::UserIdFromNetId", 0x1401c9520, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x40, 0x49, 0x8b, 0xc0, 0x48, 0x8b, 0xfa}, &SetUserIdFromNetId},
    {"CPhysicsCS::PrimaryBody", 0x14044cc40, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xda}, &SetPrimaryBody},
    {"CPhTarget::ResolveBody", 0x140638830, {0x44, 0x8b, 0x49, 0x08, 0x41, 0x83, 0xf9, 0xff, 0x74, 0x3f, 0x8b, 0x41, 0x0c, 0x4c, 0x69, 0xc0}, &SetResolveBody},
    {"CTransformCS::ComputeLocalToWorldTransfQ", 0x1403c4470, {0x40, 0x53, 0x48, 0x83, 0xec, 0x50, 0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0xda}, &SetLocalToWorld},
    {"CR15NetPropertyModifiersCS::Value", 0x140d8ab80, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x40, 0x0f}, &SetValue},
    {"CR15NetDamageableCS::AddCurrentShield", 0x140ca6b90, {0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x70}, &SetAddCurrentShield},
    {"CR15NetHealBubbleCS::SetTargetOutsideBubble", 0x140d49080, {0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x8d, 0x6c}, &SetSetTargetOutsideBubble},
    {"Balance Boolean", 0x140ce4350, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x41, 0x8b, 0xf8, 0x48, 0x8b, 0xda}, &SetBalanceBoolean},
    {"find-or-insert the bubble's target entry", 0x140ce13b0, {0x40, 0x55, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x81}, &SetFindTargetEntry},
    {"the target's inside-bubble setter", 0x140d46330, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x4c, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x55}, &SetSetInsideBubble},
}};

// The install's resolution of the callee table: resolve(va) answers the live address or nullptr, matches(at, expected, count) compares the
// live bytes with the pin. Every callee must resolve and match; the table is filled only when all do (a partial fill would call some
// function through an address whose bytes were never seen). False means nothing was set, and the out parameters name the first that failed.
bool ResolvePcCallees(void* (*resolve)(std::uint64_t va), bool (*matches)(const void*, const std::uint8_t*, std::size_t),
                      const char** failedCallee, std::uint64_t* failedVa) {
  if (resolve == nullptr || matches == nullptr) return false;
  PcFunctions next{};
  for (const PcCalleePin& pin : kPcCallees) {
    void* const at = resolve(pin.va);
    if (at == nullptr || !matches(at, pin.prologue.data(), pin.prologue.size())) {
      if (failedCallee != nullptr) *failedCallee = pin.name;
      if (failedVa != nullptr) *failedVa = pin.va;
      return false;
    }
    pin.set(next, at);
  }
  g_pc = next;
  return true;
}

// What a team lookup answers in the stand-in: a team record whose flags name team 1 (flag bit 2), so the body's team id is 1.
inline constexpr std::uint32_t kStandinTeamFlags = 2;
inline constexpr std::uint16_t kStandinTeamId = 1;
inline constexpr std::uint32_t kInvalidUserIdValue = 0xffffffffu;

namespace NRadEngine {

void CMemBlock::Detach() noexcept {}
CMemBlock::CMemBlock(unsigned long long, unsigned long long, CAllocator*) noexcept : m_data(nullptr), m_flags(0) {}
CMemBlock::~CMemBlock() noexcept {}
CAllocator* CMemoryContext::CurrentPtr() noexcept { return nullptr; }

// Not established: the PC slots of the virtuals (IsComponentValid is 0x1c8 on PC, heal_bubble_update_targets.h). A component is
// invalid, owned by nobody.
// The three calls the body makes on a component system: through the object's PC slot once the install has set the flag, else the neutral
// answer (nothing installed, or a test's reconstructed object whose vtable is not the game's).
int CComponentSystem::IsComponentValid(SCompactPoolHandle h) const noexcept {
  if (!g_pc_virtuals) return 0;
  using Fn = int (*)(const void*, std::uint32_t);
  const Fn fn = PcVirtual<Fn>(this, kPcIsComponentValidSlot);
  return fn != nullptr ? fn(this, PackedHandle(h)) : 0;
}
void CComponentSystem::ComponentGUID() {}
void CComponentSystem::ComponentID() {}
SActor CComponentSystem::ComponentOwner(SCompactPoolHandle h) const noexcept {
  if (!g_pc_virtuals) return SActor{};
  using Fn = SActor* (*)(const void*, SActor*, std::uint32_t);
  const Fn fn = PcVirtual<Fn>(this, kPcComponentOwnerSlot);
  SActor out{};
  if (fn != nullptr) fn(this, &out, PackedHandle(h));
  return out;
}
SActorGUID CComponentSystem::ComponentOwnerGUID(SCompactPoolHandle h) const noexcept {
  if (!g_pc_virtuals) return SActorGUID{};
  using Fn = SActorGUID* (*)(const void*, SActorGUID*, std::uint32_t);
  const Fn fn = PcVirtual<Fn>(this, kPcComponentOwnerGuidSlot);
  SActorGUID out{};
  if (fn != nullptr) fn(this, &out, PackedHandle(h));
  return out;
}
void CComponentSystem::v00() {} void CComponentSystem::v01() {} void CComponentSystem::v02() {} void CComponentSystem::v03() {}
void CComponentSystem::v04() {} void CComponentSystem::v05() {} void CComponentSystem::v06() {} void CComponentSystem::v07() {}
void CComponentSystem::v08() {} void CComponentSystem::v09() {} void CComponentSystem::v10() {} void CComponentSystem::v11() {}
void CComponentSystem::v12() {} void CComponentSystem::v13() {} void CComponentSystem::v14() {} void CComponentSystem::v15() {}
void CComponentSystem::v16() {} void CComponentSystem::v17() {} void CComponentSystem::v18() {} void CComponentSystem::v19() {}
void CComponentSystem::v20() {} void CComponentSystem::v21() {} void CComponentSystem::v22() {} void CComponentSystem::v23() {}
void CComponentSystem::v24() {} void CComponentSystem::v25() {} void CComponentSystem::v26() {} void CComponentSystem::v27() {}
void CComponentSystem::v28() {} void CComponentSystem::v29() {} void CComponentSystem::v30() {} void CComponentSystem::v31() {}
void CComponentSystem::v32() {} void CComponentSystem::v33() {} void CComponentSystem::v34() {} void CComponentSystem::v35() {}
void CComponentSystem::v36() {} void CComponentSystem::v37() {} void CComponentSystem::v38() {} void CComponentSystem::v39() {}
void CComponentSystem::v40() {} void CComponentSystem::v41() {} void CComponentSystem::v42() {} void CComponentSystem::v43() {}
void CComponentSystem::v44() {} void CComponentSystem::v45() {} void CComponentSystem::v46() {} void CComponentSystem::v47() {}
void CComponentSystem::v48() {} void CComponentSystem::v49() {} void CComponentSystem::v50() {} void CComponentSystem::v51() {}
void CComponentSystem::v52() {} void CComponentSystem::v53() {} void CComponentSystem::v54() {} void CComponentSystem::v55() {}
void CComponentSystem::v56() {} void CComponentSystem::v57() {}

// The body's out-of-line callees, through the PC table (docs/reference/overcharge-heal-bubble-pc-body.md). Null answers the neutral
// value the body already handled before the install.
CncaGameSpaceMT* CncaGameSpace::GameSpaceMT(CSymbol64 id) const noexcept {
  if (g_pc.gamespace_mt == nullptr) return nullptr;
  return g_pc.gamespace_mt(this, id.value);
}
int CncaGameSpace::StaticRaycastOccluded(const C3Vector& a, const C3Vector& b) const noexcept {
  if (g_pc.static_raycast_occluded == nullptr) return 0;
  return g_pc.static_raycast_occluded(this, &a, &b);
}
void CncaGameSpace::SendEventGlobal(CSymbol64 symbol, const void* data, unsigned long long size, CSymbol64 a4, unsigned int a5) noexcept {
  if (g_pc.send_event_global == nullptr) return;
  g_pc.send_event_global(this, symbol.value, data, static_cast<std::uint64_t>(size), a4.value, static_cast<std::uint64_t>(a5));
}

CPhTarget CPhysicsCS::PrimaryBody(SCompactPoolHandle h) const noexcept {
  CPhTarget out{};
  if (g_pc.primary_body != nullptr) g_pc.primary_body(this, &out, PackedHandle(h));
  return out;
}
CPhBody* CPhTarget::ResolveBody() const noexcept {
  return g_pc.resolve_body != nullptr ? g_pc.resolve_body(this) : nullptr;
}
CTransfQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle hxform) const noexcept {
  CTransfQ out{};
  if (g_pc.local_to_world != nullptr) g_pc.local_to_world(this, &out, PackedHandle(hxform));
  return out;
}

int CJson::Boolean(CSymbol64 name, unsigned int def) const noexcept {
  if (g_pc.balance_boolean == nullptr) return static_cast<int>(def);
  return g_pc.balance_boolean(kPcBalanceSettingsKey, name.value, def);
}
CJson* CJsonConfigCS::Json(CSymbol64 symbol) noexcept {
  static CJson sentinel{};
  if (symbol.value != kPcBalanceSettingsKey) return nullptr;
  return &sentinel;
}

// The stacking switch's value in the PE file (docs/reference/overcharge-heal-bubble-pc-body.md: 0x1416cbda0; a runtime write is not
// established, and the install reads the live word before it enables the body).
const uint64_t kR14CombatHealBubbleStackingEnable = 0;

namespace NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid = {kInvalidUserIdValue};
// "Heal Mod", the PC value (docs/reference/overcharge-heal-bubble-pc-body.md: static 0x1420d39d8 = 0x3ee8951b69f28b62).
const CSymbol64 CR15NetPropertyModifiersCS::kHealModifier{0x3ee8951b69f28b62};

SR15NetUserId CR15NetGame::UserIdFromNetId(unsigned long long netid) noexcept {
  SR15NetUserId out = SR15NetUserId::kInvalid;
  if (g_pc.user_id_from_net_id != nullptr) g_pc.user_id_from_net_id(this, &out, static_cast<std::uint64_t>(netid));
  return out;
}
float CR15NetPropertyModifiersCS::Value(SCompactPoolHandle h, CSymbol64 symbol, float def) noexcept {
  if (g_pc.value == nullptr) return def;
  return g_pc.value(this, PackedHandle(h), symbol.value, def);
}

// FindAllTargetsOfTeam: the seam, or an empty table.
void CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam(CTable<SComponentGUID>& targets, unsigned short teamid, CncaGameSpaceMT* gs,
                                                     CSymbol64 component) noexcept {
  if (g_pc.find_all_targets_of_team == nullptr) {
    return;
  }
  g_pc.find_all_targets_of_team(targets, teamid, gs, component);
}

void CR15NetDamageableCS::AddCurrentShield(SCompactPoolHandle h, float amount, SR15NetUserId healer) noexcept {
  if (g_pc.add_current_shield == nullptr) return;
  g_pc.add_current_shield(this, PackedHandle(h), amount, healer.value);
}
void CR15NetHealBubbleCS::SetTargetInsideBubble(SCompactPoolHandle h, CComponentHandle<CR15NetHealBubbleTargetCS> target,
                                                const C3Vector& position, unsigned int self) noexcept {
  if (g_pc.find_target_entry == nullptr || g_pc.set_inside_bubble == nullptr || g_pc.refresh_cache == nullptr) return;
  // The body's inlined sequence (0x140d6dd82..0x140d6de79, docs/reference/overcharge-heal-bubble-pc-body.md): locate or reuse the
  // target's entry; -1 skips. The entry is the bubble's 0x60-byte target at [this+0xf8]+0x6c0*dataidx+0x58+0x60*index.
  const std::int64_t index = g_pc.find_target_entry(this, PackedHandle(h), &target);
  if (index < 0) return;
  SR15NetHealBubbleCI& entry = Get(h);
  auto* const slot = reinterpret_cast<std::uint8_t*>(&entry) + kPcTargetListOffset + index * kPcTargetEntryStride;
  std::memcpy(slot + kPcTargetPositionOffset, &position, sizeof position);
  *reinterpret_cast<std::uint32_t*>(slot + kPcTargetSelfOffset) = self;
  // The identity the setter takes is the bubble's ComponentGUID (vtable +0x1d0), 8-byte context + 16-byte id.
  NRadEngine::SComponentGUID identity{};
  using GuidFn = void (*)(const void*, void*, std::uint32_t);
  const GuidFn guid = PcVirtual<GuidFn>(this, kPcComponentGuidSlot);
  if (guid == nullptr) return;
  guid(this, &identity, PackedHandle(h));
  // The target's system and handle come from its refreshed cache: system +0x40, handle +0x48.
  g_pc.refresh_cache(&target);
  auto* const targetBytes = reinterpret_cast<std::uint8_t*>(&target);
  void* const system = *reinterpret_cast<void**>(targetBytes + kPcHandleSystemOffset);
  const std::uint32_t targetHandle = *reinterpret_cast<std::uint32_t*>(targetBytes + kPcHandleValueOffset);
  g_pc.set_inside_bubble(system, targetHandle, &identity, 1);
}
void CR15NetHealBubbleCS::SetTargetOutsideBubble(SCompactPoolHandle h, CComponentHandle<CR15NetHealBubbleTargetCS> target) noexcept {
  if (g_pc.set_target_outside_bubble == nullptr) return;
  g_pc.set_target_outside_bubble(this, PackedHandle(h), &target);
}

// PC's accessor is a load from the game at +0x8518 (docs/reference/overcharge-heal-bubble-pc-body.md: 0x140113a90 is MOV RAX,[RCX+0x8518]).
CR15NetGame* CR15Game::NetGameMT() const noexcept {
  return *reinterpret_cast<CR15NetGame* const*>(reinterpret_cast<const char*>(this) + kPcNetGameOffset);
}

}  // namespace NRadGame

// The team lookup answers a one-record team system whose flags name team kStandinTeamId: the body reads the team record unconditionally.
namespace {
CTeamCS* StandinTeamSystem() {
  static CTeamCS system{};
  static SHandleEntry map[1] = {{0, 0}};
  static STeamCI record[1] = {{0, kStandinTeamFlags, 0}};
  system.m_handlemap = map;
  system.m_data = record;
  return &system;
}
}  // namespace

// The PC Find entry points write the handle (docs/reference/overcharge-heal-bubble-pc-body.md). With the entry unset (an uninstalled
// binding, a test), the lookup leaves the head's space null, so Valid() is false; the system it names is a zeroed stand-in of its type
// (the body calls through it before it tests validity), except the team's, which carries its record.
template <typename T>
void CComponentHandle<T>::Find(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept {
  if constexpr (std::is_same_v<T, CTeamCS>) {
    if (g_pc.find_team != nullptr) {
      g_pc.find_team(this, gs, guid.actor, name);
      return;
    }
  } else if constexpr (std::is_same_v<T, NRadGame::CR15NetActorCS>) {
    if (g_pc.find_actor != nullptr) {
      g_pc.find_actor(this, gs, guid.actor, name);
      return;
    }
  } else if constexpr (std::is_same_v<T, NRadGame::CR15NetDamageableCS>) {
    if (g_pc.find_damageable != nullptr) {
      g_pc.find_damageable(this, gs, &guid, name);
      return;
    }
  } else if constexpr (std::is_same_v<T, NRadGame::CR15NetHealBubbleTargetCS>) {
    if (g_pc.find_target != nullptr) {
      g_pc.find_target(this, gs, guid.actor, name);
      return;
    }
  } else if constexpr (std::is_same_v<T, NRadGame::CR15NetPropertyModifiersCS>) {
    if (g_pc.find_modifiers != nullptr) {
      g_pc.find_modifiers(this, gs, guid.actor, name);
      return;
    }
  } else if constexpr (std::is_same_v<T, NRadGame::CR15NetHealBubbleCS>) {
    if (g_pc.find_bubble != nullptr) {
      g_pc.find_bubble(this, gs, &guid, name);
      return;
    }
  }
  m_head.space = nullptr;
  if constexpr (std::is_same_v<T, CTeamCS>) {
    m_tail.system = StandinTeamSystem();
    m_handle = SCompactPoolHandle{0, 0};
  } else {
    static T standin{};
    m_tail.system = &standin;
  }
}
template <typename T>
CComponentHandle<T>::CComponentHandle(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept {
  Find(gs, guid, name);
}
template <typename T>
void CComponentHandle<T>::RefreshCache() const noexcept {
  if (g_pc.refresh_cache != nullptr) g_pc.refresh_cache(this);
}

// The game's deferred queue has no PC entry here: the body's queue object is the Quest layout's, the PC queue's Add (0x140198b20) layout
// is not read, and the queue is never touched. The stand-in answers a static functor, so the body's queued heal is written to the static
// and dropped; the counter is the debt row's observable, and the cutover logs a rise.
template <class F>
F* CDeferredMethodQueue::QueueFunctor(void (*)(CDeferredMethodQueue&, char*)) noexcept {
  g_deferred_drops.fetch_add(1, std::memory_order_relaxed);
  static F standin{};
  return &standin;
}
template <class R, class C, class A, class B, class D>
void CDeferredMethodQueue::SFunctor3<R, C, A, B, D>::InvokeMethod(CDeferredMethodQueue&, char*) noexcept {}

}  // namespace NRadEngine

// ---- the install gate ------------------------------------------------------------------------------------------------------------

// The gate's open-entry count, and what closed the three it listed: (1) the component virtuals, whose PC slots and functions are read
// (docs/reference/overcharge-heal-bubble-pc-body.md) and which the adapter reaches behind SetPcVirtuals, which the install turns on; (2) the
// callees and data, whose addresses, shapes and values are read (the same doc) except the deferred queue, which is the debt row at the top
// and not a datum the install needs; (3) the calls per frame, which is the debt row at the top and needs a live run. The parameter stays so
// a future entry has one home.
inline constexpr std::size_t kUnestablishedCalleeCount = 0;

inline constexpr std::size_t kPrologueBytesChecked = kPrologueBytes;

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kPrologueBytesChecked when none
};

// The gate, before any write. `live` is the 16 bytes at the resolved target. `unestablished` is how many entries of
// kUnestablishedCallees the cutover has not closed (0 means all of them are closed).
inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished) {
  std::size_t first = kPrologueBytesChecked;
  for (std::size_t i = 0; i < kPrologueBytesChecked; ++i) {
    if (live[i] != kPrologue[i]) {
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

// The Rule 6 text of a refused install (docs/standards/logging.md, Rule 6): the hook's name, the target address, the expected and the
// actual bytes, the first byte that differs and what the player loses. The cutover seam logs it at Warning, tag NEVR.PATCH.
inline constexpr unsigned kNibbleBits = 4;
inline constexpr unsigned kNibbleMask = 0xf;
inline constexpr char kHexDigits[] = "0123456789abcdef";

inline std::string HexBytes(const std::uint8_t* bytes, std::size_t count) {
  std::string out;
  for (std::size_t i = 0; i < count; ++i) {
    out += kHexDigits[(bytes[i] >> kNibbleBits) & kNibbleMask];
    out += kHexDigits[bytes[i] & kNibbleMask];
  }
  return out;
}

inline std::string HexAddress(std::uint64_t value) {
  std::string digits;
  do {
    digits.insert(digits.begin(), kHexDigits[value & kNibbleMask]);
    value >>= kNibbleBits;
  } while (value != 0);
  return "0x" + digits;
}

inline std::string PrologueMismatchWarning(const std::uint8_t* live, std::size_t first_difference) {
  return std::string("[NEVR.PATCH] hook failed name=") + kHookName + " va=" + HexAddress(kUpdateActiveHealBubbleVa) +
         " expected=" + HexBytes(kPrologue.data(), kPrologueBytes) + " actual=" + HexBytes(live, kPrologueBytes) +
         " first_difference=" + std::to_string(first_difference) +
         "; the heal bubble's update is not replaced, so the game's own update runs and the combat core's radius test is not in force";
}

// The Rule 6 text for a callee whose live bytes are not the pin's: the pin's name and VA, the expected bytes from the table, and the
// live bytes the install read at the resolved address. A callee whose address did not resolve has no bytes to show, so the line says
// actual=unresolved instead of inventing them.
inline std::string CalleePinWarning(const char* name, std::uint64_t va, const std::uint8_t* live, std::size_t live_count) {
  const PcCalleePin* pin = nullptr;
  for (const PcCalleePin& candidate : kPcCallees) {
    if (candidate.va == va) {
      pin = &candidate;
      break;
    }
  }
  const std::string expected = pin != nullptr ? HexBytes(pin->prologue.data(), pin->prologue.size()) : std::string("unknown");
  const std::string actual = live != nullptr ? HexBytes(live, live_count) : std::string("unresolved");
  return std::string("[NEVR.PATCH] hook failed name=") + (name != nullptr ? name : "unknown callee") + " va=" + HexAddress(va) +
         " expected=" + expected + " actual=" + actual +
         "; the body's call cannot be wired, so the game's own update runs and the combat core's radius test is not in force";
}

// The Rule 6 text for the body's own address not resolving: the pinned VA, the expected prologue, and the reason there are no bytes.
inline std::string UnresolvedBodyWarning() {
  return std::string("[NEVR.PATCH] hook failed name=") + kHookName + " va=" + HexAddress(kUpdateActiveHealBubbleVa) +
         " expected=" + HexBytes(kPrologue.data(), kPrologueBytes) + " actual=unresolved" +
         "; the address does not resolve in this image, so the game's own update runs and the combat core's radius test is not in force";
}

// The detour, installed at the cutover in place of UpdateActiveHealBubble. It is a full replacement (ADR 0038 decision 3, ADR 0051
// rule 3): the body runs and the original is never called, so there is no trampoline. The Win64 convention gives the body's signature
// the PC shape: RCX = this, EDX = hhealbubble, XMM2 = dt (heal_bubble_update_targets.h, kCalleeUpdateActiveHealBubble).
inline void UpdateActiveHealBubbleDetour(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, NRadEngine::SCompactPoolHandle hhealbubble,
                                         float dt) {
  self->UpdateActiveHealBubble(hhealbubble, dt);
}

// The entry the install attaches (heal_server_entry.h): the same call with the PC shape's arguments as bytes. EDX carries the packed
// handle (the game's Win64 call passes it there; heal_bubble_update_targets.h), so the word is copied into the body's handle type.
void UpdateActiveHealBubbleDetour(void* self, std::uint32_t hhealbubble, float dt) {
  NRadEngine::SCompactPoolHandle handle;
  static_assert(sizeof handle == sizeof hhealbubble, "the PC handle is the packed 32-bit word");
  std::memcpy(&handle, &hhealbubble, sizeof handle);
  UpdateActiveHealBubbleDetour(static_cast<NRadEngine::NRadGame::CR15NetHealBubbleCS*>(self), handle, dt);
}

// The gate's data for the cutover seam (heal_server_entry.h). CheckInstall and PrologueMismatchWarning stay the one definition; these
// only expose them to the install, which is compiled apart.
std::uintptr_t UpdateActiveHealBubbleVa() { return static_cast<std::uintptr_t>(kUpdateActiveHealBubbleVa); }
std::size_t CalleePinBytes() { return kCalleePrologueBytes; }
std::size_t UpdateActiveHealBubblePrologueBytes() { return kPrologueBytes; }
const std::uint8_t* UpdateActiveHealBubblePrologue() { return kPrologue.data(); }
std::size_t UnestablishedCalleeCount() { return kUnestablishedCalleeCount; }
const char* HookName() { return kHookName; }
std::uint32_t UpdateActiveHealBubbleSize() { return kUpdateActiveHealBubbleSize; }

// The stacking switch: its pinned address, and whether a live word lets the body install (the file's value does, anything else does not).
std::uintptr_t StackingSwitchVa() { return static_cast<std::uintptr_t>(kStackingSwitchVa); }
bool StackingSwitchAllowsBody(std::uint64_t live) { return live == NRadEngine::kR14CombatHealBubbleStackingEnable; }

// The queued heals the queue stand-in dropped since the last read: the cutover's per-frame line.
std::uint64_t TakeDeferredDrops() { return g_deferred_drops.exchange(0); }

InstallGate CheckInstallGate(const std::uint8_t* live, std::size_t* firstDifference) {
  const InstallCheck check = CheckInstall(live, kUnestablishedCalleeCount);
  if (firstDifference != nullptr) *firstDifference = check.first_difference;
  switch (check.result) {
    case InstallResult::kInstall: return InstallGate::kPass;
    case InstallResult::kPrologueMismatch: return InstallGate::kPrologueMismatch;
    case InstallResult::kUnestablished: return InstallGate::kUnestablished;
  }
  return InstallGate::kUnestablished;
}

std::string PrologueRefusalText(const std::uint8_t* live, std::size_t firstDifference) {
  return PrologueMismatchWarning(live, firstDifference);
}

std::string CalleePinRefusalText(const char* name, std::uint64_t va, const std::uint8_t* live, std::size_t liveBytes) {
  return CalleePinWarning(name, va, live, liveBytes);
}

std::string UnresolvedBodyRefusalText() { return UnresolvedBodyWarning(); }

}  // namespace nevr_combat::binding_update_active_heal_bubble
