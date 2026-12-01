// Tests for the PC binding of CR15NetAutoTargetCS::FireBulletLocal (src/runtime/combat/bindings/fire_bullet_local.cpp). The binding
// includes the body (src/combat/drone/fire_bullet_local.cpp, kept byte for byte); the body's own proof is fire_bullet_local_test.cpp.
// This file runs the body through the binding's routes (g_pc) on fake objects laid out at the offsets the body reads, and tests what
// the binding adds: the adapted values (target = ~0 on the message, shooter from NetId), the data labels' PC addresses and values,
// the install gate, the Rule 6 line, the unestablished table, and the inert path with every route null.
#include "runtime/combat/bindings/fire_bullet_local.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace bfire = nevr_combat::binding_fire_bullet_local;
using namespace bfire::NRadEngine;
using bfire::NRadEngine::DAT_02c2f960;
using bfire::NRadEngine::DAT_032ca58a;
using bfire::NRadEngine::DAT_03283f1f;
using bfire::NRadEngine::DAT_032cefed;

namespace {

// Named literals of this file (AGENTS.md "No magic numbers").
constexpr std::int64_t kSpaceSymbolValue = 0x3132333435363738LL;
constexpr std::int64_t kComponentTypeValue = 0x4142434445464748LL;
constexpr std::int64_t kBulletTypeValue = 0x2122232425262728LL;
constexpr std::int64_t kDecoyBulletTypeValue = 0x5152535455565758LL;
constexpr std::int64_t kNoSymbolValue = -1;
constexpr std::uint16_t kBulletTypeIndex = 1;
constexpr std::uint16_t kDecoyBulletTypeIndex = 0;
constexpr std::uint64_t kServerPeer = 0x77ULL;
constexpr std::uint64_t kNetIdOfOwner = 0x5150ULL;
constexpr std::uint32_t kOwnerUserId = 0x00010002U;
constexpr std::uint16_t kHandleSlot = 3;
constexpr std::uint16_t kHandleGeneration = 5;
constexpr std::uint16_t kRecordIndex = 2;
constexpr std::uint16_t kOwnerSlot = 5;
constexpr std::uint16_t kOwnerGeneration = 9;
constexpr std::uint16_t kBulletSlot = 0x21;
constexpr std::uint16_t kBulletGeneration = 3;
constexpr std::uint16_t kNetSlot = 1;
constexpr std::uint16_t kNetSlotGeneration = 1;
constexpr std::uint16_t kNetRecord = 0;
constexpr std::uint16_t kGunSlot = 0x42;
constexpr std::uint16_t kGunGeneration = 6;
constexpr std::uint16_t kTransformSlot = 9;
constexpr std::uint16_t kTransformGeneration = 4;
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
constexpr std::uint32_t kRemoteZero = 0;
constexpr std::uint32_t kRemoteOne = 1;
constexpr int kNoPoolLogLevel = 8;
constexpr std::uint32_t kSendEventFlags = 1;
constexpr std::uint32_t kFireArgZero = 0;
constexpr std::uint32_t kTeleportReasonZero = 0;
constexpr std::size_t kSlotCount = 8;
constexpr std::size_t kRecordCount = 4;
constexpr std::size_t kNetSlotCount = 4;
constexpr std::size_t kNetRecordCount = 2;
constexpr std::size_t kBulletTypeCount = 2;
constexpr std::size_t kUnestablishedExpected = 19;
constexpr std::uint64_t kComputeLocalVa = 0x1403C4470ULL;
constexpr std::uint64_t kFireBulletLocalVa = 0x140CE2550ULL;
// The operands of the PC instructions that read the data labels (PC disassembly, echovr.exe): the tagged address the body's
// masked read starts from, and the plain address of the log string.
constexpr std::uint64_t kOperandDat03283f1f = 0x141C46A07ULL;  // LEA RDX,[0x141C46A07] at 0x140CE25B8, then AND RDX,-0x8
constexpr std::uint64_t kOperandDat032cefed = 0x141CA66B7ULL;  // LEA RDX,[0x141CA66B7] at 0x140CE28A0, then AND RDX,-0x8
constexpr std::uint64_t kOperandDat032ca58a = 0x141CA6B40ULL;  // LEA R8,[0x141CA6B40] at 0x140CE25FB (no mask: the string itself)
constexpr std::uint64_t kFlagTagMask = 7ULL;
// The PC vtable offsets read at the PC call sites (0x140CE2883, 0x140CE289A for ComponentID; 0x140CE2955 for ComponentOwner), and the
// size of the fake PC vtable the shim cases read (large enough for the Quest offset of ComponentOwner, 0x1e8 / 8 = 61).
constexpr std::size_t kReadPcComponentIdOffset = 0x1d8;
constexpr std::size_t kReadPcComponentOwnerOffset = 0x1e0;
constexpr std::size_t kFakeVtableEntries = 64;
constexpr std::size_t kLastPrologueByte = nevr_drone_muzzle::kPrologueSize - 1;
constexpr std::size_t kDataAlignment = 8;
constexpr std::uint8_t kFlipMask = 0xff;
constexpr std::uint8_t kOneBitMask = 0x01;
constexpr std::size_t kAdapterWords = 2;

// The sequence of one local shot, in the body's order.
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

// What the routed callees recorded, in order and as the fakes received them. Each fake writes only its own globals.
std::vector<std::string> g_calls;
int g_hasPool = 1;
std::string g_writeFormat;
std::string g_writeArg;
int g_writeLevel = -1;
unsigned long long g_writeChannel = ~0ULL;
int g_writeCount = 0;
CSymbol64 g_poolType{0};
CSymbol64 g_availableType{0};
const void* g_availableThis = nullptr;
const void* g_allocateThis = nullptr;
SActorGUID g_allocGuid{};
CTransfQ g_transform{};
const CTransformCS* g_transformThis = nullptr;
std::uint32_t g_transformHandle = ~0U;
SActor g_teleportActor{};
CTransfQ g_teleportTransform{};
std::uint32_t g_teleportReason = ~0U;
std::uint32_t g_setOwnerBullet = ~0U;
std::uint32_t g_setOwnerOwner = ~0U;
std::uint32_t g_fireBullet = ~0U;
std::uint32_t g_fireGun = ~0U;
float g_fireSpeed = 0.0f;
std::uint32_t g_fireArg5 = ~0U;
std::uint32_t g_fireArg6 = ~0U;
int g_fireCount = 0;
CSymbol64 g_sendEvent{0};
CSymbol64 g_sendComponent{0};
std::uint32_t g_sendFlags = ~0U;
int g_sendCount = 0;
NRadGame::SR15NetAutoTargetFireBullet g_broadcast{};
int g_broadcastCount = 0;
unsigned long long g_broadcastFlags = ~0ULL;
std::uint64_t g_broadcastPeer = ~0ULL;
int g_actorCtorCount = 0;
CSymbol64 g_actorCtorType{0};

// The handle FindInternal returns for each handle type: the bullet, and the owner's net-actor slot (so NetId resolves).
SCompactPoolHandle g_bulletHandle(kBulletSlot, kBulletGeneration);
SCompactPoolHandle g_actorHandle(kNetSlot, kNetSlotGeneration);

// The fake world. The space the body calls through (g_space) and the view GetST returns (g_st) are two objects.
NRadGame::CR15NetBulletCS g_bullets{};
NRadGame::CR15NetGame g_netGameObj{};
NRadGame::CR15Game g_gameObj{};
CncaGameSpaceMT g_space{};
CncaGameSpaceMT g_stSpace{};
CncaGameSpaceMT* g_st = nullptr;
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
CSimpleKey<CComponentSystem*, CSymbol64> g_stTable[1]{};

const C3Vector kDirection{kDirX, kDirY, kDirZ};
const SCompactPoolHandle kSelfHandle(kHandleSlot, kHandleGeneration);

}  // namespace

// CComponentSystem's virtual slots. The auto-target object is constructed here, so its vtable needs them; the body calls only
// ComponentID and ComponentOwner, which record their calls. They are defined in the binding's NRadEngine, where the body's classes are.
namespace nevr_combat::binding_fire_bullet_local::NRadEngine {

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
void CComponentSystem::v59() {}

SComponentID CComponentSystem::ComponentID(SCompactPoolHandle) const {
    g_calls.push_back("ComponentID");
    SComponentID id{};
    id.m_actor.m_id = kComponentActorId;
    id.m_actor.m_generation = kComponentActorGeneration;
    id.m_type = CSymbol64{kComponentTypeValue};
    return id;
}

SActor CComponentSystem::ComponentOwner(SCompactPoolHandle) const {
    g_calls.push_back("ComponentOwner");
    SActor owner{};
    owner.m_id = kOwnerActorId;
    owner.m_generation = kOwnerActorGeneration;
    return owner;
}

}  // namespace nevr_combat::binding_fire_bullet_local::NRadEngine

namespace {

// ---- the fakes: one per route, each with the signature of its PcCallees member --------------------------------------------------

void FakeComputeLocal(const CTransformCS* self, CTransfQ* out, std::uint32_t handle) {
    g_calls.push_back("ComputeLocalToWorldTransfQ");
    g_transformThis = self;
    g_transformHandle = handle;
    *out = g_transform;
}

const char* FakeSymbolString(const CSymbol64*) {
    return "bullet-type";
}

void FakeWriteLog(std::uint32_t level, unsigned long long channel, const char* format, const char* arg) {
    g_calls.push_back("WriteLog");
    ++g_writeCount;
    g_writeLevel = static_cast<int>(level);
    g_writeChannel = channel;
    g_writeFormat = format;
    g_writeArg = arg;
}

CncaGameSpaceMT* FakeGetST(CncaGameSpace*) {
    return g_st;
}

void* FakeGameMT(const CncaGameSpace*) {
    return nullptr;
}

void* FakeAvailable(const CncaGameSpace* self, CSymbol64 type) {
    g_calls.push_back("AvailablePooledActors");
    g_availableType = type;
    g_availableThis = self;
    static int pool_marker = 0;
    return g_hasPool != 0 ? &pool_marker : nullptr;
}

SActorGUID FakeAllocate(CncaGameSpace* self, CSymbol64 type) {
    g_calls.push_back("AllocatePooledActor");
    g_poolType = type;
    g_allocateThis = self;
    return g_allocGuid;
}

void FakeTeleport(CncaGameSpace*, SActor actor, CTransfQ transform, std::uint32_t reason) {
    g_calls.push_back("WorldTeleport");
    g_teleportActor = actor;
    g_teleportTransform = transform;
    g_teleportReason = reason;
}

void FakeSendEvent(CncaGameSpace*, CSymbol64 event, SActor, CSymbol64 component, unsigned int flags) {
    g_calls.push_back("SendComponentEventGlobal");
    ++g_sendCount;
    g_sendEvent = event;
    g_sendComponent = component;
    g_sendFlags = flags;
}

SCompactPoolHandle FakeFindInternal(bool bullet, CncaGameSpaceMT*, SActor, CSymbol64) {
    g_calls.push_back(bullet ? "bullet.FindInternal" : "actor.FindInternal");
    return bullet ? g_bulletHandle : g_actorHandle;
}

void FakeRefreshCache(bool bullet) {
    g_calls.push_back(bullet ? "bullet.RefreshCache" : "actor.RefreshCache");
}

void FakeActorCtor(const CncaGameSpaceMT*, const SActorGUID&, CSymbol64 type) {
    g_calls.push_back("actor.ctor");
    ++g_actorCtorCount;
    g_actorCtorType = type;
}

void FakeSetBulletOwner(NRadGame::CR15NetBulletCS*, SCompactPoolHandle bullet, NRadGame::SR15NetUserId owner) {
    g_calls.push_back("SetBulletOwner");
    g_setOwnerBullet = bullet.m_value;
    g_setOwnerOwner = owner.value;
}

void FakeFireBullet(NRadGame::CR15NetBulletCS*, SCompactPoolHandle bullet, SCompactPoolHandle gun, float speed,
                    const CQuaternion&, const C3Vector&, unsigned int arg5, unsigned int arg6) {
    g_calls.push_back("FireBullet");
    ++g_fireCount;
    g_fireBullet = bullet.m_index;
    g_fireGun = gun.m_index;
    g_fireSpeed = speed;
    g_fireArg5 = arg5;
    g_fireArg6 = arg6;
}

SPeer FakeServer(const NRadGame::CR15NetGame*) {
    g_calls.push_back("Server");
    return SPeer{kServerPeer};
}

void FakeBroadcast(NRadGame::CR15NetGame*, const void* message, const void*, unsigned long long, SPeer peer,
                   unsigned long long flags) {
    g_calls.push_back("Broadcast");
    ++g_broadcastCount;
    g_broadcast = *static_cast<const NRadGame::SR15NetAutoTargetFireBullet*>(message);
    g_broadcastPeer = peer.value;
    g_broadcastFlags = flags;
}

NRadGame::CR15NetGame* FakeNetGameMT(const NRadGame::CR15Game*) {
    g_calls.push_back("NetGameMT");
    return &g_netGameObj;
}

// Points every route at its fake, as the cutover does with the image addresses.
void InstallFakeRoutes() {
    bfire::g_pc.compute_local_to_world = &FakeComputeLocal;
    bfire::g_pc.symbol_string = &FakeSymbolString;
    bfire::g_pc.write_log = &FakeWriteLog;
    bfire::g_pc.get_st = &FakeGetST;
    bfire::g_pc.game_mt = &FakeGameMT;
    bfire::g_pc.available_pooled_actors = &FakeAvailable;
    bfire::g_pc.allocate_pooled_actor = &FakeAllocate;
    bfire::g_pc.world_teleport = &FakeTeleport;
    bfire::g_pc.send_component_event_global = &FakeSendEvent;
    bfire::g_pc.find_internal = &FakeFindInternal;
    bfire::g_pc.refresh_cache = &FakeRefreshCache;
    bfire::g_pc.actor_ctor = &FakeActorCtor;
    bfire::g_pc.set_bullet_owner = &FakeSetBulletOwner;
    bfire::g_pc.fire_bullet = &FakeFireBullet;
    bfire::g_pc.server = &FakeServer;
    bfire::g_pc.broadcast = &FakeBroadcast;
    bfire::g_pc.net_game_mt = &FakeNetGameMT;
}

void ResetFakes() {
    bfire::g_pc = bfire::PcCallees{};
    InstallFakeRoutes();
    g_calls.clear();
    g_hasPool = 1;
    g_writeFormat.clear();
    g_writeArg.clear();
    g_writeLevel = -1;
    g_writeChannel = ~0ULL;
    g_writeCount = 0;
    g_poolType = CSymbol64{0};
    g_availableType = CSymbol64{0};
    g_availableThis = nullptr;
    g_allocateThis = nullptr;
    g_allocGuid = SActorGUID{};
    g_allocGuid.m_space = CSymbol64{kSpaceSymbolValue};
    g_allocGuid.m_actor.m_id = kGuidActorId;
    g_allocGuid.m_actor.m_generation = kGuidActorGeneration;
    g_transform = CTransfQ{CQuaternion{kQuatX, kQuatY, kQuatZ, kQuatW}, C3Vector{kPosX, kPosY, kPosZ}, kTransformPad};
    g_transformThis = nullptr;
    g_transformHandle = ~0U;
    g_teleportActor = SActor{};
    g_teleportTransform = CTransfQ{};
    g_teleportReason = ~0U;
    g_setOwnerBullet = ~0U;
    g_setOwnerOwner = ~0U;
    g_fireBullet = ~0U;
    g_fireGun = ~0U;
    g_fireSpeed = 0.0f;
    g_fireArg5 = ~0U;
    g_fireArg6 = ~0U;
    g_fireCount = 0;
    g_sendEvent = CSymbol64{0};
    g_sendComponent = CSymbol64{0};
    g_sendFlags = ~0U;
    g_sendCount = 0;
    g_broadcast = NRadGame::SR15NetAutoTargetFireBullet{};
    g_broadcastCount = 0;
    g_broadcastFlags = ~0ULL;
    g_broadcastPeer = ~0ULL;
    g_actorCtorCount = 0;
    g_actorCtorType = CSymbol64{0};

    g_st = &g_stSpace;
    g_space.m_game = &g_gameObj;
    g_space.m_symbol = CSymbol64{kSpaceSymbolValue};
    g_space.m_systems.m_data = nullptr;
    g_space.m_systems.m_count = 0;
    g_space.m_systems.m_flags = 0;

    g_stSpace.m_game = &g_gameObj;
    g_stSpace.m_symbol = CSymbol64{kSpaceSymbolValue};
    g_stTable[0].m_key = CSymbol64{bfire::kValueDat03283f1f};
    g_stTable[0].m_value = &g_bullets;
    g_stSpace.m_systems.m_data = g_stTable;
    g_stSpace.m_systems.m_count = 1;
    g_stSpace.m_systems.m_flags = 0;

    // The record names kBulletTypeIndex. Index 0 holds a decoy, so a body that ignores the record's bullet type fails the spawn check.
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
}

// One local shot: the body's FireBulletLocal on the fixture's auto-target with the handle the cases use.
void RunShot(std::uint32_t remote) {
    g_self.FireBulletLocal(kSelfHandle, kDirection, remote);
}

// The gate's input: the PC prologue, as the image holds it when the target is the one the facts name.
std::array<std::uint8_t, nevr_drone_muzzle::kPrologueSize> LivePrologue() {
    return nevr_drone_muzzle::kPcTargets.fireBulletLocal.prologue;
}

class FireBulletLocalBindingTest : public ::testing::Test {
protected:
    void SetUp() override { ResetFakes(); }
    void TearDown() override { bfire::g_pc = bfire::PcCallees{}; }
};

}  // namespace

// ---- the adapted values: DAT_02C2F960 (target = -1; shooter from NetId) -----------------------------------------------------

TEST_F(FireBulletLocalBindingTest, AdaptedTargetWordIsMinusOne) {
    EXPECT_EQ(DAT_02c2f960[0], ~0ULL);
    EXPECT_EQ(sizeof(DAT_02c2f960), kAdapterWords * sizeof(std::uint64_t));
}

TEST_F(FireBulletLocalBindingTest, SentMessageTargetIsMinusOne) {
    RunShot(kRemoteZero);
    ASSERT_EQ(g_broadcastCount, 1);
    EXPECT_EQ(g_broadcast.m_target, ~0ULL);
}

TEST_F(FireBulletLocalBindingTest, SentMessageShooterIsTheOwnerNetId) {
    RunShot(kRemoteZero);
    ASSERT_EQ(g_broadcastCount, 1);
    EXPECT_EQ(g_broadcast.m_shooter, kNetIdOfOwner);
    EXPECT_NE(g_broadcast.m_shooter, bfire::kAdaptedShooter);
}

// ---- the body's run through the routes -------------------------------------------------------------------------------------

TEST_F(FireBulletLocalBindingTest, LocalShotRoutesEachCalleeInBodyOrder) {
    RunShot(kRemoteZero);
    EXPECT_EQ(g_calls, kLocalSequence);
}

TEST_F(FireBulletLocalBindingTest, SpawnUsesTheRecordsBulletTypeNotTheDecoy) {
    RunShot(kRemoteZero);
    EXPECT_EQ(g_poolType.m_value, kBulletTypeValue);
    EXPECT_EQ(g_availableType.m_value, kBulletTypeValue);
}

TEST_F(FireBulletLocalBindingTest, RoutedArgumentsReachTheFakes) {
    RunShot(kRemoteZero);
    EXPECT_EQ(g_actorCtorCount, 1);
    EXPECT_EQ(g_actorCtorType.m_value, kNoSymbolValue);
    EXPECT_EQ(g_teleportActor.m_id, kGuidActorId);
    EXPECT_EQ(g_teleportActor.m_generation, kGuidActorGeneration);
    EXPECT_EQ(g_teleportReason, kTeleportReasonZero);
    EXPECT_EQ(g_setOwnerBullet, SCompactPoolHandle(kBulletSlot, kBulletGeneration).m_value);
    EXPECT_EQ(g_setOwnerOwner, kOwnerUserId);
    EXPECT_EQ(g_fireBullet, kBulletSlot);
    EXPECT_EQ(g_fireGun, kGunSlot);
    EXPECT_EQ(g_fireSpeed, kSpeed);
    EXPECT_EQ(g_fireArg5, kFireArgZero);
    EXPECT_EQ(g_fireArg6, kFireArgZero);
    EXPECT_EQ(static_cast<std::uint64_t>(g_sendEvent.m_value), bfire::kValueDat032cefed);
    EXPECT_EQ(g_sendComponent.m_value, kComponentTypeValue);
    EXPECT_EQ(g_sendFlags, kSendEventFlags);
    EXPECT_EQ(g_broadcastPeer, kServerPeer);
}

TEST_F(FireBulletLocalBindingTest, TransformIsComputedForTheRecordsTransformHandle) {
    RunShot(kRemoteZero);
    EXPECT_EQ(g_transformThis, &g_transformCS);
    EXPECT_EQ(g_transformHandle, SCompactPoolHandle(kTransformSlot, kTransformGeneration).m_value);
}

TEST_F(FireBulletLocalBindingTest, RemoteShotSpawnsButSendsNothing) {
    RunShot(kRemoteOne);
    EXPECT_EQ(g_fireCount, 1);
    EXPECT_EQ(g_broadcastCount, 0);
    for (const auto& call : g_calls) {
        EXPECT_NE(call, "Broadcast");
    }
}

TEST_F(FireBulletLocalBindingTest, NoPooledActorLogsTheFormatAndSpawnsNothing) {
    g_hasPool = 0;
    RunShot(kRemoteZero);
    ASSERT_EQ(g_writeCount, 1);
    EXPECT_EQ(g_writeLevel, kNoPoolLogLevel);
    EXPECT_EQ(g_writeChannel, 0ULL);
    EXPECT_STREQ(g_writeFormat.c_str(), DAT_032ca58a);
    EXPECT_EQ(g_writeArg, "bullet-type");
    EXPECT_EQ(g_broadcastCount, 0);
    EXPECT_EQ(g_fireCount, 0);
}

// ---- the data labels: PC addresses and values ------------------------------------------------------------------------------

TEST_F(FireBulletLocalBindingTest, DataLabelsResolveToTheirPcAddresses) {
    // Each binding constant is checked against the operand of the instruction that reads the label: the body masks the tagged
    // operand with `& ~7` to reach the symbol (0x140CE25B8 and 0x140CE28A0); the string's operand is its address (0x140CE25FB).
    EXPECT_EQ(kOperandDat03283f1f & ~kFlagTagMask, bfire::kPcDat03283f1f);
    EXPECT_EQ(kOperandDat032cefed & ~kFlagTagMask, bfire::kPcDat032cefed);
    EXPECT_EQ(kOperandDat032ca58a, bfire::kPcDat032ca58a);
}

TEST_F(FireBulletLocalBindingTest, DataLabelsHoldThePcValues) {
    EXPECT_EQ(static_cast<std::uint64_t>(g_bulletSystemType.m_value), bfire::kValueDat03283f1f);
    EXPECT_EQ(static_cast<std::uint64_t>(g_fireBulletEvent.m_value), bfire::kValueDat032cefed);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(DAT_03283f1f) % kDataAlignment, 0u);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(DAT_032cefed) % kDataAlignment, 0u);
}

TEST_F(FireBulletLocalBindingTest, DataStringIsThePcText) {
    EXPECT_STREQ(DAT_032ca58a, "No available bullets of type '%s'; add more to their pool");
}

// ---- the bound address and the facts ---------------------------------------------------------------------------------------

TEST_F(FireBulletLocalBindingTest, TransformRouteIsTheFactsCallTarget) {
    EXPECT_EQ(nevr_drone_muzzle::kPcTargets.transformCall.target, kComputeLocalVa);
}

TEST_F(FireBulletLocalBindingTest, BodyAddressIsTheFactsAddress) {
    EXPECT_EQ(nevr_drone_muzzle::kPcTargets.fireBulletLocal.va, kFireBulletLocalVa);
}

// ---- the install gate and the Rule 6 line ----------------------------------------------------------------------------------

TEST_F(FireBulletLocalBindingTest, GateInstallsWhenPrologueMatchesAndNoCalleeIsOpen) {
    // Only the two established slots are passed: the body's calls are an open entry of the default table (see the next case).
    const auto live = LivePrologue();
    const bfire::PcSlot established[] = {bfire::kPcSlots[0], bfire::kPcSlots[1]};
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 0, established, std::size(established));
    EXPECT_EQ(check.result, bfire::InstallResult::kInstall);
    EXPECT_EQ(check.first_difference, nevr_drone_muzzle::kPrologueSize);
}

TEST_F(FireBulletLocalBindingTest, GateRefusesWhileTheBodyCallsAreNotReached) {
    // The default table carries the body's two calls as an open entry: the PC slots are read, but the calls do not reach them yet.
    const auto live = LivePrologue();
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 0);
    EXPECT_EQ(check.result, bfire::InstallResult::kUnestablished);
}

TEST_F(FireBulletLocalBindingTest, GateRefusesAPrologueMismatchAtItsByte) {
    auto live = LivePrologue();
    live[kLastPrologueByte] = static_cast<std::uint8_t>(live[kLastPrologueByte] ^ kFlipMask);
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 0);
    EXPECT_EQ(check.result, bfire::InstallResult::kPrologueMismatch);
    EXPECT_EQ(check.first_difference, kLastPrologueByte);
}

TEST_F(FireBulletLocalBindingTest, GateRefusesWhileACalleeIsOpen) {
    const auto live = LivePrologue();
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 1);
    EXPECT_EQ(check.result, bfire::InstallResult::kUnestablished);
}

// The open-callee count alone refuses, even when every slot is established: the slot loop is not what refuses here.
TEST_F(FireBulletLocalBindingTest, GateRefusesAnOpenCalleeWhenEverySlotIsEstablished) {
    const auto live = LivePrologue();
    const bfire::PcSlot established[] = {
        {"CComponentSystem::ComponentID", bfire::kQuestSlotComponentId, bfire::kPcSlotComponentId, bfire::SlotGrade::kEstablished, "test"},
    };
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 1, established, std::size(established));
    EXPECT_EQ(check.result, bfire::InstallResult::kUnestablished);
}

// ---- the vtable slots of ComponentID and ComponentOwner (KNOWN-WRONG #2861 for the body's calls) ------------------------------------

TEST_F(FireBulletLocalBindingTest, PcComponentIdSlotIsTheReadValue) {
    EXPECT_EQ(bfire::kPcSlotComponentId, kReadPcComponentIdOffset);
}

TEST_F(FireBulletLocalBindingTest, PcComponentIdSlotIsNotTheQuestSlot) {
    // Fails if the PC slot is set to the Quest offset the body declares.
    EXPECT_NE(bfire::kPcSlotComponentId, bfire::kQuestSlotComponentId);
}

TEST_F(FireBulletLocalBindingTest, PcComponentOwnerSlotIsTheReadValue) {
    EXPECT_EQ(bfire::kPcSlotComponentOwner, kReadPcComponentOwnerOffset);
}

TEST_F(FireBulletLocalBindingTest, PcComponentOwnerSlotIsNotTheQuestSlot) {
    // Fails if the PC slot is set to the Quest offset the body declares.
    EXPECT_NE(bfire::kPcSlotComponentOwner, bfire::kQuestSlotComponentOwner);
}

TEST_F(FireBulletLocalBindingTest, PcShimReadsThePcSlotNotTheQuestSlot) {
    std::array<int, kFakeVtableEntries> markers{};
    std::array<const void*, kFakeVtableEntries> pc_vtable{};
    for (std::size_t i = 0; i < pc_vtable.size(); ++i) {
        pc_vtable[i] = &markers[i];
    }
    EXPECT_EQ(bfire::PcVtableSlot(pc_vtable.data(), bfire::kPcSlotComponentId), &markers[kReadPcComponentIdOffset / sizeof(void*)]);
    EXPECT_EQ(bfire::PcVtableSlot(pc_vtable.data(), bfire::kPcSlotComponentOwner),
              &markers[kReadPcComponentOwnerOffset / sizeof(void*)]);
    EXPECT_NE(bfire::PcVtableSlot(pc_vtable.data(), bfire::kPcSlotComponentId),
              bfire::PcVtableSlot(pc_vtable.data(), bfire::kQuestSlotComponentId));
}

// The open entry for the two calls names the shim and the two PC slot values the shim will read, and the table holds the same values.
TEST_F(FireBulletLocalBindingTest, GateEntryNamesTheShimSlotValues) {
    const bfire::PcSlot& calls = bfire::kPcSlots[2];
    const std::string reason = calls.reason;
    EXPECT_NE(reason.find("PcVtableSlot(const void* const* pc_vtable, std::size_t pc_offset)"), std::string::npos);
    EXPECT_NE(reason.find("0x1d8 for ComponentID (kPcSlotComponentId)"), std::string::npos);
    EXPECT_NE(reason.find("0x1e0 for ComponentOwner (kPcSlotComponentOwner)"), std::string::npos);
    EXPECT_EQ(calls.pc_offset, bfire::kPcSlotComponentId);
    EXPECT_EQ(bfire::kPcSlots[1].pc_offset, bfire::kPcSlotComponentOwner);
    std::array<int, kFakeVtableEntries> markers{};
    std::array<const void*, kFakeVtableEntries> pc_vtable{};
    for (std::size_t i = 0; i < pc_vtable.size(); ++i) {
        pc_vtable[i] = &markers[i];
    }
    EXPECT_EQ(bfire::PcVtableSlot(pc_vtable.data(), calls.pc_offset), &markers[kReadPcComponentIdOffset / sizeof(void*)]);
    EXPECT_EQ(bfire::PcVtableSlot(pc_vtable.data(), bfire::kPcSlots[1].pc_offset), &markers[kReadPcComponentOwnerOffset / sizeof(void*)]);
}

TEST_F(FireBulletLocalBindingTest, GateRefusesAnOpenSlot) {
    const auto live = LivePrologue();
    const bfire::PcSlot open[] = {bfire::kPcSlots[0],
                                  {bfire::kPcSlots[1].name, bfire::kPcSlots[1].quest_offset, bfire::kPcSlots[1].pc_offset,
                                   bfire::SlotGrade::kOpen, bfire::kPcSlots[1].reason}};
    const bfire::InstallCheck check = bfire::CheckInstall(live.data(), 0, open, std::size(open));
    EXPECT_EQ(check.result, bfire::InstallResult::kUnestablished);
}

TEST_F(FireBulletLocalBindingTest, Rule6LineNamesTheHookAddressAndBothByteRuns) {
    auto live = LivePrologue();
    live[0] = static_cast<std::uint8_t>(live[0] ^ kOneBitMask);
    const std::string line = bfire::Rule6MismatchLine(live.data(), 0);
    EXPECT_NE(line.find("[NEVR.PATCH] hook failed name=FireBulletLocal"), std::string::npos) << line;
    EXPECT_NE(line.find("va=0x140CE2550"), std::string::npos) << line;
    EXPECT_NE(line.find("expected=44894c2420"), std::string::npos) << line;
    EXPECT_NE(line.find("actual=45894c2420"), std::string::npos) << line;
    EXPECT_NE(line.find("first_difference=0"), std::string::npos) << line;
}

TEST_F(FireBulletLocalBindingTest, UnestablishedTableListsEveryRoutedCallee) {
    EXPECT_EQ(bfire::kUnestablishedCount, kUnestablishedExpected);
    for (const auto& callee : bfire::kUnestablished) {
        EXPECT_NE(callee.name, nullptr);
        EXPECT_NE(callee.reason, nullptr);
    }
}

// ---- inert: every route null ---------------------------------------------------------------------------------------------------

// With the guard gone, GetST calls a null pointer and the process dies; a death test turns that into a named failure.
TEST_F(FireBulletLocalBindingTest, NullGetStReturnsNullWithoutACall) {
    EXPECT_EXIT(
        {
            bfire::g_pc = bfire::PcCallees{};
            CncaGameSpace space{};
            std::_Exit(space.GetST() == nullptr ? 0 : EXIT_FAILURE);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST_F(FireBulletLocalBindingTest, NullRoutesDoNothingAndReturnZero) {
    bfire::g_pc = bfire::PcCallees{};
    CncaGameSpace space{};
    EXPECT_EQ(space.GameMT(), nullptr);
    EXPECT_EQ(space.AvailablePooledActors(CSymbol64{kNoSymbolValue}), nullptr);
    CTransformCS transform{};
    const CTransfQ moved = transform.ComputeLocalToWorldTransfQ(SCompactPoolHandle{});
    EXPECT_EQ(moved.p.x, 0.0f);
    NRadGame::CR15NetGame net{};
    EXPECT_EQ(net.Server().value, 0u);
    EXPECT_TRUE(g_calls.empty());
}
