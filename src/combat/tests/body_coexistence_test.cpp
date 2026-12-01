// body_coexistence_test: two proven reconstruction bodies compiled into ONE translation unit, the way the PC binding of
// ADR 0050 section 10 compiles them into nevr_runtime. Each body is included whole inside a namespace named for that body,
// so the names the two bodies share (NRadEngine::SCompactPoolHandle, NRadEngine::NRadGame::...) are two names, one per body,
// and never a redefinition. The two SCompactPoolHandle types differ in layout (the GetWeaponSlot body's is one u64, the heal
// bubble body's is a u16 index and a u16 generation), which is the collision the namespaces solve.
//
// The heal bubble body calls out-of-line members it does not define (CR15NetGame::Server, CR15Game::NetGameMT, the
// Broadcast template, CncaGameSpace::GlobalClock, CR15NetHealBubbleCS::UpdateActiveHealBubble and DeactivateHealBubbleLocally,
// and CBroadcaster::kReliable). They are defined below, inside that body's namespace. They record into one recorder at file
// scope; each records its call order, its `this` and its arguments in separate fields.
//
// Not exercised: the GetWeaponSlot body's record index past the table (a fake table holds every index the cases read), and the
// heal bubble's dead-bubble and timer paths (the case below takes the parameter-update path only; see heal_bubble_update_test).
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Shared standard headers first: the bodies include the same ones, and a body included inside a namespace must find them
// already included, so no standard declaration lands inside a body's namespace.
#include <cstdarg>
#include <new>

namespace coexistence_fakes {

constexpr std::uint64_t kReliableFlag = 0x2ULL;
constexpr std::uint64_t kServerPeerValue = 0x77ULL;
constexpr std::uint64_t kSpaceId = 0x5A5A0001ULL;
constexpr std::uint64_t kNoNetActor = 0xffffffffffffffffULL;

enum class Call {
    kNetGameMT,
    kServer,
    kBroadcast,
    kGlobalClock,
    kUpdateActive,
    kDeactivate,
};

struct Recorder {
    std::vector<Call> calls;
    const void* netGameMtSelf = nullptr;
    void* netGameReturned = nullptr;
    const void* serverSelf = nullptr;
    std::uint64_t serverPeerValue = 0;
    std::size_t broadcastCount = 0;
    std::uint64_t broadcastGamespace = 0;
    std::uint64_t broadcastOwner = 0;
    std::uint64_t broadcastNetActor = 0;
    std::uint64_t broadcastPeer = 0;
    std::uint64_t broadcastFlags = 0;
    unsigned long long broadcastSize = 0;
};

Recorder g_rec;

}  // namespace coexistence_fakes

// The GetWeaponSlot body, in its own namespace. It quotes "pipeline_prelude.h", which its own directory does not hold; the
// test's include path does, and the prelude's typedefs land in this namespace.
namespace binding_get_weapon_slot {
#include "combat/medigun/cr15_net_player_equipment_cs_get_weapon_slot.cpp"
}  // namespace binding_get_weapon_slot

// The heal bubble body, in its own namespace, and the out-of-line members it calls, defined in the same namespace.
namespace nevr_combat::binding_heal_bubble_update {
#include "combat/medigun/cr15_net_heal_bubble_cs_update.cpp"

namespace NRadEngine {

const std::uint64_t CBroadcaster::kReliable = coexistence_fakes::kReliableFlag;

SComponentSystemView::~SComponentSystemView() = default;

CClock* CncaGameSpace::GlobalClock() const
{
    coexistence_fakes::g_rec.calls.push_back(coexistence_fakes::Call::kGlobalClock);
    return nullptr;
}

namespace NRadGame {

CR15NetGame* CR15Game::NetGameMT() const
{
    coexistence_fakes::g_rec.calls.push_back(coexistence_fakes::Call::kNetGameMT);
    coexistence_fakes::g_rec.netGameMtSelf = this;
    return static_cast<CR15NetGame*>(coexistence_fakes::g_rec.netGameReturned);
}

SPeer CR15NetGame::Server() const
{
    coexistence_fakes::g_rec.calls.push_back(coexistence_fakes::Call::kServer);
    coexistence_fakes::g_rec.serverSelf = this;
    return SPeer{coexistence_fakes::g_rec.serverPeerValue};
}

template <class T>
void CR15NetGame::Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags)
{
    (void)data;
    coexistence_fakes::Recorder& rec = coexistence_fakes::g_rec;
    rec.calls.push_back(coexistence_fakes::Call::kBroadcast);
    ++rec.broadcastCount;
    rec.broadcastGamespace = msg.gamespace;
    rec.broadcastOwner = msg.owner;
    rec.broadcastNetActor = msg.netactor;
    rec.broadcastPeer = peer.value;
    rec.broadcastFlags = flags;
    rec.broadcastSize = size;
}

void CR15NetHealBubbleCS::UpdateActiveHealBubble(SCompactPoolHandle, float)
{
    coexistence_fakes::g_rec.calls.push_back(coexistence_fakes::Call::kUpdateActive);
}

void CR15NetHealBubbleCS::DeactivateHealBubbleLocally(SCompactPoolHandle, unsigned int)
{
    coexistence_fakes::g_rec.calls.push_back(coexistence_fakes::Call::kDeactivate);
}

}  // namespace NRadGame
}  // namespace NRadEngine
}  // namespace nevr_combat::binding_heal_bubble_update

namespace {

namespace fakes = coexistence_fakes;
namespace getw = binding_get_weapon_slot::NRadEngine;
namespace heal = nevr_combat::binding_heal_bubble_update::NRadEngine::NRadGame;
using HealSpace = nevr_combat::binding_heal_bubble_update::NRadEngine::CncaGameSpace;
using HealHandle = nevr_combat::binding_heal_bubble_update::NRadEngine::SCompactPoolHandle;
using WeaponHandle = binding_get_weapon_slot::NRadEngine::SCompactPoolHandle;

// The GetWeaponSlot body's handle is one u64; the heal bubble body's is a u16 index and a u16 generation.
constexpr std::size_t kWeaponHandleBytes = 8;
constexpr std::size_t kHealHandleBytes = 4;

// The equipment component as the GetWeaponSlot body reads it: the u16 index table at +0xc8 (4 bytes a handle), the record
// array at +0xf8 (0x58 bytes a record), the record's slot a u64 at +0x18.
constexpr std::size_t kObjectBytes = 0x100;
constexpr std::size_t kTableOffset = 0xc8;
constexpr std::size_t kRecordsOffset = 0xf8;
constexpr std::size_t kTableBytes = 0x40;
constexpr std::size_t kRecordStride = 0x58;
constexpr std::size_t kRecordCount = 8;
constexpr std::size_t kRecordsBytes = kRecordStride * kRecordCount;
constexpr std::size_t kIndexEntryBytes = 4;
constexpr std::size_t kSlotOffset = 0x18;
constexpr std::size_t kNeighbourOffset = 0x10;
constexpr std::uint64_t kPinnedSlot = 0x0123456789abcdefULL;
constexpr std::uint64_t kDecoySlot = 0xc0dec0dec0dec0deULL;
constexpr std::uint64_t kNeighbourValue = 0xfeedfacefeedfaceULL;
constexpr std::uint64_t kPinnedHandle = 2;
constexpr std::uint16_t kPinnedRecord = 3;

// The heal bubble's owner: the owner record's first u64 is the owner's id, read at a stride of 0x48.
constexpr std::size_t kOwnerStride = 0x48;
constexpr std::size_t kOwnerIdOffset = 0;
constexpr std::uint64_t kOwnerValue = 0x1234ULL;
constexpr std::uint16_t kInvalidIndex = 0xffff;
constexpr std::uint16_t kOneRecord = 1;
constexpr std::uint8_t kDirtyOn = 1;
constexpr std::size_t kOneBroadcast = 1;
constexpr std::size_t kHealCallCount = 3;

class EquipmentBuffer {
public:
    EquipmentBuffer() : table_(kTableBytes, 0), records_(kRecordsBytes, 0) {
        // Every record holds a decoy slot and a neighbour value, so a read at the wrong record or offset fails by name.
        for (std::size_t r = 0; r < kRecordCount; ++r) {
            SetRecordSlot(r, kDecoySlot);
            std::memcpy(records_.data() + r * kRecordStride + kNeighbourOffset, &kNeighbourValue, sizeof(kNeighbourValue));
        }
        std::uint8_t* table = table_.data();
        std::uint8_t* records = records_.data();
        std::memcpy(object_.data() + kTableOffset, &table, sizeof(table));
        std::memcpy(object_.data() + kRecordsOffset, &records, sizeof(records));
    }

    void SetHandleIndex(std::uint64_t handle, std::uint16_t index) {
        std::memcpy(table_.data() + handle * kIndexEntryBytes, &index, sizeof(index));
    }

    void SetRecordSlot(std::size_t record, std::uint64_t slot) {
        std::memcpy(records_.data() + record * kRecordStride + kSlotOffset, &slot, sizeof(slot));
    }

    std::uint64_t GetWeaponSlot(std::uint64_t handle) const {
        const auto* cs = reinterpret_cast<const getw::NRadGame::CR15NetPlayerEquipmentCS*>(object_.data());
        return cs->GetWeaponSlot(WeaponHandle{handle});
    }

private:
    alignas(alignof(std::uint64_t)) std::array<std::uint8_t, kObjectBytes> object_{};
    std::vector<std::uint8_t> table_;
    std::vector<std::uint8_t> records_;
};

// One heal bubble component system with one record that has a dirty parameter block and no status: Update sends the
// parameter update once and nothing else. The net actor's handle is invalid, so the body does not follow it.
class HealRig {
public:
    HealRig() {
        std::memcpy(owner_.data() + kOwnerIdOffset, &kOwnerValue, sizeof(kOwnerValue));
        ownerPtr_ = owner_.data();
        space_.game = &game_;
        space_.id = fakes::kSpaceId;
        record_.paramsdirty = kDirtyOn;
        record_.hnetactor.handle.index = kInvalidIndex;
        self_.m_gamespace = &space_;
        self_.m_owners = &ownerPtr_;
        self_.m_count = kOneRecord;
        self_.m_data = &record_;
        fakes::g_rec.netGameReturned = &netgame_;
        fakes::g_rec.serverPeerValue = fakes::kServerPeerValue;
    }
    HealRig(const HealRig&) = delete;
    HealRig& operator=(const HealRig&) = delete;

    void Update() { self_.Update(); }
    const heal::SR15NetHealBubbleCI& Record() const { return record_; }
    const void* GameAddress() const { return &game_; }
    const void* NetGameAddress() const { return &netgame_; }

private:
    heal::CR15Game game_{};
    heal::CR15NetGame netgame_{};
    HealSpace space_{};
    std::array<std::uint8_t, kOwnerStride> owner_{};
    std::uint8_t* ownerPtr_ = nullptr;
    heal::SR15NetHealBubbleCI record_{};
    heal::CR15NetHealBubbleCS self_{};
};

void ResetRecorder() {
    fakes::g_rec = fakes::Recorder{};
}

}  // namespace

// The two handle types are different types with different sizes: the one collision the namespaces exist to solve.
TEST(BodyCoexistence, TwoSCompactPoolHandleTypesHaveDifferentSizes) {
    EXPECT_EQ(sizeof(WeaponHandle), kWeaponHandleBytes);
    EXPECT_EQ(sizeof(HealHandle), kHealHandleBytes);
    EXPECT_NE(sizeof(WeaponHandle), sizeof(HealHandle));
}

// The GetWeaponSlot body returns the slot of the record the handle's index table entry names, read on a fake equipment buffer.
TEST(BodyCoexistence, GetWeaponSlotReturnsThePinnedRecordSlot) {
    EquipmentBuffer equipment;
    equipment.SetHandleIndex(kPinnedHandle, kPinnedRecord);
    equipment.SetRecordSlot(kPinnedRecord, kPinnedSlot);
    EXPECT_EQ(equipment.GetWeaponSlot(kPinnedHandle), kPinnedSlot);
}

// The heal bubble body sends one parameter update through its namespace's externs: the owner id, the server peer, the
// reliable flag and the game space id reach the broadcast, and the dirty flag is cleared.
TEST(BodyCoexistence, HealBubbleUpdateSendsOneParamUpdateThroughItsOwnExterns) {
    ResetRecorder();
    HealRig rig;
    rig.Update();

    const fakes::Recorder& rec = fakes::g_rec;
    EXPECT_EQ(rec.calls, (std::vector<fakes::Call>{fakes::Call::kNetGameMT, fakes::Call::kServer, fakes::Call::kBroadcast}));
    EXPECT_EQ(rec.netGameMtSelf, rig.GameAddress());
    EXPECT_EQ(rec.serverSelf, rig.NetGameAddress());
    EXPECT_EQ(rec.broadcastCount, kOneBroadcast);
    EXPECT_EQ(rec.broadcastGamespace, fakes::kSpaceId);
    EXPECT_EQ(rec.broadcastOwner, kOwnerValue);
    EXPECT_EQ(rec.broadcastNetActor, fakes::kNoNetActor);
    EXPECT_EQ(rec.broadcastPeer, fakes::kServerPeerValue);
    EXPECT_EQ(rec.broadcastFlags, fakes::kReliableFlag);
    EXPECT_EQ(rec.broadcastSize, 0ULL);
    EXPECT_EQ(rig.Record().paramsdirty, 0);
}

// Both bodies, in one binary, in one test: the GetWeaponSlot getter answers while the heal bubble update runs.
TEST(BodyCoexistence, BothBodiesRunInOneBinary) {
    ResetRecorder();
    EquipmentBuffer equipment;
    equipment.SetHandleIndex(kPinnedHandle, kPinnedRecord);
    equipment.SetRecordSlot(kPinnedRecord, kPinnedSlot);
    HealRig rig;
    rig.Update();
    EXPECT_EQ(equipment.GetWeaponSlot(kPinnedHandle), kPinnedSlot);
    EXPECT_EQ(fakes::g_rec.broadcastCount, kOneBroadcast);
    EXPECT_EQ(fakes::g_rec.broadcastGamespace, fakes::kSpaceId);
    EXPECT_EQ(fakes::g_rec.calls.size(), kHealCallCount);
}
