// fire_bullet_local_test: the body of CR15NetAutoTargetCS::FireBulletLocal (src/combat/drone/fire_bullet_local.cpp) run on
// fake objects laid out at the offsets the body reads. Reconstruction: ReVault project echovr, binary echovr.exe (0x140ce2550),
// node 100895215 (reconstructed, grade M, parent raw node 100085618). DeclaredSlotsSitAtThePcVtableOffsets and
// ActorLayoutIsTheNodesSActor pin the body's vtable slots and actor types to that node.
//
// The body is included, not linked. Its templates (CTable::Sort, CComponentHandle<T>::FindInternal, RefreshCache and the
// actor constructor, CR15NetGame::Broadcast) are then defined in this translation unit, which is the only place the
// compiler can instantiate them. Every game function the body calls is defined below and records its call in g_calls, so
// the order of the calls is pinned, and the arguments the body passes (and the object each call is made on) are kept in
// globals for the cases to assert.
//
// Not exercised: the null path of the bullet system lookup. The game's Find on a key the space does not hold returns null,
// and the body then calls through it; the fakes do not dereference `this`, so the cases assert the object each call is
// made on, which makes a null `bullets` fail a named case instead of passing silently.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

#include "combat/drone/fire_bullet_local.cpp"

using namespace NRadEngine;

namespace {

// Fixture values. The data labels in the body hold the symbols below as little-endian bytes (see the declarations after
// this namespace); the handles name the slots and generations the fake pools hold.
constexpr std::int64_t kBulletSystemValue = 0x0102030405060708LL;
constexpr std::int64_t kFireEventValue = 0x1112131415161718LL;
constexpr std::int64_t kBulletTypeValue = 0x2122232425262728LL;
constexpr std::int64_t kDecoyBulletTypeValue = 0x5152535455565758LL;
constexpr std::uint16_t kBulletTypeIndex = 1;
constexpr std::uint16_t kDecoyBulletTypeIndex = 0;
constexpr std::int64_t kSpaceSymbolValue = 0x3132333435363738LL;
constexpr std::int64_t kComponentTypeValue = 0x4142434445464748LL;
constexpr std::int64_t kNoSymbolValue = -1;
constexpr std::uint64_t kReliableFlag = 0x2ULL;
constexpr std::uint64_t kServerPeer = 0x77ULL;
constexpr std::uint64_t kNetIdOfOwner = 0x5150ULL;
constexpr std::uint32_t kOwnerUserId = 0x00010002U;
constexpr std::uint32_t kInvalidUserValue = 0xffffffffU;
constexpr std::uint16_t kUnsetU16 = 0xffff;

// The handle FireBulletLocal is called with: slot 3, generation 5. The record it names is kRecordIndex, and the owner's
// handle sits in the slot m_slotOfRecord gives, with its own generation (distinct from the handle's, so a swap or a
// misread of either shows).
constexpr std::uint16_t kHandleSlot = 3;
constexpr std::uint16_t kHandleGeneration = 5;
constexpr std::uint16_t kRecordIndex = 2;
constexpr std::uint16_t kOwnerSlot = 5;
constexpr std::uint16_t kOwnerGeneration = 9;
constexpr std::uint16_t kBulletSlot = 0x21;
constexpr std::uint16_t kBulletGeneration = 3;
constexpr std::uint16_t kActorSlot = 1;
constexpr std::uint16_t kActorGeneration = 1;
constexpr std::uint16_t kGunSlot = 0x42;
constexpr std::uint16_t kGunGeneration = 6;
constexpr std::uint16_t kTransformSlot = 9;
constexpr std::uint16_t kTransformGeneration = 4;
constexpr std::uint16_t kNetSlot = 1;
constexpr std::uint16_t kNetRecord = 0;
constexpr std::uint16_t kNetSlotGeneration = 1;

// The actor the pool allocates, the component the handle resolves to, and the owner the record's shooter resolves to.
constexpr std::uint32_t kGuidActorId = 0x40;
constexpr std::uint16_t kGuidActorGeneration = 3;
constexpr std::uint32_t kComponentActorId = 0x30;
constexpr std::uint16_t kComponentActorGeneration = 7;
constexpr std::uint32_t kOwnerActorId = 0x31;
constexpr std::uint16_t kOwnerActorGeneration = 4;

constexpr float kSpeed = 9.5f;
constexpr float kDirX = 0.25f;
constexpr float kDirY = 0.5f;
constexpr float kDirZ = 0.75f;
constexpr float kQuatX = 1.0f;
constexpr float kQuatY = 2.0f;
constexpr float kQuatZ = 3.0f;
constexpr float kQuatW = 4.0f;
constexpr float kPosX = 5.0f;
constexpr float kPosY = 6.0f;
constexpr float kPosZ = 7.0f;
constexpr float kTransformPad = 8.0f;

// The flags and levels the body passes. Zero and one are the values the body's own code compares against.
constexpr std::uint32_t kRemoteZero = 0;
constexpr std::uint32_t kRemoteOne = 1;
constexpr std::uint32_t kFireArgZero = 0;
constexpr std::uint32_t kSendEventFlags = 1;
constexpr std::uint32_t kTeleportReasonZero = 0;
constexpr int kNoPoolLogLevel = 8;
constexpr unsigned long long kLogChannelNone = 0;

// Call counts and sequence lengths, pinned by the body's shape.
constexpr std::size_t kComponentIdCallsPerShot = 2;
constexpr std::size_t kFindCallsPerShot = 2;
constexpr std::size_t kRemoteSequenceLength = 13;
constexpr int kOnceShot = 1;

// The fake tables: the space's bullet-system table, the slot and record pools, the actor pool and the auto-target records.
constexpr std::size_t kSlotCount = 8;
constexpr std::size_t kRecordCount = 4;
constexpr std::size_t kNetSlotCount = 4;
constexpr std::size_t kNetRecordCount = 2;
constexpr std::size_t kBulletTypeCount = 2;

// The layout the body reads: each offset is the one the body's pad arrays and comments give (see the fake structs in the
// body). The sizes are the sizes those structs hold.
constexpr std::ptrdiff_t kOffsetSelfGameSpace = 0x80;
constexpr std::ptrdiff_t kOffsetSelfBulletTypes = 0xb8;
constexpr std::ptrdiff_t kOffsetSelfSlots = 0xc8;
constexpr std::ptrdiff_t kOffsetSelfSlotOfRecord = 0xd8;
constexpr std::ptrdiff_t kOffsetSelfRecords = 0xf8;
constexpr std::ptrdiff_t kOffsetSelfTransformCS = 0x130;
constexpr std::ptrdiff_t kOffsetSelfNetActors = 0x150;
constexpr std::ptrdiff_t kOffsetSpaceGame = 0x8;
constexpr std::ptrdiff_t kOffsetSpaceSymbol = 0x58;
constexpr std::ptrdiff_t kOffsetSpaceSystems = 0x420;
constexpr std::ptrdiff_t kOffsetBulletTypeActor = 0x50;
constexpr std::size_t kSizeBulletType = 0x68;
constexpr std::size_t kSizeAutoTarget = 0x90;
constexpr std::ptrdiff_t kOffsetTargetBulletType = 0x60;
constexpr std::ptrdiff_t kOffsetTargetOwner = 0x64;
constexpr std::ptrdiff_t kOffsetTargetSpeed = 0x70;
constexpr std::ptrdiff_t kOffsetTargetTransform = 0x7c;
constexpr std::size_t kSizeComponentHandle = 0x50;
constexpr std::ptrdiff_t kOffsetNetActorSlots = 0xc8;
constexpr std::ptrdiff_t kOffsetNetActorRecords = 0xf8;

// The calls the body makes, in order. A label names the call; the arguments are in the globals below.
std::vector<std::string> g_calls;

// Results and arguments the fakes record.
bool g_hasPool = true;
const char* g_lastFormat = nullptr;
std::string g_lastFormatArg;
int g_lastLevel = -1;
unsigned long long g_lastChannel = ~0ULL;
CSymbol64 g_lastPoolType{0};       // the type AllocatePooledActor was given
CSymbol64 g_lastAvailableType{0};  // the type AvailablePooledActors was given (kept apart from the allocation)
SActorGUID g_allocGuid{};
CTransfQ g_transform{};
SComponentID g_componentId{};
SActor g_ownerActor{};
SCompactPoolHandle g_bulletHandle(kBulletSlot, kBulletGeneration);
SCompactPoolHandle g_actorHandle(kActorSlot, kActorGeneration);
SCompactPoolHandle g_bulletGunSeen(0, 0);
int g_gameMarker = 0;
int g_poolMarker = 0;
std::uint16_t g_transformIndex = kUnsetU16;

// What the body passed to the teleport, the set-owner, the spawn and the event.
SActor g_teleportActor{};
CTransfQ g_teleportTransform{};
std::uint32_t g_teleportReason = ~0U;
int g_teleportCount = 0;
std::uint32_t g_setOwnerBullet = ~0U;
std::uint32_t g_setOwnerOwner = ~0U;
const void* g_setOwnerThis = nullptr;
std::uint32_t g_fireBullet = ~0U;
std::uint32_t g_fireGun = ~0U;
const void* g_fireThis = nullptr;
// The object each space, game and game-net call was made on (`this`), so a call on the other of two objects fails.
const void* g_availableThis = nullptr;
const void* g_allocateThis = nullptr;
const void* g_teleportThis = nullptr;
const void* g_sendThis = nullptr;
const void* g_netGameFrom = nullptr;
const void* g_broadcastFrom = nullptr;
float g_fireSpeed = 0.0f;
CQuaternion g_fireRotation{};
C3Vector g_fireDirection{};
std::uint32_t g_fireArg5 = ~0U;
std::uint32_t g_fireArg6 = ~0U;
int g_fireCount = 0;
CSymbol64 g_sendEvent{0};
SActor g_sendActor{};
CSymbol64 g_sendComponent{0};
std::uint32_t g_sendFlags = ~0U;
int g_sendCount = 0;
int g_broadcastCount = 0;
NRadGame::SR15NetAutoTargetFireBullet g_broadcast{};
unsigned long long g_broadcastFlags = ~0ULL;
std::uint64_t g_broadcastPeer = ~0ULL;
const void* g_broadcastPayload = nullptr;
unsigned long long g_broadcastSize = ~0ULL;
std::uint32_t g_componentOwnerSlot = ~0U;
std::uint16_t g_componentOwnerGeneration = kUnsetU16;
std::vector<SCompactPoolHandle> g_componentIdArgs;

// The FindInternal calls: which handle type, the space, the actor and the symbol each was given.
struct FindCall {
    bool bullet;
    const CncaGameSpaceMT* space;
    SActor actor;
    CSymbol64 type;
};
std::vector<FindCall> g_finds;

// The actor handle's constructor: the space, the GUID and the symbol it was given.
struct CtorCall {
    const CncaGameSpaceMT* space;
    SActorGUID guid;
    CSymbol64 type;
};
CtorCall g_actorCtor{};
int g_actorCtorCount = 0;

// The fake world: the space, its bullet system, the record and slot tables, the actor pool and the game.
NRadGame::CR15NetBulletCS g_bullets{};
NRadGame::CR15NetBulletCS g_otherBullets{};  // the bullet system only the game space's table holds (a decoy)
NRadGame::CR15NetGame g_netGameObj{};
NRadGame::CR15Game g_gameObj{};    // the game space's game (g_space.m_game)
NRadGame::CR15Game g_stGameObj{};  // the ST view's game (g_stSpace.m_game): a different object from g_gameObj
// Two distinct spaces. g_space is the game space (m_gameSpace): the bullet Set, the owner handle and the fire event go
// through it. g_stSpace is the view GetST returns (`space` in the body): the pool, the spawn, the teleport and the actor
// handle go through it. Each owns its systems table, so the body's bullet-system lookup is told apart too.
CncaGameSpaceMT g_space{};
CncaGameSpaceMT g_stSpace{};
CncaGameSpaceMT* g_st = nullptr;
NRadGame::CR15NetGame* g_netGame = nullptr;
CTransformCS g_transformCS{};
NRadGame::CR15NetAutoTargetCS g_self{};
NRadGame::SNetActorPool g_netActors{};
NRadGame::SPoolSlot g_netSlots[kNetSlotCount]{};
NRadGame::SNetActorRecord g_netRecords[kNetRecordCount]{};
NRadGame::SBulletType g_types[kBulletTypeCount]{};
NRadGame::SBulletTypeTable g_typeTable{};
NRadGame::SPoolSlot g_slots[kSlotCount]{};
std::uint16_t g_slotOfRecord[kSlotCount]{};
NRadGame::SAutoTarget g_records[kRecordCount]{};
CSimpleKey<CComponentSystem*, CSymbol64> g_stTable[1]{};     // the ST view's systems: the bullet system
CSimpleKey<CComponentSystem*, CSymbol64> g_spaceTable[1]{};  // the game space's systems: the decoy bullet system

const C3Vector kDirection{kDirX, kDirY, kDirZ};

// The sequence of one local shot, in the body's order. The remote shot is its first kRemoteSequenceLength entries.
const std::vector<std::string> kLocalSequence = {
    "AvailablePooledActors",
    "AllocatePooledActor",
    "bullet.FindInternal",
    "actor.ctor",
    "ComputeLocalToWorldTransfQ",
    "WorldTeleport",
    "bullet.RefreshCache",
    "SetBulletOwner",
    "bullet.RefreshCache",
    "FireBullet",
    "ComponentID",
    "ComponentID",
    "SendComponentEventGlobal",
    "ComponentOwner",
    "actor.FindInternal",
    "actor.RefreshCache",
    "NetGameMT",
    "Server",
    "Broadcast",
};

void ResetFakes() {
    g_calls.clear();
    g_hasPool = true;
    g_lastFormat = nullptr;
    g_lastFormatArg.clear();
    g_lastLevel = -1;
    g_lastChannel = ~0ULL;
    g_lastPoolType = CSymbol64{0};
    g_lastAvailableType = CSymbol64{0};
    g_allocGuid = SActorGUID{};
    g_allocGuid.m_space = CSymbol64{kSpaceSymbolValue};
    g_allocGuid.m_actor.m_id = kGuidActorId;
    g_allocGuid.m_actor.m_generation = kGuidActorGeneration;
    g_transform = CTransfQ{CQuaternion{kQuatX, kQuatY, kQuatZ, kQuatW}, C3Vector{kPosX, kPosY, kPosZ}, kTransformPad};
    g_componentId = SComponentID{};
    g_componentId.m_actor.m_id = kComponentActorId;
    g_componentId.m_actor.m_generation = kComponentActorGeneration;
    g_componentId.m_type = CSymbol64{kComponentTypeValue};
    g_ownerActor = SActor{};
    g_ownerActor.m_id = kOwnerActorId;
    g_ownerActor.m_generation = kOwnerActorGeneration;
    g_teleportActor = SActor{};
    g_teleportTransform = CTransfQ{};
    g_teleportReason = ~0U;
    g_teleportCount = 0;
    g_setOwnerBullet = ~0U;
    g_setOwnerOwner = ~0U;
    g_setOwnerThis = nullptr;
    g_fireBullet = ~0U;
    g_fireGun = ~0U;
    g_fireThis = nullptr;
    g_availableThis = nullptr;
    g_allocateThis = nullptr;
    g_teleportThis = nullptr;
    g_sendThis = nullptr;
    g_netGameFrom = nullptr;
    g_broadcastFrom = nullptr;
    g_fireSpeed = 0.0f;
    g_fireRotation = CQuaternion{};
    g_fireDirection = C3Vector{};
    g_fireArg5 = ~0U;
    g_fireArg6 = ~0U;
    g_fireCount = 0;
    g_sendEvent = CSymbol64{0};
    g_sendActor = SActor{};
    g_sendComponent = CSymbol64{0};
    g_sendFlags = ~0U;
    g_sendCount = 0;
    g_broadcastCount = 0;
    g_broadcast = NRadGame::SR15NetAutoTargetFireBullet{};
    g_broadcastFlags = ~0ULL;
    g_broadcastPeer = ~0ULL;
    g_broadcastPayload = nullptr;
    g_broadcastSize = ~0ULL;
    g_componentOwnerSlot = ~0U;
    g_componentOwnerGeneration = kUnsetU16;
    g_componentIdArgs.clear();
    g_finds.clear();
    g_actorCtor = CtorCall{};
    g_actorCtorCount = 0;

    g_st = &g_stSpace;
    g_netGame = &g_netGameObj;
    g_space.m_game = &g_gameObj;
    g_space.m_symbol = CSymbol64{kSpaceSymbolValue};
    g_spaceTable[0].m_key = CSymbol64{kBulletSystemValue};
    g_spaceTable[0].m_value = &g_otherBullets;
    g_space.m_systems.m_data = g_spaceTable;
    g_space.m_systems.m_count = 1;
    g_space.m_systems.m_flags = 0;

    g_stSpace.m_game = &g_stGameObj;
    g_stSpace.m_symbol = CSymbol64{kSpaceSymbolValue};
    g_stTable[0].m_key = CSymbol64{kBulletSystemValue};
    g_stTable[0].m_value = &g_bullets;
    g_stSpace.m_systems.m_data = g_stTable;
    g_stSpace.m_systems.m_count = 1;
    g_stSpace.m_systems.m_flags = 0;

    // The record names kBulletTypeIndex. Index 0 holds a decoy type, so a body that ignores the record's bullet type
    // reads the decoy and fails the spawn-type assertion.
    g_types[kDecoyBulletTypeIndex].m_actorType = CSymbol64{kDecoyBulletTypeValue};
    g_types[kBulletTypeIndex].m_actorType = CSymbol64{kBulletTypeValue};
    g_typeTable.m_data = reinterpret_cast<std::uint8_t*>(g_types);

    g_slots[kHandleSlot].m_record = kRecordIndex;
    g_slots[kHandleSlot].m_generation = kHandleGeneration;
    g_slots[kOwnerSlot].m_generation = kOwnerGeneration;
    g_slotOfRecord[kRecordIndex] = kOwnerSlot;

    g_records[kRecordIndex].m_gun.m_handle = SCompactPoolHandle(kGunSlot, kGunGeneration);
    g_records[kRecordIndex].m_bulletType = kBulletTypeIndex;
    g_records[kRecordIndex].m_owner = NRadGame::SR15NetUserId{kOwnerUserId};
    g_records[kRecordIndex].m_speed = kSpeed;
    g_records[kRecordIndex].m_transform = SCompactPoolHandle(kTransformSlot, kTransformGeneration);

    g_netSlots[kNetSlot].m_record = kNetRecord;
    g_netSlots[kNetSlot].m_generation = kNetSlotGeneration;
    g_netRecords[kNetRecord].m_netId = kNetIdOfOwner;
    g_netActors.m_slots = g_netSlots;
    g_netActors.m_records = g_netRecords;

    g_self.m_gameSpace = &g_space;
    g_self.m_bulletTypes = &g_typeTable;
    g_self.m_slots = g_slots;
    g_self.m_slotOfRecord = g_slotOfRecord;
    g_self.m_records = g_records;
    g_self.m_transformCS = &g_transformCS;
    g_self.m_netActors = &g_netActors;

    g_netGameObj = NRadGame::CR15NetGame{};
    g_gameObj = NRadGame::CR15Game{};
    g_stGameObj = NRadGame::CR15Game{};
}

// Asserts that a recorded handle names the slot and generation the case expects.
void ExpectHandle(const SCompactPoolHandle& handle, std::uint16_t slot, std::uint16_t generation) {
    EXPECT_EQ(handle.m_index, slot);
    EXPECT_EQ(handle.m_generation, generation);
}

}  // namespace

// The data labels the body names. The bytes are the symbols' values, little-endian, and the data is 8-byte aligned so the
// body's masked read finds them whole. The literals are the declarations' own values.
namespace NRadEngine {
alignas(8) const char DAT_03283f1f[8] = {0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01};
alignas(8) const char DAT_032cefed[8] = {0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11};
const char DAT_032ca58a[] = "No available bullets of type '%s'; add more to their pool";
alignas(16) const std::uint64_t DAT_02c2f960[2] = {~0ULL, 0ULL};

// The symbol and the single-word parts of the game's types the body reads through.
const char* CSymbol64::String() const {
    return "bullet-type";
}

const unsigned long long CBroadcaster::kReliable = kReliableFlag;

namespace NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const char* arg = va_arg(args, const char*);
    va_end(args);
    g_calls.push_back("WriteLog");
    g_lastLevel = static_cast<int>(level);
    g_lastChannel = channel;
    g_lastFormat = format;
    g_lastFormatArg = arg;
}
}  // namespace NWriteLog

// The space. GetST returns the space the test set; the pool answers with the test's flag.
CncaGameSpaceMT* CncaGameSpace::GetST() {
    return g_st;
}

void* CncaGameSpace::GameMT() const {
    return &g_gameMarker;
}

void* CncaGameSpace::AvailablePooledActors(CSymbol64 type) const {
    g_lastAvailableType = type;
    g_availableThis = this;
    g_calls.push_back("AvailablePooledActors");
    return g_hasPool ? &g_poolMarker : nullptr;
}

SActorGUID CncaGameSpace::AllocatePooledActor(CSymbol64 type) {
    g_lastPoolType = type;
    g_allocateThis = this;
    g_calls.push_back("AllocatePooledActor");
    return g_allocGuid;
}

void CncaGameSpace::WorldTeleport(SActor actor, CTransfQ transform, EComponentTeleportReason reason) {
    g_calls.push_back("WorldTeleport");
    g_teleportThis = this;
    g_teleportActor = actor;
    g_teleportTransform = transform;
    g_teleportReason = static_cast<std::uint32_t>(reason);
    ++g_teleportCount;
}

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags) {
    g_calls.push_back("SendComponentEventGlobal");
    g_sendThis = this;
    g_sendEvent = event;
    g_sendActor = actor;
    g_sendComponent = component;
    g_sendFlags = flags;
    ++g_sendCount;
}

CTransfQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle handle) const {
    g_transformIndex = handle.m_index;
    g_calls.push_back("ComputeLocalToWorldTransfQ");
    return g_transform;
}

// CComponentSystem's virtual slots. The body calls only ComponentID and ComponentOwner; the others are defined so the
// vtable of the auto-target object links.
void CComponentSystem::v0() {}
void CComponentSystem::v1() {}
void CComponentSystem::v2() {}
void CComponentSystem::v3() {}
void CComponentSystem::v4() {}
void CComponentSystem::v5() {}
void CComponentSystem::v6() {}
void CComponentSystem::v7() {}
void CComponentSystem::v8() {}
void CComponentSystem::v9() {}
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
void CComponentSystem::v58() {}

// Records the handle each call names: the body passes its own copy of the handle in both calls.
SComponentID CComponentSystem::ComponentID(SCompactPoolHandle handle) const {
    g_calls.push_back("ComponentID");
    g_componentIdArgs.push_back(handle);
    return g_componentId;
}

SActor CComponentSystem::ComponentOwner(SCompactPoolHandle handle) const {
    g_calls.push_back("ComponentOwner");
    g_componentOwnerSlot = handle.m_index;
    g_componentOwnerGeneration = handle.m_generation;
    return g_ownerActor;
}

namespace NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid{kInvalidUserValue};

void CR15NetBulletCS::SetBulletOwner(SCompactPoolHandle bullet, SR15NetUserId owner) {
    g_calls.push_back("SetBulletOwner");
    g_setOwnerThis = this;
    g_setOwnerBullet = bullet.m_index;
    g_setOwnerOwner = owner.value;
}

void CR15NetBulletCS::FireBullet(SCompactPoolHandle bullet, CComponentHandle<CR15NetGunCS> gun, float speed,
                                 const CQuaternion& rotation, const C3Vector& direction, unsigned int arg5,
                                 unsigned int arg6) {
    g_calls.push_back("FireBullet");
    ++g_fireCount;
    g_fireThis = this;
    g_fireBullet = bullet.m_index;
    g_fireGun = gun.m_handle.m_index;
    g_bulletGunSeen = gun.m_handle;
    g_fireSpeed = speed;
    g_fireRotation = rotation;
    g_fireDirection = direction;
    g_fireArg5 = arg5;
    g_fireArg6 = arg6;
}

SPeer CR15NetGame::Server() const {
    g_calls.push_back("Server");
    return SPeer{kServerPeer};
}

template <class T>
void CR15NetGame::Broadcast(const T& message, const void* payload, unsigned long long payloadSize, SPeer peer,
                            unsigned long long flags) {
    g_calls.push_back("Broadcast");
    g_broadcastFrom = this;
    ++g_broadcastCount;
    g_broadcast = message;
    g_broadcastPayload = payload;
    g_broadcastSize = payloadSize;
    g_broadcastPeer = peer.value;
    g_broadcastFlags = flags;
}

CR15NetGame* CR15Game::NetGameMT() const {
    g_calls.push_back("NetGameMT");
    g_netGameFrom = this;
    return g_netGame;
}

}  // namespace NRadGame

// The handles. FindInternal records the space, the actor, the symbol and the handle type it was given, then sets the handle
// the body reads through Handle(). RefreshCache records the refresh. The actor constructor records its three arguments.
template <typename T>
void CComponentHandle<T>::FindInternal(CncaGameSpaceMT* gameSpace, SActor actor, CSymbol64 type) {
    const bool bullet = std::is_same_v<T, NRadGame::CR15NetBulletCS>;
    g_finds.push_back(FindCall{bullet, gameSpace, actor, type});
    if constexpr (bullet) {
        g_calls.push_back("bullet.FindInternal");
        m_handle = g_bulletHandle;
    } else {
        g_calls.push_back("actor.FindInternal");
        m_handle = g_actorHandle;
    }
}

template <typename T>
void CComponentHandle<T>::RefreshCache() const {
    if constexpr (std::is_same_v<T, NRadGame::CR15NetBulletCS>) {
        g_calls.push_back("bullet.RefreshCache");
    } else {
        g_calls.push_back("actor.RefreshCache");
    }
}

template <typename T>
CComponentHandle<T>::CComponentHandle(CncaGameSpaceMT* gameSpace, const SActorGUID& guid, CSymbol64 type) {
    g_calls.push_back("actor.ctor");
    ++g_actorCtorCount;
    g_actorCtor = CtorCall{gameSpace, guid, type};
}

// The body's Sort is declared, and the sorted table is the only one the cases build; Find calls it only for an unsorted
// table, so this definition exists for the link and is not reached.
template <unsigned long long N, typename It, typename Cmp, typename Step>
void Sort(It, unsigned long long, const Cmp&, const Step&) {}

}  // namespace NRadEngine

namespace {

// The cases. Each runs the body once and asserts what it did, in order and with the arguments it passed.

class FireBulletLocalTest : public ::testing::Test {
protected:
    void SetUp() override { ResetFakes(); }
};

TEST_F(FireBulletLocalTest, NoPooledActorLogsAndReturnsBeforeAnySpawn) {
    g_hasPool = false;

    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_calls, (std::vector<std::string>{"AvailablePooledActors", "WriteLog"}));
    EXPECT_EQ(g_lastLevel, kNoPoolLogLevel);
    EXPECT_EQ(g_lastChannel, kLogChannelNone);
    EXPECT_TRUE(g_lastFormat == DAT_032ca58a);
    EXPECT_EQ(g_lastFormatArg, "bullet-type");
    EXPECT_EQ(g_lastAvailableType.m_value, kBulletTypeValue);
    EXPECT_EQ(g_availableThis, static_cast<const void*>(&g_stSpace));
    EXPECT_EQ(g_teleportCount, 0);
    EXPECT_EQ(g_fireCount, 0);
    EXPECT_EQ(g_broadcastCount, 0);
    EXPECT_TRUE(g_finds.empty());
    EXPECT_EQ(g_actorCtorCount, 0);
}

TEST_F(FireBulletLocalTest, LocalShotCallsEachStepOnceInTheBodysOrder) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_calls, kLocalSequence);
    EXPECT_EQ(g_lastAvailableType.m_value, kBulletTypeValue);
    EXPECT_EQ(g_lastPoolType.m_value, kBulletTypeValue);
    // The pool calls are made on the ST view, not on the game space.
    EXPECT_EQ(g_availableThis, static_cast<const void*>(&g_stSpace));
    EXPECT_EQ(g_allocateThis, static_cast<const void*>(&g_stSpace));
    EXPECT_EQ(g_teleportCount, kOnceShot);
    EXPECT_EQ(g_fireCount, kOnceShot);
    EXPECT_EQ(g_sendCount, kOnceShot);
    EXPECT_EQ(g_broadcastCount, kOnceShot);
}

TEST_F(FireBulletLocalTest, SpawnTeleportsTheBulletToTheTransformTheBodyComputed) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_teleportActor.m_id, g_allocGuid.m_actor.m_id);
    EXPECT_EQ(g_teleportReason, kTeleportReasonZero);
    EXPECT_EQ(g_transformIndex, kTransformSlot);
    EXPECT_EQ(g_teleportTransform.q.x, g_transform.q.x);
    EXPECT_EQ(g_teleportTransform.q.w, g_transform.q.w);
    EXPECT_EQ(g_teleportTransform.p.z, g_transform.p.z);
    EXPECT_EQ(g_teleportTransform.pad, g_transform.pad);
    EXPECT_EQ(g_teleportThis, static_cast<const void*>(&g_stSpace));

    // The actor the body's handle names is built from the allocated GUID and the symbol that means "no symbol".
    ASSERT_EQ(g_actorCtorCount, kOnceShot);
    EXPECT_EQ(g_actorCtor.space, static_cast<const CncaGameSpaceMT*>(&g_stSpace));
    EXPECT_EQ(g_actorCtor.guid.m_space.m_value, kSpaceSymbolValue);
    EXPECT_EQ(g_actorCtor.guid.m_actor.m_id, kGuidActorId);
    EXPECT_EQ(g_actorCtor.guid.m_actor.m_generation, kGuidActorGeneration);
    EXPECT_EQ(g_actorCtor.type.m_value, kNoSymbolValue);
}

TEST_F(FireBulletLocalTest, SpawnCallReceivesTheBulletHandleSpeedRotationDirectionAndZeroFlags) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_fireCount, kOnceShot);
    EXPECT_EQ(g_fireThis, static_cast<const void*>(&g_bullets));
    EXPECT_EQ(g_fireBullet, g_bulletHandle.m_index);
    EXPECT_EQ(g_fireGun, SCompactPoolHandle(kGunSlot, kGunGeneration).m_index);
    EXPECT_EQ(g_bulletGunSeen.m_generation, kGunGeneration);
    EXPECT_EQ(g_fireSpeed, kSpeed);
    EXPECT_EQ(g_fireRotation.x, g_transform.q.x);
    EXPECT_EQ(g_fireRotation.y, g_transform.q.y);
    EXPECT_EQ(g_fireRotation.z, g_transform.q.z);
    EXPECT_EQ(g_fireRotation.w, g_transform.q.w);
    EXPECT_EQ(g_fireDirection.x, kDirX);
    EXPECT_EQ(g_fireDirection.y, kDirY);
    EXPECT_EQ(g_fireDirection.z, kDirZ);
    EXPECT_EQ(g_fireArg5, kFireArgZero);
    EXPECT_EQ(g_fireArg6, kFireArgZero);
}

TEST_F(FireBulletLocalTest, OwnerAndFireEventAreTheRecordsOwnerAndTheComponentsIdentity) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    // The bullet's owner is set on the bullet system the table finds, and the record's owner is what it receives.
    EXPECT_EQ(g_setOwnerThis, static_cast<const void*>(&g_bullets));
    EXPECT_EQ(g_setOwnerBullet, g_bulletHandle.m_index);
    EXPECT_EQ(g_setOwnerOwner, kOwnerUserId);

    // The fire event is keyed by the event symbol and names the component the handle resolves to, with the flag.
    EXPECT_EQ(g_sendEvent.m_value, kFireEventValue);
    EXPECT_EQ(g_sendActor.m_id, g_componentId.m_actor.m_id);
    EXPECT_EQ(g_sendComponent.m_value, g_componentId.m_type.m_value);
    EXPECT_EQ(g_sendFlags, kSendEventFlags);
    // The fire event is sent on the game space (m_gameSpace), not on the ST view.
    EXPECT_EQ(g_sendThis, static_cast<const void*>(&g_space));

    // ComponentID is asked about the handle the body was given, twice; ComponentOwner is asked about the owner's slot.
    ASSERT_EQ(g_componentIdArgs.size(), kComponentIdCallsPerShot);
    for (const SCompactPoolHandle& arg : g_componentIdArgs) {
        ExpectHandle(arg, kHandleSlot, kHandleGeneration);
    }
    EXPECT_EQ(g_componentOwnerSlot, kOwnerSlot);
    EXPECT_EQ(g_componentOwnerGeneration, kOwnerGeneration);

    // The owner handle is found for the actor ComponentOwner returned, in the space the body holds.
    ASSERT_EQ(g_finds.size(), kFindCallsPerShot);
    EXPECT_TRUE(g_finds[0].bullet);
    EXPECT_EQ(g_finds[0].space, static_cast<const CncaGameSpaceMT*>(&g_space));
    EXPECT_EQ(g_finds[0].type.m_value, kNoSymbolValue);
    // The bullet is bound to the GUID the pool allocated: the body's bullet.Set names guid.m_actor.
    EXPECT_EQ(g_finds[0].actor.m_id, g_allocGuid.m_actor.m_id);
    EXPECT_EQ(g_finds[0].actor.m_generation, g_allocGuid.m_actor.m_generation);
    EXPECT_FALSE(g_finds[1].bullet);
    EXPECT_EQ(g_finds[1].space, static_cast<const CncaGameSpaceMT*>(&g_space));
    EXPECT_EQ(g_finds[1].actor.m_id, g_ownerActor.m_id);
    EXPECT_EQ(g_finds[1].actor.m_generation, g_ownerActor.m_generation);
    EXPECT_EQ(g_finds[1].type.m_value, kNoSymbolValue);
}

TEST_F(FireBulletLocalTest, RemoteShotSpawnsAndSendsButBroadcastsNothing) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteOne);

    EXPECT_EQ(g_calls, (std::vector<std::string>(kLocalSequence.begin(), kLocalSequence.begin() + kRemoteSequenceLength)));
    EXPECT_EQ(g_fireCount, kOnceShot);
    EXPECT_EQ(g_sendCount, kOnceShot);
    EXPECT_EQ(g_broadcastCount, 0);
}

TEST_F(FireBulletLocalTest, LocalBroadcastCarriesTheShotToTheServerPeerWithTheReliableFlag) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_broadcastCount, kOnceShot);
    EXPECT_EQ(g_broadcastPeer, kServerPeer);
    EXPECT_EQ(g_broadcastFlags, kReliableFlag);
    EXPECT_EQ(g_broadcastPayload, static_cast<const void*>(nullptr));
    EXPECT_EQ(g_broadcastSize, 0ULL);
    // The game comes from the game space's game (g_space.m_game), and the broadcast is made on the net game it returns.
    EXPECT_EQ(g_netGameFrom, static_cast<const void*>(&g_gameObj));
    EXPECT_EQ(g_broadcastFrom, static_cast<const void*>(&g_netGameObj));
}

TEST_F(FireBulletLocalTest, BroadcastPayloadHoldsTheTargetsFields) {
    g_self.FireBulletLocal(SCompactPoolHandle(kHandleSlot, kHandleGeneration), kDirection, kRemoteZero);

    EXPECT_EQ(g_broadcast.m_target, ~0ULL);
    EXPECT_EQ(g_broadcast.m_shooter, kNetIdOfOwner);
    EXPECT_EQ(g_broadcast.m_owner.value, kOwnerUserId);
    EXPECT_EQ(g_broadcast.m_direction.x, kDirX);
    EXPECT_EQ(g_broadcast.m_direction.y, kDirY);
    EXPECT_EQ(g_broadcast.m_direction.z, kDirZ);
    EXPECT_EQ(g_broadcast.m_speed, kSpeed);
}

// The layout the body reads: each field of the fakes sits at the offset the body's comments and pad arrays give.
TEST_F(FireBulletLocalTest, FieldsSitAtTheOffsetsTheBodyReads) {
    const auto at = [](const void* base, const void* field) {
        return static_cast<const char*>(field) - static_cast<const char*>(base);
    };
    EXPECT_EQ(at(&g_self, &g_self.m_gameSpace), kOffsetSelfGameSpace);
    EXPECT_EQ(at(&g_self, &g_self.m_bulletTypes), kOffsetSelfBulletTypes);
    EXPECT_EQ(at(&g_self, &g_self.m_slots), kOffsetSelfSlots);
    EXPECT_EQ(at(&g_self, &g_self.m_slotOfRecord), kOffsetSelfSlotOfRecord);
    EXPECT_EQ(at(&g_self, &g_self.m_records), kOffsetSelfRecords);
    EXPECT_EQ(at(&g_self, &g_self.m_transformCS), kOffsetSelfTransformCS);
    EXPECT_EQ(at(&g_self, &g_self.m_netActors), kOffsetSelfNetActors);
    EXPECT_EQ(at(&g_space, &g_space.m_game), kOffsetSpaceGame);
    EXPECT_EQ(at(&g_space, &g_space.m_symbol), kOffsetSpaceSymbol);
    EXPECT_EQ(at(&g_space, &g_space.m_systems), kOffsetSpaceSystems);
    EXPECT_EQ(at(&g_types[0], &g_types[0].m_actorType), kOffsetBulletTypeActor);
    EXPECT_EQ(sizeof(NRadGame::SBulletType), kSizeBulletType);
    EXPECT_EQ(sizeof(NRadGame::SAutoTarget), kSizeAutoTarget);
    EXPECT_EQ(at(&g_records[0], &g_records[0].m_bulletType), kOffsetTargetBulletType);
    EXPECT_EQ(at(&g_records[0], &g_records[0].m_owner), kOffsetTargetOwner);
    EXPECT_EQ(at(&g_records[0], &g_records[0].m_speed), kOffsetTargetSpeed);
    EXPECT_EQ(at(&g_records[0], &g_records[0].m_transform), kOffsetTargetTransform);
    EXPECT_EQ(sizeof(CComponentHandle<NRadGame::CR15NetBulletCS>), kSizeComponentHandle);
    EXPECT_EQ(at(&g_netActors, &g_netActors.m_slots), kOffsetNetActorSlots);
    EXPECT_EQ(at(&g_netActors, &g_netActors.m_records), kOffsetNetActorRecords);
}

// The body's two calls dispatch through the vtable slots echovr.exe's call sites use: ComponentID at +0x1d8 (0x140CE2883 and
// 0x140CE289A) and ComponentOwner at +0x1e0 (0x140CE2955). On the Itanium ABI (the MinGW and host GCC and Clang this test builds
// with) a pointer to a virtual member function holds 1 + the byte offset of its slot, so the slot of each declaration is read back.
TEST_F(FireBulletLocalTest, DeclaredSlotsSitAtThePcVtableOffsets) {
    constexpr std::uint64_t kPcComponentIdOffset = 0x1d8;     // echovr.exe 0x140CE2883 and 0x140CE289A
    constexpr std::uint64_t kPcComponentOwnerOffset = 0x1e0;  // echovr.exe 0x140CE2955
    constexpr std::uint64_t kItaniumVirtualMarker = 1;
    const auto component_id = &CComponentSystem::ComponentID;
    const auto component_owner = &CComponentSystem::ComponentOwner;
    std::uint64_t id_word = 0;
    std::uint64_t owner_word = 0;
    std::memcpy(&id_word, &component_id, sizeof id_word);
    std::memcpy(&owner_word, &component_owner, sizeof owner_word);
    EXPECT_EQ(id_word, kPcComponentIdOffset + kItaniumVirtualMarker);
    EXPECT_EQ(owner_word, kPcComponentOwnerOffset + kItaniumVirtualMarker);
}

// The actor types are node 100895215's: SActor is 8 bytes written as one qword (0x140ce26cc) with its generation at +0x4, and
// SActorGUID (AllocatePooledActor's out at RBP-0x10) holds the space at +0x0 (read at 0x140ce2766) and the actor at +0x8 (read
// at 0x140ce264b).
TEST(FireBulletLocalNode, ActorLayoutIsTheNodesSActor) {
    constexpr std::size_t kActorBytes = 0x8;
    constexpr std::size_t kActorGenerationOffset = 0x4;
    constexpr std::size_t kGuidBytes = 0x10;
    constexpr std::size_t kGuidSpaceOffset = 0x0;
    constexpr std::size_t kGuidActorOffset = 0x8;
    EXPECT_EQ(sizeof(SActor), kActorBytes);
    EXPECT_EQ(offsetof(SActor, m_generation), kActorGenerationOffset);
    EXPECT_EQ(sizeof(SActorGUID), kGuidBytes);
    EXPECT_EQ(offsetof(SActorGUID, m_space), kGuidSpaceOffset);
    EXPECT_EQ(offsetof(SActorGUID, m_actor), kGuidActorOffset);
}

}  // namespace
