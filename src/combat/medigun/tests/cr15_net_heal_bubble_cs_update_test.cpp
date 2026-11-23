// cr15_net_heal_bubble_cs_update_test: the proven body of NRadEngine::NRadGame::CR15NetHealBubbleCS::Update
// (src/combat/medigun/cr15_net_heal_bubble_cs_update.cpp) run on fake objects laid out at the offsets the body reads.
//
// The body is included, not linked. Its out-of-line members that the body calls but does not define (CR15NetGame::Broadcast,
// CR15NetGame::Server, CR15Game::NetGameMT, CncaGameSpace::GlobalClock, CR15NetHealBubbleCS::UpdateActiveHealBubble and
// DeactivateHealBubbleLocally, and the virtual slot of the component system) are defined below. Each fake records its
// arguments, the object it was called on (`this`), and its place in the call order, each in its own variable, so a case
// asserts each one separately.
//
// Not exercised: the body's own compiled-in constants are checked against what the fake objects read, not against the game:
// the PC address and the PC vtable slot are not part of this test (the Quest slot 0x1d0 is the one the body uses).
// Not exercised: the first-record-of-the-pool-only path of GlobalClock returning null; the fake clock always returns a clock.
// The message's default member values ({owner = UINT64_MAX, netactor = 0}) are checked on the type, not through Update: Update
// assigns both fields before the broadcast, so the defaults are never sent.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

#include "combat/medigun/cr15_net_heal_bubble_cs_update.cpp"

using NRadEngine::CBroadcaster;
using NRadEngine::CClock;
using NRadEngine::CncaGameSpace;
using NRadEngine::SComponentSystemView;
using NRadEngine::SCompactPoolHandle;
using NRadEngine::SHandleEntry;
using NRadEngine::SPeer;
using NRadEngine::NRadGame::CR15Game;
using NRadEngine::NRadGame::CR15NetGame;
using NRadEngine::NRadGame::CR15NetHealBubbleCS;
using NRadEngine::NRadGame::SR15NetHealBubbleCI;
using NRadEngine::NRadGame::SR15NetHealBubbleParamUpdate;

namespace {

// Fixture values. Distinct where a swap or a misread would otherwise pass.
constexpr std::uint64_t kReliableFlag = 0x2ULL;
constexpr std::uint64_t kServerPeerValue = 0x77ULL;
constexpr std::uint64_t kSpaceId = 0x5A5A0001ULL;
constexpr std::uint64_t kNoNetActor = 0xffffffffffffffffULL;
constexpr std::uint64_t kHealOwnerValue0 = 0x1000ULL;
constexpr std::uint64_t kHealOwnerValue1 = 0x1001ULL;
constexpr std::uint64_t kHealOwnerValue2 = 0x1002ULL;
constexpr std::uint64_t kHealOwnerValue3 = 0x1003ULL;
constexpr std::uint64_t kNetGuid0 = 0x7000ULL;
constexpr std::uint64_t kNetGuid1 = 0x7001ULL;
constexpr std::uint64_t kNetGuid2 = 0x7002ULL;
constexpr std::uint64_t kNetGuid3 = 0x7003ULL;
constexpr std::uint64_t kUnsetValue = 0xababababababababULL;

// The heal pool: loop index i names the sparse handle kSparseBase + i, whose generation is kGenerationBase + i, and whose
// slot is i. The decoy record (index kRecordCount) sits past m_count and must never be visited.
constexpr std::uint16_t kRecordCount = 4;
constexpr std::uint16_t kDecoyIndex = 4;
constexpr std::size_t kRecordSlots = 0x20;
constexpr std::size_t kHealHandleSpan = 0x10;
constexpr std::uint16_t kSparseBase = 3;
constexpr std::uint16_t kGenerationBase = 0x11;
constexpr std::uint16_t kLiveSlotGeneration = 0x14;
constexpr std::uint16_t kMapGenerationDecoy = 0x3c;

// The stride and offset constants the body uses (its comments and expressions name each one).
constexpr std::size_t kHealOwnerStride = 0x48;
constexpr std::size_t kDamOwnerStride = 0x38;
constexpr std::size_t kDamRecordStride = 0xb8;
constexpr std::size_t kCompactEntryBytes = 4;
constexpr std::size_t kHandleEntryBytes = 4;
constexpr std::size_t kNetRecordStride = 0x18;
constexpr std::size_t kNetGuidOffset = 8;
constexpr std::size_t kOwnerFlagOffset = 0x18;
constexpr std::size_t kOwnerIdFieldOffset = 0;
constexpr std::size_t kCIOwnerOffset = 0x662;
constexpr std::size_t kCIStatusOffset = 0x54;
constexpr std::size_t kCIParamsDirtyOffset = 0x660;
constexpr std::size_t kCITimerOffset = 0x50;
constexpr std::size_t kCIHealDurationOffset = 0x34;
constexpr std::size_t kCIHealRadiusOffset = 0x38;
constexpr std::size_t kCountOffset = 0xf4;
constexpr std::size_t kDataOffset = 0xf8;
constexpr std::size_t kOwnersOffset = 0xb8;
constexpr std::size_t kHandleMapOffset = 0xc8;
constexpr std::size_t kCompactToSparseOffset = 0xd8;
constexpr std::size_t kGameSpaceOffset = 0x80;
constexpr std::size_t kSpaceIdOffset = 0x58;
constexpr std::size_t kSpaceClockOffset = 0x10;
constexpr std::size_t kSpaceGameOffset = 0x08;
constexpr std::size_t kClockDeltaOffset = 0x3c;
constexpr std::size_t kComponentOwnersOffset = 0xc0;
constexpr std::size_t kComponentCompactOffset = 0xd0;
constexpr std::size_t kComponentRecordsOffset = 0xf8;
constexpr std::size_t kComponentDataOffset = 0x100;
constexpr std::size_t kCIStride = 0x6c0;

// The record flag byte the dead test reads (bit 2 of byte 2) and the owner flag byte (bit 6 of byte 0x18).
constexpr std::size_t kRecordFlagByte = 2;
constexpr unsigned kRecordDeadBit = 2;
constexpr unsigned kOwnerAliveBit = 6;
constexpr std::uint8_t kDeadCandidateByte = 0x04;
constexpr std::uint8_t kAliveOwnerByte = 0x40;
constexpr std::uint8_t kDecoyByte = 0xee;
constexpr std::uint8_t kDeadOwnerFlag = 0x00;

// The vtable slot of IsComponentValid the body calls (0x1d0 / 8) and the slot one below it, which holds a decoy.
constexpr std::size_t kIsComponentValidSlot = 0x1d0 / 8;
constexpr std::size_t kDecoySlot = kIsComponentValidSlot - 1;
constexpr std::size_t kVtableSlots = kIsComponentValidSlot + 1;
constexpr int kDecoyValidResult = 0;
constexpr int kValidResult = 1;
constexpr int kInvalidResult = 0;

// Times. Each is exact in binary, so the timer sums in the cases compare exactly.
constexpr float kSpaceDelta = 0.125f;
constexpr float kGlobalDelta = 0.5f;
constexpr float kQuarterSecond = 0.25f;
constexpr float kHalfSecond = 0.5f;
constexpr float kThreeEighths = 0.375f;
constexpr float kLongDuration = 100.0f;
constexpr float kShortDuration = 0.25f;
constexpr float kEqualDuration = 0.375f;
constexpr float kRadiusFarAbove = 7.5f;
constexpr float kMinHealAmount = 1.5f;
constexpr float kTimeToMaxHeal = 2.5f;
constexpr float kSelfHealMult = 3.5f;
constexpr float kMaxHealAmount = 4.5f;
constexpr float kHealAmount = 5.5f;
constexpr float kHealDuration = 6.5f;
constexpr float kHealRadius = 7.5f;
constexpr unsigned kSendEventOne = 1;
constexpr std::size_t kBitCount = 8;
constexpr unsigned kBitAboveHigh = 15;
constexpr std::uint16_t kIndexAllButBitZero = 0xfffe;
constexpr std::uint16_t kInvalidIndex = 0xffff;
constexpr std::uint16_t kNetSlotCount = 4;
constexpr std::uint16_t kOwnerDeadIndex = 2;
constexpr std::uint16_t kOwnerAliveIndex = 0;
constexpr std::uint16_t kOwnerOtherDeadIndex = 1;
constexpr std::uint16_t kOwnerAliveIndexThree = 3;
constexpr std::size_t kCallCountOne = 1;
constexpr std::size_t kCallCountTwo = 2;
constexpr std::size_t kCallCountThree = 3;
constexpr std::size_t kCallCountFour = 4;
constexpr std::size_t kCallCountZero = 0;
constexpr std::size_t kCompactDataFour = 4;

constexpr std::uint16_t kNetIndexForParam = 3;
constexpr std::uint16_t kNetSlotForParam = 2;
constexpr unsigned kIndexBitCount = 15;
constexpr std::uint8_t kZeroFlagByte = 0x00;
constexpr std::uint8_t kAllFlagBits = 0xff;
constexpr std::uint16_t kCompactDataTwo = 2;
constexpr std::size_t kSlotOfOtherRecord = 1;
constexpr std::size_t kDamSpan = 8;

// A pool past the 8-bit range, an owner index whose high byte is set, decoy GUIDs for the damageable system,
// a second net-actor index, and values that are nonzero but not 1 (the body's tests of a flag and of a result).
constexpr std::size_t kHealMapSlots = 0x200;
constexpr std::uint16_t kBigPoolCount = 300;
constexpr std::uint16_t kHighOwnerIndex = 0x102;
constexpr std::uint64_t kHighOwnerValue = 0x9102ULL;
constexpr std::uint64_t kDamDecoyGuid = 0xdec0dec0ULL;
constexpr std::uint16_t kNetIndexForOther = 5;
constexpr std::uint16_t kNetSlotForOther = 1;
constexpr float kOtherHealAmount = 9.25f;
constexpr float kOtherHealRadius = 11.5f;
constexpr std::uint32_t kStatusTwo = 2;
constexpr std::uint32_t kStatusHighBit = 0x80000000u;
constexpr std::uint8_t kDirtyTwo = 2;
constexpr std::uint8_t kDirtyHighBit = 0x80;
constexpr int kValidTwo = 2;
constexpr int kValidMinusOne = -1;
constexpr int kValidHighByte = 0x100;

// Indexes and values past the 8-bit and 32-bit ranges on the dead path and in the owner id. Each high index has a
// decoy at its truncated value (the index with its high bits dropped) whose outcome is the opposite, so a narrowed read
// changes what Update does.
constexpr std::uint16_t kHighRecordIndex = 0x104;     // a heal record past 255; truncated to 8 bits it is record 4
constexpr std::uint16_t kHighRecordTruncated = 0x04;
constexpr std::uint16_t kHighDamDataIndex = 0x103;    // a damageable compact entry past 255; truncated it is record 3
constexpr std::uint16_t kHighDamDataTruncated = 0x03;
constexpr std::uint16_t kHighDamOwnerIndex = 0x105;   // a damageable owner index past 255; truncated it is owner 5
constexpr std::uint16_t kHighDamOwnerTruncated = 0x05;
constexpr std::size_t kDamRecordSlots = kHighDamDataIndex + 1;
constexpr std::size_t kDamOwnerSlots = kHighDamOwnerIndex + 1;
constexpr std::uint16_t kWideOwnerIndex = 4;
constexpr std::uint64_t kWideOwnerValue = 0x8000000100001004ULL; // bits 32 and 63 set; the low half is 0x1004

// The four narrowing reads of the net-actor path, the handle generation and the gamespace id. Each high value has a decoy at
// its truncated value: a live slot or GUID or generation or id that a narrowed read would return instead.
constexpr std::uint16_t kHighNetIndex = 0x104;
constexpr std::uint16_t kHighNetSlot = 0x101;
constexpr std::uint16_t kTruncatedNetSlot = 0x01;
constexpr std::uint64_t kHighNetSlotGuid = 0x7101ULL;
constexpr std::uint64_t kWideNetGuid = 0x8000000100007001ULL; // bits 32 and 63 set; the low half is kNetGuid1
constexpr std::uint16_t kHighGeneration = 0x112;               // past 255; the low byte is record 1's own generation
constexpr std::uint64_t kWideSpaceId = 0x000001005A5A0001ULL;  // bit 40 set; the low 32 bits are kSpaceId

enum class Call {
    kNetGameMT,
    kServer,
    kBroadcast,
    kGlobalClock,
    kIsComponentValid,
    kUpdateActive,
    kDeactivate,
};

struct BroadcastCall {
    SR15NetHealBubbleParamUpdate msg;
    const void* data = nullptr;
    unsigned long long size = kUnsetValue;
    SPeer peer{kUnsetValue};
    unsigned long long flags = kUnsetValue;
    const CR15NetGame* self = nullptr;
    std::uint8_t dirtyAtCall = 0xff;
};

struct UpdateCall {
    SCompactPoolHandle handle{0xffff, 0xffff};
    float dt = -1.0f;
    float timerAtCall = -1.0f;
    const CR15NetHealBubbleCS* self = nullptr;
};

struct DeactivateCall {
    SCompactPoolHandle handle{0xffff, 0xffff};
    unsigned int sendEvent = 0;
    float timerAtCall = -1.0f;
    const CR15NetHealBubbleCS* self = nullptr;
};

struct ValidCall {
    const SComponentSystemView* cs = nullptr;
    SCompactPoolHandle handle{0xffff, 0xffff};
};

// Every fake writes its own vector or field. No two fakes share a variable, so a case can assert each call on its own.
struct Recorder {
    std::vector<Call> calls;
    const CR15Game* netGameMtSelf = nullptr;
    CR15NetGame* netGameReturned = nullptr;
    const CR15NetGame* serverSelf = nullptr;
    SPeer serverPeerReturned{kServerPeerValue};
    std::vector<BroadcastCall> broadcasts;
    const CncaGameSpace* globalClockSelf = nullptr;
    CClock* globalClockReturned = nullptr;
    std::vector<ValidCall> validCalls;
    std::size_t decoyValidCalls = 0;
    int validResult = kValidResult;
    std::vector<UpdateCall> updates;
    std::vector<DeactivateCall> deactivations;
    const std::uint8_t* dirtyProbe = nullptr;
    const float* timerProbe = nullptr;
};

Recorder g_rec;

void ResetRecorder()
{
    g_rec = Recorder{};
}

int FakeIsComponentValid(SComponentSystemView* cs, SCompactPoolHandle handle)
{
    g_rec.calls.push_back(Call::kIsComponentValid);
    g_rec.validCalls.push_back(ValidCall{cs, handle});
    return g_rec.validResult;
}

int FakeDecoyValid(SComponentSystemView* cs, SCompactPoolHandle handle)
{
    ++g_rec.decoyValidCalls;
    g_rec.validCalls.push_back(ValidCall{cs, handle});
    return kDecoyValidResult;
}

void** FakeVtable()
{
    static void* table[kVtableSlots] = {};
    table[kIsComponentValidSlot] = reinterpret_cast<void*>(&FakeIsComponentValid);
    table[kDecoySlot] = reinterpret_cast<void*>(&FakeDecoyValid);
    return table;
}

template <class T>
void Put(std::uint8_t* base, std::size_t offset, T value)
{
    std::memcpy(base + offset, &value, sizeof(T));
}

template <class T>
T Peek(const std::uint8_t* base, std::size_t offset)
{
    T value{};
    std::memcpy(&value, base + offset, sizeof(T));
    return value;
}

SCompactPoolHandle Handle(std::uint16_t index, std::uint16_t generation)
{
    return SCompactPoolHandle{index, generation};
}

// The fixture: one heal component system with four live records and a decoy, a damageable component system, a net-actor
// component system, a game space, a game and a net game. Every pointer the body follows is set to a member of this object,
// so the object is never copied.
class HealBubbleRig {
public:
    explicit HealBubbleRig(std::uint16_t poolCount = kRecordCount);
    HealBubbleRig(const HealBubbleRig&) = delete;
    HealBubbleRig& operator=(const HealBubbleRig&) = delete;

    CR15NetHealBubbleCS self{};
    CncaGameSpace space{};
    CR15Game game{};
    CR15NetGame netgame{};
    CClock spaceClock{};
    CClock globalClock{};
    SComponentSystemView damageable{};
    SComponentSystemView netactor{};

    std::vector<SHandleEntry> healMap;
    std::vector<std::uint16_t> compactToSparse;
    std::vector<SR15NetHealBubbleCI> records;
    std::vector<std::uint8_t> healOwners;
    std::uint8_t* healOwnersPtr = nullptr;

    std::vector<std::uint8_t> damOwners;
    std::uint8_t* damOwnersPtr = nullptr;
    std::vector<std::uint8_t> damRecords;
    std::uint8_t* damDataPtr = nullptr;
    std::vector<std::uint8_t> damCompact;
    std::vector<SHandleEntry> damHandleMap;
    std::vector<std::uint8_t> damDecoyRecords;

    std::vector<SHandleEntry> netHandleMap;
    std::vector<std::uint8_t> netRecords;

    void RunUpdate()
    {
        self.Update();
    }

    void SetCompact(std::size_t handleIndex, std::uint16_t dataIndex)
    {
        Put<std::uint16_t>(damCompact.data(), handleIndex * kCompactEntryBytes, dataIndex);
    }

    void SetDamRecord(std::size_t dataIndex, std::uint16_t owner, std::uint8_t flagByte)
    {
        std::uint8_t* rec = damRecords.data() + dataIndex * kDamRecordStride;
        for (std::size_t k = 0; k < kDamRecordStride; ++k) {
            rec[k] = 0;
        }
        Put<std::uint16_t>(rec, kOwnerIdFieldOffset, owner);
        rec[kRecordFlagByte] = flagByte;
    }

    void SetDamOwnerFlag(std::size_t owner, std::uint8_t flag)
    {
        damOwners[owner * kDamOwnerStride + kOwnerFlagOffset] = flag;
    }

    void SetNetRecordGuid(std::size_t slot, std::uint64_t guid)
    {
        Put<std::uint64_t>(netRecords.data(), slot * kNetRecordStride + kNetGuidOffset, guid);
    }

    void SetNetSlot(std::size_t handleIndex, std::uint16_t slot)
    {
        netHandleMap[handleIndex].slot = slot;
    }

    SR15NetHealBubbleCI& Record(std::size_t i)
    {
        return records[i];
    }
};

HealBubbleRig::HealBubbleRig(std::uint16_t poolCount)
    : healMap(kHealMapSlots),
      compactToSparse(poolCount + 1, 0),
      records(2 * (static_cast<std::size_t>(poolCount) + 1) + kRecordSlots),
      healOwners(kHealOwnerStride * (kHighOwnerIndex + 1), kDecoyByte),
      damOwners(kDamOwnerStride * kDamOwnerSlots, kAliveOwnerByte),
      damRecords(kDamRecordStride * kDamRecordSlots, 0),
      damCompact(kCompactEntryBytes * (static_cast<std::size_t>(poolCount) + 1), 0),
      netHandleMap(0x10000),
      netRecords(kNetRecordStride * kNetSlotCount + kNetRecordStride, kDecoyByte)
{
    ResetRecorder();
    const std::size_t slots = static_cast<std::size_t>(poolCount) + 1;
    const std::uint16_t decoy = poolCount;

    // Heal owners: the uint64 at each owner's record start is the owner's id, read by the body at stride 0x48. The entry at
    // kHighOwnerIndex lies past the 8-bit range; the body reads it through the full 16-bit owner word.
    Put<std::uint64_t>(healOwners.data(), kHealOwnerStride * 0 + kOwnerIdFieldOffset, kHealOwnerValue0);
    Put<std::uint64_t>(healOwners.data(), kHealOwnerStride * 1 + kOwnerIdFieldOffset, kHealOwnerValue1);
    Put<std::uint64_t>(healOwners.data(), kHealOwnerStride * 2 + kOwnerIdFieldOffset, kHealOwnerValue2);
    Put<std::uint64_t>(healOwners.data(), kHealOwnerStride * 3 + kOwnerIdFieldOffset, kHealOwnerValue3);
    Put<std::uint64_t>(healOwners.data(), kHealOwnerStride * kHighOwnerIndex + kOwnerIdFieldOffset, kHighOwnerValue);
    healOwnersPtr = healOwners.data();

    // Damageable owners: alive everywhere except owner 2, whose flag byte is cleared (dead).
    damOwnersPtr = damOwners.data();
    SetDamOwnerFlag(kOwnerDeadIndex, kDeadOwnerFlag);

    // Damageable records: all alive, owner 0, bit 2 of byte 2 set (the body's dead test reads it). The table runs to
    // kHighDamDataIndex; the records past kDamSpan stay zero (bit 2 clear, so never dead) until a case writes one.
    for (std::size_t d = 0; d < kDamSpan; ++d) {
        SetDamRecord(d, kOwnerAliveIndex, kDeadCandidateByte);
    }
    damDataPtr = damRecords.data();
    // Damageable compact: handle index h names record h % kDamSpan, for every index a record can carry.
    for (std::size_t h = 0; h < slots; ++h) {
        SetCompact(h, static_cast<std::uint16_t>(h % kDamSpan));
    }

    // Damageable handle map and decoy records. The body reads them only in a mutant that reads the wrong system or field; the
    // decoy records are alive (byte 2 clear) and carry a decoy GUID at +8 of each 0x18-byte slot.
    damHandleMap.assign(kDamSpan, SHandleEntry{});
    for (std::size_t h = 0; h < kDamSpan; ++h) {
        damHandleMap[h].slot = static_cast<std::uint16_t>(h);
    }
    damDecoyRecords.assign(kDamRecordStride * kDamSpan, 0);
    for (std::size_t s = 0; s < kDamSpan; ++s) {
        Put<std::uint64_t>(damDecoyRecords.data(), s * kNetRecordStride + kNetGuidOffset, kDamDecoyGuid);
    }

    // Net-actor slots: each record holds a GUID at +8, decoy bytes elsewhere.
    for (std::size_t s = 0; s < kNetSlotCount; ++s) {
        for (std::size_t k = 0; k < kNetRecordStride; ++k) {
            netRecords[s * kNetRecordStride + k] = kDecoyByte;
        }
    }
    SetNetRecordGuid(0, kNetGuid0);
    SetNetRecordGuid(1, kNetGuid1);
    SetNetRecordGuid(2, kNetGuid2);
    SetNetRecordGuid(3, kNetGuid3);

    // Heal pool: loop index i -> sparse kSparseBase + i, generation kGenerationBase + i, slot i. The generation numbers index
    // the map as well; their entries name the decoy record, so a lookup by generation finds a live record that is not the
    // bubble. The sparse entries are written after them.
    for (std::uint16_t i = 0; i < poolCount; ++i) {
        healMap[kGenerationBase + i].slot = decoy;
    }
    for (std::uint16_t i = 0; i < poolCount; ++i) {
        const std::uint16_t sparse = static_cast<std::uint16_t>(kSparseBase + i);
        compactToSparse[i] = sparse;
        healMap[sparse].slot = i;
        healMap[sparse].generation = static_cast<std::uint16_t>(kGenerationBase + i);
    }
    compactToSparse[decoy] = static_cast<std::uint16_t>(kSparseBase + decoy);
    healMap[kSparseBase + decoy].slot = decoy;
    healMap[kSparseBase + decoy].generation = kLiveSlotGeneration;
    healMap[0].generation = kMapGenerationDecoy;

    // Records past the pool (the decoy and the spare slots) are never visited by the loop. Only the pool's own records name
    // the damageable system; a spare record names none, so a mutant that reads one gets an invalid component, not a read past
    // the compact table.
    for (std::size_t i = 0; i < records.size(); ++i) {
        SR15NetHealBubbleCI& ci = records[i];
        ci.hdamageable.cs = i < slots ? &damageable : nullptr;
        ci.hdamageable.handle = Handle(static_cast<std::uint16_t>(i), static_cast<std::uint16_t>(kGenerationBase + i));
        ci.hnetactor.cs = &netactor;
        ci.hnetactor.handle = Handle(kInvalidIndex, 0);
        ci.owner = static_cast<std::uint16_t>(kOwnerAliveIndex);
        ci.status = 0;
        ci.paramsdirty = 0;
        ci.healamount = kHealAmount;
        ci.healduration = kLongDuration;
        ci.healradius = kHealRadius;
        ci.selfhealmult = kSelfHealMult;
        ci.maxhealamount = kMaxHealAmount;
        ci.minhealamount = kMinHealAmount;
        ci.timetomaxheal = kTimeToMaxHeal;
        ci.currenttimer = 0.0f;
    }

    spaceClock.timedelta = kSpaceDelta;
    globalClock.timedelta = kGlobalDelta;
    space.game = &game;
    space.clock = &spaceClock;
    space.id = kSpaceId;

    // The heal component system: the body reads these fields at the offsets the fixture sets.
    self.m_gamespace = &space;
    self.m_owners = &healOwnersPtr;
    self.m_handlemap = healMap.data();
    self.m_compacttosparse = compactToSparse.data();
    self.m_count = poolCount;
    self.m_data = records.data();

    // The damageable system (the hdamageable of each record): vtable, owners, compact map, handle map, data and decoy records.
    *reinterpret_cast<void***>(&damageable) = FakeVtable();
    damageable.owners = &damOwnersPtr;
    damageable.compact = damCompact.data();
    damageable.handlemap = damHandleMap.data();
    damageable.records = damDecoyRecords.data();
    damageable.data = damDataPtr;

    // The net-actor system: its handle map and its records (the GUIDs). Its vtable is never used.
    netactor.handlemap = netHandleMap.data();
    netactor.records = netRecords.data();

    g_rec.netGameReturned = &netgame;
    g_rec.globalClockReturned = &globalClock;
    g_rec.dirtyProbe = &records[0].paramsdirty;
    g_rec.timerProbe = &records[0].currenttimer;
}

} // namespace

// Out-of-line members the body calls but does not define. Each records its call, its arguments and `this`.
namespace NRadEngine {

CClock* CncaGameSpace::GlobalClock() const
{
    g_rec.calls.push_back(Call::kGlobalClock);
    g_rec.globalClockSelf = this;
    return g_rec.globalClockReturned;
}

SComponentSystemView::~SComponentSystemView() = default;

const std::uint64_t CBroadcaster::kReliable = kReliableFlag;

namespace NRadGame {

CR15NetGame* CR15Game::NetGameMT() const
{
    g_rec.calls.push_back(Call::kNetGameMT);
    g_rec.netGameMtSelf = this;
    return g_rec.netGameReturned;
}

SPeer CR15NetGame::Server() const
{
    g_rec.calls.push_back(Call::kServer);
    g_rec.serverSelf = this;
    return g_rec.serverPeerReturned;
}

template <class T>
void CR15NetGame::Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags)
{
    static_assert(std::is_same<T, SR15NetHealBubbleParamUpdate>::value, "the heal bubble sends its param update");
    g_rec.calls.push_back(Call::kBroadcast);
    BroadcastCall call;
    call.msg = msg;
    call.data = data;
    call.size = size;
    call.peer = peer;
    call.flags = flags;
    call.self = this;
    call.dirtyAtCall = g_rec.dirtyProbe != nullptr ? *g_rec.dirtyProbe : 0xff;
    g_rec.broadcasts.push_back(call);
}

void CR15NetHealBubbleCS::UpdateActiveHealBubble(SCompactPoolHandle hhealbubble, float dt)
{
    g_rec.calls.push_back(Call::kUpdateActive);
    UpdateCall call;
    call.handle = hhealbubble;
    call.dt = dt;
    call.timerAtCall = g_rec.timerProbe != nullptr ? *g_rec.timerProbe : -1.0f;
    call.self = this;
    g_rec.updates.push_back(call);
}

void CR15NetHealBubbleCS::DeactivateHealBubbleLocally(SCompactPoolHandle hhealbubble, unsigned int sendevent)
{
    g_rec.calls.push_back(Call::kDeactivate);
    DeactivateCall call;
    call.handle = hhealbubble;
    call.sendEvent = sendevent;
    call.timerAtCall = g_rec.timerProbe != nullptr ? *g_rec.timerProbe : -1.0f;
    call.self = this;
    g_rec.deactivations.push_back(call);
}

} // namespace NRadGame
} // namespace NRadEngine

namespace {

std::size_t CountCalls(Call call)
{
    std::size_t n = 0;
    for (Call c : g_rec.calls) {
        if (c == call) {
            ++n;
        }
    }
    return n;
}

// Clears what the fakes recorded, keeping the fixture's own pointers (ResetRecorder would clear them too).
void ClearCalls()
{
    g_rec.calls.clear();
    g_rec.validCalls.clear();
    g_rec.decoyValidCalls = 0;
    g_rec.broadcasts.clear();
    g_rec.updates.clear();
    g_rec.deactivations.clear();
    g_rec.globalClockSelf = nullptr;
    g_rec.netGameMtSelf = nullptr;
    g_rec.serverSelf = nullptr;
}

constexpr std::uint64_t kNetGuids[kNetSlotCount] = {kNetGuid0, kNetGuid1, kNetGuid2, kNetGuid3};

// The offset of a field within its object, without offsetof (the component system is not standard-layout).
template <class S, class M>
std::size_t FieldOffset(const S* base, const M* field)
{
    return static_cast<std::size_t>(reinterpret_cast<const std::uint8_t*>(field) - reinterpret_cast<const std::uint8_t*>(base));
}

} // namespace

TEST(HealBubbleUpdate, LayoutMatchesTheOffsetsTheBodyReads)
{
    HealBubbleRig rig;
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_gamespace), kGameSpaceOffset);
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_owners), kOwnersOffset);
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_handlemap), kHandleMapOffset);
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_compacttosparse), kCompactToSparseOffset);
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_count), kCountOffset);
    EXPECT_EQ(FieldOffset(&rig.self, &rig.self.m_data), kDataOffset);
    EXPECT_EQ(sizeof(SR15NetHealBubbleCI), kCIStride);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].status), kCIStatusOffset);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].paramsdirty), kCIParamsDirtyOffset);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].owner), kCIOwnerOffset);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].currenttimer), kCITimerOffset);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].healduration), kCIHealDurationOffset);
    EXPECT_EQ(FieldOffset(&rig.records[0], &rig.records[0].healradius), kCIHealRadiusOffset);
    EXPECT_EQ(FieldOffset(&rig.damageable, &rig.damageable.owners), kComponentOwnersOffset);
    EXPECT_EQ(FieldOffset(&rig.damageable, &rig.damageable.compact), kComponentCompactOffset);
    EXPECT_EQ(FieldOffset(&rig.damageable, &rig.damageable.records), kComponentRecordsOffset);
    EXPECT_EQ(FieldOffset(&rig.damageable, &rig.damageable.data), kComponentDataOffset);
    EXPECT_EQ(FieldOffset(&rig.spaceClock, &rig.spaceClock.timedelta), kClockDeltaOffset);
    EXPECT_EQ(FieldOffset(&rig.space, &rig.space.game), kSpaceGameOffset);
    EXPECT_EQ(FieldOffset(&rig.space, &rig.space.clock), kSpaceClockOffset);
    EXPECT_EQ(FieldOffset(&rig.space, &rig.space.id), kSpaceIdOffset);
}

TEST(HealBubbleUpdate, EmptyPoolCallsNothing)
{
    HealBubbleRig rig;
    rig.self.m_count = 0;
    rig.Record(0).status = 1;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    EXPECT_TRUE(g_rec.calls.empty());
    EXPECT_EQ(rig.Record(0).paramsdirty, 1);
}

TEST(HealBubbleUpdate, LoopVisitsEveryRecordInIndexOrder)
{
    HealBubbleRig rig;
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        rig.Record(i).status = 1;
    }
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), static_cast<std::size_t>(kRecordCount));
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        SCOPED_TRACE("record " + std::to_string(i));
        EXPECT_EQ(g_rec.updates[i].handle.index, static_cast<std::uint16_t>(kSparseBase + i));
        EXPECT_EQ(g_rec.updates[i].handle.generation, static_cast<std::uint16_t>(kGenerationBase + i));
        EXPECT_EQ(g_rec.updates[i].self, &rig.self);
    }
}

TEST(HealBubbleUpdate, LoopStopsAtMCountAndNeverReadsTheDecoy)
{
    HealBubbleRig rig;
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        rig.Record(i).status = 1;
    }
    rig.Record(kDecoyIndex).status = 1;
    rig.RunUpdate();
    EXPECT_EQ(g_rec.updates.size(), static_cast<std::size_t>(kRecordCount));
    for (const UpdateCall& u : g_rec.updates) {
        EXPECT_NE(u.handle.index, static_cast<std::uint16_t>(kSparseBase + kDecoyIndex));
    }
}

TEST(HealBubbleUpdate, DirtyRecordSendsOneParamUpdateAndClearsTheFlagFirst)
{
    HealBubbleRig rig;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].dirtyAtCall, 0);
    EXPECT_EQ(rig.Record(0).paramsdirty, 0);
    EXPECT_EQ(CountCalls(Call::kBroadcast), kCallCountOne);
}

TEST(HealBubbleUpdate, CleanRecordSendsNoParamUpdate)
{
    HealBubbleRig rig;
    rig.RunUpdate();
    EXPECT_TRUE(g_rec.broadcasts.empty());
    EXPECT_EQ(CountCalls(Call::kNetGameMT), kCallCountZero);
}

TEST(HealBubbleUpdate, ParamUpdateCarriesTheRecordsFields)
{
    HealBubbleRig rig;
    rig.Record(0).owner = kOwnerDeadIndex;
    rig.Record(0).paramsdirty = 1;
    rig.Record(0).hnetactor.handle = Handle(kNetIndexForParam, 0);
    rig.SetNetSlot(kNetIndexForParam, kNetSlotForParam);
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    const SR15NetHealBubbleParamUpdate& msg = g_rec.broadcasts[0].msg;
    EXPECT_EQ(msg.gamespace, kSpaceId);
    EXPECT_EQ(msg.owner, kHealOwnerValue2);
    EXPECT_EQ(msg.netactor, kNetGuids[kNetSlotForParam]);
    EXPECT_FLOAT_EQ(msg.minhealamount, kMinHealAmount);
    EXPECT_FLOAT_EQ(msg.timetomaxheal, kTimeToMaxHeal);
    EXPECT_FLOAT_EQ(msg.selfhealmult, kSelfHealMult);
    EXPECT_FLOAT_EQ(msg.maxhealamount, kMaxHealAmount);
    EXPECT_FLOAT_EQ(msg.healamount, kHealAmount);
    EXPECT_FLOAT_EQ(msg.healduration, kLongDuration);
    EXPECT_FLOAT_EQ(msg.healradius, kHealRadius);
    EXPECT_EQ(msg.reserved, 0u);
}

TEST(HealBubbleUpdate, ParamUpdateBroadcastArguments)
{
    HealBubbleRig rig;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    const BroadcastCall& b = g_rec.broadcasts[0];
    EXPECT_EQ(b.data, static_cast<const void*>(nullptr));
    EXPECT_EQ(b.size, 0ULL);
    EXPECT_EQ(b.peer.value, kServerPeerValue);
    EXPECT_EQ(b.flags, kReliableFlag);
    EXPECT_EQ(b.self, &rig.netgame);
    EXPECT_EQ(g_rec.netGameMtSelf, &rig.game);
    EXPECT_EQ(g_rec.serverSelf, &rig.netgame);
}

TEST(HealBubbleUpdate, InvalidNetActorHandleGivesMinusOne)
{
    HealBubbleRig rig;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kNoNetActor);
}

TEST(HealBubbleUpdate, NetActorHandleReadsTheGuidOfItsSlot)
{
    HealBubbleRig rig;
    rig.SetNetSlot(kNetIndexForParam, kNetSlotForParam);
    rig.Record(0).hnetactor.handle = Handle(kNetIndexForParam, 0);
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kNetGuids[kNetSlotForParam]);
}

TEST(HealBubbleUpdate, NetActorIndexIsReadOverEveryBit)
{
    HealBubbleRig rig;
    for (unsigned b = 0; b < kIndexBitCount; ++b) {
        SCOPED_TRACE("index bit " + std::to_string(b));
        const std::uint16_t index = static_cast<std::uint16_t>(1u << b);
        const std::uint16_t slot = static_cast<std::uint16_t>(b % kNetSlotCount);
        rig.SetNetSlot(index, slot);
        rig.Record(0).hnetactor.handle = Handle(index, 0);
        rig.Record(0).paramsdirty = 1;
        ClearCalls();
        rig.RunUpdate();
        ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
        EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kNetGuids[slot]);
    }
    // Index 0 (no bit set) and the largest valid index (every bit but bit 0) are the two ends of the range.
    rig.SetNetSlot(0, 0);
    rig.Record(0).hnetactor.handle = Handle(0, 0);
    rig.Record(0).paramsdirty = 1;
    ClearCalls();
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kNetGuids[0]);
    rig.SetNetSlot(kIndexAllButBitZero, 1);
    rig.Record(0).hnetactor.handle = Handle(kIndexAllButBitZero, 0);
    rig.Record(0).paramsdirty = 1;
    ClearCalls();
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kNetGuids[1]);
}

TEST(HealBubbleUpdate, StatusZeroLeavesTheRecordAlone)
{
    HealBubbleRig rig;
    rig.Record(0).status = 0;
    rig.Record(0).currenttimer = kQuarterSecond;
    rig.RunUpdate();
    EXPECT_TRUE(g_rec.calls.empty());
    EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kQuarterSecond);
}

TEST(HealBubbleUpdate, ActiveRecordTicksItsTimerByTheSpaceClock)
{
    HealBubbleRig rig;
    rig.Record(0).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_FLOAT_EQ(g_rec.updates[0].dt, kSpaceDelta);
    EXPECT_FLOAT_EQ(g_rec.updates[0].timerAtCall, 0.0f);
    EXPECT_EQ(g_rec.updates[0].self, &rig.self);
    EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kSpaceDelta);
    EXPECT_TRUE(g_rec.deactivations.empty());
    EXPECT_EQ(CountCalls(Call::kGlobalClock), kCallCountZero);
}

TEST(HealBubbleUpdate, TimerPastItsDurationDeactivatesAfterTheUpdate)
{
    HealBubbleRig rig;
    rig.Record(0).status = 1;
    rig.Record(0).currenttimer = kQuarterSecond;
    rig.Record(0).healduration = kShortDuration;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_FLOAT_EQ(g_rec.updates[0].timerAtCall, kQuarterSecond);
    EXPECT_FLOAT_EQ(g_rec.deactivations[0].timerAtCall, kEqualDuration);
    EXPECT_EQ(g_rec.deactivations[0].sendEvent, kSendEventOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    EXPECT_EQ(g_rec.deactivations[0].self, &rig.self);
    EXPECT_EQ(g_rec.calls, (std::vector<Call>{Call::kIsComponentValid, Call::kUpdateActive, Call::kDeactivate}));
}

TEST(HealBubbleUpdate, TimerExactlyAtItsDurationDoesNotDeactivate)
{
    HealBubbleRig rig;
    rig.Record(0).status = 1;
    rig.Record(0).currenttimer = kQuarterSecond;
    rig.Record(0).healduration = kEqualDuration;
    rig.RunUpdate();
    EXPECT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_TRUE(g_rec.deactivations.empty());
    EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kEqualDuration);
}

TEST(HealBubbleUpdate, DeadBubbleDeactivatesAndSkipsTheRecord)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.Record(0).currenttimer = kQuarterSecond;
    rig.Record(1).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    EXPECT_EQ(g_rec.deactivations[0].handle.generation, kGenerationBase);
    EXPECT_EQ(g_rec.deactivations[0].sendEvent, kSendEventOne);
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_EQ(g_rec.updates[0].handle.index, static_cast<std::uint16_t>(kSparseBase + 1));
    EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kQuarterSecond);
}

TEST(HealBubbleUpdate, ClockFallsBackToTheGlobalClockWhenTheSpaceHasNone)
{
    HealBubbleRig rig;
    rig.space.clock = nullptr;
    rig.Record(0).status = 1;
    rig.RunUpdate();
    EXPECT_EQ(CountCalls(Call::kGlobalClock), kCallCountOne);
    EXPECT_EQ(g_rec.globalClockSelf, &rig.space);
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_FLOAT_EQ(g_rec.updates[0].dt, kGlobalDelta);
    EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kGlobalDelta);
}

TEST(HealBubbleUpdate, DeactivateSendsEventOneWithTheRecordsOwnHandle)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].sendEvent, kSendEventOne);
    EXPECT_EQ(g_rec.deactivations[0].self, &rig.self);
}

TEST(HealBubbleUpdate, ValidityCallsTheComponentSlotWithTheRecordedArguments)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    g_rec.validResult = kValidResult;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.validCalls.size(), kCallCountOne);
    EXPECT_EQ(g_rec.validCalls[0].cs, &rig.damageable);
    EXPECT_EQ(g_rec.validCalls[0].handle.index, 0);
    EXPECT_EQ(g_rec.validCalls[0].handle.generation, kGenerationBase);
    EXPECT_EQ(g_rec.decoyValidCalls, kCallCountZero);
    EXPECT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_TRUE(g_rec.updates.empty());
}

TEST(HealBubbleUpdate, InvalidComponentIsNeverDead)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    g_rec.validResult = kInvalidResult;
    rig.RunUpdate();
    EXPECT_TRUE(g_rec.deactivations.empty());
    EXPECT_EQ(g_rec.updates.size(), kCallCountOne);
}

TEST(HealBubbleUpdate, NullDamageableSystemIsNeverDead)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).hdamageable.cs = nullptr;
    rig.Record(0).status = 1;
    rig.RunUpdate();
    EXPECT_TRUE(g_rec.validCalls.empty());
    EXPECT_TRUE(g_rec.deactivations.empty());
    EXPECT_EQ(g_rec.updates.size(), kCallCountOne);
}

TEST(HealBubbleUpdate, RecordFlagByteIsTestedOverEveryBit)
{
    HealBubbleRig rig;
    rig.Record(0).status = 1;
    std::vector<std::uint8_t> values;
    for (unsigned b = 0; b < kBitCount; ++b) {
        values.push_back(static_cast<std::uint8_t>(1u << b));
    }
    values.push_back(kZeroFlagByte);
    values.push_back(kAllFlagBits);
    for (std::uint8_t value : values) {
        SCOPED_TRACE("flag byte " + std::to_string(static_cast<unsigned>(value)));
        const bool expectDead = ((value >> kRecordDeadBit) & 1u) != 0;
        rig.SetDamRecord(0, kOwnerDeadIndex, value);
        ClearCalls();
        rig.RunUpdate();
        EXPECT_EQ(g_rec.deactivations.size(), expectDead ? kCallCountOne : kCallCountZero);
        EXPECT_EQ(g_rec.updates.size(), expectDead ? kCallCountZero : kCallCountOne);
    }
}

TEST(HealBubbleUpdate, OwnerFlagByteIsTestedOverEveryBit)
{
    HealBubbleRig rig;
    rig.Record(0).status = 1;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    std::vector<std::uint8_t> values;
    for (unsigned b = 0; b < kBitCount; ++b) {
        values.push_back(static_cast<std::uint8_t>(1u << b));
    }
    values.push_back(kZeroFlagByte);
    values.push_back(kAllFlagBits);
    for (std::uint8_t value : values) {
        SCOPED_TRACE("owner flag " + std::to_string(static_cast<unsigned>(value)));
        const bool expectDead = ((value >> kOwnerAliveBit) & 1u) == 0;
        rig.SetDamOwnerFlag(kOwnerDeadIndex, value);
        ClearCalls();
        rig.RunUpdate();
        EXPECT_EQ(g_rec.deactivations.size(), expectDead ? kCallCountOne : kCallCountZero);
        EXPECT_EQ(g_rec.updates.size(), expectDead ? kCallCountZero : kCallCountOne);
    }
}

TEST(HealBubbleUpdate, OwnerRecordsAreFoundAtTheirStrideAndFlagOffset)
{
    HealBubbleRig rig;
    rig.SetDamOwnerFlag(kOwnerOtherDeadIndex, kDeadOwnerFlag);
    rig.SetDamRecord(0, kOwnerOtherDeadIndex, kDeadCandidateByte);
    rig.SetDamRecord(1, kOwnerAliveIndexThree, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.Record(1).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_EQ(g_rec.updates[0].handle.index, static_cast<std::uint16_t>(kSparseBase + 1));
}

TEST(HealBubbleUpdate, DamageableRecordIsFoundThroughItsCompactEntry)
{
    HealBubbleRig rig;
    rig.SetCompact(1, kCompactDataTwo);
    rig.SetDamRecord(kCompactDataTwo, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).hdamageable.handle = Handle(1, kGenerationBase);
    rig.Record(0).status = 1;
    rig.RunUpdate();
    EXPECT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_TRUE(g_rec.updates.empty());
    ASSERT_EQ(g_rec.validCalls.size(), kCallCountOne);
    EXPECT_EQ(g_rec.validCalls[0].handle.index, 1);
}

TEST(HealBubbleUpdate, HandleCarriesTheSparseIndexAndItsGeneration)
{
    HealBubbleRig rig;
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        rig.Record(i).status = 1;
    }
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), static_cast<std::size_t>(kRecordCount));
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        SCOPED_TRACE("record " + std::to_string(i));
        EXPECT_EQ(g_rec.updates[i].handle.index, static_cast<std::uint16_t>(kSparseBase + i));
        EXPECT_EQ(g_rec.updates[i].handle.generation, static_cast<std::uint16_t>(kGenerationBase + i));
    }
}

TEST(HealBubbleUpdate, BubbleLookupUsesTheHandlesSlot)
{
    HealBubbleRig rig;
    rig.healMap[kSparseBase].slot = kSlotOfOtherRecord;
    rig.SetDamRecord(kSlotOfOtherRecord, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    EXPECT_TRUE(g_rec.updates.empty());
}

TEST(HealBubbleUpdate, OrderIsParamUpdateThenValidityThenUpdate)
{
    HealBubbleRig rig;
    rig.Record(0).paramsdirty = 1;
    rig.Record(0).status = 1;
    rig.RunUpdate();
    EXPECT_EQ(g_rec.calls, (std::vector<Call>{Call::kNetGameMT, Call::kServer, Call::kBroadcast,
                                              Call::kIsComponentValid, Call::kUpdateActive}));
}

TEST(HealBubbleUpdate, EveryRecordActiveAndDirtyIsHandledInOnePass)
{
    HealBubbleRig rig;
    for (std::size_t i = 0; i < kRecordCount; ++i) {
        rig.Record(i).status = 1;
        rig.Record(i).paramsdirty = 1;
    }
    rig.RunUpdate();
    EXPECT_EQ(g_rec.broadcasts.size(), static_cast<std::size_t>(kRecordCount));
    EXPECT_EQ(g_rec.updates.size(), static_cast<std::size_t>(kRecordCount));
    EXPECT_TRUE(g_rec.deactivations.empty());
    for (const BroadcastCall& b : g_rec.broadcasts) {
        EXPECT_EQ(b.msg.owner, kHealOwnerValue0);
    }
}

TEST(HealBubbleUpdate, DefaultParamUpdateIsOwnerMinusOneAndNetActorZero)
{
    // The type's own defaults. Update assigns both fields before it broadcasts, so these are never sent.
    SR15NetHealBubbleParamUpdate defaults;
    EXPECT_EQ(defaults.owner, kNoNetActor);
    EXPECT_EQ(defaults.netactor, 0ULL);
    EXPECT_EQ(defaults.reserved, 0u);
}

TEST(HealBubbleUpdate, ValidResultOtherThanOneIsValid)
{
    HealBubbleRig rig;
    rig.SetDamRecord(0, kOwnerDeadIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    const int results[] = {kValidTwo, kValidMinusOne, kValidHighByte};
    for (int result : results) {
        SCOPED_TRACE("validity result " + std::to_string(result));
        g_rec.validResult = result;
        ClearCalls();
        rig.RunUpdate();
        EXPECT_EQ(g_rec.deactivations.size(), kCallCountOne);
        EXPECT_TRUE(g_rec.updates.empty());
    }
}

TEST(HealBubbleUpdate, StatusOtherThanOneIsActive)
{
    const std::uint32_t statuses[] = {kStatusTwo, kStatusHighBit};
    for (std::uint32_t status : statuses) {
        SCOPED_TRACE("status " + std::to_string(status));
        HealBubbleRig rig;
        rig.Record(0).status = status;
        rig.RunUpdate();
        ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
        EXPECT_FLOAT_EQ(rig.Record(0).currenttimer, kSpaceDelta);
        EXPECT_TRUE(g_rec.deactivations.empty());
    }
}

TEST(HealBubbleUpdate, DirtyByteOtherThanOneSendsParamUpdate)
{
    const std::uint8_t values[] = {kDirtyTwo, kDirtyHighBit};
    for (std::uint8_t value : values) {
        SCOPED_TRACE("dirty byte " + std::to_string(static_cast<unsigned>(value)));
        HealBubbleRig rig;
        rig.Record(0).paramsdirty = value;
        rig.RunUpdate();
        ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
        EXPECT_EQ(g_rec.broadcasts[0].dirtyAtCall, 0);
        EXPECT_EQ(rig.Record(0).paramsdirty, 0);
    }
}

TEST(HealBubbleUpdate, PoolPastTheByteRangeVisitsEachRecordWithItsOwnFields)
{
    HealBubbleRig rig(kBigPoolCount);
    for (std::uint16_t i = 0; i < kBigPoolCount; ++i) {
        rig.Record(i).status = 1;
    }
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), static_cast<std::size_t>(kBigPoolCount));
    for (std::uint16_t i = 0; i < kBigPoolCount; ++i) {
        SCOPED_TRACE("record " + std::to_string(i));
        EXPECT_EQ(g_rec.updates[i].handle.index, static_cast<std::uint16_t>(kSparseBase + i));
        EXPECT_FLOAT_EQ(rig.Record(i).currenttimer, kSpaceDelta);
    }
}

TEST(HealBubbleUpdate, OwnerIndexKeepsItsHighByte)
{
    HealBubbleRig rig;
    rig.Record(0).owner = kHighOwnerIndex;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.owner, kHighOwnerValue);
}

TEST(HealBubbleUpdate, TwoDirtyRecordsCarryTheirOwnFields)
{
    HealBubbleRig rig;
    rig.Record(0).paramsdirty = 1;
    rig.Record(0).owner = kOwnerDeadIndex;
    rig.Record(0).hnetactor.handle = Handle(kNetIndexForParam, 0);
    rig.SetNetSlot(kNetIndexForParam, kNetSlotForParam);
    rig.Record(1).paramsdirty = 1;
    rig.Record(1).owner = kOwnerOtherDeadIndex;
    rig.Record(1).hnetactor.handle = Handle(kNetIndexForOther, 0);
    rig.SetNetSlot(kNetIndexForOther, kNetSlotForOther);
    rig.Record(1).healamount = kOtherHealAmount;
    rig.Record(1).healradius = kOtherHealRadius;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountTwo);
    const SR15NetHealBubbleParamUpdate& first = g_rec.broadcasts[0].msg;
    EXPECT_EQ(first.owner, kHealOwnerValue2);
    EXPECT_EQ(first.netactor, kNetGuids[kNetSlotForParam]);
    EXPECT_FLOAT_EQ(first.healamount, kHealAmount);
    EXPECT_FLOAT_EQ(first.healradius, kHealRadius);
    const SR15NetHealBubbleParamUpdate& second = g_rec.broadcasts[1].msg;
    EXPECT_EQ(second.owner, kHealOwnerValue1);
    EXPECT_EQ(second.netactor, kNetGuids[kNetSlotForOther]);
    EXPECT_FLOAT_EQ(second.healamount, kOtherHealAmount);
    EXPECT_FLOAT_EQ(second.healradius, kOtherHealRadius);
}

TEST(HealBubbleUpdate, BubbleRecordPastTheByteRangeIsFoundThroughItsFullSlot)
{
    // Record kHighRecordIndex is the only active one; its damageable component is dead. The record at the truncated slot
    // (kHighRecordTruncated) is the decoy: its damageable component is alive, so a slot read as 8 bits updates instead.
    HealBubbleRig rig(kBigPoolCount);
    rig.SetCompact(kHighRecordIndex, kCompactDataTwo);
    rig.SetDamRecord(kCompactDataTwo, kOwnerDeadIndex, kDeadCandidateByte);
    rig.SetCompact(kHighRecordTruncated, kHighDamDataTruncated);
    rig.SetDamRecord(kHighDamDataTruncated, kOwnerAliveIndex, kDeadCandidateByte);
    rig.Record(kHighRecordIndex).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.validCalls.size(), kCallCountOne);
    EXPECT_EQ(g_rec.validCalls[0].handle.index, kHighRecordIndex);
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, static_cast<std::uint16_t>(kSparseBase + kHighRecordIndex));
    EXPECT_TRUE(g_rec.updates.empty());
}

TEST(HealBubbleUpdate, DamageableCompactEntryPastTheByteRangeIsReadWhole)
{
    // The compact entry names data record kHighDamDataIndex, which is dead. The data record at the truncated entry is the
    // decoy and is alive, so an entry read as 8 bits updates instead.
    HealBubbleRig rig;
    rig.SetCompact(0, kHighDamDataIndex);
    rig.SetDamRecord(kHighDamDataIndex, kOwnerDeadIndex, kDeadCandidateByte);
    rig.SetDamRecord(kHighDamDataTruncated, kOwnerAliveIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    EXPECT_TRUE(g_rec.updates.empty());
}

TEST(HealBubbleUpdate, DamageableOwnerIndexPastTheByteRangeIsReadWhole)
{
    // The damageable record's owner is kHighDamOwnerIndex, which is dead. The owner at the truncated index is the decoy and
    // is alive, so an owner index read as 8 bits updates instead.
    HealBubbleRig rig;
    rig.SetDamOwnerFlag(kHighDamOwnerIndex, kDeadOwnerFlag);
    rig.SetDamOwnerFlag(kHighDamOwnerTruncated, kAliveOwnerByte);
    rig.SetDamRecord(0, kHighDamOwnerIndex, kDeadCandidateByte);
    rig.Record(0).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.deactivations.size(), kCallCountOne);
    EXPECT_EQ(g_rec.deactivations[0].handle.index, kSparseBase);
    EXPECT_TRUE(g_rec.updates.empty());
}

TEST(HealBubbleUpdate, OwnerIdKeepsItsUpperHalf)
{
    // The owner id has bits 32 and 63 set; read as 32 bits it is 0x1004, which no owner holds.
    HealBubbleRig rig;
    Put<std::uint64_t>(rig.healOwners.data(), kHealOwnerStride * kWideOwnerIndex + kOwnerIdFieldOffset, kWideOwnerValue);
    rig.Record(0).owner = kWideOwnerIndex;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.owner, kWideOwnerValue);
}

TEST(HealBubbleUpdate, NetActorSlotPastTheByteRangeIsReadWhole)
{
    // The handle's slot is kHighNetSlot, past 255, and holds its own GUID. Read as 8 bits the slot is kTruncatedNetSlot, a
    // live slot with another GUID, so the narrowed read names that GUID instead.
    HealBubbleRig rig;
    rig.netRecords.resize(kNetRecordStride * (kHighNetSlot + 1), kDecoyByte);
    rig.netactor.records = rig.netRecords.data();
    rig.SetNetRecordGuid(kHighNetSlot, kHighNetSlotGuid);
    rig.SetNetSlot(kHighNetIndex, kHighNetSlot);
    rig.Record(0).hnetactor.handle = Handle(kHighNetIndex, 0);
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kHighNetSlotGuid);
    EXPECT_NE(g_rec.broadcasts[0].msg.netactor, kNetGuids[kTruncatedNetSlot]);
}

TEST(HealBubbleUpdate, NetActorGuidKeepsItsUpperHalf)
{
    // The GUID has bits 32 and 63 set. Its low half is kNetGuid1, the GUID of another slot, so a GUID read as 32 bits
    // names that slot's GUID instead.
    HealBubbleRig rig;
    rig.SetNetRecordGuid(kNetSlotForParam, kWideNetGuid);
    rig.SetNetSlot(kNetIndexForParam, kNetSlotForParam);
    rig.Record(0).hnetactor.handle = Handle(kNetIndexForParam, 0);
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.netactor, kWideNetGuid);
}

TEST(HealBubbleUpdate, HandleGenerationPastTheByteRangeIsKept)
{
    // Record 1's handle generation is kHighGeneration, past 255. Its low byte is the generation record 1 had before the
    // fixture set it (kGenerationBase + 1), so a generation read as 8 bits hands the update that one.
    HealBubbleRig rig;
    rig.healMap[kSparseBase + 1].generation = kHighGeneration;
    rig.Record(1).status = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.updates.size(), kCallCountOne);
    EXPECT_EQ(g_rec.updates[0].handle.generation, kHighGeneration);
}

TEST(HealBubbleUpdate, GameSpaceIdKeepsItsUpperHalf)
{
    // The space id has bit 40 set. Its low 32 bits are the fixture's id, so a gamespace read as 32 bits names that id.
    HealBubbleRig rig;
    rig.space.id = kWideSpaceId;
    rig.Record(0).paramsdirty = 1;
    rig.RunUpdate();
    ASSERT_EQ(g_rec.broadcasts.size(), kCallCountOne);
    EXPECT_EQ(g_rec.broadcasts[0].msg.gamespace, kWideSpaceId);
}
