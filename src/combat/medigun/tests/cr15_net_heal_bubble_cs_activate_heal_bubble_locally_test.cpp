// cr15_net_heal_bubble_cs_activate_heal_bubble_locally_test: the proven body of
// NRadEngine::NRadGame::CR15NetHealBubbleCS::ActivateHealBubbleLocally (src/combat/medigun/cr15_net_heal_bubble_cs_activate_heal_bubble_locally.cpp)
// run on fake objects laid out at the offsets the body reads.
//
// The body is included, not linked. Its members the body calls but does not define (CLocalComponentHandle<T>::Find,
// CncaGameSpace::SendComponentEventGlobal, CTransformCS::ComputeLocalToWorldTransfQ) and the virtual slots of the component
// system are defined below. Each fake records its arguments, the object it was called on (`this`) and its place in the call
// order, each in its own variable, so each case asserts each one separately.
//
// The record and the handle map are raw byte buffers. Every byte the body may write is checked at its literal offset, and
// every other byte of the buffer is checked to be the sentinel, so a write that lands one byte off fails a named case.
//
// Offsets, each with its source in the PC twin fcn.140ca5930 (echovr.exe VA 0x140ca5930, 444 bytes), read in a disassembler
// (review 1 of this import, claim 4; the Quest libr15.so bytes of these offsets are the body's own and were not read):
//   [RCX+0xc8]           the system's m_handleMap; [RCX+0x80] its m_gameSpace; [RCX+0xf8] its m_components.
//   MOVZX EDX,[RAX+RDX*4] a handle map slot is 4 bytes, its record index a uint16 at +0 (the slot's pad is a uint16 at +2).
//   IMUL ...,0x6c0       the record size.
//   [R13+0x50]           currenttimer, written as R15D = 0 (a float +0.0).
//   [R13+0x54]           status, written as 1 (eActive).
//   +0x668 (8 bytes), +0x670 (4 bytes)  the position (C3Vector, 12 bytes).
// The checks that these offsets are the body's own struct layout are in SystemLayoutMatchesTheReadOffsets.
//
// The event symbol at DAT_032aaec4 is the PC address 0x141c7bfe0, read as b6 10 f9 e0 1c 3b c7 7b = 0x7bc73b1ce0f910b6.
// The PC code reaches it with LEA 0x141c7bfe7 followed by AND -8, so the mask `& ~7` is live in the game. This fixture
// places DAT_032aaec4 misaligned, 3 bytes into a 16-byte blob, with a GAS alias (see the definition near the end of the
// file), so the mask is live here too: dropping it reads the decoy bytes and SendsTheEventSymbolReadFromTheDatAddress fails.
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "combat/medigun/cr15_net_heal_bubble_cs_activate_heal_bubble_locally.cpp"

using NRadEngine::CncaGameSpace;
using NRadEngine::CncaGameSpaceMT;
using NRadEngine::CSymbol64;
using NRadEngine::CTransformCS;
using NRadEngine::CTransformQ;
using NRadEngine::C3Vector;
using NRadEngine::SActor;
using NRadEngine::SComponentID;
using NRadEngine::SCompactPoolHandle;
using NRadEngine::NRadGame::CR15NetHealBubbleCS;
using NRadEngine::NRadGame::SHandleSlot;
using NRadEngine::NRadGame::SR15NetHealBubbleCI;

namespace {

// ---- layout and sizes the body reads (raw offsets, see the header) -------------------------------------------------------
constexpr std::size_t kRecordSize = 0x6c0;
constexpr std::size_t kRecordCount = 0x110;  // more than 255 records, so a record index kept to 8 bits lands elsewhere
constexpr std::size_t kTimerOffset = 0x50;
constexpr std::size_t kStatusOffset = 0x54;
constexpr std::size_t kPositionOffset = 0x668;
constexpr std::size_t kPositionSize = 0xc;
constexpr std::size_t kGameSpaceOffset = 0x80;
constexpr std::size_t kHandleMapOffset = 0xc8;
constexpr std::size_t kComponentsOffset = 0xf8;
constexpr std::size_t kSlotSize = 0x4;
constexpr std::size_t kHandleMapEntries = 0x200;

constexpr std::uint8_t kSentinelByte = 0xa5;
constexpr std::uint8_t kZeroByte = 0x0;

// ---- the handle, its slot and the records the map names -----------------------------------------------------------------
constexpr std::uint16_t kHealIndex = 0x0123;           // above 255: a slot index kept to 8 bits reads entry 0x23
constexpr std::uint16_t kHealGeneration = 0x0077;      // a generation read as the slot reads entry 0x77
constexpr std::uint16_t kHealIndexLowByte = 0x0023;
constexpr std::uint16_t kRecordForHeal = 0x0104;       // above 255: a record index kept to 8 bits writes record 0x04
constexpr std::uint16_t kRecordLowByte = 0x0004;
constexpr std::uint16_t kRecordForLowByteSlot = 0x0005;
constexpr std::uint16_t kRecordForGenerationSlot = 0x0006;
constexpr std::uint16_t kRecordForPadDecoy = 0x0007;  // the slots' pad halves name this record: a body that reads .pad writes it

// ---- the component id, the owner and the transform handle ---------------------------------------------------------------
constexpr std::int16_t kIdActorIndex = 0x0221;
constexpr std::uint16_t kIdActorGeneration = 0x0334;
constexpr std::uint32_t kIdActorUid = 0x55667788;
constexpr std::int64_t kComponentType = 0x2468ace013579bdf;
constexpr std::int16_t kOwnerIndex = 0x0456;
constexpr std::uint16_t kOwnerGeneration = 0x0789;
constexpr std::uint32_t kOwnerUid = 0x0abcdef0;
constexpr std::uint16_t kFindIndex = 0x0345;
constexpr std::uint16_t kFindGeneration = 0x0112;
constexpr std::int64_t kNameMinusOne = -1;
constexpr std::size_t kSymbolBytes = 8;           // the event symbol is 8 bytes, read at the body's masked address
constexpr std::size_t kSymbolBlobBytes = 16;      // the blob the symbol lives in, 16-aligned, with 8 decoy bytes after it
constexpr std::size_t kSymbolOffset = 3;          // the symbol's alias sits this many bytes into the blob (the `+3` in the asm)
constexpr std::int64_t kEventSymbolValue = 0x7bc73b1ce0f910b6;  // the body's header names DAT_032aaec4 as this value
constexpr std::uint32_t kBroadcastFlags = 1;
constexpr std::int32_t kActiveStatus = 1;
// The body reads the component id twice (for the actor and for the type), so ComponentID is called twice.
constexpr int kComponentIdCalls = 2;

// ---- the transform's position and its validity answers --------------------------------------------------------------------
constexpr float kPosX = 1.25f;
constexpr float kPosY = -2.5f;
constexpr float kPosZ = 9.75f;
constexpr int kValidResult = 1;
constexpr int kOtherValidResult = 2;
constexpr int kInvalidResult = 0;

// ---- fakes: every call records its order, its arguments and its receiver, each in its own variable -----------------------
struct CallRecord {
    int seq = 0;
    int calls = 0;
};

int g_seq = 0;

// CncaGameSpace::SendComponentEventGlobal
const CncaGameSpace* g_send_this = nullptr;
CallRecord g_send;
std::int64_t g_send_event = 0;
SActor g_send_actor{};
CSymbol64 g_send_component{};
unsigned int g_send_flags = 0;

// CLocalComponentHandle<CTransformCS>::Find
const void* g_find_this = nullptr;
CallRecord g_find;
CncaGameSpaceMT* g_find_gs = nullptr;
SActor g_find_actor{};
CSymbol64 g_find_name{};
CTransformCS* g_find_result = nullptr;
SCompactPoolHandle g_find_result_handle{};

// CR15NetHealBubbleCS::ComponentID and ComponentOwner, called on the system
const void* g_id_this = nullptr;
CallRecord g_id;
int g_id_other_handles = 0;
SCompactPoolHandle g_id_handle{};
SComponentID g_component_id{};
const void* g_owner_this = nullptr;
CallRecord g_owner;
SCompactPoolHandle g_owner_handle{};
SActor g_owner_value{};

// CTransformCS::ComputeLocalToWorldTransfQ, called on the transform the handle holds
const void* g_compute_this = nullptr;
CallRecord g_compute;
SCompactPoolHandle g_compute_handle{};
CTransformQ g_transform_q{};

// IsComponentValid, called on the transform
const void* g_valid_this = nullptr;
CallRecord g_valid;
SCompactPoolHandle g_valid_handle{};
int g_valid_result = kInvalidResult;

void ResetFakes() {
    g_seq = 0;
    g_send_this = nullptr;
    g_send = CallRecord{};
    g_send_event = 0;
    g_send_actor = SActor{};
    g_send_component = CSymbol64{};
    g_send_flags = 0;
    g_find_this = nullptr;
    g_find = CallRecord{};
    g_find_gs = nullptr;
    g_find_actor = SActor{};
    g_find_name = CSymbol64{};
    g_find_result = nullptr;
    g_find_result_handle = SCompactPoolHandle{};
    g_id_this = nullptr;
    g_id = CallRecord{};
    g_id_other_handles = 0;
    g_id_handle = SCompactPoolHandle{};
    g_owner_this = nullptr;
    g_owner = CallRecord{};
    g_owner_handle = SCompactPoolHandle{};
    g_compute_this = nullptr;
    g_compute = CallRecord{};
    g_compute_handle = SCompactPoolHandle{};
    g_valid_this = nullptr;
    g_valid = CallRecord{};
    g_valid_handle = SCompactPoolHandle{};
    g_valid_result = kInvalidResult;
}

// The heal system: the body's own class, with the two virtual calls the body makes on itself overridden to record.
class FakeHealSystem : public CR15NetHealBubbleCS {
public:
    SComponentID ComponentID(SCompactPoolHandle handle) const override {
        g_id.calls += 1;
        g_id.seq = ++g_seq;
        g_id_this = this;
        g_id_handle = handle;
        if (handle.index != kHealIndex || handle.generation != kHealGeneration) {
            g_id_other_handles += 1;
        }
        return g_component_id;
    }
    SActor ComponentOwner(SCompactPoolHandle handle) const override {
        g_owner.calls += 1;
        g_owner.seq = ++g_seq;
        g_owner_this = this;
        g_owner_handle = handle;
        return g_owner_value;
    }
};

// The transform: IsComponentValid records and answers with g_valid_result.
class FakeTransform : public CTransformCS {
public:
    int IsComponentValid(SCompactPoolHandle handle) const override {
        g_valid.calls += 1;
        g_valid.seq = ++g_seq;
        g_valid_this = this;
        g_valid_handle = handle;
        return g_valid_result;
    }
};

}  // namespace

// The event symbol the body reads at DAT_032aaec4, little-endian: 0x7bc73b1ce0f910b6. The PC code forms the address
// 0x141c7bfe7 and masks it with -8, so the symbol sits 3 bytes below that address (0x141c7bfe0) and the mask is live in
// the game. Here the 8 symbol bytes are the first 8 of a 16-byte, 16-aligned blob, followed by 8 decoy bytes, and the
// global DAT_032aaec4 is a GAS alias kSymbolOffset bytes into the blob. Its address is therefore misaligned, and only the
// body's `& ~7` reads the symbol; a mask that is wrong reads the decoy. The `+3` in the alias is the one literal of the asm
// text: it is kSymbolOffset, and SendsTheEventSymbolReadFromTheDatAddress checks the alias sits at that offset. The alias is
// plain GAS, built and run on the host ELF only (not under mingw/COFF).
extern "C" const char kSymbolBlob[kSymbolBlobBytes];
alignas(kSymbolBlobBytes) const char kSymbolBlob[kSymbolBlobBytes] = {
    '\xb6', '\x10', '\xf9', '\xe0', '\x1c', ';', '\xc7', '{',  // the 8 symbol bytes, read by the body's masked address
    '\x11', '\x22', '\x33', '\x44', '\x55', '\x66', '\x77', '\x01'};  // decoy: an unmasked read at +3 mixes these with the tail
asm(".globl DAT_032aaec4\n\t.set DAT_032aaec4, kSymbolBlob+3");

// ---- the body's undefined members and the component system's virtual slots -----------------------------------------------
// The base's virtual slots, defined so the vtables can be emitted. The fakes override the two the body calls.
namespace NRadEngine {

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
int CComponentSystem::IsComponentValid(SCompactPoolHandle) const { return kInvalidResult; }
void CComponentSystem::ComponentGUID() {}
SComponentID CComponentSystem::ComponentID(SCompactPoolHandle) const { return SComponentID{}; }
SActor CComponentSystem::ComponentOwner(SCompactPoolHandle) const { return SActor{}; }

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags) {
    g_send.calls += 1;
    g_send.seq = ++g_seq;
    g_send_this = this;
    g_send_event = event.value;
    g_send_actor = actor;
    g_send_component = component;
    g_send_flags = flags;
}

CTransformQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle handle) const {
    g_compute.calls += 1;
    g_compute.seq = ++g_seq;
    g_compute_this = this;
    g_compute_handle = handle;
    return g_transform_q;
}

template <typename T>
void CLocalComponentHandle<T>::Find(CncaGameSpaceMT* gs, SActor actor, CSymbol64 name) {
    g_find.calls += 1;
    g_find.seq = ++g_seq;
    g_find_this = this;
    g_find_gs = gs;
    g_find_actor = actor;
    g_find_name = name;
    compsys = static_cast<T*>(g_find_result);
    comp = g_find_result_handle;
}

}  // namespace NRadEngine

namespace {

// ---- the fixture: a system over real byte buffers, a map with decoys, a gamespace and a transform ----------------------
struct Fixture {
    std::vector<unsigned char> records;
    std::vector<unsigned char> handleMap;
    CncaGameSpace gameSpace;
    FakeHealSystem sys;
    FakeTransform transform;
    SCompactPoolHandle heal{kHealIndex, kHealGeneration};
    std::vector<unsigned char> mapAtStart;

    Fixture() : records(kRecordSize * kRecordCount, kSentinelByte), handleMap(kHandleMapEntries * kSlotSize, kSentinelByte) {
        ResetFakes();
        // The map: each entry's record index is a uint16 at the entry's start. The heal's entry names record 0x104.
        // The decoys name records the body would write if it kept the index to 8 bits, or read the generation.
        SetSlot(kHealIndex, kRecordForHeal);
        SetSlot(kHealIndexLowByte, kRecordForLowByteSlot);
        SetSlot(kHealGeneration, kRecordForGenerationSlot);
        SetSlotPad(kHealIndex, kRecordForPadDecoy);
        SetSlotPad(kHealIndexLowByte, kRecordForPadDecoy);
        SetSlotPad(kHealGeneration, kRecordForPadDecoy);
        mapAtStart = handleMap;
        sys.m_gameSpace = &gameSpace;
        sys.m_handleMap = reinterpret_cast<SHandleSlot*>(handleMap.data());
        sys.m_components = reinterpret_cast<SR15NetHealBubbleCI*>(records.data());
        // The component id, the owner and the transform's handle: distinct from each other and from the heal's handle.
        g_component_id.actor = SActor{kIdActorIndex, kIdActorGeneration, kIdActorUid};
        g_component_id.type = CSymbol64{kComponentType};
        g_owner_value = SActor{kOwnerIndex, kOwnerGeneration, kOwnerUid};
        g_find_result = &transform;
        g_find_result_handle = SCompactPoolHandle{kFindIndex, kFindGeneration};
        g_transform_q.position = C3Vector{kPosX, kPosY, kPosZ};
        g_valid_result = kValidResult;
    }

    void SetSlot(std::uint16_t slot, std::uint16_t record) {
        const std::size_t at = static_cast<std::size_t>(slot) * kSlotSize;
        std::memcpy(handleMap.data() + at, &record, sizeof record);
    }

    // The slot's pad half (the uint16 at +2) names the pad decoy record.
    void SetSlotPad(std::uint16_t slot, std::uint16_t record) {
        const std::size_t at = static_cast<std::size_t>(slot) * kSlotSize + sizeof(std::uint16_t);
        std::memcpy(handleMap.data() + at, &record, sizeof record);
    }

    unsigned char* Record(std::uint16_t index) { return records.data() + static_cast<std::size_t>(index) * kRecordSize; }
};

std::int32_t ReadI32(const unsigned char* at) {
    std::int32_t value = 0;
    std::memcpy(&value, at, sizeof value);
    return value;
}

float ReadF32(const unsigned char* at) {
    float value = 0.0f;
    std::memcpy(&value, at, sizeof value);
    return value;
}

// Every byte of every record and of the handle map, other than the bytes the case expects to have changed, is the sentinel.
// The expected changed bytes are the record's [timer, status, position] at its own offsets.
void ExpectOnlyTheRecordFieldsWritten(const Fixture& f, std::uint16_t written, bool positionWritten) {
    const std::size_t target = static_cast<std::size_t>(written);
    std::size_t changed = 0;
    for (std::size_t r = 0; r < kRecordCount; ++r) {
        const unsigned char* rec = f.records.data() + r * kRecordSize;
        for (std::size_t b = 0; b < kRecordSize; ++b) {
            const bool inTimer = b >= kTimerOffset && b < kTimerOffset + sizeof(float);
            const bool inStatus = b >= kStatusOffset && b < kStatusOffset + sizeof(std::int32_t);
            const bool inPosition = positionWritten && b >= kPositionOffset && b < kPositionOffset + kPositionSize;
            if (r == target && (inTimer || inStatus || inPosition)) {
                continue;
            }
            if (rec[b] != kSentinelByte) {
                changed += 1;
            }
        }
    }
    EXPECT_EQ(changed, 0u) << "bytes outside the record's timer, status and position changed";
    EXPECT_EQ(f.handleMap, f.mapAtStart) << "the handle map changed";
}

}  // namespace

// ---- the cases -------------------------------------------------------------------------------------------------------

TEST(ActivateHealBubbleLocally, TimerIsWrittenAsZeroOverASentinel) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    const unsigned char* rec = f.Record(kRecordForHeal);
    EXPECT_EQ(ReadF32(rec + kTimerOffset), 0.0f);
    EXPECT_FALSE(std::signbit(ReadF32(rec + kTimerOffset)));
    for (std::size_t b = 0; b < sizeof(float); ++b) {
        EXPECT_EQ(rec[kTimerOffset + b], kZeroByte) << "timer byte " << b << " is not +0.0";
    }
}

TEST(ActivateHealBubbleLocally, StatusIsWrittenAsEActiveOverASentinel) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(ReadI32(f.Record(kRecordForHeal) + kStatusOffset), kActiveStatus);
}

TEST(ActivateHealBubbleLocally, SendsTheEventSymbolReadFromTheDatAddress) {
    Fixture f;
    // The premise of the case: the symbol is misaligned, so only the body's masked read reaches its 8 bytes.
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(DAT_032aaec4) % kSymbolBlobBytes, kSymbolOffset);
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_send.calls, 1);
    EXPECT_EQ(g_send_event, kEventSymbolValue);
}

TEST(ActivateHealBubbleLocally, SendsFlagOneOnTheGameSpace) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_send_flags, kBroadcastFlags);
    EXPECT_EQ(g_send_this, &f.gameSpace);
}

TEST(ActivateHealBubbleLocally, SendsTheComponentIdsActorAndTypeOfTheHealHandle) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_send_actor.index, kIdActorIndex);
    EXPECT_EQ(g_send_actor.generation, kIdActorGeneration);
    EXPECT_EQ(g_send_actor.uid, kIdActorUid);
    EXPECT_EQ(g_send_component.value, kComponentType);
}

TEST(ActivateHealBubbleLocally, ComponentIdIsReadForTheHealHandleOnTheSystem) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_id.calls, kComponentIdCalls);
    EXPECT_EQ(g_id_other_handles, 0) << "a ComponentID call named a handle other than the heal's";
    EXPECT_EQ(g_id_this, &f.sys);
    EXPECT_EQ(g_id_handle.index, kHealIndex);
    EXPECT_EQ(g_id_handle.generation, kHealGeneration);
}

TEST(ActivateHealBubbleLocally, OwnerIsReadForTheHealHandleAndPassedToFind) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_owner.calls, 1);
    EXPECT_EQ(g_owner_this, &f.sys);
    EXPECT_EQ(g_owner_handle.index, kHealIndex);
    EXPECT_EQ(g_owner_handle.generation, kHealGeneration);
    EXPECT_EQ(g_find_actor.index, kOwnerIndex);
    EXPECT_EQ(g_find_actor.generation, kOwnerGeneration);
    EXPECT_EQ(g_find_actor.uid, kOwnerUid);
}

TEST(ActivateHealBubbleLocally, FindIsCalledWithTheGameSpaceTheOwnerAndNameMinusOne) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_find.calls, 1);
    EXPECT_EQ(g_find_gs, &f.gameSpace);
    EXPECT_EQ(g_find_name.value, kNameMinusOne);
}

TEST(ActivateHealBubbleLocally, ValidTransformComputesThePositionFromItsCompHandle) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_valid.calls, 1);
    EXPECT_EQ(g_valid_this, &f.transform);
    EXPECT_EQ(g_valid_handle.index, kFindIndex);
    EXPECT_EQ(g_valid_handle.generation, kFindGeneration);
    EXPECT_EQ(g_compute.calls, 1);
    EXPECT_EQ(g_compute_this, &f.transform);
    EXPECT_EQ(g_compute_handle.index, kFindIndex);
    EXPECT_EQ(g_compute_handle.generation, kFindGeneration);
    const unsigned char* rec = f.Record(kRecordForHeal);
    EXPECT_EQ(ReadF32(rec + kPositionOffset), kPosX);
    EXPECT_EQ(ReadF32(rec + kPositionOffset + sizeof(float)), kPosY);
    EXPECT_EQ(ReadF32(rec + kPositionOffset + sizeof(float) + sizeof(float)), kPosZ);
}

TEST(ActivateHealBubbleLocally, InvalidTransformLeavesThePositionAndSkipsCompute) {
    Fixture f;
    g_valid_result = kInvalidResult;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_valid.calls, 1);
    EXPECT_EQ(g_compute.calls, 0);
    ExpectOnlyTheRecordFieldsWritten(f, kRecordForHeal, false);
}

TEST(ActivateHealBubbleLocally, AValidResultOtherThanZeroIsValid) {
    Fixture f;
    g_valid_result = kOtherValidResult;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_compute.calls, 1);
}

TEST(ActivateHealBubbleLocally, HealSlotIsReadByItsIndexNotItsGeneration) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(f.Record(kRecordForGenerationSlot)[kStatusOffset], kSentinelByte) << "the decoy at the generation was written";
    EXPECT_EQ(f.Record(kRecordForPadDecoy)[kStatusOffset], kSentinelByte) << "the decoy at the slot's pad half was written";
    EXPECT_EQ(f.Record(kRecordForLowByteSlot)[kStatusOffset], kSentinelByte) << "the decoy at the low byte was written";
    EXPECT_EQ(ReadI32(f.Record(kRecordForHeal) + kStatusOffset), kActiveStatus);
}

TEST(ActivateHealBubbleLocally, HealSlotIndexPastTheByteRangeIsReadWhole) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(f.Record(kRecordForLowByteSlot)[kStatusOffset], kSentinelByte) << "the decoy at the low byte was written";
    EXPECT_EQ(ReadI32(f.Record(kRecordForHeal) + kStatusOffset), kActiveStatus);
}

TEST(ActivateHealBubbleLocally, RecordPastTheByteRangeIsWrittenWhole) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(f.Record(kRecordLowByte)[kStatusOffset], kSentinelByte) << "the record at the low byte was written";
    EXPECT_EQ(ReadI32(f.Record(kRecordForHeal) + kStatusOffset), kActiveStatus);
}

TEST(ActivateHealBubbleLocally, OnlyTheRecordsTimerStatusAndPositionAreWritten) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    ExpectOnlyTheRecordFieldsWritten(f, kRecordForHeal, true);
}

TEST(ActivateHealBubbleLocally, CallOrderIsTheIdsSendThenOwnerFindValidCompute) {
    Fixture f;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_LT(g_id.seq, g_send.seq);
    EXPECT_LT(g_send.seq, g_owner.seq);
    EXPECT_LT(g_owner.seq, g_find.seq);
    EXPECT_LT(g_find.seq, g_valid.seq);
    EXPECT_LT(g_valid.seq, g_compute.seq);
}

TEST(ActivateHealBubbleLocally, SystemLayoutMatchesTheReadOffsets) {
    Fixture f;
    const unsigned char* base = reinterpret_cast<const unsigned char*>(&f.sys);
    EXPECT_EQ(reinterpret_cast<const unsigned char*>(&f.sys.m_gameSpace) - base, static_cast<std::ptrdiff_t>(kGameSpaceOffset));
    EXPECT_EQ(reinterpret_cast<const unsigned char*>(&f.sys.m_handleMap) - base, static_cast<std::ptrdiff_t>(kHandleMapOffset));
    EXPECT_EQ(reinterpret_cast<const unsigned char*>(&f.sys.m_components) - base, static_cast<std::ptrdiff_t>(kComponentsOffset));
    EXPECT_EQ(sizeof(SR15NetHealBubbleCI), kRecordSize);
}

TEST(ActivateHealBubbleLocally, NullFindResultSkipsTheTransform) {
    Fixture f;
    g_find_result = nullptr;
    f.sys.ActivateHealBubbleLocally(f.heal);
    EXPECT_EQ(g_find.calls, 1);
    EXPECT_EQ(g_valid.calls, 0);
    EXPECT_EQ(g_compute.calls, 0);
}
