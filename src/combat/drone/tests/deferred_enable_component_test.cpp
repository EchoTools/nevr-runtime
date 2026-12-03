// Tests for combat/drone/deferred_enable_component.cpp, the PC body of
// CComponentSystem::DeferredEnableComponent (echovr.exe 0x140160070). Every game call is a fake that records its own
// arguments and `this` in separate fields. The system's vtable slot 0x200 records the immediate enable; every other slot
// records the wrong call and returns at once, so a mutant that reads another slot fails by name and does not crash.
#include "combat/drone/deferred_enable_component.cpp"

#include "combat/drone/drone_kill_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace body = NRadEngine::nevr_drone;
namespace dk = nevr_combat_drone_kill;

constexpr std::size_t kLGameSpaceOffset = 0x80;  // the disassembly literal, see the body header
constexpr std::size_t kLDeferredCountOffset = 0x368;  // the disassembly literal, see the body header
constexpr std::size_t kLQueueCounterOffset = 0x358;  // the disassembly literal, see the body header
constexpr std::size_t kLBlockOffset = 0x338;  // the disassembly literal, see the body header
constexpr std::size_t kLQueueOffset = 0x180;  // the disassembly literal, see the body header
constexpr std::size_t kLQueueCallsOffset = 0xc0;  // the disassembly literal, see the body header
constexpr std::size_t kLEnableSlot = 0x200;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordThunkOffset = 0x0;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordSystemOffset = 0x8;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordCalleeOffset = 0x10;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordZeroOffset = 0x18;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordLowWordOffset = 0x20;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordIndexOffset = 0x28;  // the disassembly literal, see the body header
constexpr std::size_t kLRecordFlagOffset = 0x2c;  // the disassembly literal, see the body header

namespace {

constexpr std::size_t kPointerBytes = sizeof(void*);
constexpr std::size_t kSystemBytes = 0x400;      // the vtable at 0, the game space pointer at 0x80, the decoy count at 0x368
constexpr std::size_t kGameSpaceBytes = 0x400;   // covers the counter at 0x358, the count at 0x368 and the queue at 0x180
constexpr std::size_t kQueueStateBytes = 0x100;  // covers the call count at 0xc0
constexpr std::size_t kArenaBytes = 0x1000;      // the block's bytes: every record the test writes lands here
constexpr std::size_t kRecordBytes = 0x30;
constexpr std::size_t kTwoRecords = 2;
constexpr std::uint64_t kDeferredCallVa = 0x140160070;
constexpr std::size_t kVtableSlots = kLEnableSlot / kPointerBytes + 4;  // spare slots: a wrong slot is counted, not read past the array
constexpr std::size_t kEnableSlotIndex = kLEnableSlot / kPointerBytes;
constexpr std::uint8_t kDecoyByte = 0xee;
constexpr std::uint32_t kNonZeroCount = 1;          // any nonzero count takes the immediate branch
constexpr std::uint32_t kSystemDecoyCount = 1;      // at the system's own +0x368: a wrong object would read this
constexpr std::uint32_t kZeroCount = 0;
constexpr std::int64_t kAmpleCapacity = 0x10000;
constexpr std::uint64_t kCounterStart = 0x1d0;
constexpr std::uint32_t kIndex = 0x9a3c'5e71;
constexpr std::uint16_t kFlag = 0x2b7d;
constexpr std::uint64_t kFailureCalls = 0x1'0000'1f40;  // needs all 64 bits: the max-calls message's count, at [[game space+0x180]+0xc0]
constexpr std::uint64_t kRecordThunkVa = 0x140176a60;
constexpr std::uint64_t kEnableTargetVa = 0x14014fcd0;
constexpr std::int32_t kErrorLevel = 8;
constexpr std::int32_t kErrorChannel = 0;
constexpr std::int64_t kSmallCapacityGap = 0x10;    // the block has this much room beyond the cursor, in the refusal tests
constexpr std::int64_t kRefusalOffset = 0x2f;       // one byte short of a record: refused
constexpr std::int64_t kAgainDistance = 0x123;      // the second GetSize call answers a value distinct from the first
constexpr std::size_t kCallsPerEnqueue = 1;
constexpr std::size_t kBitsOfIndex = 32;
constexpr std::size_t kBitsOfFlag = 16;
constexpr std::size_t kCapacityCallsOnRefusal = 2;
constexpr std::size_t kByteRecordTail = 0x2e;       // bytes beyond the flag's two bytes: the stock writes exactly two
constexpr std::size_t kByteAfterRecord = 0x30;      // the first byte past a record: never written
constexpr std::uint64_t kHighCursor = 0x1'0000'01d0;  // a cursor above 2^32: its high dword must survive the XADD and the check
constexpr std::int64_t kRefusedSize = 0x1000;        // a 4 KiB block: the low 32 bits of the cursor would fit it, 2^32 + 0x200 does not
constexpr std::int64_t kNegativeSize = -1;           // a block size below any cursor, as the stock signed compare reads it
constexpr std::uint64_t kWideIndex = 0xdead'beef'9a3c'5e71;  // the caller's RDX: all 64 bits must reach the enable call
constexpr std::uint64_t kWideFlag = 0xabcd'0000'0000'2b7d;   // the caller's R8: its high bits must reach the enable call
constexpr std::size_t kCalleeAndZeroBytes = sizeof(void*) + sizeof(std::uint64_t);  // +0x10 and +0x18, one 16-byte store
constexpr std::string_view kExpectedOutOfSpace =
    "CDeferredMethodQueue buffer is out of space (size = %lld). This is probably because of too many deferred calls "
    "from scriptnodes in Autorun threads that should be in Initialize instead. Please verify recent changes and if the "
    "issue continues, shelve your changes and alert the gameplay team.";
constexpr std::string_view kExpectedMaxCalls =
    "CDeferredMethodQueue buffer has exceeded max number of calls (%llu). This is probably because of too many deferred "
    "calls from scriptnodes in Autorun threads that should be in Initialize instead. Please verify recent changes and if "
    "the issue continues, shelve your changes and alert the gameplay team.";

struct EnableCall {
  const void* self;  // `this` of the immediate call
  std::uint64_t index;
  std::uint64_t flag;
};

struct LogCall {
  std::int32_t level;
  std::int32_t channel;
  const char* format;
  std::uint64_t value;
};

struct EnqueueCall {
  const void* queue;
  const void* item;
};

struct StoreCall {
  std::size_t offset;
  std::size_t size;
};

class DeferredEnableFixture;
DeferredEnableFixture* g_active = nullptr;

void FakeEnable(void* self, std::uint64_t index, std::uint64_t flag);
void FakeWrongSlot(void* self, std::uint64_t index, std::uint64_t flag);

template <typename T>
void Put(std::byte* base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

template <typename T>
T Get(const std::byte* base, std::size_t offset) {
  T value{};
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

class DeferredEnableFixture : public ::testing::Test {
 protected:
  struct RecordingOps : body::DeferredEnableOps {
    std::int64_t MemBlockSize(void* block) override {
      g_active->block_size_calls_.push_back(block);
      const std::size_t call = g_active->block_size_calls_.size() - 1;
      return call < g_active->sizes_.size() ? g_active->sizes_[call] : kAmpleCapacity;
    }
    void* MemBlockDataPtr(void* block) override {
      g_active->data_calls_.push_back(block);
      return g_active->arena_;
    }
    int Enqueue(void* queue, void** item) override {
      g_active->enqueue_calls_.push_back({queue, *item});
      return g_active->enqueue_result_;
    }
    void WriteLog(std::int32_t level, std::int32_t channel, const char* format, std::uint64_t value) override {
      g_active->logs_.push_back({level, channel, format, value});
    }
    void Trap() override { ++g_active->traps_; }
    void* RecordThunk() override { return reinterpret_cast<void*>(kRecordThunkVa); }
    void* EnableTarget() override { return reinterpret_cast<void*>(kEnableTargetVa); }
    void RecordStore(std::byte* record, std::size_t offset, const void* src, std::size_t size) override {
      g_active->stores_.push_back({offset, size});
      std::memcpy(record + offset, src, size);
    }
  };

  void SetUp() override {
    g_active = this;
    std::memset(system_, kDecoyByte, sizeof system_);
    std::memset(decoy_space_, 0, sizeof decoy_space_);
    for (std::size_t offset = kPointerBytes; offset + kPointerBytes <= kSystemBytes; offset += kPointerBytes) {
      if (offset != kLGameSpaceOffset) StorePointer(system_, offset, decoy_space_);
    }
    std::memset(game_space_, 0, sizeof game_space_);  // zero: a wrong offset reads a small value, not a wild pointer
    std::memset(queue_state_, kDecoyByte, sizeof queue_state_);
    std::memset(arena_, kDecoyByte, sizeof arena_);
    for (auto& slot : system_vtable_) slot = reinterpret_cast<void*>(&FakeWrongSlot);
    system_vtable_[kEnableSlotIndex] = reinterpret_cast<void*>(&FakeEnable);
    StorePointer(system_, 0, system_vtable_);
    StorePointer(system_, kLGameSpaceOffset, game_space_);
    Put<std::uint32_t>(system_, kLDeferredCountOffset, kSystemDecoyCount);
    StorePointer(game_space_, kLQueueOffset, queue_state_);
    Put<std::uint64_t>(queue_state_, kLQueueCallsOffset, kFailureCalls);
    Reset(kZeroCount);
  }

  void TearDown() override { g_active = nullptr; }

  // Makes the game space and the block fresh: the count, the cursor and the arena, with no recorded call.
  void Reset(std::uint32_t count) {
    Put<std::uint32_t>(game_space_, kLDeferredCountOffset, count);
    Put<std::uint64_t>(game_space_, kLQueueCounterOffset, kCounterStart);
    std::memset(arena_, kDecoyByte, sizeof arena_);
    sizes_.clear();
    block_size_calls_.clear();
    data_calls_.clear();
    enqueue_calls_.clear();
    enable_calls_.clear();
    logs_.clear();
    stores_.clear();
    traps_ = 0;
    wrong_slot_calls_ = 0;
    enqueue_result_ = 1;
  }

  void Run(std::uint64_t index, std::uint64_t flag) {
    body::DeferredEnableComponent(system_, index, flag, ops_);
  }

  std::uint64_t Counter() const { return Get<std::uint64_t>(game_space_, kLQueueCounterOffset); }

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }

  alignas(8) std::byte system_[kSystemBytes];
  alignas(8) std::byte game_space_[kGameSpaceBytes];
  alignas(8) std::byte decoy_space_[kGameSpaceBytes];  // a valid game space at every wrong offset of the system
  alignas(8) std::byte queue_state_[kQueueStateBytes];
  alignas(8) std::byte arena_[kArenaBytes];
  void* system_vtable_[kVtableSlots];
  std::vector<std::int64_t> sizes_;
  std::vector<const void*> block_size_calls_;
  std::vector<const void*> data_calls_;
  std::vector<EnqueueCall> enqueue_calls_;
  std::vector<EnableCall> enable_calls_;
  std::vector<LogCall> logs_;
  std::vector<StoreCall> stores_;
  int traps_ = 0;
  int wrong_slot_calls_ = 0;
  int enqueue_result_ = 1;
  RecordingOps ops_;

  friend void FakeEnable(void* self, std::uint64_t index, std::uint64_t flag);
  friend void FakeWrongSlot(void* self, std::uint64_t index, std::uint64_t flag);
};

void FakeEnable(void* self, std::uint64_t index, std::uint64_t flag) {
  g_active->enable_calls_.push_back({self, index, flag});
}

void FakeWrongSlot(void* /*self*/, std::uint64_t /*index*/, std::uint64_t /*flag*/) {
  ++g_active->wrong_slot_calls_;
}

TEST_F(DeferredEnableFixture, ImmediateEnableWhenTheGameSpaceCountIsNonZero) {
  Reset(kNonZeroCount);
  Run(kIndex, kFlag);
  ASSERT_EQ(enable_calls_.size(), 1u);
  EXPECT_EQ(enable_calls_[0].self, static_cast<const void*>(system_)) << "`this` of the enable call";
  EXPECT_EQ(enable_calls_[0].index, kIndex);
  EXPECT_EQ(enable_calls_[0].flag, kFlag);
  EXPECT_EQ(Counter(), kCounterStart) << "the immediate branch takes no cursor";
  EXPECT_TRUE(enqueue_calls_.empty());
  EXPECT_TRUE(block_size_calls_.empty());
  EXPECT_TRUE(logs_.empty());
  EXPECT_EQ(traps_, 0);
  EXPECT_EQ(wrong_slot_calls_, 0);
}

TEST_F(DeferredEnableFixture, ImmediateForEveryBitOfTheCount) {
  for (std::size_t bit = 0; bit < kBitsOfIndex; ++bit) {
    Reset(static_cast<std::uint32_t>(std::uint64_t{1} << bit));
    Run(kIndex, kFlag);
    ASSERT_EQ(enable_calls_.size(), 1u) << "count bit " << bit;
    EXPECT_TRUE(enqueue_calls_.empty()) << "count bit " << bit;
  }
}

TEST_F(DeferredEnableFixture, DeferredWhenTheGameSpaceCountIsZeroQueuesOneRecord) {
  Reset(kZeroCount);
  Run(kIndex, kFlag);
  EXPECT_TRUE(enable_calls_.empty()) << "the deferred branch calls no enable now";
  EXPECT_EQ(Counter(), kCounterStart + kRecordBytes) << "the cursor moves by one record";
  ASSERT_EQ(block_size_calls_.size(), kCallsPerEnqueue);
  EXPECT_EQ(block_size_calls_[0], static_cast<const void*>(game_space_ + kLBlockOffset));
  ASSERT_EQ(data_calls_.size(), kCallsPerEnqueue);
  EXPECT_EQ(data_calls_[0], static_cast<const void*>(game_space_ + kLBlockOffset)) << "the data pointer is taken from the block";
  ASSERT_EQ(enqueue_calls_.size(), 1u);
  EXPECT_EQ(enqueue_calls_[0].queue, static_cast<const void*>(game_space_ + kLQueueOffset));
  EXPECT_EQ(enqueue_calls_[0].item, static_cast<const void*>(arena_ + kCounterStart));
  EXPECT_TRUE(logs_.empty());
  EXPECT_EQ(traps_, 0);
}

TEST_F(DeferredEnableFixture, RecordFieldsAreWrittenAtTheirOffsets) {
  Reset(kZeroCount);
  Run(kIndex, kFlag);
  const std::byte* record = arena_ + kCounterStart;
  EXPECT_EQ(Get<std::uint64_t>(record, kLRecordThunkOffset), kRecordThunkVa) << "the record's first qword: the thunk address";
  EXPECT_EQ(Get<std::uint64_t>(record, kLRecordSystemOffset),
            static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(system_))) << "the system at +0x8";
  EXPECT_EQ(Get<std::uint64_t>(record, kLRecordCalleeOffset), kEnableTargetVa) << "the trampoline at +0x10";
  EXPECT_EQ(Get<std::uint64_t>(record, kLRecordZeroOffset), 0u) << "+0x18 is zero";
  EXPECT_EQ(Get<std::uint32_t>(record, kLRecordLowWordOffset), 0u) << "the low dword at +0x20 is zero";
  EXPECT_EQ(Get<std::uint32_t>(record, kLRecordIndexOffset), kIndex) << "the index at +0x28";
  EXPECT_EQ(Get<std::uint16_t>(record, kLRecordFlagOffset), kFlag) << "the flag at +0x2c";
  EXPECT_EQ(Get<std::uint8_t>(record, kByteRecordTail), kDecoyByte) << "the flag is a word: byte +0x2e stays";
  EXPECT_EQ(Get<std::uint8_t>(record, kByteRecordTail + 1), kDecoyByte) << "the flag is a word: byte +0x2f stays";
  EXPECT_EQ(Get<std::uint8_t>(record, kByteAfterRecord), kDecoyByte) << "nothing past the record is written";
}

TEST_F(DeferredEnableFixture, IndexBitsAreStoredExhaustively) {
  for (std::size_t bit = 0; bit < kBitsOfIndex; ++bit) {
    Reset(kZeroCount);
    const auto index = static_cast<std::uint32_t>(std::uint64_t{1} << bit);
    Run(index, kFlag);
    EXPECT_EQ(Get<std::uint32_t>(arena_ + kCounterStart, kLRecordIndexOffset), index) << "index bit " << bit;
  }
}

TEST_F(DeferredEnableFixture, FlagBitsAreStoredExhaustively) {
  for (std::size_t bit = 0; bit < kBitsOfFlag; ++bit) {
    Reset(kZeroCount);
    const auto flag = static_cast<std::uint16_t>(std::uint16_t{1} << bit);
    Run(kIndex, flag);
    EXPECT_EQ(Get<std::uint16_t>(arena_ + kCounterStart, kLRecordFlagOffset), flag) << "flag bit " << bit;
  }
}

TEST_F(DeferredEnableFixture, RecordsAreContiguousAtTheCursor) {
  Reset(kZeroCount);
  Run(kIndex, kFlag);
  Run(kIndex, kFlag);
  ASSERT_EQ(enqueue_calls_.size(), kTwoRecords);
  EXPECT_EQ(enqueue_calls_[0].item, static_cast<const void*>(arena_ + kCounterStart));
  EXPECT_EQ(enqueue_calls_[1].item, static_cast<const void*>(arena_ + kCounterStart + kRecordBytes));
  EXPECT_EQ(Counter(), kCounterStart + kTwoRecords * kRecordBytes);
}

TEST_F(DeferredEnableFixture, ExactlyFullBlockStillQueues) {
  Reset(kZeroCount);
  sizes_ = {static_cast<std::int64_t>(kCounterStart + kRecordBytes)};
  Run(kIndex, kFlag);
  EXPECT_EQ(enqueue_calls_.size(), 1u) << "old + one record equal to the size is in bounds";
  EXPECT_TRUE(logs_.empty());
  EXPECT_EQ(traps_, 0);
}

TEST_F(DeferredEnableFixture, OneByteShortOfARecordIsOutOfSpace) {
  Reset(kZeroCount);
  sizes_ = {static_cast<std::int64_t>(kCounterStart + kRefusalOffset)};
  Run(kIndex, kFlag);
  EXPECT_TRUE(enqueue_calls_.empty());
  EXPECT_EQ(logs_.size(), 1u);
  EXPECT_EQ(traps_, 1);
  EXPECT_EQ(Counter(), kCounterStart + kRecordBytes) << "the cursor moved before the check, as the stock does";
  EXPECT_EQ(Get<std::uint8_t>(arena_ + kCounterStart, 0), kDecoyByte) << "no record is written";
}

TEST_F(DeferredEnableFixture, OutOfSpaceLogsTheSecondSizeReadAtErrorLevel) {
  Reset(kZeroCount);
  const auto first = static_cast<std::int64_t>(kCounterStart + kSmallCapacityGap);
  sizes_ = {first, first + kAgainDistance};
  Run(kIndex, kFlag);
  ASSERT_EQ(block_size_calls_.size(), kCapacityCallsOnRefusal);
  EXPECT_EQ(block_size_calls_[1], static_cast<const void*>(game_space_ + kLBlockOffset)) << "the second size read takes the block";
  ASSERT_EQ(logs_.size(), 1u);
  EXPECT_EQ(logs_[0].level, kErrorLevel);
  EXPECT_EQ(logs_[0].channel, kErrorChannel);
  EXPECT_EQ(logs_[0].value, static_cast<std::uint64_t>(first + kAgainDistance)) << "the value is the second read";
  EXPECT_EQ(std::string_view(logs_[0].format), kExpectedOutOfSpace) << "the whole message, word for word";
  EXPECT_EQ(traps_, 1);
}

TEST_F(DeferredEnableFixture, EnqueueFailureLogsTheCallCountAndTraps) {
  Reset(kZeroCount);
  enqueue_result_ = 0;
  Run(kIndex, kFlag);
  ASSERT_EQ(logs_.size(), 1u);
  EXPECT_EQ(logs_[0].level, kErrorLevel);
  EXPECT_EQ(logs_[0].channel, kErrorChannel);
  EXPECT_EQ(logs_[0].value, kFailureCalls) << "[[game space+0x180]+0xc0]";
  EXPECT_EQ(std::string_view(logs_[0].format), kExpectedMaxCalls) << "the whole message, word for word";
  EXPECT_EQ(traps_, 1);
  EXPECT_EQ(Get<std::uint8_t>(arena_ + kCounterStart, 0), kDecoyByte) << "no record is written on a failed enqueue";
  EXPECT_EQ(Counter(), kCounterStart + kRecordBytes);
}

TEST_F(DeferredEnableFixture, EnableTargetAndVtableSlotAreTheOnesTheHeaderRecords) {
  EXPECT_EQ(dk::kEnableTail, kEnableTargetVa);
  EXPECT_EQ(dk::kEnableVtableOffset, kLEnableSlot);
  EXPECT_EQ(dk::kDeferredComponentCall.va, kDeferredCallVa);
}

TEST_F(DeferredEnableFixture, LayoutConstantsAreTheDisassemblysOffsets) {
  EXPECT_EQ(body::kGameSpaceOffset, kLGameSpaceOffset);
  EXPECT_EQ(body::kDeferredCountOffset, kLDeferredCountOffset);
  EXPECT_EQ(body::kQueueCounterOffset, kLQueueCounterOffset);
  EXPECT_EQ(body::kBlockOffset, kLBlockOffset);
  EXPECT_EQ(body::kQueueOffset, kLQueueOffset);
  EXPECT_EQ(body::kQueueCallsOffset, kLQueueCallsOffset);
  EXPECT_EQ(body::kEnableSlot, kLEnableSlot);
  EXPECT_EQ(body::kRecordThunkOffset, kLRecordThunkOffset);
  EXPECT_EQ(body::kRecordSystemOffset, kLRecordSystemOffset);
  EXPECT_EQ(body::kRecordCalleeOffset, kLRecordCalleeOffset);
  EXPECT_EQ(body::kRecordZeroOffset, kLRecordZeroOffset);
  EXPECT_EQ(body::kRecordLowWordOffset, kLRecordLowWordOffset);
  EXPECT_EQ(body::kRecordIndexOffset, kLRecordIndexOffset);
  EXPECT_EQ(body::kRecordFlagOffset, kLRecordFlagOffset);
}

TEST_F(DeferredEnableFixture, NegativeBlockSizeIsRefusedAsTheStockSignedCompareRefusesIt) {
  Reset(kZeroCount);
  sizes_ = {kNegativeSize, kNegativeSize};  // the compare's read and the log's read
  Run(kIndex, kFlag);
  EXPECT_TRUE(enqueue_calls_.empty()) << "a negative block size is below old + one record";
  ASSERT_EQ(logs_.size(), 1u);
  EXPECT_EQ(logs_[0].value, static_cast<std::uint64_t>(kNegativeSize));
  EXPECT_EQ(traps_, 1);
}

TEST_F(DeferredEnableFixture, CursorKeepsItsHighDwordThroughTheXaddAndTheCheck) {
  Reset(kZeroCount);
  Put<std::uint64_t>(game_space_, kLQueueCounterOffset, kHighCursor);
  sizes_ = {kRefusedSize, kRefusedSize};  // the compare's read and the log's read
  Run(kIndex, kFlag);
  EXPECT_TRUE(enqueue_calls_.empty()) << "old + one record is past a 4 KiB block";
  ASSERT_EQ(logs_.size(), 1u);
  EXPECT_EQ(logs_[0].value, static_cast<std::uint64_t>(kRefusedSize));
  EXPECT_EQ(Counter(), kHighCursor + kRecordBytes) << "the XADD adds the record to all 64 bits";
  EXPECT_EQ(traps_, 1);
}

TEST_F(DeferredEnableFixture, RecordStoresRunInTheStockOrder) {
  Reset(kZeroCount);
  Run(kIndex, kFlag);
  // The stock (0x14016016d..0x14016018b): +0x00 (MOV [RDI],RAX), then +0x10 and +0x18 as one 16-byte store (MOVUPS at
  // 0x140160170), then +0x28, +0x20, +0x08, +0x2c. A consumer on another thread that sees the queued record sees these
  // writes in this order.
  const std::vector<StoreCall> expected = {
      {kLRecordThunkOffset, sizeof(void*)},
      {kLRecordCalleeOffset, kCalleeAndZeroBytes},
      {kLRecordIndexOffset, sizeof(std::uint32_t)},
      {kLRecordLowWordOffset, sizeof(std::uint64_t)},
      {kLRecordSystemOffset, sizeof(void*)},
      {kLRecordFlagOffset, sizeof(std::uint16_t)},
  };
  ASSERT_EQ(stores_.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(stores_[i].offset, expected[i].offset) << "store " << i << " offset";
    EXPECT_EQ(stores_[i].size, expected[i].size) << "store " << i << " size";
  }
}

TEST_F(DeferredEnableFixture, LowWordAndHighDwordAreZeroed) {
  Reset(kZeroCount);
  Run(kIndex, kFlag);
  EXPECT_EQ(Get<std::uint64_t>(arena_ + kCounterStart, kLRecordLowWordOffset), 0u)
      << "the 8 bytes at +0x20 are zero: the stock's high dword is uninitialised stack, and this body writes no stack word";
}

TEST_F(DeferredEnableFixture, ImmediateEnablePassesTheFullRegisterValues) {
  Reset(kNonZeroCount);
  Run(kWideIndex, kWideFlag);
  ASSERT_EQ(enable_calls_.size(), 1u);
  EXPECT_EQ(enable_calls_[0].index, kWideIndex) << "the caller's RDX, all 64 bits, as the stock's tail jump passes it";
  EXPECT_EQ(enable_calls_[0].flag, kWideFlag) << "the caller's R8, all 64 bits, as the stock's tail jump passes it";
}

TEST_F(DeferredEnableFixture, DeferredRecordTakesTheLowBitsOfTheRegisters) {
  Reset(kZeroCount);
  Run(kWideIndex, kWideFlag);
  EXPECT_EQ(Get<std::uint32_t>(arena_ + kCounterStart, kLRecordIndexOffset), static_cast<std::uint32_t>(kWideIndex));
  EXPECT_EQ(Get<std::uint16_t>(arena_ + kCounterStart, kLRecordFlagOffset), static_cast<std::uint16_t>(kWideFlag));
}

}  // namespace
