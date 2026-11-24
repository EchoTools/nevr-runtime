// test_capture_volume_set_possession: the proven body of CR15NetCaptureVolumeCS::SetPossession
// (src/combat/capture_volume/cr15_net_capture_volume_cs_set_possession.cpp), run on fake objects laid out at the offsets the body
// reads and writes. The body is included, not linked, so its inline EmitOnPossessionChanged is instantiated in this translation unit.
// Every game call the body makes is defined below and appends to g_order, in call order, with its receiver and its arguments, each
// held in its own variable. The cases assert that order and those values.
//
// The offsets are literals in this file, with their source in the comment beside each: the body's own struct declarations are not
// used to check the body. The object is a byte buffer: the vtable pointer at +0x0, the space at +0x80, the sparse table at +0xd0 and
// the record array at +0x100. Records are 0x50 bytes; the flags are the u16 at +0x40 (bit 2 is replicate, the body's own comment),
// the u16 pad at +0x42 and the int16 possession at +0x44.
//
// Every word a mutated offset or index could read is a real, valid location: the sparse table is larger than the unmasked handle
// value (so a read without the 0xffff mask lands on a decoy entry, not past the buffer), the records near the real one hold their own
// patterns, the space at +0x88 is a decoy, and the vtable's neighbouring slots are decoys that record their own call.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "combat/capture_volume/cr15_net_capture_volume_cs_set_possession.cpp"

namespace {

// Object offsets (the body's CR15NetCaptureVolumeCS fields: vtbl_, space_, sparse_, data_).
constexpr std::size_t kVtblOffset = 0x0;
constexpr std::size_t kSpaceOffset = 0x80;
constexpr std::size_t kDecoySpaceOffset = 0x88;
constexpr std::size_t kSparseOffset = 0xd0;
constexpr std::size_t kDataOffset = 0x100;
// The object's bytes: data_ is the last field of the body's layout (8 bytes at +0x100); 0x118 keeps the words a moved field could
// read (up to +0x10 past it) inside the buffer.
constexpr std::size_t kObjectBytes = 0x118;

// The component link slot: the vtable offset the body calls, 0x1e0 bytes in. Its neighbours (0x1d8, 0x1e8) are decoys: the default fill.
constexpr std::size_t kLinkSlotOffset = 0x1e0;
constexpr std::size_t kSlotBytes = sizeof(void *);
constexpr std::size_t kVtableSlots = 0x200 / kSlotBytes;  // every slot the body or its neighbours can name

// The record: 0x50 bytes, flags at +0x40 (u16), pad at +0x42 (u16), possession at +0x44 (int16), tail at +0x46 to 0x50.
constexpr std::size_t kRecordBytes = 0x50;
constexpr std::size_t kFlagsOffset = 0x40;
constexpr std::size_t kFlagsEnd = 0x42;
constexpr std::size_t kPossessionOffset = 0x44;
constexpr std::size_t kPossessionEnd = 0x46;
// The record array is larger than the largest dense index any case names (kHighDenseRecord, 0x8107): a read of the dense index
// narrowed to one byte, or of a high bit dropped, lands on a record the case did not write, and the case fails by name.
constexpr std::size_t kRecordCount = 0x8110;
constexpr std::size_t kRealRecord = 3;        // the dense index the real handle's sparse entry names
constexpr std::size_t kUnmaskedRecord = 7;    // a decoy: the sparse entry at the handle's unmasked value names it
constexpr std::size_t kLeftRecord = 9;        // a decoy: the sparse entry one below the handle's index
constexpr std::size_t kRightRecord = 11;      // a decoy: the sparse entry one above the handle's index

// The handle: generation 1 in its high 16 bits, index 5 in its low 16. The sparse entry for index 5 carries generation 2 above
// the dense index 3, which is what the body must read the low 16 bits of.
constexpr std::uint32_t kGenerationShift = 16;
constexpr std::uint32_t kHandleGeneration = 0x1;
constexpr std::uint32_t kHandleIndex = 0x5;
constexpr std::uint32_t kHandleValue = (kHandleGeneration << kGenerationShift) | kHandleIndex;  // 0x10005
constexpr std::uint32_t kEntryGeneration = 0x2;
// Covers kPerBitHandleValue (0x1ffff), the largest value any case reads: a mask that keeps bit 16 reads inside the table.
constexpr std::size_t kSparseEntries = 0x20010;
constexpr std::uint16_t kReplicateBit = 0x4;     // bit 2 of the flags word

// The wide handle: index 0x8105 (bit 15 set, bit 8 set, bit 2 set), generation 1. Its own sparse entry names kWideRecord, which is
// neither the real record nor record 0. Each narrower mask reads a decoy: 0xff reads index 0x05 (the real entry, record 3),
// 0x7fff reads index 0x0105 (kWideNarrowRecord), 0xfffe reads index 0x8104 (kWideLowNeighbourRecord), the unmasked value reads
// kWideUnmaskedRecord, and the generation half of the entry names record 2.
constexpr std::uint32_t kWideIndex = 0x8105;
constexpr std::uint32_t kWideHandleValue = (kHandleGeneration << kGenerationShift) | kWideIndex;  // 0x18105
constexpr std::uint32_t kWideNarrowIndex = 0x0105;  // kWideIndex with bit 15 cleared: the index the 0x7fff mask reads
constexpr std::size_t kWideRecord = 6;
constexpr std::size_t kWideLowNeighbourRecord = 7;   // sparse[kWideIndex - 1]
constexpr std::size_t kWideHighNeighbourRecord = 8;  // sparse[kWideIndex + 1]
constexpr std::size_t kWideNarrowRecord = 10;        // sparse[kWideNarrowIndex]
constexpr std::size_t kWideUnmaskedRecord = 11;      // sparse[kWideHandleValue]

// The zero-dense handle: index 0x7, generation 1, whose entry names dense index 0. Record 0 is the real record here; record 1 is
// the one a body that replaces dense 0 with 1 would write. Its neighbour at index 0x8 names kLeftRecord.
constexpr std::uint32_t kZeroIndex = 0x7;
constexpr std::uint32_t kZeroHandleValue = (kHandleGeneration << kGenerationShift) | kZeroIndex;  // 0x10007
constexpr std::size_t kZeroDenseRecord = 0;

// The per-bit handle: index 0xffff, every bit of the 16-bit mask set. Its own entry names kPerBitRecord. Clearing bit k of the mask
// reads sparse[0xffff ^ (1 << k)], which names kPerBitDecoyBase + k; the unmasked value reads kPerBitUnmaskedRecord; the mask 0x8fff
// (three bits cleared at once) reads kMaskSmashedRecord. Every one of those is a different record.
constexpr std::uint32_t kMaskBits = 16;
constexpr std::uint32_t kPerBitIndex = 0xffff;
constexpr std::uint32_t kPerBitHandleValue = (kHandleGeneration << kGenerationShift) | kPerBitIndex;  // 0x1ffff
constexpr std::uint32_t kPerBitUnmaskedValue = kPerBitHandleValue;
constexpr std::size_t kPerBitRecord = 0x0200;
constexpr std::size_t kPerBitDecoyBase = 0x0300;  // records 0x300 to 0x30f, one per cleared bit
constexpr std::size_t kPerBitUnmaskedRecord = 0x0310;
constexpr std::uint32_t kMaskSmashedIndex = 0x8fff;
constexpr std::size_t kMaskSmashedRecord = 0x0311;

// The dense-high handle: index 0x9, whose entry names dense index 0x8107 (bit 15 and bit 8 set, low byte 0x07). A dense index read
// one byte wide reads record 0x07 instead.
constexpr std::uint32_t kDenseHighIndex = 0x9;
constexpr std::uint32_t kDenseHighHandleValue = (kHandleGeneration << kGenerationShift) | kDenseHighIndex;
constexpr std::size_t kHighDenseRecord = 0x8107;

// Seed values.
constexpr std::uint16_t kSeedFlags = 0x0a01;            // bit 2 clear
constexpr std::uint16_t kSeedFlagsReplicateSet = 0x0a04;  // bit 2 already set
constexpr std::uint16_t kSeedFlagsAllBits = 0xfffb;     // every bit but replicate set
constexpr std::int16_t kSeedPossession = 0x0055;
constexpr std::int16_t kStatusAlpha = 0x0002;
constexpr std::int16_t kStatusNegative = -0x0002;
constexpr unsigned int kPatternBase = 0x30;
constexpr unsigned int kPatternRecordStride = 0x07;

// The event symbol the body reads from DAT_02cb195a, and the values the fakes return and the body must pass on.
constexpr std::uint64_t kPossessionEvent = 0xea580f491680c6e0ULL;
constexpr std::uint64_t kActorFromFirst = 0x0a0a0a0a0a0a0a01ULL;
constexpr std::uint64_t kIdFromFirst = 0x0b0b0b0b0b0b0b02ULL;
constexpr std::uint64_t kActorFromSecond = 0x0c0c0c0c0c0c0c03ULL;
constexpr std::uint64_t kIdFromSecond = 0x0d0d0d0d0d0d0d04ULL;
constexpr std::uint64_t kDecoyActor = 0x0e0e0e0e0e0e0e05ULL;
constexpr std::uint64_t kDecoyId = 0x0f0f0f0f0f0f0f06ULL;
constexpr unsigned int kSendFlags = 1;  // the body's last SendComponentEventGlobal argument
constexpr std::size_t kFirstLinkCall = 1;
constexpr std::size_t kLinkCallCount = 2;  // the body makes two link calls: the actor link and the param link

enum Call : unsigned char { kLinkCall, kDecoyCall, kSendCall };

struct LinkCall {
  const void *self;
  std::uint32_t handle;
  std::int16_t possession_seen;  // the real record's possession at the moment of the call
  std::uint16_t flags_seen;      // the real record's flags at the moment of the call
};

struct SendCall {
  const void *space;
  std::uint64_t event;
  std::uint64_t actor;
  std::uint64_t param;
  unsigned int flags;
};

std::vector<Call> g_order;
std::vector<LinkCall> g_link_calls;
std::vector<SendCall> g_sends;
std::size_t g_decoy_calls = 0;
const unsigned char *g_watched_record = nullptr;

NRadEngine::CncaGameSpace g_space_a;
NRadEngine::CncaGameSpace g_space_b;

}  // namespace

// The body reads its event from DAT_02cb195a & ~7. DAT_02cb195a is an alias, made in assembly, of g_symbol_storage plus
// kSymbolMisalignment: 0xa bytes past a 16-byte boundary, the real symbol's own offset in its block (DAT_02cb195a & 0xf). The mask
// ~7 moves the address to g_symbol_storage + 8, where the event sits. A mask of ~15 moves it to g_symbol_storage + 0, which holds
// kSixteenAlignedWord, another nonzero value. A mask of ~0 reads the misaligned word at +0xa, whose last two bytes (+0x10 and +0x11)
// hold kSymbolTailByte, so it cannot equal the event either. A mask of ~3 also lands on +8 at this offset (0xa & ~3 == 8), as it
// does at the real address, so no case here can tell ~3 from ~7.
constexpr std::size_t kSymbolStorageBytes = 0x20, kBlobAlignment = 16;
constexpr std::size_t kSymbolMisalignment = 0xa;
constexpr std::size_t kEventWordOffset = 0x8;      // kSymbolMisalignment & ~7
constexpr std::size_t kSixteenAlignedOffset = 0x0;  // kSymbolMisalignment & ~15
constexpr std::size_t kSymbolTailOffset = 0x10;     // the first byte of the misaligned word past the event word
constexpr std::size_t kSymbolTailBytes = 2;         // +0x10 and +0x11: the misaligned word's last two bytes
constexpr std::uint64_t kSixteenAlignedWord = 0x1717171717171707ULL;
constexpr unsigned char kSymbolTailByte = 0xaa;
alignas(kBlobAlignment) unsigned char g_symbol_storage[kSymbolStorageBytes];

namespace {

// Emitted as a used function so the assembler sees the alias; the offset is a named constant, passed as an "i" operand.
__attribute__((used)) void DefineSymbolAlias() {
  asm(".globl DAT_02cb195a\n\t.set DAT_02cb195a, g_symbol_storage + %c0"
      :
      : "i"(kSymbolMisalignment));
}

}  // namespace

namespace {

template <class T>
void Put(unsigned char *base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

std::uint16_t ReadU16(const unsigned char *base, std::size_t offset) {
  std::uint16_t value = 0;
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

std::int16_t ReadI16(const unsigned char *base, std::size_t offset) {
  std::int16_t value = 0;
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

// The vtable slot the body calls. It records its receiver and the handle as given, and the real record's state at the call.
// The first call returns the actor link and the second the param link: the body reads .actor from the first and .id from the second.
NRadEngine::SComponentLink FakeComponentLink(const NRadEngine::NRadGame::CR15NetCaptureVolumeCS *self,
                                             NRadEngine::SCompactPoolHandle handle) {
  g_order.push_back(kLinkCall);
  g_link_calls.push_back(LinkCall{self, handle.value, ReadI16(g_watched_record, kPossessionOffset),
                                  ReadU16(g_watched_record, kFlagsOffset)});
  if (g_link_calls.size() == kFirstLinkCall) {
    return NRadEngine::SComponentLink{kActorFromFirst, kIdFromFirst};
  }
  return NRadEngine::SComponentLink{kActorFromSecond, kIdFromSecond};
}

// Every other vtable slot: it records that a wrong slot was called, and returns values no case expects.
NRadEngine::SComponentLink DecoyComponentLink(const NRadEngine::NRadGame::CR15NetCaptureVolumeCS *,
                                              NRadEngine::SCompactPoolHandle) {
  g_order.push_back(kDecoyCall);
  ++g_decoy_calls;
  return NRadEngine::SComponentLink{kDecoyActor, kDecoyId};
}

}  // namespace

// The game call the body makes last: the event and the actors, with the receiver in its own variable.
void NRadEngine::CncaGameSpace::SendComponentEventGlobal(NRadEngine::CSymbol64 event, NRadEngine::SActor actor,
                                                         NRadEngine::CSymbol64 param, unsigned int flags) {
  g_order.push_back(kSendCall);
  g_sends.push_back(SendCall{this, event.value, actor.value, param.value, flags});
}

namespace {

class CaptureVolumeSetPossession : public ::testing::Test {
 protected:
  void SetUp() override {
    g_order.clear();
    g_link_calls.clear();
    g_sends.clear();
    g_decoy_calls = 0;

    std::memset(g_symbol_storage, 0, sizeof g_symbol_storage);
    std::memcpy(g_symbol_storage + kSixteenAlignedOffset, &kSixteenAlignedWord, sizeof kSixteenAlignedWord);
    std::memcpy(g_symbol_storage + kEventWordOffset, &kPossessionEvent, sizeof kPossessionEvent);
    for (std::size_t i = kSymbolTailOffset; i < kSymbolTailOffset + kSymbolTailBytes; ++i) {
      g_symbol_storage[i] = kSymbolTailByte;
    }

    void *decoy = reinterpret_cast<void *>(&DecoyComponentLink);
    for (std::size_t slot = 0; slot < kVtableSlots; ++slot) {
      vtable_[slot] = decoy;
    }
    vtable_[kLinkSlotOffset / kSlotBytes] = reinterpret_cast<void *>(&FakeComponentLink);

    std::memset(object_.data(), 0, object_.size());
    // Every pointer word the object holds is valid: a mutated offset that reads a word the case did not set (a sparse table
    // moved by one word, say) reads the decoy block, and the case then fails by name instead of faulting.
    decoy_block_.assign(kSparseEntries, 0);
    for (std::size_t offset = kVtblOffset + kSlotBytes; offset < kObjectBytes; offset += kSlotBytes) {
      Put(object_.data(), offset, decoy_block_.data());
    }
    void *const *table = vtable_;
    Put(object_.data(), kVtblOffset, table);
    NRadEngine::CncaGameSpace *space = &g_space_a;
    NRadEngine::CncaGameSpace *decoy_space = &g_space_b;
    Put(object_.data(), kSpaceOffset, space);
    Put(object_.data(), kDecoySpaceOffset, decoy_space);

    // Sparse entries: the real one (index 5, generation 2, dense 3); its neighbours (dense 9 and 11); the unmasked handle value
    // (dense 7). Everything else is zero: dense 0, generation 0.
    sparse_.assign(kSparseEntries, 0);
    sparse_[kHandleIndex] = (kEntryGeneration << kGenerationShift) | static_cast<std::uint32_t>(kRealRecord);
    sparse_[kHandleIndex - 1] = static_cast<std::uint32_t>(kLeftRecord);
    sparse_[kHandleIndex + 1] = static_cast<std::uint32_t>(kRightRecord);
    sparse_[kHandleValue] = static_cast<std::uint32_t>(kUnmaskedRecord);
    Put(object_.data(), kSparseOffset, sparse_.data());

    // Records: each byte patterned by its record and offset, then the flags and possession of every record seeded.
    records_.resize(kRecordCount * kRecordBytes);
    for (std::size_t record = 0; record < kRecordCount; ++record) {
      for (std::size_t j = 0; j < kRecordBytes; ++j) {
        records_[record * kRecordBytes + j] =
            static_cast<unsigned char>(kPatternBase + record * kPatternRecordStride + j);
      }
      Put(records_.data(), record * kRecordBytes + kFlagsOffset, kSeedFlags);
      Put(records_.data(), record * kRecordBytes + kPossessionOffset, kSeedPossession);
    }
    Put(object_.data(), kDataOffset, records_.data());
    g_watched_record = records_.data() + kRealRecord * kRecordBytes;
    seed_ = records_;

    cs_ = reinterpret_cast<NRadEngine::NRadGame::CR15NetCaptureVolumeCS *>(object_.data());
  }

  // Replaces the real record's flags word, before the call, in both the live copy and the snapshot.
  void SeedRealFlags(std::uint16_t flags) {
    Put(records_.data(), kRealRecord * kRecordBytes + kFlagsOffset, flags);
    seed_ = records_;
  }

  void RunSetPossessionOn(std::uint32_t handle, std::int16_t status) {
    cs_->SetPossession(NRadEngine::SCompactPoolHandle{handle},
                       static_cast<NRadEngine::NRadGame::ECapturePossessionStatus>(status));
  }

  void RunSetPossession(std::int16_t status) { RunSetPossessionOn(kHandleValue, status); }

  // Every record other than the target is unchanged, and the target changes only in its flags and possession.
  void ExpectOnlyRecordFieldsChanged(std::size_t target, std::uint16_t flags, std::int16_t possession) {
    const unsigned char *after = records_.data() + target * kRecordBytes;
    const unsigned char *before = seed_.data() + target * kRecordBytes;
    EXPECT_EQ(ReadU16(after, kFlagsOffset), flags) << "record " << target << " flags";
    EXPECT_EQ(ReadI16(after, kPossessionOffset), possession) << "record " << target << " possession";
    for (std::size_t j = 0; j < kRecordBytes; ++j) {
      const bool written = (j >= kFlagsOffset && j < kFlagsEnd) || (j >= kPossessionOffset && j < kPossessionEnd);
      if (!written) {
        EXPECT_EQ(after[j], before[j]) << "record " << target << " byte " << j << " changed";
      }
    }
    for (std::size_t record = 0; record < kRecordCount; ++record) {
      if (record == target) {
        continue;
      }
      EXPECT_EQ(std::memcmp(records_.data() + record * kRecordBytes, seed_.data() + record * kRecordBytes, kRecordBytes), 0)
          << "record " << record << " changed";
    }
  }

  void ExpectOnlyRealRecordFieldsChanged(std::uint16_t flags, std::int16_t possession) {
    ExpectOnlyRecordFieldsChanged(kRealRecord, flags, possession);
  }

  void ExpectNoDecoyCall() const { EXPECT_EQ(g_decoy_calls, 0U) << "a vtable slot other than the link slot was called"; }

  alignas(kBlobAlignment) std::array<unsigned char, kObjectBytes> object_{};
  void *vtable_[kVtableSlots] = {};
  std::vector<std::uint32_t> sparse_;
  std::vector<std::uint32_t> decoy_block_;
  std::vector<unsigned char> records_;
  std::vector<unsigned char> seed_;
  NRadEngine::NRadGame::CR15NetCaptureVolumeCS *cs_ = nullptr;
};

TEST_F(CaptureVolumeSetPossession, WideIndexReadsItsOwnEntryAndRecord) {
  // Bit 15 and bit 8 are both set in kWideIndex: a mask narrower than 0xffff, or one that drops bit 15, reads a decoy entry.
  sparse_[kWideIndex] = (kEntryGeneration << kGenerationShift) | static_cast<std::uint32_t>(kWideRecord);
  sparse_[kWideIndex - 1] = static_cast<std::uint32_t>(kWideLowNeighbourRecord);
  sparse_[kWideIndex + 1] = static_cast<std::uint32_t>(kWideHighNeighbourRecord);
  sparse_[kWideNarrowIndex] = static_cast<std::uint32_t>(kWideNarrowRecord);
  sparse_[kWideHandleValue] = static_cast<std::uint32_t>(kWideUnmaskedRecord);
  RunSetPossessionOn(kWideHandleValue, kStatusAlpha);
  ExpectOnlyRecordFieldsChanged(kWideRecord, static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
  ASSERT_EQ(g_link_calls.size(), kLinkCallCount);
  EXPECT_EQ(g_link_calls[0].handle, kWideHandleValue) << "first link call handle";
}

TEST_F(CaptureVolumeSetPossession, ZeroDenseIndexIsARealRecord) {
  // The entry names dense index 0: the body writes record 0, not record 1 (a body that treats 0 as "use 1" writes record 1).
  sparse_[kZeroIndex] = (kEntryGeneration << kGenerationShift) | static_cast<std::uint32_t>(kZeroDenseRecord);
  sparse_[kZeroIndex + 1] = static_cast<std::uint32_t>(kLeftRecord);
  RunSetPossessionOn(kZeroHandleValue, kStatusAlpha);
  ExpectOnlyRecordFieldsChanged(kZeroDenseRecord, static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, WritesStatusAndReplicateBitIntoTheHandlesRecord) {
  RunSetPossession(kStatusAlpha);
  ExpectOnlyRealRecordFieldsChanged(static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, ReplicateBitAlreadySetKeepsTheFlagsAsTheyAre) {
  SeedRealFlags(kSeedFlagsReplicateSet);
  RunSetPossession(kStatusAlpha);
  ExpectOnlyRealRecordFieldsChanged(kSeedFlagsReplicateSet, kStatusAlpha);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, SettingReplicateKeepsEveryOtherFlagBit) {
  SeedRealFlags(kSeedFlagsAllBits);
  RunSetPossession(kStatusAlpha);
  ExpectOnlyRealRecordFieldsChanged(static_cast<std::uint16_t>(kSeedFlagsAllBits | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, StoresANegativeStatusAsASigned16BitPossession) {
  RunSetPossession(kStatusNegative);
  ExpectOnlyRealRecordFieldsChanged(static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusNegative);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, LookupTakesOnlyTheHandlesLowSixteenBits) {
  // The unmasked value (0x10005) names record 7 and the generation half of the real entry names record 2; the real record is 3.
  RunSetPossession(kStatusAlpha);
  ExpectOnlyRealRecordFieldsChanged(static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
}

TEST_F(CaptureVolumeSetPossession, LookupDoesNotReadTheEntriesNextToTheHandle) {
  // The entries at index 4 and 6 name records 9 and 11: a read one index off changes one of them.
  RunSetPossession(kStatusAlpha);
  ExpectOnlyRealRecordFieldsChanged(static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
}

TEST_F(CaptureVolumeSetPossession, ComponentLinkIsReadFromTheLinkSlotAndNoOther) {
  RunSetPossession(kStatusAlpha);
  EXPECT_EQ(g_link_calls.size(), kLinkCallCount);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, BothLinkCallsAreMadeOnTheObjectWithTheHandle) {
  RunSetPossession(kStatusAlpha);
  ASSERT_EQ(g_link_calls.size(), kLinkCallCount);
  EXPECT_EQ(g_link_calls[0].self, static_cast<const void *>(object_.data())) << "first link call receiver";
  EXPECT_EQ(g_link_calls[1].self, static_cast<const void *>(object_.data())) << "second link call receiver";
  EXPECT_EQ(g_link_calls[0].handle, kHandleValue) << "first link call handle";
  EXPECT_EQ(g_link_calls[1].handle, kHandleValue) << "second link call handle";
}

TEST_F(CaptureVolumeSetPossession, ActorIsTheFirstLinksActorAndParamIsTheSecondLinksId) {
  RunSetPossession(kStatusAlpha);
  ASSERT_EQ(g_sends.size(), 1U);
  EXPECT_EQ(g_sends[0].actor, kActorFromFirst) << "actor argument";
  EXPECT_EQ(g_sends[0].param, kIdFromSecond) << "param argument";
}

TEST_F(CaptureVolumeSetPossession, EventSymbolIsReadFromTheDataSymbol) {
  RunSetPossession(kStatusAlpha);
  ASSERT_EQ(g_sends.size(), 1U);
  EXPECT_EQ(g_sends[0].event, kPossessionEvent);
  EXPECT_NE(g_sends[0].event, kSixteenAlignedWord) << "the event was read at DAT_02cb195a & ~15";
}

TEST_F(CaptureVolumeSetPossession, SendGoesToTheSpaceAtOffsetEightyWithFlagsOne) {
  RunSetPossession(kStatusAlpha);
  ASSERT_EQ(g_sends.size(), 1U);
  EXPECT_EQ(g_sends[0].space, static_cast<const void *>(&g_space_a)) << "space receiver";
  EXPECT_NE(g_sends[0].space, static_cast<const void *>(&g_space_b)) << "the decoy space at +0x88 was used";
  EXPECT_EQ(g_sends[0].flags, kSendFlags);
}

TEST_F(CaptureVolumeSetPossession, RecordIsWrittenBeforeTheEventIsRaised) {
  RunSetPossession(kStatusAlpha);
  ASSERT_GE(g_link_calls.size(), 1U);
  EXPECT_EQ(g_link_calls[0].possession_seen, kStatusAlpha) << "possession not yet written when the event was raised";
  EXPECT_EQ(g_link_calls[0].flags_seen, static_cast<std::uint16_t>(kSeedFlags | kReplicateBit))
      << "replicate bit not yet set when the event was raised";
}

TEST_F(CaptureVolumeSetPossession, CallsAreMadeInOrderLinkLinkSendOnce) {
  RunSetPossession(kStatusAlpha);
  const std::vector<Call> expected = {kLinkCall, kLinkCall, kSendCall};
  EXPECT_EQ(g_order, expected);
}

// A sparse entry naming a dense index: generation kEntryGeneration above it.
std::uint32_t Entry(std::size_t record) {
  return (kEntryGeneration << kGenerationShift) | static_cast<std::uint32_t>(record);
}

TEST_F(CaptureVolumeSetPossession, EveryBitOfTheSparseMaskSelectsItsOwnEntry) {
  // Index 0xffff: clearing any one of its 16 bits reads a decoy whose entry names its own record (kPerBitDecoyBase + bit), the
  // unmasked value reads kPerBitUnmaskedRecord, and the mask 0x8fff reads kMaskSmashedRecord. Bits 0 to 15 and bit 16 (the
  // handle's one generation bit) are pinned; a mask that adds a bit above bit 16 is not (every handle here has generation 1).
  sparse_[kPerBitIndex] = Entry(kPerBitRecord);
  for (std::uint32_t bit = 0; bit < kMaskBits; ++bit) {
    sparse_[kPerBitIndex ^ (1U << bit)] = Entry(kPerBitDecoyBase + bit);
  }
  sparse_[kPerBitUnmaskedValue] = Entry(kPerBitUnmaskedRecord);
  sparse_[kMaskSmashedIndex] = Entry(kMaskSmashedRecord);
  RunSetPossessionOn(kPerBitHandleValue, kStatusAlpha);
  ExpectOnlyRecordFieldsChanged(kPerBitRecord, static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
}

TEST_F(CaptureVolumeSetPossession, DenseIndexAboveOneByteReadsItsOwnRecord) {
  // The entry's dense index is 0x8107: bit 15 and bit 8 set. A dense index read as one byte names record 0x07 instead.
  sparse_[kDenseHighIndex] = Entry(kHighDenseRecord);
  RunSetPossessionOn(kDenseHighHandleValue, kStatusAlpha);
  ExpectOnlyRecordFieldsChanged(kHighDenseRecord, static_cast<std::uint16_t>(kSeedFlags | kReplicateBit), kStatusAlpha);
  ExpectNoDecoyCall();
}

}  // namespace
