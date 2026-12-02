// PC binding of CR15NetAutoTargetCS::FireBulletLocal (ADR 0050 section 10). The body is src/combat/drone/fire_bullet_local.cpp,
// kept byte for byte: this file includes it inside a namespace of its own, after the standard headers and the prelude, and
// supplies what the PC build needs and the body does not carry:
//   - the three data labels the body reads (DAT_03283F1F, DAT_032CEFED, DAT_032CA58A), defined here with the values the PC image
//     holds at their PC addresses (the PC instructions named below read them);
//   - DAT_02C2F960, which has no PC global: PC stores target = ~0 as an immediate and takes the shooter from NetId. The adapter
//     values below stand in for the global; the body stores NetId into the shooter before any read of it;
//   - the callees the body declares and does not define. Each is routed through g_pc, which is null until the cutover
//     sets it, and each stub does nothing while its pointer is null. One callee is bound by address,
//     CTransformCS::ComputeLocalToWorldTransfQ at 0x1403C4470 (its ABI is read at its call site, drone_muzzle_targets.h). The
//     rest are listed in kUnestablished, with the reason each has no PC address or no ABI, and CheckInstall refuses while any
//     of them is open.
//
// The PC function is 0x140CE2550, 1185 bytes (nevr_drone_muzzle::kPcTargets.fireBulletLocal, drone_muzzle_targets.h). The PC
// instructions that read the data labels are 0x140CE25B8 (DAT_03283F1F, through the tagged address 0x141C46A07), 0x140CE28A0
// (DAT_032CEFED, through the tagged address 0x141CA66B7) and 0x140CE25FB (DAT_032CA58A, the log string at 0x141CA6B40).
//
// Inert: nothing in the tree installs this binding. The switch that installs it is the cutover, which is not part of this change.
// The stock code at 0x140CE2550 is the one owner of that address until then (ADR 0039).
//
// Debt: the entries of kUnestablished (19: 17 callees and 2 data values) have no PC address, no ABI or no value in
// drone_muzzle_targets.h. The table is tracked by #2851 (milestone v6.20.0). It ends when every kUnestablished entry has its PC address and ABI
// (or value) read and pinned, and the binding calls it.
//
// The vtable layout: the body declares ComponentID and ComponentOwner at the Quest offsets, and the PC binary keeps them at other
// offsets. The two calls are tracked by #2861 (KNOWN-WRONG, below); the constants and the slot shim below are their PC side.
#include <array>
#include "nevr/printf_format.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <type_traits>

#include "combat/drone/drone_muzzle_targets.h"
#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_fire_bullet_local {

// ---- the data labels: PC addresses and values (the PC instructions named in the header read them) ---------------------------
// The body reads DAT_03283F1F through a tagged address and the mask `& ~7`, so the symbol sits at the address below (its tagged form
// is 0x141C46A07, loaded by the instruction at 0x140CE25B8). DAT_032CEFED is read the same way, by the instruction at 0x140CE28A0
// (tagged 0x141CA66B7).
inline constexpr std::uint64_t kPcDat03283f1f = 0x141C46A00ULL;
inline constexpr std::uint64_t kPcDat032cefed = 0x141CA66B0ULL;
inline constexpr std::uint64_t kPcDat032ca58a = 0x141CA6B40ULL;
// The 8-byte values the PC image holds at those addresses. Each equals the Quest value of its label.
inline constexpr std::uint64_t kValueDat03283f1f = 0x48037CDE0E07C1B2ULL;
inline constexpr std::uint64_t kValueDat032cefed = 0x41552625C376E30EULL;

// ---- DAT_02C2F960: the adapter values (no PC global; PC stores these in the message as it builds it) --------------------------
inline constexpr std::uint64_t kAdaptedTarget = ~0ULL;  // PC 0x140CE2917: MOV qword ptr [RBP+0x10],-0x1 (target = -1)
inline constexpr std::uint64_t kAdaptedShooter = 0ULL;  // Quest's placeholder; PC stores the NetId result (0x140CE299C) instead

// The layout of the data labels: a symbol is one 8-byte word, the body's masked read needs that word aligned to its size, and
// DAT_02C2F960 holds the two words of the adapter.
inline constexpr std::size_t kSymbolBytes = 8;
inline constexpr std::size_t kSymbolAlign = 8;
inline constexpr std::size_t kAdapterWords = 2;
inline constexpr std::size_t kAdapterAlign = 16;
// The all-ones user id that SR15NetUserId::kInvalid is given below. Its PC value is not read (kUnestablished).
inline constexpr std::uint32_t kUnestablishedInvalidUser = 0xffffffffU;
inline constexpr std::size_t kByteTextBytes = 3;  // two hex digits and the terminating NUL
inline constexpr std::size_t kVaTextBytes = 16;   // "0x" and up to 9 hex digits, and the terminating NUL

// The data labels the body names. Each is defined here before the body is included, so the body's extern declarations refer to these
// objects. The bytes are little-endian, and the symbols are aligned so the body's masked read finds them whole.
// They live in NRadEngine, where the body declares its externs (the body's own namespace NRadEngine block).
namespace NRadEngine {
alignas(kSymbolAlign) const char DAT_03283f1f[kSymbolBytes] = {'\xb2', '\xc1', '\x07', '\x0e', '\xde', '\x7c', '\x03', '\x48'};
alignas(kSymbolAlign) const char DAT_032cefed[kSymbolBytes] = {'\x0e', '\xe3', '\x76', '\xc3', '\x25', '\x26', '\x55', '\x41'};
const char DAT_032ca58a[] = "No available bullets of type '%s'; add more to their pool";
alignas(kAdapterAlign) const std::uint64_t DAT_02c2f960[kAdapterWords] = {kAdaptedTarget, kAdaptedShooter};
}  // namespace NRadEngine

// The body, unchanged.
#include "combat/drone/fire_bullet_local.cpp"

// ---- the PC functions the body's callees reach. Null until the cutover sets them; each stub below does nothing while its pointer is
// null, so the binding is inert. The signatures are the body's, with `this` passed explicitly.
struct PcCallees {
    // Bound by address: CTransformCS::ComputeLocalToWorldTransfQ at 0x1403C4470 (nevr_drone_muzzle::kPcTargets.transformCall).
    // Its ABI is read at the call site: rcx = the transform component, rdx = the 32-byte result, r8d = the handle.
    void (*compute_local_to_world)(const NRadEngine::CTransformCS* self, NRadEngine::CTransfQ* out, std::uint32_t handle);
    // The routed callees (kUnestablished names what each one lacks).
    const char* (*symbol_string)(const NRadEngine::CSymbol64* self);
    void (*write_log)(std::uint32_t level, unsigned long long channel, const char* format, const char* arg);
    NRadEngine::CncaGameSpaceMT* (*get_st)(NRadEngine::CncaGameSpace* self);
    void* (*game_mt)(const NRadEngine::CncaGameSpace* self);
    void* (*available_pooled_actors)(const NRadEngine::CncaGameSpace* self, NRadEngine::CSymbol64 type);
    NRadEngine::SActorGUID (*allocate_pooled_actor)(NRadEngine::CncaGameSpace* self, NRadEngine::CSymbol64 type);
    void (*world_teleport)(NRadEngine::CncaGameSpace* self, NRadEngine::SActor actor, NRadEngine::CTransfQ transform,
                           std::uint32_t reason);
    void (*send_component_event_global)(NRadEngine::CncaGameSpace* self, NRadEngine::CSymbol64 event, NRadEngine::SActor actor,
                                        NRadEngine::CSymbol64 component, unsigned int flags);
    NRadEngine::SCompactPoolHandle (*find_internal)(bool bullet, NRadEngine::CncaGameSpaceMT* game_space,
                                                    NRadEngine::SActor actor, NRadEngine::CSymbol64 type);
    void (*refresh_cache)(bool bullet);
    void (*actor_ctor)(const NRadEngine::CncaGameSpaceMT* game_space, const NRadEngine::SActorGUID& guid,
                       NRadEngine::CSymbol64 type);
    void (*set_bullet_owner)(NRadEngine::NRadGame::CR15NetBulletCS* self, NRadEngine::SCompactPoolHandle bullet,
                             NRadEngine::NRadGame::SR15NetUserId owner);
    void (*fire_bullet)(NRadEngine::NRadGame::CR15NetBulletCS* self, NRadEngine::SCompactPoolHandle bullet,
                        NRadEngine::SCompactPoolHandle gun, float speed, const NRadEngine::CQuaternion& rotation,
                        const NRadEngine::C3Vector& direction, unsigned int arg5, unsigned int arg6);
    NRadEngine::SPeer (*server)(const NRadEngine::NRadGame::CR15NetGame* self);
    void (*broadcast)(NRadEngine::NRadGame::CR15NetGame* self, const void* message, const void* payload,
                      unsigned long long payload_size, NRadEngine::SPeer peer, unsigned long long flags);
    NRadEngine::NRadGame::CR15NetGame* (*net_game_mt)(const NRadEngine::NRadGame::CR15Game* self);
};
inline PcCallees g_pc{};

// ---- the vtable slots of ComponentID and ComponentOwner ----------------------------------------------------------------------------
// The body declares both at the Quest offsets (body lines 108 and 109), and its calls at body lines 454-455 and 468 dispatch through
// those offsets.
// KNOWN-WRONG #2861: the body's two calls still dispatch through the Quest offsets (ComponentID at +0x1e0, ComponentOwner at +0x1e8),
// and the PC slots below are read but not reached by them. The install gate refuses while the open entry for those calls is open.
// The PC call sites are read in the ReVault disassembly of echovr.exe (the function at 0x140CE2550): CALL qword ptr [RAX + 0x1d8] at
// 0x140CE2883 and 0x140CE289A (ComponentID), and CALL qword ptr [RAX + 0x1e0] at 0x140CE2955 (ComponentOwner). RAX is the object's
// vtable: MOV RAX,[R14] at 0x140CE286F (first ComponentID call), 0x140CE2897 (second ComponentID call) and 0x140CE294B (ComponentOwner).
inline constexpr std::size_t kQuestSlotComponentId = 0x1e0;    // the body's declaration (body line 108)
inline constexpr std::size_t kQuestSlotComponentOwner = 0x1e8;  // the body's declaration (body line 109)
inline constexpr std::size_t kPcSlotComponentId = 0x1d8;        // PC call sites 0x140CE2883 and 0x140CE289A
inline constexpr std::size_t kPcSlotComponentOwner = 0x1e0;     // PC call site 0x140CE2955

// The PC shim. The body's calls cannot be re-pointed from the binding: they dispatch through the vtable the object holds, at the Quest
// offsets. The only route is a shim that calls the PC slot instead, given the PC vtable (the object's first word as the PC build
// holds it). The shim is written here; nothing calls it in this change, because the body's calls reach it only once the cutover installs
// a shim vtable on the auto-target object, and that install is not part of this change.
inline const void* PcVtableSlot(const void* const* pc_vtable, std::size_t pc_offset) {
    return pc_vtable[pc_offset / sizeof(void*)];
}
// The PC signatures of the two slots. The call sites set RCX to the object, RDX to the hidden result and R8D to the handle.
using PcComponentIdFn = void (*)(const void* self, NRadEngine::SComponentID* out, std::uint32_t handle);
using PcComponentOwnerFn = void (*)(const void* self, NRadEngine::SActor* out, std::uint32_t handle);

// ---- the callee stubs. Each one routes the body's call through g_pc; with the pointer null it does nothing (and returns a zero). ----

namespace NRadEngine {

const char* CSymbol64::String() const {
    return g_pc.symbol_string != nullptr ? g_pc.symbol_string(this) : nullptr;
}

// UNESTABLISHED (kUnestablished): the PC value is not read. The body flags its Broadcast with this value, and that send is routed and null.
const unsigned long long CBroadcaster::kReliable = 0ULL;

namespace NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
    if (g_pc.write_log == nullptr) {
        return;
    }
    va_list args;
    va_start(args, format);
    const char* arg = va_arg(args, const char*);
    va_end(args);
    g_pc.write_log(static_cast<std::uint32_t>(level), channel, format, arg);
}
}  // namespace NWriteLog

CncaGameSpaceMT* CncaGameSpace::GetST() {
    return g_pc.get_st != nullptr ? g_pc.get_st(this) : nullptr;
}

void* CncaGameSpace::GameMT() const {
    return g_pc.game_mt != nullptr ? g_pc.game_mt(this) : nullptr;
}

void* CncaGameSpace::AvailablePooledActors(CSymbol64 type) const {
    return g_pc.available_pooled_actors != nullptr ? g_pc.available_pooled_actors(this, type) : nullptr;
}

SActorGUID CncaGameSpace::AllocatePooledActor(CSymbol64 type) {
    if (g_pc.allocate_pooled_actor == nullptr) {
        return SActorGUID{};
    }
    return g_pc.allocate_pooled_actor(this, type);
}

void CncaGameSpace::WorldTeleport(SActor actor, CTransfQ transform, EComponentTeleportReason reason) {
    if (g_pc.world_teleport != nullptr) {
        g_pc.world_teleport(this, actor, transform, static_cast<std::uint32_t>(reason));
    }
}

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags) {
    if (g_pc.send_component_event_global != nullptr) {
        g_pc.send_component_event_global(this, event, actor, component, flags);
    }
}

CTransfQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle handle) const {
    CTransfQ out{};
    if (g_pc.compute_local_to_world != nullptr) {
        g_pc.compute_local_to_world(this, &out, handle.m_value);
    }
    return out;
}

template <typename T>
CComponentHandle<T>::CComponentHandle(CncaGameSpaceMT* gameSpace, const SActorGUID& guid, CSymbol64 type) : CComponentHandle() {
    if (g_pc.actor_ctor != nullptr) {
        g_pc.actor_ctor(gameSpace, guid, type);
    }
}

template <typename T>
void CComponentHandle<T>::FindInternal(CncaGameSpaceMT* gameSpace, SActor actor, CSymbol64 type) {
    if (g_pc.find_internal != nullptr) {
        m_handle = g_pc.find_internal(std::is_same_v<T, NRadGame::CR15NetBulletCS>, gameSpace, actor, type);
    }
}

template <typename T>
void CComponentHandle<T>::RefreshCache() const {
    if (g_pc.refresh_cache != nullptr) {
        g_pc.refresh_cache(std::is_same_v<T, NRadGame::CR15NetBulletCS>);
    }
}

// UNESTABLISHED (kUnestablished): the table sort's PC address is not read. The body reaches it only for an unsorted table, and it does nothing here.
template <unsigned long long N, typename It, typename Cmp, typename Step>
void Sort(It, unsigned long long, const Cmp&, const Step&) {}

namespace NRadGame {

// UNESTABLISHED (kUnestablished): the PC value is not read. The body overwrites m_owner from the record before any read of it.
const SR15NetUserId SR15NetUserId::kInvalid{kUnestablishedInvalidUser};

void CR15NetBulletCS::SetBulletOwner(SCompactPoolHandle bullet, SR15NetUserId owner) {
    if (g_pc.set_bullet_owner != nullptr) {
        g_pc.set_bullet_owner(this, bullet, owner);
    }
}

void CR15NetBulletCS::FireBullet(SCompactPoolHandle bullet, CComponentHandle<CR15NetGunCS> gun, float speed,
                                 const CQuaternion& rotation, const C3Vector& direction, unsigned int arg5,
                                 unsigned int arg6) {
    if (g_pc.fire_bullet != nullptr) {
        g_pc.fire_bullet(this, bullet, gun.m_handle, speed, rotation, direction, arg5, arg6);
    }
}

SPeer CR15NetGame::Server() const {
    return g_pc.server != nullptr ? g_pc.server(this) : SPeer{};
}

template <class T>
void CR15NetGame::Broadcast(const T& message, const void* payload, unsigned long long payloadSize, SPeer peer,
                            unsigned long long flags) {
    if (g_pc.broadcast != nullptr) {
        g_pc.broadcast(this, &message, payload, payloadSize, peer, flags);
    }
}

CR15NetGame* CR15Game::NetGameMT() const {
    return g_pc.net_game_mt != nullptr ? g_pc.net_game_mt(this) : nullptr;
}

}  // namespace NRadGame
}  // namespace NRadEngine

// ---- the unestablished callees: the table, the gate and the Rule 6 line --------------------------------------------------------

struct UnestablishedCallee {
    const char* name;    // the body's name for the callee
    const char* reason;  // what is not established
};

// Each entry is a labelled stub above. An entry leaves this table only when its PC address and ABI are read from the PC binary.
inline constexpr UnestablishedCallee kUnestablished[] = {
    {"CSymbol64::String", "no PC address in drone_muzzle_targets.h"},
    {"NWriteLog::WriteLog", "the call at 0x140CE2608 reaches 0x1400EBE50, which drone_muzzle_targets.h does not record; the variadic ABI is not read"},
    {"CncaGameSpace::GetST", "no PC address in drone_muzzle_targets.h"},
    {"CncaGameSpace::GameMT", "no PC address in drone_muzzle_targets.h"},
    {"CncaGameSpace::AvailablePooledActors", "no PC address in drone_muzzle_targets.h"},
    {"CncaGameSpace::AllocatePooledActor", "no PC address or ABI in drone_muzzle_targets.h"},
    {"CncaGameSpace::WorldTeleport", "no PC address or ABI in drone_muzzle_targets.h"},
    {"CncaGameSpace::SendComponentEventGlobal", "no PC address in drone_muzzle_targets.h"},
    {"CComponentHandle::FindInternal", "no PC address in drone_muzzle_targets.h"},
    {"CComponentHandle::RefreshCache", "no PC address in drone_muzzle_targets.h"},
    {"CComponentHandle::CComponentHandle(space, guid, type)", "no PC address or ABI in drone_muzzle_targets.h"},
    {"NRadEngine::Sort (the table sort)", "no PC address in drone_muzzle_targets.h"},
    {"CR15NetBulletCS::SetBulletOwner", "no PC address or ABI in drone_muzzle_targets.h"},
    {"CR15NetBulletCS::FireBullet", "its address 0x140CE2020 is in drone_muzzle_targets.h; its argument ABI is not read there"},
    {"CR15NetGame::Server", "no PC address in drone_muzzle_targets.h"},
    {"CR15NetGame::Broadcast<T>", "no PC address or ABI in drone_muzzle_targets.h"},
    {"CR15Game::NetGameMT", "no PC address in drone_muzzle_targets.h"},
    {"CBroadcaster::kReliable", "the PC value is not read"},
    {"SR15NetUserId::kInvalid", "the PC value is not read"},
};
inline constexpr std::size_t kUnestablishedCount = std::size(kUnestablished);

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
    InstallResult result;
    std::size_t first_difference;  // index of the first byte that differs, or the prologue size when none does
};

// The gate, before any write. `live` holds the bytes at the resolved target. `unestablished_open` is how many entries of
// kUnestablished the cutover has not closed; 0 means every callee is established. A changed prologue is reported before an open callee.
enum class SlotGrade : std::uint8_t { kEstablished, kOpen };

// The vtable slots the body's calls use, and the open entry for the calls themselves. A slot is established when its PC offset is read
// at the PC call site; the entry for the calls is open until the shim is reached by them.
struct PcSlot {
    const char* name;
    std::size_t quest_offset;
    std::size_t pc_offset;
    SlotGrade grade;
    const char* reason;
};
inline constexpr PcSlot kPcSlots[] = {
    {"CComponentSystem::ComponentID", kQuestSlotComponentId, kPcSlotComponentId, SlotGrade::kEstablished,
     "the PC slot 0x1d8 is read at 0x140CE2883 and 0x140CE289A"},
    {"CComponentSystem::ComponentOwner", kQuestSlotComponentOwner, kPcSlotComponentOwner, SlotGrade::kEstablished,
     "the PC slot 0x1e0 is read at 0x140CE2955"},
    // One open entry for the two calls. Its offsets are the ComponentID pair; the name says both calls.
    {"the body's calls at fire_bullet_local.cpp:454-455 and :468 (ComponentID, ComponentOwner)", kQuestSlotComponentId,
     kPcSlotComponentId, SlotGrade::kOpen,
     "the two calls reach the PC slots only through the shim PcVtableSlot(const void* const* pc_vtable, std::size_t pc_offset), which "
     "reads the PC slot at pc_offset: 0x1d8 for ComponentID (kPcSlotComponentId), 0x1e0 for ComponentOwner (kPcSlotComponentOwner). "
     "The body still dispatches both calls through the Quest offsets (0x1e0 and 0x1e8), and nothing routes them to the shim here; "
     "the cutover installs a shim vtable on the auto-target object and routes both calls to it, and until then this entry stays open"},
};

inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished_open, const PcSlot* slots = kPcSlots,
                                 std::size_t slot_count = std::size(kPcSlots)) {
    const auto& expected = nevr_drone_muzzle::kPcTargets.fireBulletLocal.prologue;
    std::size_t first = expected.size();
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (live[i] != expected[i]) {
            first = i;
            break;
        }
    }
    if (first != expected.size()) {
        return {InstallResult::kPrologueMismatch, first};
    }
    if (unestablished_open != 0) {
        return {InstallResult::kUnestablished, first};
    }
    for (std::size_t i = 0; i < slot_count; ++i) {
        if (slots[i].grade != SlotGrade::kEstablished) {
            return {InstallResult::kUnestablished, first};
        }
    }
    return {InstallResult::kInstall, first};
}

// The Rule 6 Warning line of a refused install, for the cutover to log: the hook, its address, the expected and the actual bytes, the
// first byte that differs, and the consequence in words.
inline std::string Rule6MismatchLine(const std::uint8_t* live, std::size_t first_difference) {
    const auto& expected = nevr_drone_muzzle::kPcTargets.fireBulletLocal.prologue;
    std::string expected_text;
    std::string actual_text;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        std::array<char, kByteTextBytes> text{};
        std::snprintf(text.data(), text.size(), "%02x", static_cast<unsigned>(expected[i]));
        expected_text += text.data();
        std::snprintf(text.data(), text.size(), "%02x", static_cast<unsigned>(live[i]));
        actual_text += text.data();
    }
    std::array<char, kVaTextBytes> va{};
    std::snprintf(va.data(), va.size(), "0x%llX", static_cast<unsigned long long>(nevr_drone_muzzle::kPcTargets.fireBulletLocal.va));
    return std::string("[NEVR.PATCH] hook failed name=FireBulletLocal va=") + va.data() + " expected=" + expected_text + " actual=" +
           actual_text + " first_difference=" + std::to_string(first_difference) +
           " consequence=binding not installed; the stock FireBulletLocal runs unchanged";
}

}  // namespace nevr_combat::binding_fire_bullet_local
