// Grade: REVIEW, not proven (masked 0.7077; nevr-pm cites 0.708; strict 0.685), ruling nevr-pm J420 (standing). B008 row 7z.
// Unproven on J543/J608/J610 terms; the proof of the whole body is owed as nevr-pm B008 row 7z (v6.21.0). Its PC binding is debt too: the radius
// test at PC RVA 0xd6dcc6 is replaced by a full reconstruction only at cutover (ADR 0038 and 0051 rule 3; never a code cave).
// The decisions the body's header and comments state, and the cases of this file that test each:
// 1, the radius: DistanceEqualToRadiusIsOutside, AreaCenterIsBubbleBodyPosition, InsideHealsOutsideStopsInBodyOrder.
// 2, the ordered lerp: TimeToMaxLerpBeforeMaxScalesTheHeal, TimeToMaxAtMaxDoesNotLerp, InfiniteTimeToMaxAtMaxDoesNotLerp,
//    TimerPastMaxDoesNotLerp, Decision2NaNTimerLerpsBecauseTheCompareIsOrdered.
// 3, the balance lookup: Decision3LockSetFallsBackToConfigForEveryFlag (lock set) and Decision3LockClearTableAnswersAndConfigIsNotAsked
//    (lock clear, the fixture's default). The flag cases (FourFlagsAllOnRaycastOccludedSkipsAfterFourRays,
//    ThreeFlagsOnRaysAreNotRunAndHealProceeds, BalanceFlagsAskTheirDefaultOfZero) run on the lock-clear table.
// 4, main thread or queue: NotMainThreadQueuesAddInsteadOfCalling.
// cr15_net_heal_bubble_cs_update_active_heal_bubble_test: the REVIEW-grade body of
// NRadEngine::NRadGame::CR15NetHealBubbleCS::UpdateActiveHealBubble (src/combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp),
// run on fake objects. The body is included, not linked. Every out-of-line member the body calls and does not define is defined
// below; each fake records its receiver (`self`), its arguments and its place in the call order, each in its own variable, so a
// case asserts each one separately.
//
// Offsets: the struct layouts are the body's own, read from its `// +0x..` comments. The Layout cases at the end read the offsets
// back from the compiled structs and compare them with those literals. The literals are the only external source for the layout.
//
// Not exercised: the stacking-enable branch. `kR14CombatHealBubbleStackingEnable` is defined here as 0, so the branch that tests
// `!= 0` is never taken; the test covers the `== 0` side only.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

#include "combat/medigun/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp"

namespace fx {

using NRadEngine::C3Vector;
using NRadEngine::CncaGameSpace;
using NRadEngine::CncaGameSpaceMT;
using NRadEngine::CPhBody;
using NRadEngine::CSymbol64;
using NRadEngine::CTransfQ;
using NRadEngine::SActor;
using NRadEngine::SActorGUID;
using NRadEngine::SComponentGUID;
using NRadEngine::SCompactPoolHandle;
using NRadEngine::SHandleEntry;
using NRadEngine::STeamCI;
using NRadEngine::NRadGame::CR15Game;
using NRadEngine::NRadGame::SR15NetActorCI;
using NRadEngine::NRadGame::CR15NetActorCS;
using NRadEngine::NRadGame::SR15NetDamageableCD;
using NRadEngine::NRadGame::SR15NetDamageableCI;
using NRadEngine::NRadGame::CR15NetDamageableCS;
using NRadEngine::NRadGame::CR15NetGame;
using NRadEngine::NRadGame::CR15NetHealBubbleCS;
using NRadEngine::NRadGame::SR15NetHealBubbleTargetCI;
using NRadEngine::NRadGame::CR15NetHealBubbleTargetCS;
using NRadEngine::NRadGame::CR15NetPropertyModifiersCS;
using NRadEngine::CTeamCS;
using NRadEngine::NRadGame::SR15NetHealBubbleCD;
using NRadEngine::NRadGame::SR15NetHealBubbleCI;
using NRadEngine::NRadGame::SR15NetUserId;

// Symbols and identities. Each is distinct from the others, so a swapped argument shows.
constexpr std::uint64_t kSpaceA = 0x5A5A0001ULL;
constexpr std::uint64_t kSpaceB = 0x5A5A0002ULL;
constexpr std::uint64_t kTargetComponent = 0x0C0C0001ULL;
constexpr std::uint64_t kSettingsKeyValue = 0x0E0E0001ULL;
constexpr std::uint64_t kKeyLow = 0x0E0E0000ULL;
constexpr std::uint64_t kKeyHigh = 0x0E0E0002ULL;
constexpr std::uint64_t kFlagSymbol0 = 0x0F0F0001ULL;
constexpr std::uint64_t kFlagSymbol1 = 0x0F0F0002ULL;
constexpr std::uint64_t kFlagSymbol2 = 0x0F0F0003ULL;
constexpr std::uint64_t kFlagSymbol3 = 0x0F0F0004ULL;
constexpr std::uint64_t kModHealSymbol = 0x0D0D0001ULL;
constexpr std::uint64_t kUserGen = 0x0007ULL;
constexpr std::uint64_t kNoNetId = ~0ULL;
constexpr std::uint64_t kGenShift = 16;
constexpr std::uint64_t kHealedEventSymbol = 0x0102030405060708ULL;
constexpr std::uint64_t kStoppedEventSymbol = 0x1112131415161718ULL;
constexpr std::uint32_t kUserSlotMask = 0xffffu;
constexpr std::uint16_t kBubbleUserSlot = 15;
constexpr std::uint16_t kUserSlotCount = 16;
constexpr std::uint64_t kUnlistedBase = 0x100ULL;
constexpr std::uint16_t kBubbleActorIndex = 9;
constexpr std::uint16_t kBubbleActorGen = 0x21;
constexpr std::uint16_t kTargetCount = 3;
constexpr std::uint16_t kTargetActorBase = 0x40;
constexpr std::uint16_t kTargetGenBase = 0x50;
constexpr std::uint16_t kMaxSlots = 8;
// A non-zero generation on the damageable handle: the packed 32-bit handle the cone is given is index | gen << 16.
constexpr std::uint16_t kDamageableGen = 3;
constexpr std::uint8_t kNoBody = 0xff;
constexpr std::uint16_t kOtherBubbleIndex = 1;
// A bubble status that is neither 0 nor 1: the body's unique-healing test compares the status with exactly 1.
constexpr std::uint32_t kStatusNotActive = 2;
constexpr std::uint32_t kHealedSlotCount = 16;
constexpr std::uint32_t kFlagsAuthority = 0x2;
constexpr std::uint32_t kFlagsNoAuthority = 0x0;
constexpr std::uint32_t kTeamFlagsOne = 0x2;
constexpr std::uint32_t kTeamFlagsZero = 0x1;
constexpr std::uint32_t kTeamFlagsNone = 0x0;
constexpr std::uint32_t kTeamFlagsUnset = 0xffffffffu;
constexpr std::uint16_t kTeamIdOne = 1;
constexpr std::uint16_t kTeamIdZero = 0;
constexpr std::uint16_t kTeamIdNone = 0xffff;
constexpr std::uint32_t kNoHealedThisFrame = 0;

// The fixed heal numbers. Each is exact in binary, so the sums in the cases compare exactly.
constexpr float kHealAmount = 8.0f;
constexpr float kSelfHealMult = 2.0f;
constexpr float kHealDuration = 4.0f;
constexpr float kHealRadius = 10.0f;
constexpr float kMinHeal = 0.5f;
constexpr float kDt = 1.0f;
constexpr float kDtDouble = 2.0f;
constexpr float kHealedAmountDoubleDt = 4.0f;
constexpr float kTimeToMaxHeal = 4.0f;
constexpr float kTimerBeforeMax = 2.0f;
constexpr float kTimerAtMax = 4.0f;
constexpr float kTimerPastMax = 6.0f;
constexpr float kTimeToMaxInfinite = std::numeric_limits<float>::infinity();
constexpr float kMaxShield = 10.0f;
constexpr float kShieldBelowMax = 1.0f;
constexpr float kShieldFull = 10.0f;
constexpr float kModValue = 1.0f;
constexpr float kModZero = 0.0f;
constexpr float kHealedAmountInside = 2.0f;
constexpr float kHealedAmountSelf = 4.0f;
constexpr float kHealedAmountStacked = 1.0f;
constexpr float kHealedAmountLerp = 1.5f;
constexpr float kHealedAmountNoLerp = 2.0f;
constexpr float kHealedAmountFullDuration = 8.0f;
constexpr float kMaxHealAmount = 5.0f;
constexpr float kTotalBelowMax = 4.0f;
constexpr float kTotalAtMax = 5.0f;
constexpr float kPosNear_x = 3.0f;
constexpr float kPosNear_y = 4.0f;
constexpr float kPosFar_x = 30.0f;
constexpr float kPosFar_y = 40.0f;
constexpr float kPosHealer_x = 1.0f;
constexpr float kPosHealer_y = 2.0f;
constexpr float kPosHealer_z = 3.0f;
constexpr float kPosHealed_x = 7.0f;
constexpr float kPosHealed_y = 8.0f;
constexpr float kPosHealed_z = 9.0f;
constexpr float kPosFarBody_x = 1000.0f;
// The bubble body's own frame in the cone case: distinct from zero, so a seam handed a default frame is caught.
constexpr float kOwnerFrameX = 1.5f;
constexpr float kOwnerFrameY = 2.5f;
constexpr float kOwnerFrameZ = 3.5f;
constexpr float kOwnerFrameW = 0.5f;
constexpr float kZeroPos = 0.0f;
constexpr float kAmountZero = 0.0f;
constexpr std::uint32_t kStackCountThree = 3;
constexpr std::uint32_t kEnteredFlagOn = 1;
constexpr std::uint32_t kEnteredFlagOff = 0;
constexpr std::uint32_t kPlayerSlotFive = 5;
constexpr std::uint32_t kPlayersHealedFive = 0x20;
constexpr std::size_t kEventDataBytes = 16;
constexpr std::size_t kBalanceEntryCount = 3;
constexpr std::size_t kBalanceLastIndex = kBalanceEntryCount - 1;
constexpr std::size_t kIndexTwo = 2;
constexpr std::size_t kIndexThree = 3;
constexpr std::size_t kTargetsInUse = 2;
constexpr std::size_t kTargetsThreeInUse = 3;
constexpr std::uint16_t kTargetIndexTwo = 2;
constexpr std::uint16_t kTargetIndexThree = 3;
constexpr std::size_t kRayCount = 4;
// The body's occlusion-test flag names (DAT_038af764.occlusionflags): one balance lookup each.
constexpr std::size_t kOcclusionFlagCount = std::size(DAT_038af764.occlusionflags);
constexpr std::uint16_t kNullHandleIndex = 0xffff;
constexpr std::uint32_t kInvalidUserIdValue = 0xffffffffu;
constexpr std::uint64_t kAllBitsSet = 0xFFFFFFFFFFFFFFFFULL;
// A shield within the body's full-shield epsilon (9.536743e-07f) below its max: full, though not equal to it.
constexpr float kSmallMaxShield = 1.0f;
constexpr float kWithinEpsilon = 5.0e-7f;
// A timer below zero with no time-to-max: the lerp's guard is timetomaxheal > 0, so no lerp runs.
constexpr float kTimerNegative = -2.0f;
// The invalid id seeded in the teammate list, plus the inside target's own id that the heal appends.
constexpr std::uint32_t kTeammatesInvalidPlusHealed = 2;
// A stale handle to the healing bubble's own slot: the same index (0), another generation.
constexpr std::uint16_t kStaleBubbleGeneration = 1;
// A negative heal modifier: its magnitude is past the body's epsilon, so the target is inside; the heal is the default times -1.
constexpr float kModNegative = -1.0f;
constexpr float kHealedAmountNegative = -2.0f;

// Call kinds, in the order the body makes them.
enum Kind { kAdd, kInside, kOutside, kEvent, kRay, kValue, kBool, kFallback, kFind, kUserId, kPhys, kXform };

struct AddShieldCall { const void* self; SCompactPoolHandle h; float amount; SR15NetUserId healer; };
struct TargetCall { bool inside; const void* self; std::uint16_t bubble; const void* target; std::uint16_t target_index; C3Vector pos; unsigned self_flag; };
struct EventCall { std::uint64_t event; std::uint64_t type; unsigned flags; std::uint64_t size; unsigned char data[kEventDataBytes]; };
struct RayCall { const void* self; C3Vector a; C3Vector b; };
struct BoolCall { const void* self; std::uint64_t name; unsigned def; };
struct ValueCall { std::uint16_t handle; std::uint64_t name; float def; };
struct FindCall { std::uint16_t team; const void* gs; std::uint64_t component; };
struct HandleCall { const void* self; std::uint16_t index; };

std::vector<Kind> order;
std::vector<AddShieldCall> adds;
std::vector<TargetCall> targets_set;
std::vector<EventCall> events;
std::vector<RayCall> rays;
std::vector<BoolCall> bools;
std::vector<std::uint64_t> fallback_names;
std::vector<ValueCall> values;
std::vector<FindCall> finds;
std::vector<std::uint64_t> userid_netids;
std::vector<HandleCall> phys_calls;
std::vector<HandleCall> xform_calls;
std::vector<HandleCall> owner_calls;
int queue_count = 0;
// The link cone's fake: refuse every target inside the radius, count the calls and keep the owner frame the body passed.
bool cone_refuse_all = false;
int cone_calls = 0;
std::uint32_t cone_last_handle = 0;
CTransfQ cone_last_owner{};

int ray_result = 0;
float mod_value = kModValue;
std::uint64_t flags_word = kFlagsAuthority;
std::vector<std::pair<std::uint64_t, unsigned>> bool_table;
std::vector<std::pair<const void*, std::uint16_t>> invalid_handles;

// The registry the handle lookups search: type, gamespace pointer, owner, component name, component, and its handle.
struct RegEntry { std::type_index type; const void* gs; std::uint64_t gamespace; SActor actor; std::uint64_t name; const void* cs; SCompactPoolHandle h; };
std::vector<RegEntry> registry;

SActorGUID target_owner[kMaxSlots];
SComponentGUID target_list[kTargetCount];
std::uint32_t target_count = 0;
std::uint8_t body_for_handle[kMaxSlots];
CPhBody bodies[kMaxSlots];
CTransfQ xform_for_handle[kMaxSlots];
SActor bubble_owner{kBubbleActorIndex, kBubbleActorGen, 0, 0};
NRadEngine::CJson fallback_json;

// The world objects. Built fresh by Build() in every case.
CncaGameSpace space_a;
CncaGameSpace space_b;
CR15Game game;
// The game object lives in a zeroed buffer big enough for every slot a 16-bit index can name, so a body that indexes m_userslots or
// m_players past their 16 entries reads real, distinct bytes and fails a named expectation instead of leaving the object.
// Offsets: the body's `// +0x..` comments on CR15NetGame (m_userslots +0x138, m_players +0x63fd8), SR15NetPlayerInfo (position +0x1c, size 0x74).
constexpr std::size_t kStorageUserSlotsOff = 0x138;
constexpr std::size_t kStoragePlayersOff = 0x63fd8;
constexpr std::size_t kStoragePlayerStride = 0x74;
constexpr std::size_t kStoragePlayerPositionOff = 0x1c;
constexpr std::size_t kStorageIndexCount = 0x10000;
constexpr std::size_t kNetStorageBytes = kStoragePlayersOff + kStorageIndexCount * kStoragePlayerStride;
alignas(CR15NetGame) unsigned char net_storage[kNetStorageBytes];
CR15NetGame& net = *reinterpret_cast<CR15NetGame*>(net_storage);
CR15NetHealBubbleCS bubble;
CR15NetHealBubbleCS other_bubble;
// A registry miss for a heal bubble answers this inert bubble (zeroed status), so the body's read of a missed bubble does not
// dereference null. Valid() of a miss is still false: the miss leaves m_head.space null.
CR15NetHealBubbleCS miss_bubble;
SHandleEntry miss_map[kMaxSlots];
SR15NetHealBubbleCI miss_ci[kMaxSlots];
std::uint32_t registry_misses = 0;
// A CR15NetActorCS miss answers this system when it is set (null by default), so a body that reads the handle map at the miss's
// null index reads real memory and fails a named expectation. The wide map covers every 16-bit index.
CR15NetActorCS* miss_actor_system = nullptr;
SHandleEntry wide_actor_map[kStorageIndexCount];
CR15NetDamageableCS dam;
CR15NetHealBubbleTargetCS tgt_cs;
CR15NetActorCS actor_cs;
CTeamCS team_cs;
CR15NetPropertyModifiersCS mod_cs;
NRadEngine::CPhysicsCS phys_cs;
NRadEngine::CTransformCS xform_cs;
SHandleEntry bubble_map[kMaxSlots];
SHandleEntry other_map[kMaxSlots];
SHandleEntry tgt_map[kMaxSlots];
SHandleEntry dam_map[kMaxSlots];
SHandleEntry actor_map[kMaxSlots];
SHandleEntry team_map[kMaxSlots];
SR15NetHealBubbleCI bubble_ci[kMaxSlots];
SR15NetHealBubbleCI other_ci[kMaxSlots];
SR15NetHealBubbleTargetCI tgt_ci[kMaxSlots];
SR15NetDamageableCI dam_ci[kMaxSlots];
SR15NetDamageableCD::SProperties dam_props[kMaxSlots];
SR15NetDamageableCD::SProperties* dam_props_base = dam_props;
SR15NetHealBubbleCD::SProperties cd_props[kMaxSlots];
SR15NetHealBubbleCD::SProperties* cd_base = cd_props;
SR15NetActorCI actor_ci[kMaxSlots];
STeamCI team_ci[kMaxSlots];
SBalanceEntry balance_entries[kBalanceEntryCount];
SBalanceTable balance_table;

// Queued functor for the deferred path of AddCurrentShieldMT.
template <class F>
F g_queued{};

inline bool SameActor(const SActor& a, const SActor& b)
{
    return a.index == b.index && a.generation == b.generation && a.uid == b.uid;
}

inline void Reset()
{
    order.clear();
    adds.clear();
    targets_set.clear();
    events.clear();
    rays.clear();
    bools.clear();
    fallback_names.clear();
    values.clear();
    finds.clear();
    userid_netids.clear();
    phys_calls.clear();
    xform_calls.clear();
    owner_calls.clear();
    queue_count = 0;
    cone_refuse_all = false;
    cone_calls = 0;
    cone_last_handle = 0;
    cone_last_owner = CTransfQ{};
    ray_result = 0;
    mod_value = kModValue;
    flags_word = kFlagsAuthority;
    bool_table.clear();
    invalid_handles.clear();
    registry.clear();
    registry_misses = 0;
    miss_actor_system = nullptr;
    target_count = kTargetsInUse;
}

} // namespace fx

using namespace fx;

// The out-of-line members the body calls. Each one records its call; none of them is the body.
namespace NRadEngine {

void CMemBlock::Detach() noexcept {}
CMemBlock::CMemBlock(unsigned long long, unsigned long long, CAllocator*) noexcept : m_data(nullptr), m_flags(0) {}
CMemBlock::~CMemBlock() noexcept {}
CAllocator* CMemoryContext::CurrentPtr() noexcept { return nullptr; }

int CComponentSystem::IsComponentValid(SCompactPoolHandle h) const noexcept
{
    for (const auto& p : fx::invalid_handles) {
        if (p.first == this && p.second == h.index)
            return 0;
    }
    return 1;
}
void CComponentSystem::ComponentGUID() {}
void CComponentSystem::ComponentID() {}
SActor CComponentSystem::ComponentOwner(SCompactPoolHandle h) const noexcept
{
    fx::owner_calls.push_back({this, h.index});
    return fx::bubble_owner;
}
SActorGUID CComponentSystem::ComponentOwnerGUID(SCompactPoolHandle h) const noexcept
{
    fx::owner_calls.push_back({this, h.index});
    return fx::target_owner[h.index];
}
void CComponentSystem::v00() {}
void CComponentSystem::v01() {}
void CComponentSystem::v02() {}
void CComponentSystem::v03() {}
void CComponentSystem::v04() {}
void CComponentSystem::v05() {}
void CComponentSystem::v06() {}
void CComponentSystem::v07() {}
void CComponentSystem::v08() {}
void CComponentSystem::v09() {}
void CComponentSystem::v10() {}
void CComponentSystem::v11() {}
void CComponentSystem::v12() {}
void CComponentSystem::v13() {}
void CComponentSystem::v14() {}
void CComponentSystem::v15() {}
void CComponentSystem::v16() {}
void CComponentSystem::v17() {}
void CComponentSystem::v18() {}
void CComponentSystem::v19() {}
void CComponentSystem::v20() {}
void CComponentSystem::v21() {}
void CComponentSystem::v22() {}
void CComponentSystem::v23() {}
void CComponentSystem::v24() {}
void CComponentSystem::v25() {}
void CComponentSystem::v26() {}
void CComponentSystem::v27() {}
void CComponentSystem::v28() {}
void CComponentSystem::v29() {}
void CComponentSystem::v30() {}
void CComponentSystem::v31() {}
void CComponentSystem::v32() {}
void CComponentSystem::v33() {}
void CComponentSystem::v34() {}
void CComponentSystem::v35() {}
void CComponentSystem::v36() {}
void CComponentSystem::v37() {}
void CComponentSystem::v38() {}
void CComponentSystem::v39() {}
void CComponentSystem::v40() {}
void CComponentSystem::v41() {}
void CComponentSystem::v42() {}
void CComponentSystem::v43() {}
void CComponentSystem::v44() {}
void CComponentSystem::v45() {}
void CComponentSystem::v46() {}
void CComponentSystem::v47() {}
void CComponentSystem::v48() {}
void CComponentSystem::v49() {}
void CComponentSystem::v50() {}
void CComponentSystem::v51() {}
void CComponentSystem::v52() {}
void CComponentSystem::v53() {}
void CComponentSystem::v54() {}
void CComponentSystem::v55() {}
void CComponentSystem::v56() {}
void CComponentSystem::v57() {}

CncaGameSpaceMT* CncaGameSpace::GameSpaceMT(CSymbol64 name) const noexcept
{
    if (name.value == static_cast<std::int64_t>(kSpaceA))
        return &fx::space_a;
    if (name.value == static_cast<std::int64_t>(kSpaceB))
        return &fx::space_b;
    return nullptr;
}
int CncaGameSpace::StaticRaycastOccluded(const C3Vector& a, const C3Vector& b) const noexcept
{
    fx::order.push_back(fx::kRay);
    fx::rays.push_back({this, a, b});
    return fx::ray_result;
}
void CncaGameSpace::SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type,
                                    unsigned int flags) noexcept
{
    fx::order.push_back(fx::kEvent);
    fx::EventCall e{};
    e.event = static_cast<std::uint64_t>(event.value);
    e.type = static_cast<std::uint64_t>(type.value);
    e.flags = flags;
    e.size = size;
    std::memcpy(e.data, data, size < sizeof(e.data) ? static_cast<std::size_t>(size) : sizeof(e.data));
    fx::events.push_back(e);
}

CPhTarget CPhysicsCS::PrimaryBody(SCompactPoolHandle h) const noexcept
{
    fx::order.push_back(fx::kPhys);
    fx::phys_calls.push_back({this, h.index});
    CPhTarget t{};
    t.raw[0] = fx::body_for_handle[h.index];
    return t;
}
CPhBody* CPhTarget::ResolveBody() const noexcept
{
    if (raw[0] == fx::kNoBody)
        return nullptr;
    return &fx::bodies[raw[0]];
}
CTransfQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle h) const noexcept
{
    fx::order.push_back(fx::kXform);
    fx::xform_calls.push_back({this, h.index});
    return fx::xform_for_handle[h.index];
}

int CJson::Boolean(CSymbol64 name, unsigned int def) const noexcept
{
    fx::order.push_back(fx::kBool);
    fx::bools.push_back({this, static_cast<std::uint64_t>(name.value), def});
    for (const auto& p : fx::bool_table) {
        if (p.first == static_cast<std::uint64_t>(name.value))
            return static_cast<int>(p.second);
    }
    return 0;
}
CJson* CJsonConfigCS::Json(CSymbol64 name) noexcept
{
    fx::order.push_back(fx::kFallback);
    fx::fallback_names.push_back(static_cast<std::uint64_t>(name.value));
    return &fx::fallback_json;
}

const uint64_t kR14CombatHealBubbleStackingEnable = 0;

namespace NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid = {kInvalidUserIdValue};
const CSymbol64 CR15NetPropertyModifiersCS::kHealModifier{static_cast<std::int64_t>(kModHealSymbol)};

SR15NetUserId CR15NetGame::UserIdFromNetId(unsigned long long netid) noexcept
{
    fx::order.push_back(fx::kUserId);
    fx::userid_netids.push_back(netid);
    return SR15NetUserId{static_cast<std::uint32_t>(netid)};
}

float CR15NetPropertyModifiersCS::Value(SCompactPoolHandle h, CSymbol64 name, float def) noexcept
{
    fx::order.push_back(fx::kValue);
    fx::values.push_back({h.index, static_cast<std::uint64_t>(name.value), def});
    return fx::mod_value;
}

void CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam(CTable<SComponentGUID>& targets, unsigned short teamid,
                                                     CncaGameSpaceMT* gs, CSymbol64 component) noexcept
{
    fx::order.push_back(fx::kFind);
    fx::finds.push_back({teamid, static_cast<const void*>(gs), static_cast<std::uint64_t>(component.value)});
    targets.m_data = static_cast<void*>(fx::target_list);
    targets.m_count = fx::target_count;
}

void CR15NetDamageableCS::AddCurrentShield(SCompactPoolHandle h, float amount, SR15NetUserId healer) noexcept
{
    fx::order.push_back(fx::kAdd);
    fx::adds.push_back({this, h, amount, healer});
}

void CR15NetHealBubbleCS::SetTargetInsideBubble(SCompactPoolHandle hhealbubble,
                                                CComponentHandle<CR15NetHealBubbleTargetCS> htarget,
                                                const C3Vector& position, unsigned int self) noexcept
{
    fx::order.push_back(fx::kInside);
    fx::targets_set.push_back({true, this, hhealbubble.index, htarget.System(), htarget.Handle().index, position, self});
}
void CR15NetHealBubbleCS::SetTargetOutsideBubble(SCompactPoolHandle hhealbubble,
                                                 CComponentHandle<CR15NetHealBubbleTargetCS> htarget) noexcept
{
    fx::order.push_back(fx::kOutside);
    fx::targets_set.push_back({false, this, hhealbubble.index, htarget.System(), htarget.Handle().index, C3Vector{}, 0});
}

bool ConeAllows(const SR15NetHealBubbleCI& ci, const CTransfQ& owner, CR15NetDamageableCS* target, std::uint32_t targetHandle,
                const C3Vector& targetPosition)
{
    (void)ci;
    (void)target;
    (void)targetPosition;
    ++fx::cone_calls;
    if (fx::cone_calls == 1) fx::cone_last_handle = targetHandle;
    fx::cone_last_owner = owner;
    return !fx::cone_refuse_all;
}

CR15NetGame* CR15Game::NetGameMT() const noexcept
{
    return &fx::net;
}

} // namespace NRadGame

template <typename T>
void CComponentHandle<T>::Find(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept
{
    for (const auto& r : fx::registry) {
        if (r.type == std::type_index(typeid(T)) && r.gs == static_cast<const void*>(gs) &&
            r.gamespace == static_cast<std::uint64_t>(guid.gamespace.value) && fx::SameActor(r.actor, guid.actor) &&
            r.name == static_cast<std::uint64_t>(name.value)) {
            m_head.space = const_cast<void*>(static_cast<const void*>(gs));
            m_tail.system = const_cast<void*>(r.cs);
            m_handle = r.h;
            return;
        }
    }
    ++fx::registry_misses;
    m_head.space = nullptr;
    void* miss_system = nullptr;
    if (typeid(T) == typeid(CR15NetHealBubbleCS))
        miss_system = static_cast<void*>(&fx::miss_bubble);
    else if (typeid(T) == typeid(CR15NetActorCS))
        miss_system = static_cast<void*>(fx::miss_actor_system);
    m_tail.system = miss_system;
    // A bubble miss names slot 0 of the inert bubble's map, so a read of its handle stays in range.
    m_handle = typeid(T) == typeid(CR15NetHealBubbleCS) ? SCompactPoolHandle{0, 0} : SCompactPoolHandle{kNullHandleIndex, 0};
}
template <typename T>
CComponentHandle<T>::CComponentHandle(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept
{
    Find(gs, guid, name);
}
template <typename T>
void CComponentHandle<T>::RefreshCache() const noexcept
{
}

template <class F>
F* CDeferredMethodQueue::QueueFunctor(void (*)(CDeferredMethodQueue&, char*)) noexcept
{
    ++fx::queue_count;
    return &fx::g_queued<F>;
}
template <class R, class C, class A, class B, class D>
void CDeferredMethodQueue::SFunctor3<R, C, A, B, D>::InvokeMethod(CDeferredMethodQueue&, char*) noexcept
{
}

} // namespace NRadEngine

constexpr std::size_t kDataBlockBytes = 8;
constexpr std::size_t kDataAlign = 8;

// The statics the body reads at fixed addresses. The bytes of the two names are the symbol values, little-endian.
alignas(kDataAlign) extern constexpr char DAT_02cb19da[kDataBlockBytes] = {0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01};
alignas(kDataAlign) extern constexpr char DAT_02cb1a03[kDataBlockBytes] = {0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11};
SHealBubbleStatics DAT_038af764;

namespace fx {

NRadEngine::CSymbol64 SymbolOf(std::uint64_t v)
{
    return NRadEngine::CSymbol64{static_cast<std::int64_t>(v)};
}

// Builds the world the cases share. Every map is the identity: handle index i names slot i.
// Slot 0 is the healing bubble; slots 1..kTargetCount are its targets. The bubble's user is kBubbleUserSlot.
// Defaults: the bubble is authoritative, the target at slot 1 is 5 units from the bubble (inside), the target at slot 2 is 50
// units away (outside), and the target at slot 3 is past the count of 2 and is not visited.
inline void Build()
{
    Reset();
    std::memset(net_storage, 0, sizeof(net_storage));
    space_a.game = &game;
    space_a.id = SymbolOf(kSpaceA);
    space_a.mainthread = 1;
    space_b.game = &game;
    space_b.id = SymbolOf(kSpaceB);
    space_b.mainthread = 1;
    balance_entries[0] = SBalanceEntry{static_cast<std::int64_t>(kKeyLow), 0, 0};
    balance_entries[1] = SBalanceEntry{static_cast<std::int64_t>(kSettingsKeyValue), 0, 0};
    balance_entries[kBalanceLastIndex] = SBalanceEntry{static_cast<std::int64_t>(kKeyHigh), 0, 0};
    balance_table.entries = balance_entries;
    balance_table.count = kBalanceEntryCount;
    DAT_038af764.balancelock = 0;
    DAT_038af764.balancetable = &balance_table;
    DAT_038af764.settingskey = SymbolOf(kSettingsKeyValue);
    DAT_038af764.occlusionflags[0] = SymbolOf(kFlagSymbol0);
    DAT_038af764.occlusionflags[1] = SymbolOf(kFlagSymbol1);
    DAT_038af764.occlusionflags[kIndexTwo] = SymbolOf(kFlagSymbol2);
    DAT_038af764.occlusionflags[kIndexThree] = SymbolOf(kFlagSymbol3);
    for (std::uint16_t i = 0; i < kMaxSlots; ++i) {
        bubble_map[i] = SHandleEntry{i, 0};
        other_map[i] = SHandleEntry{i, 0};
        miss_map[i] = SHandleEntry{i, 0};
        tgt_map[i] = SHandleEntry{i, 0};
        dam_map[i] = SHandleEntry{i, 0};
        actor_map[i] = SHandleEntry{i, 0};
        team_map[i] = SHandleEntry{i, 0};
        body_for_handle[i] = static_cast<std::uint8_t>(i);
    }
    for (std::uint16_t i = 0; i < kMaxSlots; ++i) {
        target_owner[i] = SActorGUID{SymbolOf(kSpaceA), SActor{i, 0, 0, 0}};
    }
    for (std::uint16_t i = 0; i < kUserSlotCount; ++i) {
        net.m_userslots[i] = SHandleEntry{i, static_cast<std::uint16_t>(kUserGen)};
    }
    net.m_flags = &flags_word;

    // The bubble.
    bubble.m_gamespace = &space_a;
    bubble.m_datatable = &cd_base;
    bubble.m_handlemap = bubble_map;
    bubble.m_data = bubble_ci;
    bubble.m_uniquehealingonly = 0;
    bubble_ci[0].hphys.cs = &phys_cs;
    bubble_ci[0].hphys.handle = SCompactPoolHandle{0, 0};
    bubble_ci[0].dataidx = 0;
    bubble_ci[0].healamount = kHealAmount;
    bubble_ci[0].healduration = kHealDuration;
    bubble_ci[0].healradius = kHealRadius;
    bubble_ci[0].selfhealmult = kSelfHealMult;
    bubble_ci[0].minhealamount = kMinHeal;
    bubble_ci[0].timetomaxheal = 0.0f;
    bubble_ci[0].currenttimer = 0.0f;
    bubble_ci[0].maxhealamount = 0.0f;
    bubble_ci[0].totalamounthealed = 0.0f;
    bubble_ci[0].status = 0;
    bubble_ci[0].onlyhealedself = 1;
    bubble_ci[0].playershealed = 0;
    bubble_ci[0].numteammateshealing = 0;
    cd_props[0].targetcomponent = SymbolOf(kTargetComponent);
    dam_props_base = dam_props;
    cd_base = cd_props;

    other_bubble.m_gamespace = &space_a;
    other_bubble.m_datatable = &cd_base;
    other_bubble.m_handlemap = other_map;
    other_bubble.m_data = other_ci;
    miss_bubble.m_gamespace = &space_a;
    miss_bubble.m_datatable = &cd_base;
    miss_bubble.m_handlemap = miss_map;
    miss_bubble.m_data = miss_ci;
    other_ci[kOtherBubbleIndex].status = 0;

    dam.m_gamespace = &space_a;
    dam.m_props = &dam_props_base;
    dam.m_handlemap = dam_map;
    dam.m_data = dam_ci;
    dam.m_transformcs = &xform_cs;
    dam.m_physicscs = &phys_cs;
    tgt_cs.m_handlemap = tgt_map;
    tgt_cs.m_data = tgt_ci;
    actor_cs.m_handlemap = actor_map;
    actor_cs.m_data = actor_ci;
    team_cs.m_handlemap = team_map;
    team_cs.m_data = team_ci;

    team_ci[0].flags = kTeamFlagsOne;
    actor_ci[0].netid = (kUserGen << kGenShift) | kBubbleUserSlot;
    net.m_players[kBubbleUserSlot].position = C3Vector{kPosHealer_x, kPosHealer_y, kPosHealer_z};

    // The bubble's own registrations: its team, its actor and itself, all on the bubble's actor.
    SActor bubble_actor{kBubbleActorIndex, kBubbleActorGen, 0, 0};
    SActorGUID bubble_guid{SymbolOf(kSpaceA), bubble_actor};
    registry.push_back({std::type_index(typeid(CTeamCS)), &space_a, kSpaceA, bubble_actor, kAllBitsSet, &team_cs, SCompactPoolHandle{0, 0}});
    registry.push_back({std::type_index(typeid(CR15NetActorCS)), &space_a, kSpaceA, bubble_actor, kAllBitsSet, &actor_cs, SCompactPoolHandle{0, 0}});
    registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &space_a, kSpaceA, bubble_actor, kAllBitsSet, &bubble, SCompactPoolHandle{0, 0}});

    // Bubble physics: the body 0 is the bubble's position, at the origin.
    body_for_handle[0] = 0;
    bodies[0].position = C3Vector{kZeroPos, kZeroPos, kZeroPos};

    // The targets: slot k+1 for target k. Target 0 is near, target 1 is far, target 2 is far and past the count.
    static const float kPosX[kTargetCount] = {kPosNear_x, kPosFar_x, kPosFar_x};
    static const float kPosY[kTargetCount] = {kPosNear_y, kPosFar_y, kPosFar_y};
    for (std::uint16_t k = 0; k < kTargetCount; ++k) {
        std::uint16_t h = static_cast<std::uint16_t>(k + 1);
        SActor actor{static_cast<std::uint16_t>(kTargetActorBase + k), static_cast<std::uint16_t>(kTargetGenBase + k), 0, 0};
        SActorGUID guid{SymbolOf(kSpaceA), actor};
        target_owner[h] = guid;
        target_list[k] = SComponentGUID{SymbolOf(kSpaceA), actor, SymbolOf(kTargetComponent)};
        actor_ci[h].netid = (kUserGen << kGenShift) | k;
        net.m_userslots[k] = SHandleEntry{k, static_cast<std::uint16_t>(kUserGen)};
        net.m_players[k].position = C3Vector{kZeroPos, kZeroPos, kZeroPos};
        bodies[h].position = C3Vector{kPosX[k], kPosY[k], kZeroPos};
        body_for_handle[h] = static_cast<std::uint8_t>(h);
        dam_ci[h].hphys = SCompactPoolHandle{h, 0};
        dam_ci[h].hxform = SCompactPoolHandle{h, 0};
        dam_ci[h].dataidx = 0;
        dam_ci[h].currentshield = kShieldBelowMax;
        tgt_ci[h].count = 0;
        tgt_ci[h].healedthisframe = kNoHealedThisFrame;
        registry.push_back({std::type_index(typeid(CR15NetDamageableCS)), &space_a, kSpaceA, actor, kAllBitsSet, &dam,
                            SCompactPoolHandle{h, kDamageableGen}});
        registry.push_back({std::type_index(typeid(CR15NetHealBubbleTargetCS)), &space_a, kSpaceA, actor, kTargetComponent, &tgt_cs, SCompactPoolHandle{h, 0}});
        registry.push_back({std::type_index(typeid(CR15NetPropertyModifiersCS)), &space_a, kSpaceA, actor, kAllBitsSet, &mod_cs, SCompactPoolHandle{h, 0}});
        registry.push_back({std::type_index(typeid(CR15NetActorCS)), &space_a, kSpaceA, actor, kAllBitsSet, &actor_cs, SCompactPoolHandle{h, 0}});
    }
    dam_props[0].maxshield = kMaxShield;
    dam_props[1].maxshield = kMaxShield;
    target_count = kTargetsInUse;
    (void)bubble_guid;
}

// Writes a user-slot entry or a player position at any 16-bit index, inside the zeroed object buffer.
inline void SetUserSlotRaw(std::size_t index, SHandleEntry entry)
{
    std::memcpy(net_storage + kStorageUserSlotsOff + index * sizeof(SHandleEntry), &entry, sizeof(entry));
}
inline void SetPlayerPositionRaw(std::size_t index, C3Vector position)
{
    std::memcpy(net_storage + kStoragePlayersOff + index * kStoragePlayerStride + kStoragePlayerPositionOff, &position, sizeof(position));
}

inline SR15NetHealBubbleCI& Bubble0()
{
    return bubble_ci[0];
}

} // namespace fx

// The fixture's bubble call.
inline void RunOnce()
{
    fx::bubble.UpdateActiveHealBubble(SCompactPoolHandle{0, 0}, kDt);
}

template <class T>
T As(const fx::EventCall& e)
{
    T t{};
    std::memcpy(&t, e.data, sizeof(T));
    return t;
}

template <class C, class F>
std::size_t Off(const C& c, const F& f)
{
    return static_cast<std::size_t>(reinterpret_cast<const char*>(&f) - reinterpret_cast<const char*>(&c));
}

// Layout: the body's own offset comments, read back from the compiled structs.
TEST(HealBubbleActiveUpdateLayout, BubbleFieldOffsetsMatchBodyComments)
{
    constexpr std::size_t kGameSpaceOff = 0x80;
    constexpr std::size_t kDatatableOff = 0xb8;
    constexpr std::size_t kHandleMapOff = 0xc8;
    constexpr std::size_t kDataOff = 0xf8;
    constexpr std::size_t kUniqueOff = 0x138;
    constexpr std::size_t kCIStride = 0x6c0;
    constexpr std::size_t kHealAmountOff = 0x30;
    constexpr std::size_t kHealDurationOff = 0x34;
    constexpr std::size_t kHealRadiusOff = 0x38;
    constexpr std::size_t kSelfHealOff = 0x3c;
    constexpr std::size_t kTotalHealedOff = 0x44;
    constexpr std::size_t kMinHealOff = 0x48;
    constexpr std::size_t kTimeToMaxOff = 0x4c;
    constexpr std::size_t kCurrentTimerOff = 0x50;
    constexpr std::size_t kStatusOff = 0x54;
    constexpr std::size_t kDataIdxOff = 0x662;
    constexpr std::size_t kOnlySelfOff = 0x664;
    constexpr std::size_t kPlayersHealedOff = 0x666;
    constexpr std::size_t kTeammatesIdsOff = 0x674;
    constexpr std::size_t kTeammatesCountOff = 0x6b4;
    EXPECT_EQ(Off(fx::bubble, fx::bubble.m_gamespace), kGameSpaceOff);
    EXPECT_EQ(Off(fx::bubble, fx::bubble.m_datatable), kDatatableOff);
    EXPECT_EQ(Off(fx::bubble, fx::bubble.m_handlemap), kHandleMapOff);
    EXPECT_EQ(Off(fx::bubble, fx::bubble.m_data), kDataOff);
    EXPECT_EQ(Off(fx::bubble, fx::bubble.m_uniquehealingonly), kUniqueOff);
    EXPECT_EQ(sizeof(SR15NetHealBubbleCI), kCIStride);
    const SR15NetHealBubbleCI& ci = fx::bubble_ci[0];
    EXPECT_EQ(Off(ci, ci.healamount), kHealAmountOff);
    EXPECT_EQ(Off(ci, ci.healduration), kHealDurationOff);
    EXPECT_EQ(Off(ci, ci.healradius), kHealRadiusOff);
    EXPECT_EQ(Off(ci, ci.selfhealmult), kSelfHealOff);
    EXPECT_EQ(Off(ci, ci.totalamounthealed), kTotalHealedOff);
    EXPECT_EQ(Off(ci, ci.minhealamount), kMinHealOff);
    EXPECT_EQ(Off(ci, ci.timetomaxheal), kTimeToMaxOff);
    EXPECT_EQ(Off(ci, ci.currenttimer), kCurrentTimerOff);
    EXPECT_EQ(Off(ci, ci.status), kStatusOff);
    EXPECT_EQ(Off(ci, ci.dataidx), kDataIdxOff);
    EXPECT_EQ(Off(ci, ci.onlyhealedself), kOnlySelfOff);
    EXPECT_EQ(Off(ci, ci.playershealed), kPlayersHealedOff);
    EXPECT_EQ(Off(ci, ci.currentteammateshealingids), kTeammatesIdsOff);
    EXPECT_EQ(Off(ci, ci.numteammateshealing), kTeammatesCountOff);
}

TEST(HealBubbleActiveUpdateLayout, TargetDamageableAndPoolOffsetsMatchBodyComments)
{
    constexpr std::size_t kTargetCountOff = 0x140;
    constexpr std::size_t kTargetHealedOff = 0x158;
    constexpr std::size_t kDamShieldOff = 0x1c;
    constexpr std::size_t kDamHPhysOff = 0x0c;
    constexpr std::size_t kDamHXformOff = 0x08;
    constexpr std::size_t kDamGameSpaceOff = 0x80;
    constexpr std::size_t kDamPropsOff = 0xc0;
    constexpr std::size_t kDamHandleMapOff = 0xd0;
    constexpr std::size_t kDamDataOff = 0x100;
    constexpr std::size_t kDamTransformOff = 0x138;
    constexpr std::size_t kDamPhysicsOff = 0x140;
    constexpr std::size_t kMaxShieldOff = 0x20;
    constexpr std::size_t kCDStride = 0x48;
    constexpr std::size_t kDamPropsStride = 0x38;
    constexpr std::size_t kTargetComponentOff = 0x30;
    constexpr std::size_t kTargetCIStride = 0x160;
    constexpr std::size_t kEnteredStride = 0x20;
    constexpr std::size_t kPlayerPositionOff = 0x1c;
    constexpr std::size_t kPlayerStride = 0x74;
    constexpr std::size_t kNetIdOff = 8;
    constexpr std::size_t kCIFlagsOff = 4;
    constexpr std::size_t kBodyPositionOff = 0x8f8;
    constexpr std::size_t kBodyScaleOff = 0xb38;
    constexpr std::size_t kBodyRotationOff = 0xbd0;
    constexpr std::size_t kSpaceGameOff = 0x08;
    constexpr std::size_t kSpaceIdOff = 0x58;
    constexpr std::size_t kSpaceMainThreadOff = 0x368;
    constexpr std::size_t kNetFlagsOff = 0x2da0;
    constexpr std::size_t kNetUserSlotsOff = 0x138;
    constexpr std::size_t kNetPlayersOff = 0x63fd8;
    EXPECT_EQ(Off(fx::tgt_ci[1], fx::tgt_ci[1].count), kTargetCountOff);
    EXPECT_EQ(Off(fx::tgt_ci[1], fx::tgt_ci[1].healedthisframe), kTargetHealedOff);
    EXPECT_EQ(sizeof(SR15NetHealBubbleTargetCI), kTargetCIStride);
    EXPECT_EQ(sizeof(NRadEngine::NRadGame::SR15NetEnteredBubbleEntry), kEnteredStride);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_gamespace), kDamGameSpaceOff);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_props), kDamPropsOff);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_handlemap), kDamHandleMapOff);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_data), kDamDataOff);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_transformcs), kDamTransformOff);
    EXPECT_EQ(Off(fx::dam, fx::dam.m_physicscs), kDamPhysicsOff);
    EXPECT_EQ(Off(fx::dam_ci[1], fx::dam_ci[1].currentshield), kDamShieldOff);
    EXPECT_EQ(Off(fx::dam_ci[1], fx::dam_ci[1].hxform), kDamHXformOff);
    EXPECT_EQ(Off(fx::dam_ci[1], fx::dam_ci[1].hphys), kDamHPhysOff);
    EXPECT_EQ(Off(fx::dam_props[0], fx::dam_props[0].maxshield), kMaxShieldOff);
    EXPECT_EQ(sizeof(SR15NetDamageableCD::SProperties), kDamPropsStride);
    EXPECT_EQ(sizeof(SR15NetHealBubbleCD::SProperties), kCDStride);
    EXPECT_EQ(Off(fx::cd_props[0], fx::cd_props[0].targetcomponent), kTargetComponentOff);
    EXPECT_EQ(Off(fx::actor_ci[1], fx::actor_ci[1].netid), kNetIdOff);
    EXPECT_EQ(Off(fx::team_ci[1], fx::team_ci[1].flags), kCIFlagsOff);
    EXPECT_EQ(Off(fx::bodies[1], fx::bodies[1].position), kBodyPositionOff);
    EXPECT_EQ(Off(fx::bodies[1], fx::bodies[1].scale), kBodyScaleOff);
    EXPECT_EQ(Off(fx::bodies[1], fx::bodies[1].rotation), kBodyRotationOff);
    EXPECT_EQ(Off(fx::space_a, fx::space_a.game), kSpaceGameOff);
    EXPECT_EQ(Off(fx::space_a, fx::space_a.id), kSpaceIdOff);
    EXPECT_EQ(Off(fx::space_a, fx::space_a.mainthread), kSpaceMainThreadOff);
    EXPECT_EQ(Off(fx::net, fx::net.m_flags), kNetFlagsOff);
    EXPECT_EQ(Off(fx::net, fx::net.m_userslots[0]), kNetUserSlotsOff);
    EXPECT_EQ(Off(fx::net, fx::net.m_players[0]), kNetPlayersOff);
    EXPECT_EQ(sizeof(NRadEngine::NRadGame::SR15NetPlayerInfo), kPlayerStride);
    EXPECT_EQ(Off(fx::net.m_players[0], fx::net.m_players[0].position), kPlayerPositionOff);
}

// Heal cases. Each one states the expected calls, their order, and the fields the body writes.

// Default world: target 1 inside (heals 2), target 2 outside (stop event). The order is the body's own call order.
TEST(HealBubbleActiveUpdate, InsideHealsOutsideStopsInBodyOrder)
{
    fx::Build();
    RunOnce();
    const std::vector<fx::Kind> want = {fx::kPhys, fx::kUserId, fx::kFind, fx::kUserId, fx::kValue, fx::kPhys, fx::kInside, fx::kBool,
                                        fx::kBool, fx::kBool, fx::kBool, fx::kAdd, fx::kUserId, fx::kValue, fx::kPhys,
                                        fx::kOutside, fx::kEvent};
    EXPECT_EQ(fx::order, want);
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].self, static_cast<const void*>(&fx::dam));
    EXPECT_EQ(fx::adds[0].h.index, 1);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
    EXPECT_EQ(fx::adds[0].healer.value, static_cast<std::uint32_t>((kUserGen << kGenShift) | kBubbleUserSlot));
}

// The cone is asked for every target, as the removed ConeFilter was, and its refusal puts an inside target outside: no heal, no
// SetTargetInsideBubble. The far targets stay outside through the body's own radius test whatever the cone answers.
TEST(HealBubbleActiveUpdate, ATargetTheConeRefusesIsOutsideTheBubble)
{
    fx::Build();
    fx::cone_refuse_all = true;
    RunOnce();
    EXPECT_EQ(fx::cone_calls, fx::target_count);
    EXPECT_EQ(std::count(fx::order.begin(), fx::order.end(), fx::kInside), 0);
    EXPECT_EQ(std::count(fx::order.begin(), fx::order.end(), fx::kOutside), fx::target_count);
    EXPECT_TRUE(fx::adds.empty());
}

TEST(HealBubbleActiveUpdate, TheConeGetsTheOwnersBodyFrame)
{
    fx::Build();
    fx::bodies[0].position = C3Vector{kOwnerFrameX, kOwnerFrameY, kOwnerFrameZ};
    fx::bodies[0].rotation.w = kOwnerFrameW;
    RunOnce();
    ASSERT_EQ(fx::cone_calls, fx::target_count);
    EXPECT_EQ(fx::cone_last_handle, static_cast<std::uint32_t>(1) | (static_cast<std::uint32_t>(kDamageableGen) << kGenShift));
    EXPECT_EQ(fx::cone_last_owner.position.x, kOwnerFrameX);
    EXPECT_EQ(fx::cone_last_owner.position.y, kOwnerFrameY);
    EXPECT_EQ(fx::cone_last_owner.rotation.w, kOwnerFrameW);
    fx::bodies[0].position = C3Vector{kZeroPos, kZeroPos, kZeroPos};
    fx::bodies[0].rotation.w = kZeroPos;
}

TEST(HealBubbleActiveUpdate, InsideTargetReceivesSetInsideWithSelfZeroAndPosition)
{
    fx::Build();
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    const auto& t = fx::targets_set[0];
    EXPECT_TRUE(t.inside);
    EXPECT_EQ(t.self, static_cast<const void*>(&fx::bubble));
    EXPECT_EQ(t.bubble, 0);
    EXPECT_EQ(t.target, static_cast<const void*>(&fx::tgt_cs));
    EXPECT_EQ(t.target_index, 1);
    EXPECT_EQ(t.pos.x, kPosNear_x);
    EXPECT_EQ(t.pos.y, kPosNear_y);
    EXPECT_EQ(t.self_flag, 0u);
}

TEST(HealBubbleActiveUpdate, OutsideTargetGetsSetOutsideAndStopEventWithPair)
{
    fx::Build();
    RunOnce();
    ASSERT_EQ(fx::events.size(), 1u);
    EXPECT_EQ(fx::events[0].event, kStoppedEventSymbol);
    EXPECT_EQ(fx::events[0].type, ~0ULL);
    EXPECT_EQ(fx::events[0].flags, 1u);
    EXPECT_EQ(fx::events[0].size, sizeof(NRadEngine::NRadGame::SR15NetPlayerStoppedHealingEvent));
    const auto e = As<NRadEngine::NRadGame::SR15NetPlayerStoppedHealingEvent>(fx::events[0]);
    EXPECT_EQ(e.healedid.value, static_cast<std::uint32_t>((kUserGen << kGenShift) | 1u));
    EXPECT_EQ(e.healerid.value, static_cast<std::uint32_t>((kUserGen << kGenShift) | kBubbleUserSlot));
    EXPECT_EQ(e.clearall, 0u);
    ASSERT_EQ(fx::targets_set.size(), kTargetsInUse);
    EXPECT_FALSE(fx::targets_set[1].inside);
    EXPECT_EQ(fx::targets_set[1].target_index, kTargetIndexTwo);
}

TEST(HealBubbleActiveUpdate, InsideHealUpdatesBubbleFieldsAndTeammateList)
{
    fx::Build();
    RunOnce();
    const auto& ci = fx::bubble_ci[0];
    EXPECT_EQ(ci.totalamounthealed, kHealedAmountInside);
    EXPECT_EQ(fx::tgt_ci[1].healedthisframe, 1u);
    EXPECT_EQ(ci.numteammateshealing, 1u);
    EXPECT_EQ(ci.currentteammateshealingids[0].value, static_cast<std::uint32_t>(kUserGen << kGenShift));
    EXPECT_EQ(ci.onlyhealedself, 0u);
    EXPECT_EQ(ci.playershealed, 1u << 0);
}

TEST(HealBubbleActiveUpdate, SelfHealUsesSelfMultiplierAndKeepsOnlyHealedSelf)
{
    fx::Build();
    // Target 1 becomes the bubble's own actor: the same guid, so the lookups resolve to the bubble's registrations.
    SActor bubble_actor{kBubbleActorIndex, kBubbleActorGen, 0, 0};
    fx::target_owner[1] = SActorGUID{fx::SymbolOf(kSpaceA), bubble_actor};
    fx::target_list[0] = SComponentGUID{fx::SymbolOf(kSpaceA), bubble_actor, fx::SymbolOf(kTargetComponent)};
    fx::registry.push_back({std::type_index(typeid(CR15NetDamageableCS)), &fx::space_a, kSpaceA, bubble_actor, kAllBitsSet, &fx::dam, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleTargetCS)), &fx::space_a, kSpaceA, bubble_actor, kTargetComponent, &fx::tgt_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetPropertyModifiersCS)), &fx::space_a, kSpaceA, bubble_actor, kAllBitsSet, &fx::mod_cs, SCompactPoolHandle{1, 0}});
    fx::actor_ci[1].netid = fx::actor_ci[0].netid;
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_EQ(fx::targets_set[0].self_flag, 1u);
    ASSERT_GE(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountSelf);
    EXPECT_EQ(fx::bubble_ci[0].onlyhealedself, 1u);
}

TEST(HealBubbleActiveUpdate, ZeroHealModifierMarksOutsideButStillAddsZero)
{
    fx::Build();
    fx::mod_value = kModZero;
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kAmountZero);
}

// The inside test reads the modifier's magnitude: -1 marks the target inside, and the heal carries the sign.
TEST(HealBubbleActiveUpdate, NegativeHealModifierMarksInside)
{
    fx::Build();
    fx::mod_value = kModNegative;
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_TRUE(fx::targets_set[0].inside);
    EXPECT_EQ(fx::targets_set[0].target_index, 1);
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountNegative);
}

TEST(HealBubbleActiveUpdate, ValueReadWithHealModifierNameAndDefaultOne)
{
    fx::Build();
    RunOnce();
    ASSERT_GE(fx::values.size(), 1u);
    EXPECT_EQ(fx::values[0].name, kModHealSymbol);
    EXPECT_EQ(fx::values[0].def, kModValue);
    EXPECT_EQ(fx::values[0].handle, 1);
}

TEST(HealBubbleActiveUpdate, NonAuthorityOnlyMarksTargetAndSendsNothing)
{
    fx::Build();
    fx::flags_word = kFlagsNoAuthority;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    EXPECT_TRUE(fx::events.empty());
    ASSERT_EQ(fx::targets_set.size(), kTargetsInUse);
    EXPECT_TRUE(fx::targets_set[0].inside);
    EXPECT_FALSE(fx::targets_set[1].inside);
}

TEST(HealBubbleActiveUpdate, MaxHealReachedSkipsTheHeal)
{
    fx::Build();
    fx::bubble_ci[0].maxhealamount = kMaxHealAmount;
    fx::bubble_ci[0].totalamounthealed = kTotalAtMax;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    EXPECT_EQ(fx::bubble_ci[0].totalamounthealed, kTotalAtMax);
}

TEST(HealBubbleActiveUpdate, MaxHealBelowLimitStillHeals)
{
    fx::Build();
    fx::bubble_ci[0].maxhealamount = kMaxHealAmount;
    fx::bubble_ci[0].totalamounthealed = kTotalBelowMax;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

TEST(HealBubbleActiveUpdate, FullShieldQueuesHealedEventAndNoShieldAdd)
{
    fx::Build();
    fx::dam_ci[1].currentshield = kShieldFull;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_GE(fx::events.size(), 1u);
    EXPECT_EQ(fx::events[0].event, kHealedEventSymbol);
    EXPECT_EQ(fx::events[0].type, ~0ULL);
    const auto e = As<NRadEngine::NRadGame::SR15NetPlayerHealedEvent>(fx::events[0]);
    EXPECT_EQ(e.healedid.value, static_cast<std::uint32_t>(kUserGen << kGenShift));
    EXPECT_EQ(e.healerid.value, static_cast<std::uint32_t>((kUserGen << kGenShift) | kBubbleUserSlot));
    EXPECT_EQ(e.healamt, 0.0f);
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 1u);
    EXPECT_EQ(fx::bubble_ci[0].totalamounthealed, 0.0f);
}

TEST(HealBubbleActiveUpdate, FullShieldWithInvalidHealedUserSendsNothing)
{
    fx::Build();
    fx::dam_ci[1].currentshield = kShieldFull;
    fx::actor_ci[1].netid = kNoNetId;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    // Target 2 is still outside and sends its own stop event; no healed event is sent for the invalid user.
    ASSERT_EQ(fx::events.size(), 1u);
    EXPECT_EQ(fx::events[0].event, kStoppedEventSymbol);
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 0u);
}

TEST(HealBubbleActiveUpdate, FullShieldWithInvalidBubbleUserSendsNothing)
{
    fx::Build();
    fx::dam_ci[1].currentshield = kShieldFull;
    fx::actor_ci[0].netid = kNoNetId; // the bubble's own user is invalid
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    // No healed event for the full-shield target, and target 2's stop event needs a valid bubble user too.
    EXPECT_TRUE(fx::events.empty());
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 0u);
}

TEST(HealBubbleActiveUpdate, RaycastFromAPresentHealerStartsAtTheHealersPosition)
{
    // Ordered before the null-healer case: a healer that exists is raycast from its own position, not the origin.
    fx::Build();
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 1}};
    fx::ray_result = 1;
    fx::net.m_players[0].position = C3Vector{kPosHealed_x, kPosHealed_y, kPosHealed_z};
    RunOnce();
    ASSERT_GE(fx::rays.size(), 1u);
    EXPECT_EQ(fx::rays[0].a.x, kPosHealer_x);
    EXPECT_EQ(fx::rays[0].b.x, kPosHealed_x);
}

TEST(HealBubbleActiveUpdate, InvalidBubbleUserSkipsHealAndEvents)
{
    fx::Build();
    fx::actor_ci[0].netid = kNoNetId;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    EXPECT_TRUE(fx::events.empty());
}

TEST(HealBubbleActiveUpdate, FourFlagsAllOnRaycastOccludedSkipsAfterFourRays)
{
    fx::Build();
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 1}};
    fx::ray_result = 1;
    fx::net.m_players[0].position = C3Vector{kPosHealed_x, kPosHealed_y, kPosHealed_z};
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::rays.size(), kRayCount);
    EXPECT_EQ(fx::rays[0].a.x, kPosHealer_x);
    EXPECT_EQ(fx::rays[0].b.x, kPosHealed_x);
    EXPECT_EQ(fx::rays[1].a.x, kPosHealer_x);
    EXPECT_EQ(fx::rays[1].b.x, kPosNear_x);
    EXPECT_EQ(fx::rays[kIndexTwo].a.x, kZeroPos);
    EXPECT_EQ(fx::rays[kIndexTwo].b.x, kPosHealed_x);
    EXPECT_EQ(fx::rays[kIndexThree].a.x, kZeroPos);
    EXPECT_EQ(fx::rays[kIndexThree].b.x, kPosNear_x);
}

TEST(HealBubbleActiveUpdate, FourFlagsAllOnRaycastClearHealsAfterOneRay)
{
    fx::Build();
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 1}};
    fx::ray_result = 0;
    RunOnce();
    EXPECT_EQ(fx::rays.size(), 1u);
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

TEST(HealBubbleActiveUpdate, ThreeFlagsOnRaysAreNotRunAndHealProceeds)
{
    fx::Build();
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 0}};
    fx::ray_result = 1;
    RunOnce();
    EXPECT_TRUE(fx::rays.empty());
    ASSERT_EQ(fx::adds.size(), 1u);
}

TEST(HealBubbleActiveUpdate, StackingDividesByUnpausedEnteredCount)
{
    fx::Build();
    fx::tgt_ci[1].count = kStackCountThree;
    fx::tgt_ci[1].enteredbubbles[0].flags = kEnteredFlagOn;
    fx::tgt_ci[1].enteredbubbles[1].flags = kEnteredFlagOff;
    fx::tgt_ci[1].enteredbubbles[kIndexTwo].flags = kEnteredFlagOn;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountStacked);
}

TEST(HealBubbleActiveUpdate, UniqueHealingOnlySkipsTargetHealedThisFrame)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::tgt_ci[1].healedthisframe = 1;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
    EXPECT_EQ(fx::targets_set[0].target_index, kTargetIndexTwo);
}

TEST(HealBubbleActiveUpdate, UniqueHealingOnlyOtherActiveBubbleSkipsTarget)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[kOtherBubbleIndex].status = 1;
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{kOtherBubbleIndex, 0}});
    fx::other_map[kOtherBubbleIndex] = SHandleEntry{kOtherBubbleIndex, 0};
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
}

// The same active other bubble with unique-healing-only off (the fixture's default 0): the body never looks at the other
// bubble, so the target is healed.
TEST(HealBubbleActiveUpdate, UniqueHealingOffOtherActiveBubbleStillHeals)
{
    fx::Build();
    fx::other_ci[kOtherBubbleIndex].status = 1;
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{kOtherBubbleIndex, 0}});
    fx::other_map[kOtherBubbleIndex] = SHandleEntry{kOtherBubbleIndex, 0};
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].h.index, 1);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_TRUE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, UniqueHealingOnlyOwnBubbleProceeds)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::bubble_ci[0].status = 1;
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::bubble, SCompactPoolHandle{0, 0}});
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
}

TEST(HealBubbleActiveUpdate, UniqueHealingOnlyForeignGamespaceOtherBubbleSkips)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[kOtherBubbleIndex].status = 1;
    fx::other_map[kOtherBubbleIndex] = SHandleEntry{kOtherBubbleIndex, 0};
    // Target 0 moves to gamespace B: its own registrations and its owner guid are re-keyed to B.
    SActor actor0 = fx::target_owner[1].actor;
    fx::target_owner[1] = SActorGUID{fx::SymbolOf(kSpaceB), actor0};
    fx::target_list[0] = SComponentGUID{fx::SymbolOf(kSpaceB), actor0, fx::SymbolOf(kTargetComponent)};
    fx::registry.push_back({std::type_index(typeid(CR15NetDamageableCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::dam, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleTargetCS)), &fx::space_b, kSpaceB, actor0, kTargetComponent, &fx::tgt_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetPropertyModifiersCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::mod_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetActorCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::actor_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{kOtherBubbleIndex, 0}});
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_EQ(fx::targets_set[0].target_index, kTargetIndexTwo);
}

// The target's owner has a heal bubble whose handle is not valid. Its slot reads status 1, so a body that read the status
// without the Valid() test would compare the handle (index 1, not the healing bubble's 0) and skip; the body heals.
TEST(HealBubbleActiveUpdate, UniqueHealingOnlyWithNoOtherBubbleStillHeals)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[kOtherBubbleIndex].status = 1;
    fx::other_map[kOtherBubbleIndex] = SHandleEntry{kOtherBubbleIndex, 0};
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{kOtherBubbleIndex, 0}});
    fx::invalid_handles.push_back({&fx::other_bubble, kOtherBubbleIndex});
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].h.index, 1);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_TRUE(fx::targets_set[0].inside);
}

// An active bubble in the same gamespace whose handle has the healing bubble's index and another generation: a stale handle,
// not this bubble, so the target is skipped.
TEST(HealBubbleActiveUpdate, UniqueHealingOnlyOtherBubbleSameIndexOtherGenerationSkips)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[0].status = 1;
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{0, kStaleBubbleGeneration}});
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
    EXPECT_EQ(fx::targets_set[0].target_index, kTargetIndexTwo);
}

// Unique-healing-only off (the fixture's 0) and a target another bubble already healed this frame: the healed-this-frame skip
// applies only with the flag on, so the target is healed.
TEST(HealBubbleActiveUpdate, UniqueHealingOffHealedThisFrameStillHeals)
{
    fx::Build();
    fx::tgt_ci[1].healedthisframe = 1;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].h.index, 1);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

// Unique-healing-only on, no other bubble, and a target with two unpaused entered bubbles: the divide by the unpaused count runs
// only with the flag off, so the heal is not divided.
TEST(HealBubbleActiveUpdate, UniqueHealingOnlyDoesNotDivideByEnteredCount)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::tgt_ci[1].count = kStackCountThree;
    fx::tgt_ci[1].enteredbubbles[0].flags = kEnteredFlagOn;
    fx::tgt_ci[1].enteredbubbles[1].flags = kEnteredFlagOff;
    fx::tgt_ci[1].enteredbubbles[kIndexTwo].flags = kEnteredFlagOn;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

// As UniqueHealingOnlyForeignGamespaceOtherBubbleSkips, but the foreign active bubble's handle equals the healing bubble's own
// ({0, 0}; pools are per gamespace, so handles can coincide). The gamespace test skips the target before the handles are compared.
TEST(HealBubbleActiveUpdate, UniqueHealingOnlyForeignGamespaceSameHandleSkips)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[0].status = 1;
    fx::other_map[0] = SHandleEntry{0, 0};
    SActor actor0 = fx::target_owner[1].actor;
    fx::target_owner[1] = SActorGUID{fx::SymbolOf(kSpaceB), actor0};
    fx::target_list[0] = SComponentGUID{fx::SymbolOf(kSpaceB), actor0, fx::SymbolOf(kTargetComponent)};
    fx::registry.push_back({std::type_index(typeid(CR15NetDamageableCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::dam, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleTargetCS)), &fx::space_b, kSpaceB, actor0, kTargetComponent, &fx::tgt_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetPropertyModifiersCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::mod_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetActorCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::actor_cs, SCompactPoolHandle{1, 0}});
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_b, kSpaceB, actor0, kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{0, 0}});
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_EQ(fx::targets_set[0].target_index, kTargetIndexTwo);
}

// Unique-healing-only on and the target's owner has a valid bubble whose status is neither 0 nor 1: the body compares the
// status with exactly 1, so that bubble does not count as active and the target is healed.
TEST(HealBubbleActiveUpdate, UniqueHealingOnlyOtherBubbleStatusNotOneStillHeals)
{
    fx::Build();
    fx::bubble.m_uniquehealingonly = 1;
    fx::other_ci[kOtherBubbleIndex].status = kStatusNotActive;
    fx::registry.push_back({std::type_index(typeid(CR15NetHealBubbleCS)), &fx::space_a, kSpaceA, fx::target_owner[1].actor,
                            kAllBitsSet, &fx::other_bubble, SCompactPoolHandle{kOtherBubbleIndex, 0}});
    fx::other_map[kOtherBubbleIndex] = SHandleEntry{kOtherBubbleIndex, 0};
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].h.index, 1);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

// The inside target's CR15NetActorCS lookup misses, so its handle is {kNullHandleIndex, 0}. The body reads no handle map at the
// null index: the net id is ~0, the user id is invalid, and the target is not healed. The actor system's wide map points the
// null index at slot 1, which holds a valid net id, so a body that read it would heal.
TEST(HealBubbleActiveUpdate, ActorLookupMissGivesNoNetIdAndNoHeal)
{
    fx::Build();
    SActor actor0 = fx::target_owner[1].actor;
    for (auto it = fx::registry.begin(); it != fx::registry.end();) {
        if (it->type == std::type_index(typeid(CR15NetActorCS)) && fx::SameActor(it->actor, actor0))
            it = fx::registry.erase(it);
        else
            ++it;
    }
    std::memset(fx::wide_actor_map, 0, sizeof(fx::wide_actor_map));
    for (std::uint16_t i = 0; i < kMaxSlots; ++i)
        fx::wide_actor_map[i] = fx::actor_map[i];
    fx::wide_actor_map[kNullHandleIndex] = SHandleEntry{1, 0};
    fx::actor_cs.m_handlemap = fx::wide_actor_map;
    fx::miss_actor_system = &fx::actor_cs;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_GE(fx::userid_netids.size(), kTargetsInUse);
    EXPECT_EQ(fx::userid_netids[1], kNoNetId);
}

TEST(HealBubbleActiveUpdate, TimeToMaxLerpBeforeMaxScalesTheHeal)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = kTimeToMaxHeal;
    fx::bubble_ci[0].currenttimer = kTimerBeforeMax;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountLerp);
}

TEST(HealBubbleActiveUpdate, TimeToMaxAtMaxDoesNotLerp)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = kTimeToMaxHeal;
    fx::bubble_ci[0].currenttimer = kTimerAtMax;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountNoLerp);
}

TEST(HealBubbleActiveUpdate, InfiniteTimeToMaxAtMaxDoesNotLerp)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = kTimeToMaxInfinite;
    fx::bubble_ci[0].currenttimer = kTimeToMaxInfinite;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountNoLerp);
}

TEST(HealBubbleActiveUpdate, TimerPastMaxDoesNotLerp)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = kTimeToMaxHeal;
    fx::bubble_ci[0].currenttimer = kTimerPastMax;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountNoLerp);
}

TEST(HealBubbleActiveUpdate, ZeroTimeToMaxDoesNotLerp)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = 0.0f;
    fx::bubble_ci[0].currenttimer = kTimerBeforeMax;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountNoLerp);
}

TEST(HealBubbleActiveUpdate, ZeroHealDurationDoesNotScaleByDt)
{
    fx::Build();
    fx::bubble_ci[0].healduration = 0.0f;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealAmount);
}

TEST(HealBubbleActiveUpdate, InvalidDamageableSkipsBeforeAnyTargetCall)
{
    fx::Build();
    fx::invalid_handles.push_back({&fx::dam, 1});
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, InvalidHealTargetSkipsBeforeAnyTargetCall)
{
    fx::Build();
    fx::invalid_handles.push_back({&fx::tgt_cs, 1});
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_EQ(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, TeamIdFromFlagsZeroOneOrNone)
{
    fx::Build();
    fx::team_ci[0].flags = kTeamFlagsZero;
    RunOnce();
    ASSERT_GE(fx::finds.size(), 1u);
    EXPECT_EQ(fx::finds[0].team, kTeamIdZero);
    fx::Build();
    fx::team_ci[0].flags = kTeamFlagsUnset;
    RunOnce();
    EXPECT_EQ(fx::finds[0].team, kTeamIdNone);
    fx::Build();
    fx::team_ci[0].flags = kTeamFlagsNone;
    RunOnce();
    EXPECT_EQ(fx::finds[0].team, kTeamIdNone);
    fx::Build();
    RunOnce();
    EXPECT_EQ(fx::finds[0].team, kTeamIdOne);
    EXPECT_EQ(fx::finds[0].component, kTargetComponent);
}

TEST(HealBubbleActiveUpdate, TargetCountBoundsTheLoop)
{
    fx::Build();
    fx::target_count = kTargetCount;
    RunOnce();
    EXPECT_EQ(fx::targets_set.size(), kTargetsThreeInUse);
    ASSERT_EQ(fx::targets_set.size(), kTargetsThreeInUse);
    EXPECT_EQ(fx::targets_set[kIndexTwo].target_index, kTargetIndexThree);
}

TEST(HealBubbleActiveUpdate, ActorTransformFallsBackToTransformWhenNoBody)
{
    fx::Build();
    fx::body_for_handle[1] = kNoBody;
    fx::xform_for_handle[1].position = C3Vector{kPosNear_x, kPosNear_y, kZeroPos};
    RunOnce();
    ASSERT_EQ(fx::xform_calls.size(), 1u);
    EXPECT_EQ(fx::xform_calls[0].index, 1);
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_TRUE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, AreaCenterIsBubbleBodyPosition)
{
    fx::Build();
    fx::bodies[0].position = C3Vector{kPosFarBody_x, kZeroPos, kZeroPos};
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, AreaCenterIsOriginWhenBubbleBodyMissing)
{
    fx::Build();
    fx::body_for_handle[0] = kNoBody;
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_TRUE(fx::targets_set[0].inside);
}

TEST(HealBubbleActiveUpdate, HealedPlayerIdSetsItsPlayersHealedBit)
{
    fx::Build();
    fx::actor_ci[1].netid = (kUserGen << kGenShift) | kPlayerSlotFive;
    fx::net.m_players[kPlayerSlotFive].position = C3Vector{kPosNear_x, kPosNear_y, kZeroPos};
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::bubble_ci[0].playershealed, kPlayersHealedFive);
}

TEST(HealBubbleActiveUpdate, HealingTeammateListCapsAtSixteen)
{
    fx::Build();
    fx::actor_ci[1].netid = 1;
    fx::bubble_ci[0].numteammateshealing = kHealedSlotCount;
    for (std::uint32_t i = 0; i < kHealedSlotCount; ++i)
        fx::bubble_ci[0].currentteammateshealingids[i].value = static_cast<std::uint32_t>(kUnlistedBase + i);
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, kHealedSlotCount);
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[kHealedSlotCount - 1].value,
              static_cast<std::uint32_t>(kUnlistedBase + kHealedSlotCount - 1));
    EXPECT_TRUE(fx::adds.empty() == false);
}

TEST(HealBubbleActiveUpdate, HealingTeammateAlreadyListedIsNotAddedAgain)
{
    fx::Build();
    fx::bubble_ci[0].numteammateshealing = 1;
    fx::bubble_ci[0].currentteammateshealingids[0].value = static_cast<std::uint32_t>(kUserGen << kGenShift);
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 1u);
}

TEST(HealBubbleActiveUpdate, NotMainThreadQueuesAddInsteadOfCalling)
{
    fx::Build();
    fx::space_a.mainthread = 0;
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    EXPECT_EQ(fx::queue_count, 1);
    using SFunctor = NRadEngine::CDeferredMethodQueue::SFunctor3<void, CR15NetDamageableCS,
                                                                           SCompactPoolHandle, float, SR15NetUserId>;
    EXPECT_EQ(fx::g_queued<SFunctor>.object, &fx::dam);
    EXPECT_EQ(fx::g_queued<SFunctor>.a.Index(), 1);
    EXPECT_EQ(fx::g_queued<SFunctor>.b, kHealedAmountInside);
    EXPECT_EQ(fx::g_queued<SFunctor>.d.value, static_cast<std::uint32_t>((kUserGen << kGenShift) | kBubbleUserSlot));
    EXPECT_EQ(fx::g_queued<SFunctor>.method, &CR15NetDamageableCS::AddCurrentShield);
}

TEST(HealBubbleActiveUpdate, DistanceEqualToRadiusIsOutside)
{
    fx::Build();
    fx::bodies[1].position = C3Vector{kHealRadius, kZeroPos, kZeroPos};
    RunOnce();
    ASSERT_GE(fx::targets_set.size(), 1u);
    EXPECT_FALSE(fx::targets_set[0].inside);
    EXPECT_TRUE(fx::adds.empty());
}

TEST(HealBubbleActiveUpdate, DeltaTimeScalesHealOverDuration)
{
    fx::Build();
    fx::bubble.UpdateActiveHealBubble(SCompactPoolHandle{0, 0}, kDtDouble);
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountDoubleDt);
}

TEST(HealBubbleActiveUpdate, OutsideTargetRemovesItsHealingTeammate)
{
    fx::Build();
    const auto user1 = static_cast<std::uint32_t>((kUserGen << kGenShift) | 1u);
    const auto user0 = static_cast<std::uint32_t>(kUserGen << kGenShift);
    fx::bubble_ci[0].numteammateshealing = 1;
    fx::bubble_ci[0].currentteammateshealingids[0].value = user1;
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 1u);
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[0].value, user0);
}

TEST(HealBubbleActiveUpdate, TotalAmountHealedAccumulatesAcrossHeals)
{
    fx::Build();
    fx::bubble_ci[0].totalamounthealed = kTotalBelowMax;
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].totalamounthealed, kTotalBelowMax + kHealedAmountInside);
}

TEST(HealBubbleActiveUpdate, AuthorityIsBitOneOrBitSixWithoutBitTwo)
{
    // IsAuthority: bit 1 set, or bit 6 set with bit 2 clear. An authority run adds a shield; a non-authority run adds none.
    constexpr std::uint64_t kBitOne = 0x2ULL;
    constexpr std::uint64_t kBitTwo = 0x4ULL;
    constexpr std::uint64_t kBitThree = 0x8ULL;
    constexpr std::uint64_t kBitFive = 0x20ULL;
    constexpr std::uint64_t kBitSix = 0x40ULL;
    constexpr std::uint64_t kBitSeven = 0x80ULL;
    constexpr std::uint64_t kBitZero = 0x1ULL;
    const std::uint64_t kAuthorityFlags[] = {kBitOne, kBitSix, kBitSix | kBitThree};
    const std::uint64_t kNotAuthorityFlags[] = {0ULL, kBitZero, kBitTwo, kBitThree, kBitFive, kBitSix | kBitTwo, kBitSeven};
    for (std::uint64_t f : kAuthorityFlags) {
        fx::Build();
        fx::flags_word = f;
        RunOnce();
        EXPECT_FALSE(fx::adds.empty()) << "flags=" << f;
    }
    for (std::uint64_t f : kNotAuthorityFlags) {
        fx::Build();
        fx::flags_word = f;
        RunOnce();
        EXPECT_TRUE(fx::adds.empty()) << "flags=" << f;
    }
}

TEST(HealBubbleActiveUpdate, OutsideTargetRemovesTheLastOfTwoHealingTeammates)
{
    fx::Build();
    constexpr std::uint32_t kTwoTeammates = 2;
    const auto user1 = static_cast<std::uint32_t>((kUserGen << kGenShift) | 1u);
    const auto user0 = static_cast<std::uint32_t>(kUserGen << kGenShift);
    fx::bubble_ci[0].numteammateshealing = kTwoTeammates;
    fx::bubble_ci[0].currentteammateshealingids[0].value = user0;
    fx::bubble_ci[0].currentteammateshealingids[1].value = user1;
    constexpr std::uint32_t kStaleSentinel = 0xABCD0001u;
    fx::bubble_ci[0].currentteammateshealingids[kIndexTwo].value = kStaleSentinel;
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, 1u);
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[0].value, user0);
    // The shift stops at the last entry: the slot at the new count keeps its stale value, and the slot past it is not read into it.
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[1].value, user1);
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[kIndexTwo].value, kStaleSentinel);
}

TEST(HealBubbleActiveUpdate, PlayerShealedKeepsEarlierBitsAndSetsTheHealedSlotBit)
{
    fx::Build();
    constexpr unsigned kEarlierBitIndex = 3;
    constexpr std::uint16_t kEarlierBit = 1u << kEarlierBitIndex;
    constexpr std::uint16_t kHealedSlotBit = 1u;
    fx::bubble_ci[0].playershealed = kEarlierBit;
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].playershealed, static_cast<std::uint16_t>(kEarlierBit | kHealedSlotBit));
}

TEST(HealBubbleActiveUpdate, PlayerShealedSlotSixteenSetsNoBit)
{
    // A slot of 16 shifts 1 past the 16 bits of playershealed, so the bit is truncated and nothing is set.
    fx::Build();
    constexpr std::uint32_t kSlotSixteen = 0x10;
    for (std::uint16_t h = 1; h < kMaxSlots; ++h)
        fx::actor_ci[h].netid = static_cast<std::uint32_t>((kUserGen << kGenShift) | kSlotSixteen);
    RunOnce();
    EXPECT_EQ(fx::bubble_ci[0].playershealed, 0u);
}

TEST(HealBubbleActiveUpdate, UnpausedCountIgnoresPausedEnteredBubbleFlags)
{
    // An entry whose flags carry bit 1 (paused) and not bit 0 is not counted: no stacking divide.
    fx::Build();
    constexpr std::uint32_t kPausedFlag = 0x2;
    fx::tgt_ci[1].count = kStackCountThree;
    fx::tgt_ci[1].enteredbubbles[0].flags = kPausedFlag;
    fx::tgt_ci[1].enteredbubbles[1].flags = kPausedFlag;
    fx::tgt_ci[1].enteredbubbles[kIndexTwo].flags = kPausedFlag;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

TEST(HealBubbleActiveUpdate, FullShieldReadsTheDamageablesOwnPropsEntry)
{
    // The healed damageable's dataidx names entry 1 of the props table; entry 0 stays at kMaxShield, so a read of
    // entry 0 instead would see a shield below max and add one.
    constexpr std::uint32_t kSecondPropsIndex = 1;
    constexpr std::size_t kOneAddLess = 1;
    fx::Build();
    RunOnce();
    const std::size_t defaultadds = fx::adds.size();
    fx::Build();
    fx::dam_ci[1].dataidx = kSecondPropsIndex;
    fx::dam_props[kSecondPropsIndex].maxshield = kShieldBelowMax;
    RunOnce();
    EXPECT_EQ(fx::adds.size() + kOneAddLess, defaultadds);
}

TEST(HealBubbleActiveUpdate, BalanceFlagsAskTheirDefaultOfZero)
{
    // A flag absent from the balance table is read with a default of 0: a default of 1 would raycast it.
    fx::Build();
    constexpr unsigned kBalanceFlagDefault = 0;
    constexpr std::size_t kAtLeastOneRead = 1;
    const auto name = static_cast<std::uint64_t>(SymbolOf(kFlagSymbol0).value);
    RunOnce();
    std::size_t seen = 0;
    for (const auto& b : fx::bools) {
        if (b.name == name) {
            ++seen;
            EXPECT_EQ(b.def, kBalanceFlagDefault);
        }
    }
    EXPECT_GE(seen, kAtLeastOneRead);
}

// NetPlayerInfo, driven through the first raycast: with all four flags on, ray 0 runs from the healer's position to the healed
// user's position, and a user with no player entry reads the origin. Player p stands at x = kPlayerBaseX + p; user slot i names
// player 15 - i with generation kUserGen + i, so a wrong index, mask, slot or generation reads a different player.
constexpr float kPlayerBaseX = 100.0f;
constexpr float kDecoyX = 500.0f;
constexpr std::uint16_t kLastUserSlot = kUserSlotCount - 1;
constexpr std::uint16_t kAllGenerationBits = 0xffff;
constexpr std::uint16_t kNoPlayerSlot = 0xffff;
constexpr std::uint32_t kFirstBeyondIndexBit = 4;
constexpr std::uint32_t kLastIndexBit = 15;
constexpr std::uint32_t kGenerationBits = 16;
constexpr std::uint32_t kSlotInsideTheArray = 3;
constexpr std::uint16_t kPlayerOfThatSlot = 5;

inline float PlayerX(unsigned player)
{
    return kPlayerBaseX + static_cast<float>(player);
}

inline void SetAllFlagsOnAndOccluded()
{
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 1}};
    fx::ray_result = 1;
}

inline void PlacePlayers()
{
    for (std::uint16_t p = 0; p < kUserSlotCount; ++p)
        fx::net.m_players[p].position = C3Vector{PlayerX(p), kZeroPos, kZeroPos};
}

inline std::uint64_t UserNetId(std::uint64_t generation, std::uint64_t slot)
{
    return (generation << kGenShift) | slot;
}

// Runs one heal of target 1 for the user id given and returns the first ray, from the healer to the healed position.
inline fx::RayCall FirstRayForHealedNetId(std::uint64_t netid)
{
    fx::actor_ci[1].netid = netid;
    RunOnce();
    EXPECT_GE(fx::rays.size(), 1u);
    return fx::rays.empty() ? fx::RayCall{} : fx::rays[0];
}

TEST(HealBubbleActiveUpdate, NetPlayerInfoReadsEachUserSlotsOwnEntryAndPlayer)
{
    for (std::uint16_t i = 0; i < kUserSlotCount; ++i) {
        SCOPED_TRACE(i);
        fx::Build();
        SetAllFlagsOnAndOccluded();
        PlacePlayers();
        for (std::uint16_t k = 0; k < kUserSlotCount; ++k)
            fx::net.m_userslots[k] = SHandleEntry{static_cast<std::uint16_t>(kLastUserSlot - k), static_cast<std::uint16_t>(kUserGen + k)};
        fx::actor_ci[0].netid = UserNetId(kUserGen + kLastUserSlot, kLastUserSlot);
        const fx::RayCall ray = FirstRayForHealedNetId(UserNetId(kUserGen + i, i));
        EXPECT_EQ(ray.b.x, PlayerX(kLastUserSlot - i));
        EXPECT_EQ(ray.a.x, PlayerX(0));
    }
}

TEST(HealBubbleActiveUpdate, NetPlayerInfoMatchesEveryGenerationBitAndRefusesEachOneBitMismatch)
{
    for (std::uint32_t b = 0; b < kGenerationBits; ++b) {
        SCOPED_TRACE(b);
        const std::uint16_t generation = static_cast<std::uint16_t>(1u << b);
        fx::Build();
        SetAllFlagsOnAndOccluded();
        PlacePlayers();
        fx::net.m_userslots[kSlotInsideTheArray] = SHandleEntry{kPlayerOfThatSlot, generation};
        EXPECT_EQ(FirstRayForHealedNetId(UserNetId(generation, kSlotInsideTheArray)).b.x, PlayerX(kPlayerOfThatSlot));

        fx::Build();
        SetAllFlagsOnAndOccluded();
        PlacePlayers();
        fx::net.m_userslots[kSlotInsideTheArray] = SHandleEntry{kPlayerOfThatSlot, static_cast<std::uint16_t>(kUserGen ^ generation)};
        EXPECT_EQ(FirstRayForHealedNetId(UserNetId(kUserGen, kSlotInsideTheArray)).b.x, kZeroPos);
    }
}

TEST(HealBubbleActiveUpdate, NetPlayerInfoRefusesTheAllOnesGeneration)
{
    fx::Build();
    SetAllFlagsOnAndOccluded();
    PlacePlayers();
    fx::net.m_userslots[kSlotInsideTheArray] = SHandleEntry{kPlayerOfThatSlot, kAllGenerationBits};
    EXPECT_EQ(FirstRayForHealedNetId(UserNetId(kAllGenerationBits, kSlotInsideTheArray)).b.x, kZeroPos);
}

TEST(HealBubbleActiveUpdate, NetPlayerInfoRefusesTheNoPlayerSlot)
{
    fx::Build();
    SetAllFlagsOnAndOccluded();
    PlacePlayers();
    fx::SetPlayerPositionRaw(kNoPlayerSlot, C3Vector{kDecoyX, kZeroPos, kZeroPos});
    fx::net.m_userslots[kSlotInsideTheArray] = SHandleEntry{kNoPlayerSlot, static_cast<std::uint16_t>(kUserGen)};
    EXPECT_EQ(FirstRayForHealedNetId(UserNetId(kUserGen, kSlotInsideTheArray)).b.x, kZeroPos);
}

TEST(HealBubbleActiveUpdate, NetPlayerInfoRefusesEachUserIndexBitAboveTheArray)
{
    for (std::uint32_t b = kFirstBeyondIndexBit; b <= kLastIndexBit; ++b) {
        SCOPED_TRACE(b);
        const std::size_t index = static_cast<std::size_t>(1u) << b;
        fx::Build();
        SetAllFlagsOnAndOccluded();
        PlacePlayers();
        fx::SetUserSlotRaw(index, SHandleEntry{kPlayerOfThatSlot, static_cast<std::uint16_t>(kUserGen)});
        EXPECT_EQ(FirstRayForHealedNetId(UserNetId(kUserGen, index)).b.x, kZeroPos);
    }
}

TEST(HealBubbleActiveUpdate, PlayersHealedBitIsTheUserSlotBitAndNothingPastSixteen)
{
    constexpr std::uint32_t kLastDefinedShift = 31;
    for (std::uint32_t s = 0; s <= kLastDefinedShift; ++s) {
        SCOPED_TRACE(s);
        fx::Build();
        fx::actor_ci[1].netid = UserNetId(kUserGen, s);
        RunOnce();
        const std::uint16_t want = s < kHealedSlotCount ? static_cast<std::uint16_t>(1u << s) : static_cast<std::uint16_t>(0);
        EXPECT_EQ(fx::bubble_ci[0].playershealed, want);
    }
}

TEST(HealBubbleActiveUpdate, HealAndStopEventsAreSixteenBytes)
{
    static_assert(sizeof(NRadEngine::NRadGame::SR15NetPlayerHealedEvent) == sizeof(NRadEngine::NRadGame::SR15NetPlayerStoppedHealingEvent),
                  "both events are the same 16 bytes");
    EXPECT_EQ(sizeof(NRadEngine::NRadGame::SR15NetPlayerHealedEvent), kEventDataBytes);
}

// A shield within the epsilon below max counts as full: a healed event, no shield add.
TEST(HealBubbleActiveUpdate, FullShieldWithinEpsilonBelowMaxCountsAsFull)
{
    fx::Build();
    fx::dam_props[0].maxshield = kSmallMaxShield;
    fx::dam_props[1].maxshield = kSmallMaxShield;
    fx::dam_ci[1].currentshield = kSmallMaxShield - kWithinEpsilon;
    ASSERT_LT(fx::dam_ci[1].currentshield, kSmallMaxShield);
    RunOnce();
    EXPECT_TRUE(fx::adds.empty());
    ASSERT_GE(fx::events.size(), 1u);
    EXPECT_EQ(fx::events[0].event, kHealedEventSymbol);
    const auto e = As<NRadEngine::NRadGame::SR15NetPlayerHealedEvent>(fx::events[0]);
    EXPECT_EQ(e.healedid.value, static_cast<std::uint32_t>(kUserGen << kGenShift));
    EXPECT_EQ(fx::bubble_ci[0].totalamounthealed, 0.0f);
}

// The outside (stop) branch with an invalid healed user: no stop event, and the invalid id stays in the teammate list.
TEST(HealBubbleActiveUpdate, OutsideTargetWithInvalidHealedUserSendsNoStop)
{
    fx::Build();
    fx::actor_ci[kTargetIndexTwo].netid = kNoNetId;
    fx::bubble_ci[0].numteammateshealing = 1;
    fx::bubble_ci[0].currentteammateshealingids[0].value = kInvalidUserIdValue;
    RunOnce();
    EXPECT_TRUE(fx::events.empty());
    ASSERT_EQ(fx::targets_set.size(), kTargetsInUse);
    EXPECT_FALSE(fx::targets_set[1].inside);
    EXPECT_EQ(fx::targets_set[1].target_index, kTargetIndexTwo);
    EXPECT_EQ(fx::bubble_ci[0].numteammateshealing, kTeammatesInvalidPlusHealed);
    EXPECT_EQ(fx::bubble_ci[0].currentteammateshealingids[0].value, kInvalidUserIdValue);
}

// No time-to-max and a timer below zero: the lerp does not run (it would divide by zero).
TEST(HealBubbleActiveUpdate, ZeroTimeToMaxWithNegativeTimerDoesNotLerp)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = 0.0f;
    fx::bubble_ci[0].currenttimer = kTimerNegative;
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_EQ(fx::adds[0].amount, kHealedAmountInside);
}

// Decision 2 of the source's header ("behaviour fixed on the way": the heal lerp tests !(currenttimer >= timetomaxheal), the ordered
// form). A NaN timer is not at the maximum for that compare, so the lerp runs and the amount is NaN. The < form is false for NaN and
// would leave the amount unlerped: this case is the one that tells the two apart.
TEST(HealBubbleActiveUpdate, Decision2NaNTimerLerpsBecauseTheCompareIsOrdered)
{
    fx::Build();
    fx::bubble_ci[0].timetomaxheal = kTimeToMaxHeal;
    fx::bubble_ci[0].currenttimer = std::numeric_limits<float>::quiet_NaN();
    RunOnce();
    ASSERT_EQ(fx::adds.size(), 1u);
    EXPECT_TRUE(std::isnan(fx::adds[0].amount)) << "the ordered compare lerps a NaN timer, so the amount is NaN";
}

// Decision 3 of the source's header comments (BalanceJson, "inlined"): with the balance lock set, every occlusion flag's lookup falls
// back to CJsonConfigCS, keyed by the settings key; the locked table is not read.
TEST(HealBubbleActiveUpdate, Decision3LockSetFallsBackToConfigForEveryFlag)
{
    fx::Build();
    DAT_038af764.balancelock = 1;
    RunOnce();
    ASSERT_EQ(fx::fallback_names.size(), kOcclusionFlagCount) << "one config fallback per occlusion flag";
    for (std::uint64_t name : fx::fallback_names) {
        EXPECT_EQ(name, static_cast<std::uint64_t>(DAT_038af764.settingskey.value)) << "keyed by the settings key";
    }
}

// Decision 3, the lock-clear side: with the lock clear (Build's default) the balance table answers each occlusion flag through its
// settings entry, entry 1, whose value is the CJson the body reads, and the config fallback is not asked. The fake's Boolean answers
// from bool_table for any receiver, so the fallback would answer 1 here too; what tells the two apart is the fallback call and the
// receiver of each flag's Boolean, not the rays. A body that answers from config when the lock is clear asks the fallback for every
// flag and fails the first EXPECT.
TEST(HealBubbleActiveUpdate, Decision3LockClearTableAnswersAndConfigIsNotAsked)
{
    fx::Build();
    fx::bool_table = {{kFlagSymbol0, 1}, {kFlagSymbol1, 1}, {kFlagSymbol2, 1}, {kFlagSymbol3, 1}};
    fx::ray_result = 1;
    RunOnce();
    EXPECT_TRUE(fx::fallback_names.empty()) << "the lock is clear, so no flag is read through the config fallback";
    ASSERT_EQ(fx::bools.size(), kOcclusionFlagCount) << "one table read per occlusion flag";
    for (const auto& b : fx::bools) {
        EXPECT_EQ(b.self, static_cast<const void*>(&fx::balance_entries[1].value))
            << "the flag is read from the table's settings entry";
    }
    EXPECT_EQ(fx::rays.size(), kRayCount) << "the four table answers run all four rays";
    EXPECT_TRUE(fx::adds.empty()) << "the blocked ray skips the heal";
}
