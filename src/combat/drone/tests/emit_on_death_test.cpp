// Tests for combat/drone/emit_on_death.cpp, the PC body of CR15NetDamageableCS::EmitOnDeath
// (echovr.exe 0x140ccf3a0). The fakes record `this`, each argument and the call order in separate fields. Every vtable
// slot except the one the body must call answers with a decoy record and counts the wrong call, so a mutant that reads a
// wrong slot fails by name and does not crash.
#include "combat/drone/emit_on_death.cpp"

#include "combat/drone/drone_kill_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace body = NRadEngine::nevr_drone;
namespace dk = nevr_combat_drone_kill;

constexpr std::size_t kLGameSpaceOffset = 0x80;  // the disassembly literal, see the body header
constexpr std::size_t kLActorRecordSlot = 0x1d8;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordValueOffset = 0x8;  // the disassembly literal, see the body header

constexpr std::size_t kLOutBytes = 0x10;  // the disassembly literal, see the body header

namespace {

constexpr std::size_t kPointerBytes = sizeof(void*);
constexpr std::size_t kWordBytes = sizeof(std::uint64_t);
constexpr std::size_t kObjectBytes = 0x100;   // covers the vtable at 0 and the game space pointer at kGameSpaceOffset
constexpr std::size_t kGameSpaceBytes = 0x100;
constexpr std::size_t kRecordBytes = 0x20;    // covers the key at +0x0 and the value at +0x8
constexpr std::size_t kVtableSlots = kLActorRecordSlot / kPointerBytes + 4;  // spare slots: a wrong slot is counted, not read past the array
constexpr std::size_t kActorSlotIndex = kLActorRecordSlot / kPointerBytes;
constexpr std::size_t kRecordValueWord = kLRecordValueOffset / kWordBytes;
constexpr std::uint8_t kDecoyByte = 0xee;
constexpr std::uint32_t kSlot = 0x0002'a7c5;                 // the slot the test passes
constexpr std::uint64_t kValue = 0x0123'4567'89ab'cdef;      // the first record's value at +0x8
constexpr std::uint64_t kKey = 0x7654'3210'fedc'ba98;        // the second record's key at +0x0
constexpr std::uint64_t kDecoy = 0xdead'beef'cafe'f00d;      // what a wrong read would return
constexpr std::uint64_t kDecoyOverwrite = 0x0bad'c0de'0bad'c0de;  // the second call writes this over the first value
constexpr std::uint64_t kExpectedEvent = 0xa4c9'beee'd373'373e;   // the test's own copy of the event value
constexpr std::uintptr_t kSyntheticGameSpaceBits = 0x1'2345'6789'a0;  // above 4 GiB: a 32-bit read cannot return it
constexpr std::uint32_t kExpectedFlags = 1;                  // the fifth argument: MOV dword [RSP+0x20],1
constexpr std::size_t kActorCallsPerDeath = 2;
constexpr std::size_t kFirstCall = 1;
constexpr std::size_t kByteBits = 8;
constexpr std::size_t kSlotBits = 32;
constexpr std::size_t kDeathEventBytes = 8;

struct ActorCall {
  const void* self;  // `this` of the call
  const void* out;   // the out buffer the body passed
  std::uint32_t slot;
};

struct DispatchCall {
  const void* game_space;
  std::uint64_t event;
  std::uint64_t key;
  std::uint64_t value;
  std::uint32_t flags;
};

class EmitOnDeathFixture;
EmitOnDeathFixture* g_active = nullptr;

void* FakeActorRecord(void* self, void* out, std::uint32_t slot);
void* FakeWrongSlot(void* self, void* out, std::uint32_t slot);

class EmitOnDeathFixture : public ::testing::Test {
 protected:
  struct RecordingOps : body::EmitOnDeathOps {
    void DispatchComponentEvent(void* game_space, std::uint64_t event, std::uint64_t key, std::uint64_t value,
                                std::uint32_t flags) override {
      g_active->dispatches_.push_back({game_space, event, key, value, flags});
    }
  };

  void SetUp() override {
    g_active = this;
    std::memset(object_, kDecoyByte, sizeof object_);
    std::memset(game_space_, kDecoyByte, sizeof game_space_);
    for (auto& slot : vtable_) slot = reinterpret_cast<void*>(&FakeWrongSlot);
    for (auto& slot : game_space_vtable_) slot = reinterpret_cast<void*>(&FakeWrongSlot);
    vtable_[kActorSlotIndex] = reinterpret_cast<void*>(&FakeActorRecord);
    StorePointer(object_, 0, vtable_);
    StorePointer(object_, kLGameSpaceOffset, reinterpret_cast<const void*>(kSyntheticGameSpaceBits));
    StorePointer(game_space_, 0, game_space_vtable_);

    for (auto& word : first_record_) word = kDecoy;
    for (auto& word : second_record_) word = kDecoy;
    for (auto& word : decoy_record_) word = kDecoy;
    first_record_[kRecordValueWord] = kValue;
    second_record_[0] = kKey;
    second_record_[kRecordValueWord] = kDecoy;
  }

  void TearDown() override { g_active = nullptr; }

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }

  // Runs the body on the fixture's damageable with `slot`.
  void Run(std::uint32_t slot) {
    actor_calls_.clear();
    dispatches_.clear();
    wrong_slot_calls_ = 0;
    body::EmitOnDeath(object_, slot, ops_);
  }

  alignas(8) std::byte object_[kObjectBytes];
  alignas(8) std::byte game_space_[kGameSpaceBytes];
  void* vtable_[kVtableSlots];
  void* game_space_vtable_[kVtableSlots];
  alignas(8) std::uint64_t first_record_[kRecordBytes / kWordBytes];
  alignas(8) std::uint64_t second_record_[kRecordBytes / kWordBytes];
  alignas(8) std::uint64_t decoy_record_[kRecordBytes / kWordBytes];
  std::vector<ActorCall> actor_calls_;
  std::vector<DispatchCall> dispatches_;
  int wrong_slot_calls_ = 0;
  RecordingOps ops_;

  friend void* FakeActorRecord(void* self, void* out, std::uint32_t slot);
  friend void* FakeWrongSlot(void* self, void* out, std::uint32_t slot);
};

void* FakeActorRecord(void* self, void* out, std::uint32_t slot) {
  g_active->actor_calls_.push_back({self, out, slot});
  if (g_active->actor_calls_.size() == kFirstCall) {
    return g_active->first_record_;
  }
  // The second call overwrites the first record's value: the body must have read that value before this call.
  g_active->first_record_[kRecordValueWord] = kDecoyOverwrite;
  return g_active->second_record_;
}

void* FakeWrongSlot(void* /*self*/, void* /*out*/, std::uint32_t /*slot*/) {
  ++g_active->wrong_slot_calls_;
  return g_active->decoy_record_;
}

// The event symbol the test holds for itself, the little-endian value of the bytes the S24 header records.
std::uint64_t LittleEndian(const std::array<std::uint8_t, kDeathEventBytes>& bytes) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    value |= static_cast<std::uint64_t>(bytes[i]) << (i * kByteBits);
  }
  return value;
}

TEST_F(EmitOnDeathFixture, ActorRecordCalledTwiceOnTheDamageableWithTheSameSlot) {
  Run(kSlot);
  ASSERT_EQ(actor_calls_.size(), kActorCallsPerDeath);
  for (const ActorCall& call : actor_calls_) {
    EXPECT_EQ(call.self, static_cast<const void*>(object_)) << "`this` of the virtual call";
    EXPECT_EQ(call.slot, kSlot) << "the slot argument";
    EXPECT_NE(call.out, nullptr) << "the out buffer";
  }
  EXPECT_NE(actor_calls_[0].out, actor_calls_[1].out) << "each call gets its own out buffer";
  EXPECT_EQ(wrong_slot_calls_, 0) << "no other vtable slot is called";
}

TEST_F(EmitOnDeathFixture, DispatchesTheDeathEventOnceWithGameSpaceKeyValueAndFlags) {
  Run(kSlot);
  ASSERT_EQ(dispatches_.size(), 1u);
  const DispatchCall& call = dispatches_[0];
  EXPECT_EQ(call.game_space, reinterpret_cast<const void*>(kSyntheticGameSpaceBits)) << "the game space read at offset 0x80, above 4 GiB";
  EXPECT_EQ(call.event, kExpectedEvent) << "the OnDeath event symbol";
  EXPECT_EQ(call.key, kKey) << "the key of the second record";
  EXPECT_EQ(call.value, kValue) << "the value of the first record, read before the second call";
  EXPECT_EQ(call.flags, kExpectedFlags) << "the trailing flags argument";
}

TEST_F(EmitOnDeathFixture, ValueIsTheFirstRecordsValueReadBeforeTheSecondCall) {
  Run(kSlot);
  ASSERT_EQ(dispatches_.size(), 1u);
  EXPECT_EQ(dispatches_[0].value, kValue);
  EXPECT_NE(dispatches_[0].value, kDecoyOverwrite) << "the second call's overwrite must not reach the value";
}

TEST_F(EmitOnDeathFixture, NoVirtualSlotOtherThanTheActorRecordIsCalled) {
  Run(kSlot);
  EXPECT_EQ(wrong_slot_calls_, 0);
  EXPECT_EQ(actor_calls_.size(), kActorCallsPerDeath);
}

TEST_F(EmitOnDeathFixture, SlotPassesThroughEveryBitOfItsWidth) {
  for (std::size_t bit = 0; bit < kSlotBits; ++bit) {
    const auto slot = static_cast<std::uint32_t>(std::uint64_t{1} << bit);
    Run(slot);
    ASSERT_EQ(actor_calls_.size(), kActorCallsPerDeath) << "bit " << bit;
    for (const ActorCall& call : actor_calls_) {
      EXPECT_EQ(call.slot, slot) << "bit " << bit;
    }
  }
}

TEST_F(EmitOnDeathFixture, DeathEventIsTheSymbolBytesRecordedInTheTargetsHeader) {
  EXPECT_EQ(LittleEndian(dk::kDeathEventSymbolBytes), body::kDeathEvent);
  EXPECT_EQ(body::kDeathEvent, kExpectedEvent);
  EXPECT_EQ(dk::kDeathEventSymbol, body::kDeathEvent);
  EXPECT_EQ(dk::kDeathEventFlags, body::kDeathFlags);
}


TEST_F(EmitOnDeathFixture, LayoutConstantsAreTheDisassemblysOffsets) {
  EXPECT_EQ(body::kGameSpaceOffset, kLGameSpaceOffset);
  EXPECT_EQ(body::kActorRecordSlot, kLActorRecordSlot);
  EXPECT_EQ(body::kRecordValueOffset, kLRecordValueOffset);
  EXPECT_EQ(body::kOutBytes, kLOutBytes) << "the out buffer: 16 bytes, undefined1 local_28[16] in the raw decompilation";
  EXPECT_EQ(body::kDeathFlags, kExpectedFlags);
  EXPECT_EQ(dk::kActorRecordVtableOffset, kLActorRecordSlot);
}
}  // namespace
