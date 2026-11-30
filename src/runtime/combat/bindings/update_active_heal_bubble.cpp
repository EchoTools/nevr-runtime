// The PC binding of CR15NetHealBubbleCS::UpdateActiveHealBubble (docs/adr/0050-combat-message-schema.md section 10; ADR 0051 rule 3).
//
// Debt (ADR 0051 rule 5):
//   Debt: the body is REVIEW grade, not proven (src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp: strict 0.685,
//     masked 0.7077).
//   Rule departed from: ADR 0038 and ADR 0050 section 10: a hot path is fully reconstructed, and a reconstruction is proven before it
//     is kept.
//   Why: B008 row 7z. UpdateActiveHealBubble is a hot path (1110 instructions); OVERCHARGE needs its radius test, which today is the
//     byte patch at PC RVA 0xd6dcc6 inside it, and the full reconstruction is the way off that patch. The reconstruction is the only
//     one the loop has, at REVIEW grade, until its checker proves it.
//   Owner: nevr-pm.
//   What ends it: checker #518 holds R4 ACCEPT (B008 7z, v6.21.0).
//
// The body is src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp, kept byte for byte except at the cone seam this
// file supplies (ConeAllows, a departure written as debt under ADR 0051 rule 5 in that commit). This file includes it inside
// a namespace of its own and defines what the body needs from the PC build: the out-of-line functions it calls and the data it reads
// by address. Every one of them is a stand-in that does nothing or answers neutrally: no PC ABI of a callee was read for this seam, and
// the table kUnestablishedCallees names each open item. The install gate (CheckInstall) refuses while the table is not empty.
//
// Inert: nothing in the tree installs this binding, and the byte patch at 0xd6dcc6 stays. The cutover seam that installs the detour
// is the one that closes the table. This file includes no Windows header (ADR 0050 section 10), so the PatchDetour call and the
// resolution of the image base live in the cutover seam; the Rule 6 text of a refused install is built here (PrologueMismatchWarning)
// and logged there.
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

#include "combat/overcharge/cone_edge.h"
#include "runtime/combat/bindings/heal_server_entry.h"

namespace binding_update_active_heal_bubble {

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
// The radius test the byte patch replaces today (a code cave at RVA 0xd6dcc6, inside the function). It stays until the cutover.
inline constexpr std::uint64_t kRadiusTestCaveRva = 0xd6dcc6;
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

// Not established: the PC address of the stacking switch was not read; it is off.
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

template <class F>
F* CDeferredMethodQueue::QueueFunctor(void (*)(CDeferredMethodQueue&, char*)) noexcept {
  static F standin{};
  return &standin;
}
template <class R, class C, class A, class B, class D>
void CDeferredMethodQueue::SFunctor3<R, C, A, B, D>::InvokeMethod(CDeferredMethodQueue&, char*) noexcept {}

}  // namespace NRadEngine

// ---- the install gate ------------------------------------------------------------------------------------------------------------

// The callees and data the body needs on PC whose address, ABI, slot or value has not been read. The gate refuses while any is listed.
struct UnestablishedCallee {
  const char* what;
  const char* reason;
};
inline constexpr std::size_t kUnestablishedCalleeCount = 3;
inline constexpr std::array<UnestablishedCallee, kUnestablishedCalleeCount> kUnestablishedCallees = {{
    {"the virtual slots of IsComponentValid, ComponentOwner and ComponentOwnerGUID",
     "read: +0x1c8 IsComponentValid (0x140331990 damageable / 0x1403319d0 the other three), +0x1e0 ComponentOwner 0x1402d52b0 and +0x1e8 ComponentOwnerGUID 0x1402d52e0 on all four classes (docs/reference/overcharge-heal-bubble-pc-body.md). The adapter uses those slots behind SetPcVirtuals; this entry closes with the install seam."},
    {"the deferred method queue (QueueFunctor) and the data DAT_02cb19da, DAT_02cb1a03, kR14CombatHealBubbleStackingEnable, SR15NetUserId::kInvalid",
     "the two event names are supplied (the PC qwords), kR14CombatHealBubbleStackingEnable is 0 by the PE file, and kInvalid is 0xffffffff; the deferred queue's PC layout and the statics' runtime values are the doc's unread items."},
    {"calls per frame (ADR 0038 measurement)", "not measured: a hot path by the debt row; owed to the cutover seam."},
}};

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

// The detour, installed at the cutover in place of UpdateActiveHealBubble. It is a full replacement (ADR 0038 decision 3, ADR 0051
// rule 3): the body runs and the original is never called, so there is no trampoline. The Win64 convention gives the body's signature
// the PC shape: RCX = this, EDX = hhealbubble, XMM2 = dt (heal_bubble_update_targets.h, kCalleeUpdateActiveHealBubble).
inline void UpdateActiveHealBubbleDetour(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, NRadEngine::SCompactPoolHandle hhealbubble,
                                         float dt) {
  self->UpdateActiveHealBubble(hhealbubble, dt);
}

// The gate's data for the cutover seam (heal_server_entry.h). CheckInstall and PrologueMismatchWarning stay the one definition; these
// only expose them to the install, which is compiled apart.
std::uintptr_t UpdateActiveHealBubbleVa() { return static_cast<std::uintptr_t>(kUpdateActiveHealBubbleVa); }
std::size_t UpdateActiveHealBubblePrologueBytes() { return kPrologueBytes; }
const std::uint8_t* UpdateActiveHealBubblePrologue() { return kPrologue.data(); }
std::size_t UnestablishedCalleeCount() { return kUnestablishedCalleeCount; }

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

}  // namespace binding_update_active_heal_bubble
