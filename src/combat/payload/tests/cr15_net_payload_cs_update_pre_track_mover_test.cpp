// test_payload_pre_track_mover: the body of CR15NetPayloadCS::UpdatePreTrackMover, run on fake objects.
// The body (src/combat/payload/cr15_net_payload_cs_update_pre_track_mover.cpp, REVIEW grade) is included, not linked.
// Every out-of-line member the body calls and does not define is defined here as a fake. Each fake records its arguments
// and its receiver ("this") in separate fields, and each case reads them back.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "combat/payload/cr15_net_payload_cs_update_pre_track_mover.cpp"

using namespace NRadEngine;
using namespace NRadEngine::NRadGame;

namespace {

// Symbols. The body reads each DAT_ string as the 8-byte CSymbol64 at its address; the definitions below write the value
// into the low byte and zero the other seven. The values are the test's own, chosen so that no two symbols are equal.
constexpr int64_t kSymGameState = 1;          // DAT_02ca741a "game_state"
constexpr int64_t kSymMainLoop = 2;           // DAT_02cafec7 "main_loop_update"
constexpr int64_t kSymStill = 3;              // DAT_032cbb92 "still"
constexpr int64_t kSymForward = 4;            // DAT_032cbba8 "forward"
constexpr int64_t kSymBackward = 5;           // DAT_032cbbc0 "backward"
constexpr int64_t kSymCountChanged = 6;       // DAT_032cfc4e "delegate_OnClaimCountsChanged"
constexpr int64_t kSymOtherState = 7;         // a game state that is not main_loop_update
constexpr int64_t kSymDisableObjectives = 8;  // CR15NetPropertyModifiersCS::kDisableObjectives
constexpr int64_t kSymOtherModifier = 9;      // a modifier that is not DisableObjectives
constexpr int64_t kSymPayloadType = 10;       // the payload component's type, from the fake ComponentID

// Named values of the fixture. Each one is the test's own choice; the layout constants are the body's own offset comments.
constexpr int64_t kSpaceA = 0xa1;
constexpr int64_t kSpaceB = 0xb2;
constexpr uint64_t kReliableFlag = 0x40;
constexpr uint64_t kAllPeersValue = 0x77;
constexpr uint32_t kInvalidUserValue = 0xffffffffu;
constexpr uint32_t kGenerationShift = 16;
constexpr uint16_t kUserGeneration = 3;
constexpr uint16_t kActorGeneration = 5;
constexpr uint32_t kActorUidBase = 0x100;
constexpr uint32_t kPayloadUid = 0x200;
constexpr uint16_t kHandleGeneration = 7;
constexpr uint16_t kNetIdBase = 0x40;
constexpr uint32_t kPayloadFlagHigh = 0x40;
constexpr float kAccelRate = 2.0f;

constexpr std::size_t kPayloadSlots = 8;
// Handle slots: enough for the two wide handle indices below (one just past the 8-bit range, one with the top bit set).
constexpr std::size_t kHandleSlots = 0x8400;
constexpr uint16_t kWideHandleLow = 0x0134;   // above 0xff; its low byte 0x34 is the decoy slot
constexpr uint16_t kWideHandleTop = 0x8234;   // top bit set; its low byte 0x34 is the decoy slot
constexpr uint16_t kLowByteMask = 0xff;
constexpr uint32_t kAllFlagBits = 0xffffffffu;   // every bit of comps.flags set, so each mask's bits show
constexpr uint32_t kLowFlagMask = 0x1f;          // the body's msg.flags = ci.flags & 0x1f (the flag bits below the count bit)
constexpr std::size_t kIndexBits = 16;           // a uint16 index: the single-bit changes of kNoPoint
constexpr std::size_t kStateBits = 64;           // the bits of the game's state word
constexpr std::size_t kSymbolWordCount = 7;      // the six ids and the closing zero word
constexpr std::size_t kSpaceAlternation = 2;     // user slots alternate between the two game spaces
constexpr uint16_t kPrevPoint = 3;               // the mover's previous track point in the point cases
constexpr uint16_t kOtherPoint = 4;              // an ordinary point (not the track start)
constexpr uint16_t kNextPoint = 5;
constexpr uint16_t kHandleA = 5;                 // handle indices the loop cases give the payloads
constexpr uint16_t kHandleB = 2;
constexpr uint16_t kHandleC = 7;
constexpr uint16_t kHandleD = 6;
constexpr uint16_t kTouchSecond = 4;
constexpr uint16_t kTouchThird = 2;
constexpr std::size_t kIndexThird = 2;           // the third element of an array
constexpr std::size_t kIndexFourth = 3;
constexpr std::size_t kLoopCount = 3;
constexpr std::size_t kTwoPayloads = 2;
constexpr std::size_t kTwoHolders = 2;
constexpr std::size_t kBindsPerHolder = 2;       // one modifiers bind and one damageable bind per holder
constexpr int kTwoAttackers = 2;
constexpr unsigned kThirdSlot = 2;
constexpr unsigned kOtherAlignment = 2;          // neither attackers (1) nor defenders (0)
constexpr uint8_t kSpoofAttackers = 2;
constexpr uint8_t kSpoofDefenders = 3;
constexpr uint8_t kDamageSkipFlag = 4;           // body: dci.flags & 4
constexpr uint8_t kDamageProp40 = 0x40;          // body: property flags & 0x40
constexpr std::size_t kGateOpenBit = 1;
constexpr std::size_t kGateLiveBit = 6;
constexpr std::size_t kClaimSlotThird = 2;
constexpr std::size_t kClaimSlotFourth = 3;
constexpr std::size_t kPayloadPropSlots = 0x8200;  // props array long enough for the wide data indexes below
constexpr uint16_t kWideDataLow = 0x0102;          // above 0xff; its low byte 0x02 is the decoy properties slot
constexpr uint16_t kWideDataTop = 0x8102;          // top bit set; its low byte 0x02 is the decoy properties slot
constexpr uint8_t kEveryBit = 0xff;
constexpr std::size_t kFlagBitCount = 32;          // the bits of the payload component's flag word
constexpr std::size_t kLocalFlagBit = 0;           // body: flags & 1
constexpr std::size_t kOverrideFlagBit = 1;        // body: flags & 2
constexpr std::size_t kCheckFlagBit = 2;           // body: flags & 4
constexpr std::size_t kCountFlagBit = 5;           // body: flags & 0x20
constexpr float kPriorSpeed = 2.0f;
constexpr float kLongIdle = 10.0f;
constexpr float kIdleAboveStart = 0.75f;
constexpr std::size_t kUserSlots = 16;
constexpr std::size_t kTouchSlots = 8;
constexpr std::size_t kPointSlots = 8;
// What a track-point fake answers for an index past kPointSlots, after it fails the test: the default handle (index
// kNoPoint, the track's end, so the body walks no further) and a point that is neither a checkpoint nor a major one.
constexpr uint32_t kDecoyCheckPoint = 0;
constexpr std::size_t kModsKeys = 4;
constexpr std::size_t kThreeKeys = 3;
constexpr std::size_t kPropSlots = 2;
constexpr std::size_t kVarRecords = 6;
constexpr std::size_t kVarRecordSize = 0x120;  // the body's var record (FindVarValue, the record type of CTable<uint8_t[0x120]>)
constexpr std::size_t kVarValueOffset = 0x118;  // the body's FindVarValue reads the value at +0x118
constexpr std::size_t kNoHolders = 0;
constexpr std::size_t kHolderCapacity = 16;     // the body's CArrayView count for the holders array

// The body's own offsets, checked against its struct layouts below. Source: the offset comment on each field in the body.
constexpr std::size_t kOffClockDelta = 0x3c;
constexpr std::size_t kOffTableCount = 0x30;
constexpr std::size_t kOffTableFlags = 0x38;
constexpr std::size_t kOffPropFlags = 0x18;
constexpr std::size_t kOffPropAcceleration = 0x24;
constexpr std::size_t kOffPropIdle = 0x28;
constexpr std::size_t kOffPropReverseScale = 0x44;
constexpr std::size_t kOffCiTrackMover = 0x04;
constexpr std::size_t kOffCiTouch = 0x08;
constexpr std::size_t kOffCiNetActor = 0x0c;
constexpr std::size_t kOffCiIdle = 0x14;
constexpr std::size_t kOffCiSpeed = 0x18;
constexpr std::size_t kOffCiOverride = 0x1c;
constexpr std::size_t kOffCiScale = 0x20;
constexpr std::size_t kOffCiAttackers = 0x28;
constexpr std::size_t kOffCiDefenders = 0x29;
constexpr std::size_t kOffCiSpoofedAttackers = 0x2a;
constexpr std::size_t kOffCiSpoofedDefenders = 0x2b;
constexpr std::size_t kOffCiFlags = 0x30;
constexpr std::size_t kOffCiClaimSpeeds = 0x38;
constexpr std::size_t kOffCiReverseSpeed = 0x48;
constexpr std::size_t kOffCiReverseSpeedPerDefender = 0x4c;
constexpr std::size_t kOffCiDirection = 0x57;

// Each game-state flag word bit the gate reads (the body's own masks).
constexpr uint64_t kGateOpen = 0x2;
constexpr uint64_t kGateSkipWhenNoLive = 0x4;
constexpr uint64_t kGateLive = 0x40;

// The body's own threshold, 4.76837158e-07f, is read from the listing and written again here (the test does not use the
// body's constant to check the body).
constexpr float kEpsilon = 4.76837158e-07f;
constexpr float kFarDistance = 1.0f;
constexpr float kDt = 0.5f;
constexpr float kAccel = 1.0f;       // acceleration 2.0 times dt 0.5
constexpr float kFastAccel = 1000.0f;
constexpr float kIdleLimit = 1.0f;
constexpr float kReverseScale = 0.5f;
constexpr float kReverseSpeed = 2.0f;
constexpr float kReversePerDefender = 0.5f;
constexpr float kOverrideSpeed = 3.0f;
constexpr float kScaleOne = 1.0f;
constexpr float kScaleTwo = 2.0f;
constexpr float kClaimOne = 1.0f;
constexpr float kClaimTwo = 2.0f;
constexpr float kClaimThree = 4.0f;
constexpr float kClaimFour = 8.0f;
constexpr float kClaimBig = 4.0f;
constexpr uint32_t kTrackPrev = 0;
constexpr uint32_t kTrackCheck = 1;
constexpr uint32_t kTrackMajor = 2;
constexpr uint16_t kNoPoint = 0xffff;
constexpr uint8_t kCountBit = 0x20;
constexpr uint8_t kLocalFlag = 0x1;
constexpr uint8_t kHoldFlag = 0x2;
constexpr uint8_t kCheckFlag = 0x4;
constexpr uint8_t kPropReverseFlag = 0x20;

// Fake state. Config is set by a case; records are read by it. Both are reset by the fixture.
struct Config {
    std::array<std::vector<SR15NetUserId>, kTouchSlots> holdersForTouch{};
    std::array<uint64_t, kUserSlots> userSpace{};
    std::array<uint16_t, kUserSlots> userAlignment{};
    std::array<CR15NetPropertyModifiersCS*, kUserSlots> actorMods{};
    std::array<CR15NetDamageableCS*, kUserSlots> actorDmg{};
    std::array<SCompactPoolHandle, kPointSlots> prevPoint{};
    std::array<uint32_t, kPointSlots> checkPoint{};
    std::array<uint32_t, kPointSlots> majorPoint{};
    const CComponentSystem* invalidSystem = nullptr;
    CncaGame* game = nullptr;
    CncaGameSpaceMT* spaceA = nullptr;
    CncaGameSpaceMT* spaceB = nullptr;
};

struct SendCall {
    const void* self;
    int64_t event;
    SActor actor;
    int64_t component;
    uint32_t flags;
};

struct BroadcastCall {
    const void* self;
    uint16_t payload;
    uint16_t flags;
    int8_t attackers;
    int8_t defenders;
    int8_t direction;
    const void* extra;
    unsigned long long extraSize;
    uint64_t peer;
    unsigned long long broadcastFlags;
};

struct HoldersCall {
    const void* self;
    uint16_t touchIndex;
    unsigned long long capacity;
};

struct SlotCall {
    const void* self;
    unsigned short slot;
};

struct SpaceCall {
    const void* self;
    int64_t name;
};

struct BindCall {
    const void* self;
    const void* space;
    uint64_t gameSpace;
    int16_t actorIndex;
    int64_t name;
    bool damageable;
};

struct TrackCall {
    uint32_t kind;
    const void* self;
    uint16_t point;
};

struct Records {
    std::vector<SendCall> sends;
    std::vector<BroadcastCall> broadcasts;
    std::vector<HoldersCall> holders;
    std::vector<SlotCall> userActors;
    std::vector<SlotCall> alignments;
    std::vector<SpaceCall> spaces;
    std::vector<BindCall> binds;
    std::vector<TrackCall> tracks;
};

Config g_cfg;
Records g_rec;

}  // namespace

// The body's undefined members, each defined as a fake. The virtual members of CComponentSystem are defined so its vtable
// links: the body calls IsComponentValid and ComponentID through it.
namespace NRadEngine {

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
int CComponentSystem::IsComponentValid(SCompactPoolHandle) const
{
    return this == g_cfg.invalidSystem ? 0 : 1;
}

void CComponentSystem::ComponentGUID() {}

SComponentID CComponentSystem::ComponentID(SCompactPoolHandle handle) const
{
    SComponentID id;
    id.actor.index = static_cast<int16_t>(handle.index);
    id.actor.generation = handle.generation;
    id.actor.uid = kPayloadUid;
    id.type = CSymbol64{kSymPayloadType};
    return id;
}

CncaGameSpaceMT* CncaGame::GameSpaceMT(CSymbol64 name) const
{
    g_rec.spaces.push_back(SpaceCall{this, name.value});
    if (name.value == kSpaceA) {
        return g_cfg.spaceA;
    }
    if (name.value == kSpaceB) {
        return g_cfg.spaceB;
    }
    return nullptr;
}

const CClock* CncaGameSpace::GlobalClock() const
{
    return nullptr;
}

CncaGame* CncaGameSpace::GameMT() const
{
    return g_cfg.game;
}

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags)
{
    g_rec.sends.push_back(SendCall{this, event.value, actor, component.value, flags});
}

SActorGUID CR15NetGame::UserActor(unsigned short slot) const
{
    g_rec.userActors.push_back(SlotCall{this, slot});
    SActorGUID guid;
    // A slot past the table (the invalid user id) gets no game space: the body then binds nothing and the call is still recorded.
    guid.gameSpace = slot < kUserSlots ? g_cfg.userSpace[slot] : 0;
    guid.actor.index = static_cast<int16_t>(slot);
    guid.actor.generation = kActorGeneration;
    guid.actor.uid = kActorUidBase + slot;
    return guid;
}

unsigned short CR15NetGame::Alignment(unsigned short slot) const
{
    g_rec.alignments.push_back(SlotCall{this, slot});
    return slot < kUserSlots ? g_cfg.userAlignment[slot] : kOtherAlignment;
}

template <typename T>
void CR15NetGame::Broadcast(const T& message, const void* extra, unsigned long long extraSize, SPeer peer, unsigned long long flags)
{
    BroadcastCall call{};
    call.self = this;
    call.payload = message.payload;
    call.flags = message.flags;
    call.attackers = message.attackers;
    call.defenders = message.defenders;
    call.direction = message.direction;
    call.extra = extra;
    call.extraSize = extraSize;
    call.peer = peer.value;
    call.broadcastFlags = flags;
    g_rec.broadcasts.push_back(call);
}

unsigned long long CR15NetTouchInteractCS::Holders(SCompactPoolHandle handle, const CArrayView<SR15NetUserId, 0ull>& holders) const
{
    g_rec.holders.push_back(HoldersCall{this, handle.index, holders.count});
    if (handle.index >= kTouchSlots) {
        ADD_FAILURE() << "touch index out of range: " << handle.index;
        return kNoHolders;
    }
    const std::vector<SR15NetUserId>& list = g_cfg.holdersForTouch[handle.index];
    for (std::size_t i = 0; i < list.size() && i < holders.count; ++i) {
        holders.data[i] = list[i];
    }
    return list.size();
}

SCompactPoolHandle CR15TrackPointCS::PrevTrackPoint(SCompactPoolHandle handle) const
{
    g_rec.tracks.push_back(TrackCall{kTrackPrev, this, handle.index});
    if (handle.index >= kPointSlots) {
        ADD_FAILURE() << "track point index out of range: " << handle.index;
        return SCompactPoolHandle{};
    }
    return g_cfg.prevPoint[handle.index];
}

unsigned int CR15TrackPointCS::CheckPoint(SCompactPoolHandle handle) const
{
    g_rec.tracks.push_back(TrackCall{kTrackCheck, this, handle.index});
    if (handle.index >= kPointSlots) {
        ADD_FAILURE() << "track point index out of range: " << handle.index;
        return kDecoyCheckPoint;
    }
    return g_cfg.checkPoint[handle.index];
}

unsigned int CR15TrackPointCS::MajorCheckPoint(SCompactPoolHandle handle) const
{
    g_rec.tracks.push_back(TrackCall{kTrackMajor, this, handle.index});
    if (handle.index >= kPointSlots) {
        ADD_FAILURE() << "track point index out of range: " << handle.index;
        return kDecoyCheckPoint;
    }
    return g_cfg.majorPoint[handle.index];
}

template <typename T>
T* ConfiguredSystem(int actor)
{
    if (actor < 0 || static_cast<std::size_t>(actor) >= kUserSlots) {
        return nullptr;
    }
    if constexpr (std::is_same<T, CR15NetPropertyModifiersCS>::value) {
        return g_cfg.actorMods[actor];
    } else {
        return g_cfg.actorDmg[actor];
    }
}

template <typename T>
void BindHandle(CComponentHandle<T>& h, CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name)
{
    g_rec.binds.push_back(BindCall{&h, space, guid.gameSpace, guid.actor.index, name.value, std::is_same<T, CR15NetDamageableCS>::value});
    h.m_space = space;
    h.m_system = ConfiguredSystem<T>(guid.actor.index);
    h.m_handle.index = 0;
    h.m_handle.generation = 0;
}

template <typename T>
CComponentHandle<T>::CComponentHandle(CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name)
{
    BindHandle(*this, space, guid, name);
}

template <typename T>
void CComponentHandle<T>::Find(CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name)
{
    BindHandle(*this, space, guid, name);
}

template <typename T>
void CComponentHandle<T>::RefreshCache() const {}

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P items, unsigned long long count, const C& less, const Q&)
{
    // Insertion sort by the comparator the body passes (the body's 4-argument Sort is declared, not defined, in the body).
    for (unsigned long long i = 1; i < count; ++i) {
        for (unsigned long long j = i; j > 0 && less(items[j], items[j - 1]); --j) {
            auto tmp = items[j];
            items[j] = items[j - 1];
            items[j - 1] = tmp;
        }
    }
}

}  // namespace NRadEngine

// The static members and the globals the body names through GOT references.
NRadEngine::SPeer NRadEngine::SPeer::kAllPeers{kAllPeersValue};
NRadEngine::NRadGame::SR15NetUserId NRadEngine::NRadGame::SR15NetUserId::kInvalid{kInvalidUserValue};
const uint64_t NRadEngine::CBroadcaster::kReliable = kReliableFlag;
NRadEngine::CSymbol64 NRadEngine::NRadGame::CR15NetPropertyModifiersCS::kDisableObjectives{kSymDisableObjectives};

// The DAT_ names the body reads as symbols. Each id is the aligned 8-byte word that Symbol() reads (Symbol masks the
// address with ~7). Each DAT_ name is an assembler alias kSymbolMisalign bytes past its word, so the mask is what finds
// the id: a read without it sees bytes of the words around the id, which are not the id (the words are zero except
// their id). The alias offsets are "i" operands, so the asm strings hold no literal. The last word is zero and only
// keeps the unmasked read inside the array.
struct alignas(alignof(int64_t)) SSymbolWord {
    int64_t value;
};
constexpr uint64_t kSymbolMisalign = 3;
constexpr uint64_t kWordGameState = 0;
constexpr uint64_t kWordMainLoop = 1;
constexpr uint64_t kWordStill = 2;
constexpr uint64_t kWordForward = 3;
constexpr uint64_t kWordBackward = 4;
constexpr uint64_t kWordCountChanged = 5;
SSymbolWord kSymbolWords[kSymbolWordCount] = {
    {kSymGameState}, {kSymMainLoop}, {kSymStill}, {kSymForward}, {kSymBackward}, {kSymCountChanged}, {0},
};
struct SSymbolAliases {
    SSymbolAliases()
    {
        asm(".globl DAT_02ca741a\n\t.set DAT_02ca741a, kSymbolWords + %c0" : : "i"(kWordGameState * sizeof(SSymbolWord) + kSymbolMisalign));
        asm(".globl DAT_02cafec7\n\t.set DAT_02cafec7, kSymbolWords + %c0" : : "i"(kWordMainLoop * sizeof(SSymbolWord) + kSymbolMisalign));
        asm(".globl DAT_032cbb92\n\t.set DAT_032cbb92, kSymbolWords + %c0" : : "i"(kWordStill * sizeof(SSymbolWord) + kSymbolMisalign));
        asm(".globl DAT_032cbba8\n\t.set DAT_032cbba8, kSymbolWords + %c0" : : "i"(kWordForward * sizeof(SSymbolWord) + kSymbolMisalign));
        asm(".globl DAT_032cbbc0\n\t.set DAT_032cbbc0, kSymbolWords + %c0" : : "i"(kWordBackward * sizeof(SSymbolWord) + kSymbolMisalign));
        asm(".globl DAT_032cfc4e\n\t.set DAT_032cfc4e, kSymbolWords + %c0" : : "i"(kWordCountChanged * sizeof(SSymbolWord) + kSymbolMisalign));
    }
};
const SSymbolAliases kSymbolAliases;

namespace {

// The layout the body reads. The standard-layout structs are checked with offsetof; the class layouts with a pointer
// member at a fixed offset are checked through the body's own member names in the fixture.
static_assert(offsetof(CClock, deltaTime) == kOffClockDelta, "CClock deltaTime at +0x3c");
static_assert(offsetof(CTable<uint8_t[kVarRecordSize]>, count) == kOffTableCount, "CTable count at +0x30");
static_assert(offsetof(CTable<uint8_t[kVarRecordSize]>, flags) == kOffTableFlags, "CTable flags at +0x38");
static_assert(offsetof(SR15NetPayloadCD::SProperties, flags) == kOffPropFlags, "SProperties flags at +0x18");
static_assert(offsetof(SR15NetPayloadCD::SProperties, acceleration) == kOffPropAcceleration, "acceleration at +0x24");
static_assert(offsetof(SR15NetPayloadCD::SProperties, idleTime) == kOffPropIdle, "idleTime at +0x28");
static_assert(offsetof(SR15NetPayloadCD::SProperties, reverseScale) == kOffPropReverseScale, "reverseScale at +0x44");
static_assert(offsetof(SR15NetPayloadCI, trackMover) == kOffCiTrackMover, "trackMover at +0x04");
static_assert(offsetof(SR15NetPayloadCI, touch) == kOffCiTouch, "touch at +0x08");
static_assert(offsetof(SR15NetPayloadCI, netActor) == kOffCiNetActor, "netActor at +0x0c");
static_assert(offsetof(SR15NetPayloadCI, idleTime) == kOffCiIdle, "idleTime at +0x14");
static_assert(offsetof(SR15NetPayloadCI, speed) == kOffCiSpeed, "speed at +0x18");
static_assert(offsetof(SR15NetPayloadCI, overrideSpeed) == kOffCiOverride, "overrideSpeed at +0x1c");
static_assert(offsetof(SR15NetPayloadCI, speedScale) == kOffCiScale, "speedScale at +0x20");
static_assert(offsetof(SR15NetPayloadCI, attackers) == kOffCiAttackers, "attackers at +0x28");
static_assert(offsetof(SR15NetPayloadCI, defenders) == kOffCiDefenders, "defenders at +0x29");
static_assert(offsetof(SR15NetPayloadCI, spoofedAttackers) == kOffCiSpoofedAttackers, "spoofedAttackers at +0x2a");
static_assert(offsetof(SR15NetPayloadCI, spoofedDefenders) == kOffCiSpoofedDefenders, "spoofedDefenders at +0x2b");
static_assert(offsetof(SR15NetPayloadCI, flags) == kOffCiFlags, "flags at +0x30");
static_assert(offsetof(SR15NetPayloadCI, claimSpeeds) == kOffCiClaimSpeeds, "claimSpeeds at +0x38");
static_assert(offsetof(SR15NetPayloadCI, reverseSpeed) == kOffCiReverseSpeed, "reverseSpeed at +0x48");
static_assert(offsetof(SR15NetPayloadCI, reverseSpeedPerDefender) == kOffCiReverseSpeedPerDefender, "reverseSpeedPerDefender at +0x4c");
static_assert(offsetof(SR15NetPayloadCI, direction) == kOffCiDirection, "direction at +0x57");


SR15NetUserId UserId(unsigned slot)
{
    SR15NetUserId id;
    id.value = (static_cast<uint32_t>(kUserGeneration) << kGenerationShift) | slot;
    return id;
}

class PayloadPreTrackMover : public ::testing::Test {
protected:
    PayloadPreTrackMover()
    {
        g_cfg = Config{};
        g_rec = Records{};
        payloads.m_count = 1;
        game.m_stateFlags = &stateFlags;
        game.m_netVars.m_system = &varsSystem;
        game.m_netVars.m_handle.index = 0;
        game.m_netVars.m_handle.generation = 0;
        game.m_netVars.m_space = &cncaGame;
        for (std::size_t k = 0; k < kUserSlots; ++k) {
            game.m_userSlots[k].slot = static_cast<uint16_t>(k);
            game.m_userSlots[k].generation = kUserGeneration;
            g_cfg.userSpace[k] = (k % kSpaceAlternation == 0) ? kSpaceA : kSpaceB;
            g_cfg.userAlignment[k] = 1;
        }

        varsSystem.m_handleMap = varsMap;
        varsMap[0].index = 0;
        varsMap[0].generation = 0;
        varsSystem.m_components = &varCI;
        varCI.lock = &spinLock;
        varCI.table = &varTable;
        varTable.vars.data = varBuf;
        SetVar(0, kSymGameState, kSymMainLoop);
        varTable.vars.count = 1;

        space.m_clock = &clock;
        clock.deltaTime = kDt;
        cfg_setup();

        for (std::size_t p = 0; p < kPropSlots; ++p) {
            props[p].flags = 0;
            props[p].acceleration = kAccelRate;
            props[p].idleTime = kIdleLimit;
            props[p].reverseScale = kReverseScale;
        }
        propPtr = props.data();

        for (std::size_t k = 0; k < kHandleSlots; ++k) {
            payloadMap[k].index = static_cast<uint16_t>(k);
            payloadMap[k].generation = kHandleGeneration;
            moverMap[k].index = static_cast<uint16_t>(k);
            moverMap[k].generation = 0;
            netMap[k].index = static_cast<uint16_t>(k);
            netMap[k].generation = 0;
        }
        for (std::size_t k = 0; k < kPayloadSlots; ++k) {
            handleIndices[k] = static_cast<uint16_t>(k);
            netIds[k] = static_cast<uint16_t>(kNetIdBase + k);
            comps[k] = SR15NetPayloadCI{};
            comps[k].dataidx = 0;
            comps[k].trackMover = static_cast<uint16_t>(k);
            comps[k].touch.index = static_cast<uint16_t>(k);
            comps[k].touch.generation = 0;
            comps[k].netActor = static_cast<uint16_t>(k);
            comps[k].overrideSpeed = kOverrideSpeed;
            comps[k].speedScale = kScaleOne;
            comps[k].claimSpeeds[0] = kClaimOne;
            comps[k].claimSpeeds[1] = kClaimTwo;
            comps[k].claimSpeeds[kClaimSlotThird] = kClaimThree;
            comps[k].claimSpeeds[kClaimSlotFourth] = kClaimFour;
            comps[k].reverseSpeed = kReverseSpeed;
            comps[k].reverseSpeedPerDefender = kReversePerDefender;
            moverCI[k] = SR15NetTrackMoverCI{};
            moverCI[k].distFromPrev = kFarDistance;
            moverCI[k].distToNext = kFarDistance;
            moverCI[k].prevPoint.index = kNoPoint;
            moverCI[k].nextPoint.index = kNoPoint;
        }
        for (std::size_t k = 0; k < kUserSlots; ++k) {
            modsMap[k].index = 0;
            modsMap[k].generation = 0;
            modsCI[k] = SR15NetPropertyModifiersCI{};
            modsCI[k].modifiers.data = modKeys[k];
            modsCI[k].modifiers.count = 0;
            modsCI[k].modifiers.flags = 0;
            mods[k].m_handleMap = &modsMap[k];
            mods[k].m_components = &modsCI[k];
            mods[k].m_lock = &spinLock;
            dmgMap[k].index = 0;
            dmgMap[k].generation = 0;
            dmgCI[k] = SR15NetDamageableCI{};
            for (std::size_t d = 0; d < kPropSlots; ++d) {
                dmgProps[k][d] = SR15NetDamageableCD::SProperties{};
            }
            dmgPropPtr[k] = dmgProps[k];
            dmg[k].m_handleMap = &dmgMap[k];
            dmg[k].m_components = &dmgCI[k];
            dmg[k].m_props = &dmgPropPtr[k];
        }
        // Every user slot has a real, empty modifiers component and a real damageable with no flags, so a mutant that
        // consults one it should not reads a real table and fails an expectation instead of crashing.
        for (std::size_t k = 0; k < kUserSlots; ++k) {
            g_cfg.actorMods[k] = &mods[k];
            g_cfg.actorDmg[k] = &dmg[k];
        }
        for (std::size_t k = 0; k < kPointSlots; ++k) {
            g_cfg.prevPoint[k].index = kNoPoint;
        }
        netActors.m_handleMap = netMap;
        netActors.m_ids = netIds;
        mover.m_handleMap = moverMap;
        mover.m_components = moverCI;
        mover.m_trackPoints = &points;

        payloads.m_gameSpace = &space;
        payloads.m_netGame = &game;
        payloads.m_props = &propPtr;
        payloads.m_handleMap = payloadMap;
        payloads.m_handleIndices = handleIndices;
        payloads.m_components = comps;
        payloads.m_netActors = &netActors;
        payloads.m_trackMover = &mover;
        payloads.m_touchInteract = &touch;
    }

    void cfg_setup()
    {
        g_cfg.game = &cncaGame;
        g_cfg.spaceA = &spaceA;
        g_cfg.spaceB = &spaceB;
        g_rec = Records{};
    }

    void SetVar(std::size_t index, int64_t key, int64_t value)
    {
        std::memcpy(varBuf[index], &key, sizeof key);
        std::memcpy(varBuf[index] + kVarValueOffset, &value, sizeof value);
    }

    void Run()
    {
        payloads.UpdatePreTrackMover();
    }

    void Reset()
    {
        g_rec = Records{};
        for (auto& list : g_cfg.holdersForTouch) {
            list.clear();
        }
        g_cfg.invalidSystem = nullptr;
    }

    void Hold(uint16_t touch, std::initializer_list<unsigned> slots)
    {
        for (unsigned slot : slots) {
            g_cfg.holdersForTouch[touch].push_back(UserId(slot));
        }
    }

    // A modifier table for user slot a: the entries are keys with null values, in the order given.
    void Modifiers(unsigned a, const std::vector<int64_t>& keys)
    {
        std::size_t i = 0;
        for (int64_t key : keys) {
            modKeys[a][i].key = CSymbol64{key};
            modKeys[a][i].value = nullptr;
            ++i;
        }
        modsCI[a].modifiers.data = modKeys[a];
        modsCI[a].modifiers.count = i;
        g_cfg.actorMods[a] = &mods[a];
    }

    // A damageable component for user slot a with one entry of flags per data index.
    void Damageable(unsigned a, uint8_t componentFlags, uint16_t dataidx, uint8_t propFlags0, uint8_t propFlags1)
    {
        dmgCI[a].flags = componentFlags;
        dmgCI[a].dataidx = dataidx;
        dmgProps[a][0].flags = propFlags0;
        dmgProps[a][1].flags = propFlags1;
        g_cfg.actorDmg[a] = &dmg[a];
    }

    // Two payloads, handle indices 5 and 2; the second payload's component is 1 (a non-identity map).
    CR15NetPayloadCS payloads;
    CR15NetGame game;
    CncaGameSpace space;
    CClock clock;
    CncaGame cncaGame;
    CncaGameSpaceMT spaceA;
    CncaGameSpaceMT spaceB;
    CR15NetVarCS varsSystem;
    SR15NetVarCI varCI{};
    SR15NetVarTable varTable{};
    SHandleSlot varsMap[1]{};
    uint8_t varBuf[kVarRecords][kVarRecordSize]{};
    int spinLock = 0;
    uint64_t stateFlags = kGateOpen;
    CR15NetTouchInteractCS touch;
    CR15NetTrackMoverCS mover;
    CR15TrackPointCS points;
    CR15NetActorIdCS netActors;
    SR15NetTrackMoverCI moverCI[kPayloadSlots]{};
    SHandleSlot moverMap[kHandleSlots]{};
    SR15NetPayloadCI comps[kPayloadSlots]{};
    SHandleSlot payloadMap[kHandleSlots]{};
    uint16_t handleIndices[kPayloadSlots + 1]{};
    SHandleSlot netMap[kHandleSlots]{};
    uint16_t netIds[kHandleSlots]{};
    std::vector<SR15NetPayloadCD::SProperties> props = std::vector<SR15NetPayloadCD::SProperties>(kPayloadPropSlots);
    SR15NetPayloadCD::SProperties* propPtr = nullptr;
    CR15NetPropertyModifiersCS mods[kUserSlots];
    SR15NetPropertyModifiersCI modsCI[kUserSlots]{};
    SHandleSlot modsMap[kUserSlots]{};
    CSimpleKey<SR15NetRealModifierHeader*, CSymbol64> modKeys[kUserSlots][kModsKeys]{};
    CR15NetDamageableCS dmg[kUserSlots];
    SR15NetDamageableCI dmgCI[kUserSlots]{};
    SHandleSlot dmgMap[kUserSlots]{};
    SR15NetDamageableCD::SProperties dmgProps[kUserSlots][kPropSlots]{};
    SR15NetDamageableCD::SProperties* dmgPropPtr[kUserSlots]{};
};

}  // namespace

TEST_F(PayloadPreTrackMover, GateClosedWithoutOpenBitsRunsNothing)
{
    stateFlags = 0;
    Hold(0, {0});
    Run();
    EXPECT_TRUE(g_rec.holders.empty());
    EXPECT_TRUE(g_rec.sends.empty());
    EXPECT_TRUE(g_rec.broadcasts.empty());
}

TEST_F(PayloadPreTrackMover, GateOpensOnBitOneOrOnLiveWithoutBitTwo)
{
    // Every single bit of the 64-bit word, then the combinations that decide the gate.
    for (std::size_t bit = 0; bit < kStateBits; ++bit) {
        g_rec = Records{};
        stateFlags = uint64_t{1} << bit;
        const bool open = bit == kGateOpenBit || bit == kGateLiveBit;
        Run();
        SCOPED_TRACE(bit);
        EXPECT_EQ(g_rec.holders.size(), open ? 1u : 0u);
    }
    const std::vector<uint64_t> open_cases = {kGateLive | kGateSkipWhenNoLive | kGateOpen, kGateLive | kGateOpen, kGateLive,
                                              kGateOpen | 1u};
    const std::vector<uint64_t> closed_cases = {kGateLive | kGateSkipWhenNoLive, kGateSkipWhenNoLive};
    for (uint64_t flags : open_cases) {
        g_rec = Records{};
        stateFlags = flags;
        Run();
        SCOPED_TRACE(flags);
        EXPECT_EQ(g_rec.holders.size(), 1u);
    }
    for (uint64_t flags : closed_cases) {
        g_rec = Records{};
        stateFlags = flags;
        Run();
        SCOPED_TRACE(flags);
        EXPECT_EQ(g_rec.holders.size(), 0u);
    }
}

TEST_F(PayloadPreTrackMover, LoopVisitsEachPayloadOnceWithItsOwnTouch)
{
    // Two of the three handles are not identity; the fourth slot is past the count and must not be visited.
    payloads.m_count = kLoopCount;
    handleIndices[0] = kHandleA;
    handleIndices[1] = kHandleB;
    handleIndices[kIndexThird] = kHandleC;
    handleIndices[kIndexFourth] = kHandleD;
    comps[0].touch.index = 0;
    comps[1].touch.index = kTouchSecond;
    comps[kIndexThird].touch.index = kTouchThird;
    Hold(0, {0});
    Hold(kTouchThird, {1});
    Run();
    ASSERT_EQ(g_rec.holders.size(), kLoopCount);
    EXPECT_EQ(g_rec.holders[0].touchIndex, 0);
    EXPECT_EQ(g_rec.holders[1].touchIndex, kTouchSecond);
    EXPECT_EQ(g_rec.holders[kIndexThird].touchIndex, kTouchThird);
    for (const HoldersCall& call : g_rec.holders) {
        EXPECT_EQ(call.self, &touch);
        EXPECT_EQ(call.capacity, kHolderCapacity);
    }
}

TEST_F(PayloadPreTrackMover, HolderLoopVisitsEachCountedHolderOnly)
{
    Hold(0, {0, 1});
    Run();
    ASSERT_EQ(g_rec.userActors.size(), kTwoHolders);
    EXPECT_EQ(g_rec.userActors[0].slot, 0);
    EXPECT_EQ(g_rec.userActors[1].slot, 1);
    // The bind of each holder's modifiers: the holder's own game space, and the name the body gives it.
    ASSERT_EQ(g_rec.binds.size(), kTwoHolders * kBindsPerHolder);
    EXPECT_EQ(g_rec.binds[0].space, &spaceA);
    EXPECT_EQ(g_rec.binds[kBindsPerHolder].space, &spaceB);
    EXPECT_EQ(g_rec.binds[0].name, -1);
    EXPECT_EQ(g_rec.binds[0].damageable, false);
    EXPECT_EQ(g_rec.binds[1].damageable, true);
}

TEST_F(PayloadPreTrackMover, DisableObjectivesHolderIsNotCounted)
{
    Hold(0, {0, 1});
    Modifiers(0, {kSymDisableObjectives});
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 1);
}

TEST_F(PayloadPreTrackMover, OtherModifierHolderIsCounted)
{
    Hold(0, {0, 1});
    Modifiers(0, {kSymOtherModifier});
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, InvalidModifierComponentIsNotConsulted)
{
    Hold(0, {0, 1});
    Modifiers(0, {kSymDisableObjectives});
    g_cfg.invalidSystem = &mods[0];
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, ModifierLookupFindsTheKeyAtEveryPosition)
{
    // The disable key at position p of a sorted three-entry table: found, the holder is skipped.
    for (std::size_t p = 0; p < kThreeKeys; ++p) {
        Reset();
        cfg_setup();
        comps[0].idleTime = 0.0f;
        comps[0].speed = 0.0f;
        comps[0].direction = 0;
        Hold(0, {0});
        std::vector<int64_t> keys;
        for (std::size_t i = 0; i < kThreeKeys; ++i) {
            keys.push_back(i == p ? kSymDisableObjectives : kSymDisableObjectives + static_cast<int64_t>(i) - static_cast<int64_t>(p));
        }
        Modifiers(0, keys);
        Run();
        SCOPED_TRACE(p);
        EXPECT_TRUE(g_rec.broadcasts.empty());
    }
}

TEST_F(PayloadPreTrackMover, UnsortedModifierTableIsSortedOnLookup)
{
    Hold(0, {0});
    Modifiers(0, {kSymOtherModifier, kSymOtherModifier + 1, kSymDisableObjectives});
    modsCI[0].modifiers.flags = 1;
    Run();
    EXPECT_TRUE(g_rec.broadcasts.empty());
    EXPECT_EQ(modsCI[0].modifiers.flags, 0u);
    EXPECT_EQ(modKeys[0][0].key.value, kSymDisableObjectives);
}

TEST_F(PayloadPreTrackMover, DamageableWithoutProperty40IsSkippedWhenFlag4Set)
{
    Hold(0, {0, 1});
    Damageable(0, kDamageSkipFlag, 0, 0, 0);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 1);
}

TEST_F(PayloadPreTrackMover, DamageableWithProperty40IsCounted)
{
    Hold(0, {0, 1});
    Damageable(0, kDamageSkipFlag, 0, kDamageProp40, 0);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, DamageableWithoutFlag4IsCounted)
{
    Hold(0, {0, 1});
    Damageable(0, 0, 0, 0, 0);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, DamageableReadsItsOwnDataIndex)
{
    Hold(0, {0, 1});
    Damageable(0, kDamageSkipFlag, 1, 0, kDamageProp40);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, AlignmentOneAttacksZeroDefendsOtherIsNeither)
{
    Hold(0, {0, 1, kThirdSlot});
    g_cfg.userAlignment[0] = 1;
    g_cfg.userAlignment[1] = 0;
    g_cfg.userAlignment[kThirdSlot] = kOtherAlignment;
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 1);
    EXPECT_EQ(g_rec.broadcasts[0].defenders, 1);
}

TEST_F(PayloadPreTrackMover, SpoofedCountsAddToHolderCounts)
{
    comps[0].spoofedAttackers = kSpoofAttackers;
    comps[0].spoofedDefenders = kSpoofDefenders;
    Hold(0, {0});
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    // The message carries the counts without the spoof: the holder's one attacker, no defenders.
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 1);
    EXPECT_EQ(g_rec.broadcasts[0].defenders, 0);
    EXPECT_EQ(comps[0].attackers, kSpoofAttackers + 1);
    EXPECT_EQ(comps[0].defenders, kSpoofDefenders);
}

TEST_F(PayloadPreTrackMover, CountChangeSendsOneEventWithItsHandle)
{
    Hold(0, {0});
    Run();
    ASSERT_EQ(g_rec.sends.size(), 1u);
    EXPECT_EQ(g_rec.sends[0].self, &space);
    EXPECT_EQ(g_rec.sends[0].event, kSymCountChanged);
    EXPECT_EQ(g_rec.sends[0].actor.index, 0);
    EXPECT_EQ(g_rec.sends[0].actor.generation, kHandleGeneration);
    EXPECT_EQ(g_rec.sends[0].component, kSymPayloadType);
    EXPECT_EQ(g_rec.sends[0].flags, 1u);
    // The count bit is the only flag the change sets, and the broadcast clears it again.
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].flags, 0);
    EXPECT_EQ(comps[0].flags, 0u);
}

TEST_F(PayloadPreTrackMover, DefenderOnlyChangeAlsoSends)
{
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    ASSERT_EQ(g_rec.sends.size(), 1u);
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 0);
    EXPECT_EQ(g_rec.broadcasts[0].defenders, 1);
}

TEST_F(PayloadPreTrackMover, UnchangedCountsSendNothing)
{
    comps[0].attackers = 1;
    Hold(0, {0});
    Run();
    EXPECT_TRUE(g_rec.sends.empty());
}

TEST_F(PayloadPreTrackMover, StoredCountsAndDirectionStayQuietOnTheSecondFrame)
{
    Hold(0, {0});
    Run();
    g_rec = Records{};
    Run();
    EXPECT_TRUE(g_rec.sends.empty());
    EXPECT_TRUE(g_rec.broadcasts.empty());
}

TEST_F(PayloadPreTrackMover, ContestedHoldZeroAndResetIdle)
{
    comps[0].speed = kPriorSpeed;
    comps[0].idleTime = kLongIdle;
    Hold(0, {0, 1});
    g_cfg.userAlignment[1] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
    g_cfg.holdersForTouch[0].clear();
    g_rec = Records{};
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, FlagOneHoldsZero)
{
    comps[0].flags = kLocalFlag;
    Hold(0, {0});
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, GameStateOtherThanMainLoopHoldsZero)
{
    SetVar(0, kSymGameState, kSymOtherState);
    Hold(0, {0});
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, OverrideFlagWinsOverFlagOne)
{
    comps[0].flags = kHoldFlag | kLocalFlag;
    comps[0].overrideSpeed = kOverrideSpeed;
    Run();
    EXPECT_EQ(comps[0].speed, kOverrideSpeed);
}

TEST_F(PayloadPreTrackMover, ClaimIndexClampsAtThree)
{
    // n attackers take claimSpeeds[min(n, 4) - 1] times the scale; the fast ramp reaches the target in one frame.
    props[0].acceleration = kFastAccel;
    comps[0].speedScale = kScaleTwo;
    const std::vector<float> expected = {kClaimOne * kScaleTwo, kClaimTwo * kScaleTwo, kClaimThree * kScaleTwo,
                                           kClaimFour * kScaleTwo, kClaimFour * kScaleTwo};
    for (std::size_t n = 1; n <= expected.size(); ++n) {
        g_rec = Records{};
        comps[0].speed = 0.0f;
        comps[0].attackers = 0;
        g_cfg.holdersForTouch[0].clear();
        for (unsigned slot = 0; slot < n; ++slot) {
            Hold(0, {slot});
        }
        Run();
        SCOPED_TRACE(n);
        EXPECT_EQ(comps[0].speed, expected[n - 1]);
    }
}

TEST_F(PayloadPreTrackMover, NoOneOnRampsTowardZeroWhenIdleBelowLimit)
{
    comps[0].speed = kReverseSpeed;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, DefenderReversesWithSpeedAndPerDefenderTerm)
{
    props[0].acceleration = kFastAccel;
    comps[0].speedScale = kScaleTwo;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, -(kScaleTwo * (kReverseSpeed + kReversePerDefender)));
}

TEST_F(PayloadPreTrackMover, IdleExactlyAtLimitDoesNotReverse)
{
    comps[0].speed = kReverseSpeed;
    comps[0].idleTime = kIdleLimit - kDt;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, IdleAboveLimitReverses)
{
    comps[0].idleTime = kIdleAboveStart;
    Run();
    EXPECT_EQ(comps[0].speed, -kAccel);
}

TEST_F(PayloadPreTrackMover, CheckPointFlagHoldsWhenNoPointTestPasses)
{
    comps[0].flags = kCheckFlag;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
    EXPECT_TRUE(g_rec.tracks.empty());
}

TEST_F(PayloadPreTrackMover, PrevPointAtTrackStartHolds)
{
    moverCI[0].distFromPrev = 0.0f;
    moverCI[0].prevPoint.index = kPrevPoint;
    g_cfg.prevPoint[kPrevPoint].index = kNoPoint;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
    ASSERT_EQ(g_rec.tracks.size(), 1u);
    EXPECT_EQ(g_rec.tracks[0].kind, kTrackPrev);
    EXPECT_EQ(g_rec.tracks[0].point, kPrevPoint);
    EXPECT_EQ(g_rec.tracks[0].self, &points);
}

TEST_F(PayloadPreTrackMover, PrevPointCheckpointOrMajorHoldsAndNeitherReverses)
{
    const std::vector<std::pair<unsigned, unsigned>> cases = {{0, 0}, {1, 0}, {0, 1}};
    for (const auto& c : cases) {
        Reset();
        cfg_setup();
        comps[0].idleTime = 0.0f;
        comps[0].direction = 0;
        moverCI[0].distFromPrev = 0.0f;
        moverCI[0].prevPoint.index = kPrevPoint;
        g_cfg.prevPoint[kPrevPoint].index = kOtherPoint;
        g_cfg.checkPoint[kPrevPoint] = c.first;
        g_cfg.majorPoint[kPrevPoint] = c.second;
        Hold(0, {0});
        g_cfg.userAlignment[0] = 0;
        comps[0].speed = 0.0f;
        Run();
        SCOPED_TRACE(c.first);
        SCOPED_TRACE(c.second);
        if (c.first == 0 && c.second == 0) {
            EXPECT_LT(comps[0].speed, 0.0f);
        } else {
            EXPECT_EQ(comps[0].speed, 0.0f);
        }
    }
}

TEST_F(PayloadPreTrackMover, NextPointBranchOnlyWhenPrevIsFar)
{
    moverCI[0].distFromPrev = kFarDistance;
    moverCI[0].distToNext = 0.0f;
    moverCI[0].nextPoint.index = kNextPoint;
    g_cfg.checkPoint[kNextPoint] = 1;
    g_cfg.prevPoint[kPrevPoint].index = kNoPoint;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
    ASSERT_EQ(g_rec.tracks.size(), 1u);
    EXPECT_EQ(g_rec.tracks[0].kind, kTrackCheck);
    EXPECT_EQ(g_rec.tracks[0].point, kNextPoint);
}

TEST_F(PayloadPreTrackMover, DistanceExactlyAtEpsilonTakesPrevBranch)
{
    moverCI[0].distFromPrev = kEpsilon;
    moverCI[0].prevPoint.index = kPrevPoint;
    g_cfg.prevPoint[kPrevPoint].index = kNoPoint;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, NaNDistanceTakesPrevBranch)
{
    moverCI[0].distFromPrev = std::numeric_limits<float>::quiet_NaN();
    moverCI[0].prevPoint.index = kPrevPoint;
    g_cfg.prevPoint[kPrevPoint].index = kNoPoint;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, MoverSpeedGetsReverseScaleOnlyWithItsFlag)
{
    props[0].acceleration = kFastAccel;
    comps[0].speedScale = kScaleTwo;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    props[0].flags = kPropReverseFlag;
    Run();
    EXPECT_EQ(comps[0].speed, -(kScaleTwo * (kReverseSpeed + kReversePerDefender)));
    EXPECT_EQ(moverCI[0].speed, kReverseScale * comps[0].speed);
    g_rec = Records{};
    comps[0].speed = 0.0f;
    props[0].flags = 0;
    Run();
    EXPECT_EQ(moverCI[0].speed, comps[0].speed);
}

TEST_F(PayloadPreTrackMover, DirectionReadsTheMoverComponentsSpeed)
{
    handleIndices[0] = kHandleA;
    payloadMap[kHandleA].index = 1;
    comps[1].speed = kClaimTwo;
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].direction, 1);
    EXPECT_EQ(g_rec.broadcasts[0].flags, 0);
    EXPECT_EQ(comps[0].flags, 0u);
}

TEST_F(PayloadPreTrackMover, DirectionBackwardAndStillAtEpsilon)
{
    handleIndices[0] = kHandleA;
    payloadMap[kHandleA].index = 1;
    comps[1].speed = -kClaimTwo;
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].direction, -1);
    Reset();
    cfg_setup();
    comps[0].direction = 0;
    comps[1].speed = kEpsilon;
    Run();
    EXPECT_TRUE(g_rec.broadcasts.empty());
}

TEST_F(PayloadPreTrackMover, BroadcastCarriesTheMessageAndClearsTheFlag)
{
    comps[0].spoofedAttackers = 1;
    comps[0].flags = kLocalFlag | kPayloadFlagHigh;
    Hold(0, {0});
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    const BroadcastCall& b = g_rec.broadcasts[0];
    EXPECT_EQ(b.self, &game);
    EXPECT_EQ(b.payload, kNetIdBase);
    EXPECT_EQ(b.attackers, 1);
    EXPECT_EQ(b.defenders, 0);
    EXPECT_EQ(b.direction, 0);
    EXPECT_EQ(b.flags, kLocalFlag);
    EXPECT_EQ(b.extra, nullptr);
    EXPECT_EQ(b.extraSize, 0u);
    EXPECT_EQ(b.peer, kAllPeersValue);
    EXPECT_EQ(b.broadcastFlags, kReliableFlag);
    EXPECT_EQ(comps[0].flags, kLocalFlag | kPayloadFlagHigh);
}

TEST_F(PayloadPreTrackMover, NoChangeNoBroadcast)
{
    Run();
    EXPECT_TRUE(g_rec.broadcasts.empty());
}

TEST_F(PayloadPreTrackMover, OverrideResetsIdleTime)
{
    comps[0].flags = kHoldFlag;
    comps[0].idleTime = kLongIdle;
    Run();
    EXPECT_EQ(comps[0].speed, kOverrideSpeed);
    comps[0].flags = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, ClaimResetsIdleTime)
{
    props[0].acceleration = kFastAccel;
    comps[0].speedScale = kScaleOne;
    comps[0].claimSpeeds[0] = kClaimBig;
    comps[0].idleTime = kLongIdle;
    Hold(0, {0});
    Run();
    EXPECT_EQ(comps[0].speed, kClaimBig);
    props[0].acceleration = kAccelRate;
    g_cfg.holdersForTouch[0].clear();
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, PayloadSendsUseEachHandleIndexAndGeneration)
{
    payloads.m_count = kTwoPayloads;
    handleIndices[0] = kHandleA;
    handleIndices[1] = kHandleB;
    payloadMap[kHandleA].index = 0;
    payloadMap[kHandleB].index = 1;
    payloadMap[kHandleB].generation = kHandleGeneration + 1;
    comps[1].touch.index = 1;
    Hold(0, {0});
    Hold(1, {1});
    Run();
    ASSERT_EQ(g_rec.sends.size(), kTwoPayloads);
    EXPECT_EQ(g_rec.sends[0].actor.index, kHandleA);
    EXPECT_EQ(g_rec.sends[1].actor.index, kHandleB);
    EXPECT_EQ(g_rec.sends[1].actor.generation, kHandleGeneration + 1);
}

TEST_F(PayloadPreTrackMover, OnlyTheAllOnesIndexIsTheTrackStart)
{
    // The track-start test is index == kNoPoint (0xffff). A single-bit change of it is an ordinary point, which must not
    // hold: the defender's speed reverses instead of staying at zero. The sentinel itself holds.
    for (std::size_t bit = 0; bit < kIndexBits; ++bit) {
        Reset();
        comps[0].speed = 0.0f;
        comps[0].idleTime = 0.0f;
        comps[0].direction = 0;
        moverCI[0].distFromPrev = 0.0f;
        moverCI[0].prevPoint.index = kPrevPoint;
        g_cfg.prevPoint[kPrevPoint].index = static_cast<uint16_t>(kNoPoint ^ (1u << bit));
        Hold(0, {0});
        g_cfg.userAlignment[0] = 0;
        Run();
        SCOPED_TRACE(bit);
        EXPECT_NE(comps[0].speed, 0.0f);
    }
    Reset();
    comps[0].speed = 0.0f;
    comps[0].idleTime = 0.0f;
    comps[0].direction = 0;
    moverCI[0].distFromPrev = 0.0f;
    moverCI[0].prevPoint.index = kPrevPoint;
    g_cfg.prevPoint[kPrevPoint].index = kNoPoint;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    EXPECT_EQ(comps[0].speed, 0.0f);
}

TEST_F(PayloadPreTrackMover, WideHandleIndexReadsItsOwnSlot)
{
    // A handle index above the 8-bit range, and one with its top bit set. Each has a decoy at its low byte: a read of the
    // index narrowed to 8 bits lands on the decoy, whose index and generation differ, so the send's actor differs.
    const std::vector<uint16_t> wide = {kWideHandleLow, kWideHandleTop};
    for (uint16_t handle : wide) {
        Reset();
        comps[0].attackers = 0;   // the count change that sends is taken from the last run: start each one unchanged
        comps[0].defenders = 0;
        comps[0].flags = 0;
        payloads.m_count = 1;
        handleIndices[0] = handle;
        payloadMap[handle].index = 0;
        payloadMap[handle].generation = kHandleGeneration;
        const uint16_t decoy = static_cast<uint16_t>(handle & kLowByteMask);
        payloadMap[decoy].index = 1;
        payloadMap[decoy].generation = kHandleGeneration + 1;
        Hold(0, {0});
        Run();
        SCOPED_TRACE(handle);
        ASSERT_EQ(g_rec.sends.size(), 1u);
        EXPECT_EQ(g_rec.sends[0].actor.index, static_cast<int16_t>(handle));
        EXPECT_EQ(g_rec.sends[0].actor.generation, kHandleGeneration);
    }
}

TEST_F(PayloadPreTrackMover, FlagsBroadcastOnlyTheLowFlagBitsAndClearOnlyTheCountBit)
{
    // Every flag bit is set, so the broadcast's mask and the clear of the count bit each show every bit they keep or drop.
    comps[0].flags = kAllFlagBits;
    Hold(0, {0});
    g_cfg.userAlignment[0] = 0;
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].flags, kLowFlagMask);
    EXPECT_EQ(comps[0].flags, static_cast<uint32_t>(~kCountBit));
}

TEST_F(PayloadPreTrackMover, GateFourAndSixtyFourEachBitDecides)
{
    // With bit 6 set the gate opens unless bit 2 is also set; each other single bit b added to bit 6 leaves it open.
    for (std::size_t bit = 0; bit < kStateBits; ++bit) {
        g_rec = Records{};
        stateFlags = kGateLive | (uint64_t{1} << bit);
        Run();
        SCOPED_TRACE(bit);
        EXPECT_EQ(g_rec.holders.size(), (uint64_t{1} << bit) == kGateSkipWhenNoLive ? 0u : 1u);
    }
}

TEST_F(PayloadPreTrackMover, WideDataIndexReadsItsOwnProperties)
{
    // The data index is 16 bits wide. A read narrowed to 8 bits lands on the decoy slot, whose acceleration is slower, so the
    // claimed speed is not reached in one frame.
    const std::vector<uint16_t> wide = {kWideDataLow, kWideDataTop};
    for (uint16_t data : wide) {
        Reset();
        comps[0].dataidx = data;
        comps[0].claimSpeeds[0] = kClaimBig;
        comps[0].speed = 0.0f;
        props[data].acceleration = kFastAccel;
        props[data & kLowByteMask].acceleration = kAccelRate;
        Hold(0, {0});
        Run();
        SCOPED_TRACE(data);
        EXPECT_EQ(comps[0].speed, kClaimBig);
    }
}

TEST_F(PayloadPreTrackMover, DamageableCountsWhenAnyFlagButTheSkipBitIsSet)
{
    Hold(0, {0, 1});
    Damageable(0, static_cast<uint8_t>(kEveryBit & ~kDamageSkipFlag), 0, 0, 0);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, kTwoAttackers);
}

TEST_F(PayloadPreTrackMover, DamageableIsSkippedWhenOnlyOtherPropertyBitsAreSet)
{
    Hold(0, {0, 1});
    Damageable(0, kDamageSkipFlag, 0, static_cast<uint8_t>(kEveryBit & ~kDamageProp40), 0);
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].attackers, 1);
}

TEST_F(PayloadPreTrackMover, EveryFlagBitAloneBroadcastsOnlyTheCountBit)
{
    // With no override speed, no holders and a fresh component, one flag bit set on its own changes nothing but the count bit.
    for (std::size_t bit = 0; bit < kFlagBitCount; ++bit) {
        Reset();
        const uint32_t flag = uint32_t{1} << bit;
        comps[0].flags = flag;
        comps[0].overrideSpeed = 0.0f;
        comps[0].speed = 0.0f;
        comps[0].idleTime = 0.0f;
        comps[0].direction = 0;
        Run();
        SCOPED_TRACE(bit);
        EXPECT_EQ(g_rec.broadcasts.size(), bit == kCountFlagBit ? 1u : 0u);
        EXPECT_EQ(comps[0].flags, bit == kCountFlagBit ? 0u : flag);
    }
}

TEST_F(PayloadPreTrackMover, EveryFlagBitAloneDecidesTheSpeedBranch)
{
    // Idle is past the limit, so a branch that does not hold reverses: the override bit gives the override speed, the local and
    // check bits hold at zero, and any other bit reverses. The idle time is reset only by the override and local bits.
    for (std::size_t bit = 0; bit < kFlagBitCount; ++bit) {
        Reset();
        const uint32_t flag = uint32_t{1} << bit;
        comps[0].flags = flag;
        comps[0].speed = 0.0f;
        comps[0].idleTime = kLongIdle;
        comps[0].direction = 0;
        Run();
        SCOPED_TRACE(bit);
        if (bit == kOverrideFlagBit) {
            EXPECT_EQ(comps[0].speed, kOverrideSpeed);
        } else if (bit == kLocalFlagBit || bit == kCheckFlagBit) {
            EXPECT_EQ(comps[0].speed, 0.0f);
        } else {
            EXPECT_EQ(comps[0].speed, -kAccel);
        }
        const bool idleReset = bit == kOverrideFlagBit || bit == kLocalFlagBit;
        EXPECT_EQ(comps[0].idleTime, idleReset ? 0.0f : kLongIdle + kDt);
    }
}

TEST_F(PayloadPreTrackMover, PayloadIdComesFromTheComponentsOwnNetActor)
{
    // The component's net actor handle is not the identity and not zero: its map slot names another id slot.
    comps[0].netActor = kHandleD;
    netMap[kHandleD].index = kHandleC;
    Hold(0, {0});
    Run();
    ASSERT_EQ(g_rec.broadcasts.size(), 1u);
    EXPECT_EQ(g_rec.broadcasts[0].payload, kNetIdBase + kHandleC);
}
