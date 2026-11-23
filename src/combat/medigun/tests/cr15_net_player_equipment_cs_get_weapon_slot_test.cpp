// Tests for the GetWeaponSlot body (src/combat/medigun/cr15_net_player_equipment_cs_get_weapon_slot.cpp, the proven copy of
// nevr-giveyouup at bcbdc31298, grade ACCEPT).
// Built by the medigun area's fragment cr15_net_player_equipment_cs_get_weapon_slot_test.cmake (target test_get_weapon_slot).
// The test includes the imported file whole, so it runs the text the library ships. The object is a byte buffer laid out at
// the offsets the body reads: the u16 index table pointer at +0xc8, the record array pointer at +0xf8, and 0x58-byte records
// whose slot value (a u64) is at +0x18. The offsets are the ones the import records (and the PC bytes read by ReVault, see
// src/combat/medigun/medigun_targets.h). No constructor runs: the body reads fields only.
//
// Every word a mutated offset could read is a pointer to a valid buffer: the words at +0xc0 and +0xd0 are decoy index tables,
// the words at +0xf0 and +0x100 are decoy record arrays, and every index entry carries non-zero bits above its u16 index. Each
// record array (the real one, the decoys, and the index table, which a moved record pointer can name) is as large as the real
// records_ span, so a moved record read lands inside its buffer; every record of a decoy array holds kDecoySlot at +0x18, so
// the real index reads a decoy slot and fails an EXPECT_EQ by name, and a moved or widened read never faults.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "combat/medigun/cr15_net_player_equipment_cs_get_weapon_slot.cpp"

namespace {

constexpr std::size_t kObjectBytes = 0x110;             // the last decoy word at +0x100 ends at 0x108
constexpr std::size_t kIndexTableOffset = 0xc8;
constexpr std::size_t kRecordsOffset = 0xf8;
constexpr std::size_t kDecoyTableLowOffset = 0xc0;      // read by a body whose index-table offset moved down by 8
constexpr std::size_t kDecoyTableHighOffset = 0xd0;     // read by a body whose index-table offset moved up by 8
constexpr std::size_t kDecoyRecordsLowOffset = 0xf0;    // read by a body whose record-array offset moved down by 8
constexpr std::size_t kDecoyRecordsHighOffset = 0x100;  // read by a body whose record-array offset moved up by 8
constexpr std::size_t kIndexEntryBytes = 4;
constexpr std::size_t kIndexTableBytes = 0x40010;       // a handle's low 16 bits at 4 bytes each reach 0x3fffc, plus a u16
constexpr std::size_t kRecordBytes = 0x58;
constexpr std::size_t kSlotOffset = 0x18;
constexpr std::size_t kNeighbourBefore = 0x10;          // a field the body must not read
constexpr std::size_t kNeighbourAfter = 0x20;           // a field the body must not read
constexpr std::size_t kSignedIndexLimit = 0x8000;       // the first index an int16 index reads as negative
constexpr std::size_t kWideRecordCount = 0x18002;       // records reachable from the base by a widened index (junk plus 0x8001)
constexpr std::size_t kRecordsBefore = kSignedIndexLimit * kRecordBytes;  // what a negative int16 index reaches below the base
constexpr std::size_t kRecordsAfter = kWideRecordCount * kRecordBytes;
// The byte span of a record array: the real records_ (0x8000 records before the base, 0x18002 after it, one more for the last
// record's +0x18 read). Every buffer a record pointer can name is this large, so no moved record read leaves its buffer.
constexpr std::size_t kRecordSpanBytes = kRecordsBefore + kRecordsAfter + kRecordBytes;

constexpr std::uint16_t kJunkHigh = 0x0001;             // the bits above each entry's u16 index: a widened read takes them
constexpr std::uint32_t kJunkShift = 16;
constexpr std::uint32_t kJunkWide = static_cast<std::uint32_t>(kJunkHigh) << kJunkShift;  // 0x10000

constexpr std::uint16_t kIndexOne = 0x0001;
constexpr std::uint16_t kIndexTwo = 0x0002;
constexpr std::uint16_t kIndexThree = 0x0003;
constexpr std::uint16_t kIndexFour = 0x0004;
constexpr std::uint16_t kIndexSix = 0x0006;
constexpr std::uint16_t kIndexWide = 0x0101;            // high byte set: a byte-wide read would give record 1, not 257
constexpr std::uint16_t kIndexSignBit = 0x8000;         // a u16 index with bit 15 set: negative as an int16
constexpr std::uint64_t kHandleHighBits = 0x00010000;   // the bits above the 16-bit handle; the body must ignore them
constexpr std::uint64_t kHandleBit8Entry = 0x0102;      // bit 8 set: a mask of 0xff reads entry 2 instead
constexpr std::uint64_t kHandleBit15Entry = 0x8001;     // bit 15 set: a mask of 0x7fff reads entry 1 instead
constexpr std::uint64_t kJunkRecordIndex = kJunkWide | kIndexTwo;  // what entry 1's junk-high read names if widened
constexpr std::uint64_t kSlotA = 0x0123456789abcdef;
constexpr std::uint64_t kSlotB = 0x1122334455667788;
constexpr std::uint64_t kSlotC = 0x0a0b0c0d0e0f1011;
constexpr std::uint64_t kSlotD = 0x7e7d7c7b7a797877;
constexpr std::uint64_t kSlotE = 0x5051525354555657;
constexpr std::uint64_t kDecoySlot = 0xc0dec0dec0dec0de;
constexpr std::uint64_t kFillerBefore = 0xdeadbeefdeadbeef;
constexpr std::uint64_t kFillerAfter = 0xfeedfacefeedface;
constexpr std::size_t kDecoyIndex = 5;                  // a record the wrong entry stride would name

class WeaponSlotObject {
public:
    WeaponSlotObject()
        : table_(kRecordSpanBytes, 0),
          decoyTableLow_(kIndexTableBytes, 0),
          decoyTableHigh_(kIndexTableBytes, 0),
          records_(kRecordSpanBytes, 0),
          decoyRecordsLow_(kRecordSpanBytes, 0),
          decoyRecordsHigh_(kRecordSpanBytes, 0) {
        FillDecoyTable(decoyTableLow_);
        FillDecoyTable(decoyTableHigh_);
        FillDecoyRecords(decoyRecordsLow_);
        FillDecoyRecords(decoyRecordsHigh_);

        recordBase_ = records_.data() + kRecordsBefore;
        StorePointer(kIndexTableOffset, table_.data());
        StorePointer(kRecordsOffset, recordBase_);
        StorePointer(kDecoyTableLowOffset, decoyTableLow_.data());
        StorePointer(kDecoyTableHighOffset, decoyTableHigh_.data());
        StorePointer(kDecoyRecordsLowOffset, decoyRecordsLow_.data());
        StorePointer(kDecoyRecordsHighOffset, decoyRecordsHigh_.data());
    }

    // Writes a u16 index at a byte offset of the index table, leaving the bytes around it as they are.
    void SetIndexAtByte(std::size_t byteOffset, std::uint16_t index) {
        std::memcpy(table_.data() + byteOffset, &index, sizeof(index));
    }

    // Writes the index for a handle (its low 16 bits) at the 4-byte stride the body uses, with the junk bits above it.
    void SetIndex(std::uint16_t handle, std::uint16_t index) {
        const std::uint32_t entry = kJunkWide | index;
        std::memcpy(table_.data() + handle * kIndexEntryBytes, &entry, sizeof(entry));
    }

    // Writes a record's slot at +0x18, and distinct values at its neighbours so a read at the wrong offset shows.
    void SetRecord(std::size_t recordIndex, std::uint64_t slot) {
        std::uint8_t* record = recordBase_ + recordIndex * kRecordBytes;
        std::memcpy(record + kNeighbourBefore, &kFillerBefore, sizeof(kFillerBefore));
        std::memcpy(record + kSlotOffset, &slot, sizeof(slot));
        std::memcpy(record + kNeighbourAfter, &kFillerAfter, sizeof(kFillerAfter));
    }

    std::uint64_t GetWeaponSlot(std::uint64_t handleRaw) const {
        const auto* cs = reinterpret_cast<const NRadEngine::NRadGame::CR15NetPlayerEquipmentCS*>(object_.data());
        return cs->GetWeaponSlot(NRadEngine::SCompactPoolHandle{handleRaw});
    }

private:
    // Every entry names the decoy record kDecoyIndex, with no junk bits, so a read through a decoy table stays inside its records.
    static void FillDecoyTable(std::vector<std::uint8_t>& table) {
        const std::uint16_t index = kDecoyIndex;
        for (std::size_t offset = 0; offset + kIndexEntryBytes <= table.size(); offset += kIndexEntryBytes) {
            std::memcpy(table.data() + offset, &index, sizeof(index));
        }
    }

    // Every record of a decoy array holds kDecoySlot at +0x18. The decoy's base is its data() plus kRecordsBefore, a multiple of
    // the record stride, so the real indices read these records.
    static void FillDecoyRecords(std::vector<std::uint8_t>& records) {
        for (std::size_t offset = 0; offset + kSlotOffset + sizeof(kDecoySlot) <= records.size(); offset += kRecordBytes) {
            std::memcpy(records.data() + offset + kSlotOffset, &kDecoySlot, sizeof(kDecoySlot));
        }
    }

    void StorePointer(std::size_t offset, std::uint8_t* pointer) {
        std::memcpy(object_.data() + offset, &pointer, sizeof(pointer));
    }

    alignas(alignof(std::uint64_t)) std::array<std::uint8_t, kObjectBytes> object_{};
    std::vector<std::uint8_t> table_;
    std::vector<std::uint8_t> decoyTableLow_;
    std::vector<std::uint8_t> decoyTableHigh_;
    std::vector<std::uint8_t> records_;
    std::vector<std::uint8_t> decoyRecordsLow_;
    std::vector<std::uint8_t> decoyRecordsHigh_;
    std::uint8_t* recordBase_ = nullptr;
};

}  // namespace

// Handle 0 names index 0, and record 0's slot is what comes back, not its neighbours (+0x10, +0x20) nor the decoy record.
TEST(GetWeaponSlot, HandleZeroReturnsRecordZeroSlot) {
    WeaponSlotObject cs;
    cs.SetIndex(0, 0);
    cs.SetRecord(0, kSlotA);
    EXPECT_EQ(cs.GetWeaponSlot(0), kSlotA);
}

// Only the low 16 bits of the handle name the entry: the high bits (one set above bit 15) are ignored. The unmasked
// index would be 0x10002 * 4 = 0x40008, which holds no index, so a body that kept the high bits returns record 0's slot.
TEST(GetWeaponSlot, OnlyTheLowSixteenBitsOfTheHandleAreUsed) {
    WeaponSlotObject cs;
    cs.SetIndex(2, kIndexThree);
    cs.SetRecord(kIndexThree, kSlotB);
    cs.SetRecord(0, kSlotA);
    EXPECT_EQ(cs.GetWeaponSlot(kHandleHighBits | 2), kSlotB);
}

// Bit 8 of the handle is part of the entry: 0x102 names entry 0x102, not entry 2. A mask of 0xff reads entry 2.
TEST(GetWeaponSlot, HandleBitEightSelectsItsOwnEntry) {
    WeaponSlotObject cs;
    cs.SetIndex(static_cast<std::uint16_t>(kHandleBit8Entry), kIndexFour);
    cs.SetRecord(kIndexFour, kSlotC);
    cs.SetIndex(2, kIndexThree);
    cs.SetRecord(kIndexThree, kSlotB);
    EXPECT_EQ(cs.GetWeaponSlot(kHandleBit8Entry), kSlotC);
}

// Bit 15 of the handle is part of the entry: 0x8001 names entry 0x8001, not entry 1. A mask of 0x7fff reads entry 1.
TEST(GetWeaponSlot, HandleBitFifteenSelectsItsOwnEntry) {
    WeaponSlotObject cs;
    cs.SetIndex(static_cast<std::uint16_t>(kHandleBit15Entry), kIndexSix);
    cs.SetRecord(kIndexSix, kSlotD);
    cs.SetIndex(1, kIndexOne);
    cs.SetRecord(kIndexOne, kSlotA);
    EXPECT_EQ(cs.GetWeaponSlot(kHandleBit15Entry), kSlotD);
}

// An index with bit 15 set is a record above 0x8000, not a negative one: a body that reads the index as an int16 reaches
// the record before the array, which holds nothing of this test's.
TEST(GetWeaponSlot, IndexAtOrAboveTheSignedLimitIsUnsigned) {
    WeaponSlotObject cs;
    cs.SetIndex(0, kIndexSignBit);
    cs.SetRecord(kSignedIndexLimit, kSlotE);
    EXPECT_EQ(cs.GetWeaponSlot(0), kSlotE);
}

// The index is the u16 at the entry's start. The junk bits above it (set by SetIndex) name record 0x10002 if read as a u32;
// the body must not take them: entry 1 names record 2, and record 0x10002 holds a different slot.
TEST(GetWeaponSlot, JunkBitsAboveEachIndexAreNotTaken) {
    WeaponSlotObject cs;
    cs.SetIndex(1, kIndexTwo);
    cs.SetRecord(kIndexTwo, kSlotB);
    cs.SetRecord(kJunkRecordIndex, kSlotD);
    EXPECT_EQ(cs.GetWeaponSlot(1), kSlotB);
}

// The index table is read at 4 bytes a handle: handle 1 is at byte 4. A decoy index at byte 2 is what a 2-byte stride reads,
// and byte 8 (an 8-byte stride) holds 0.
TEST(GetWeaponSlot, IndexTableIsReadAtFourBytesAHandle) {
    WeaponSlotObject cs;
    cs.SetIndexAtByte(2, static_cast<std::uint16_t>(kDecoyIndex));
    cs.SetIndexAtByte(4, kIndexTwo);
    cs.SetRecord(kDecoyIndex, kSlotC);
    cs.SetRecord(kIndexTwo, kSlotD);
    EXPECT_EQ(cs.GetWeaponSlot(1), kSlotD);
}

// The record index is a u16: index 0x101 (257) names record 257, where a byte-wide read names record 1.
TEST(GetWeaponSlot, RecordIndexIsSixteenBits) {
    WeaponSlotObject cs;
    cs.SetIndex(0, kIndexWide);
    cs.SetRecord(1, kSlotC);
    cs.SetRecord(kIndexWide, kSlotE);
    EXPECT_EQ(cs.GetWeaponSlot(0), kSlotE);
}

// Records are 0x58 bytes: record 2 is at 0xb0. A 0x50 or 0x60 stride reads a neighbour's +0x18, which is zero here.
TEST(GetWeaponSlot, RecordsAreFiftyEightBytesApart) {
    WeaponSlotObject cs;
    cs.SetIndex(0, kIndexTwo);
    cs.SetRecord(kIndexTwo, kSlotB);
    EXPECT_EQ(cs.GetWeaponSlot(0), kSlotB);
}

// The slot is the u64 at +0x18: the neighbours at +0x10 and +0x20 hold other values, and a read at either returns those.
TEST(GetWeaponSlot, SlotIsTheU64AtOffsetEighteen) {
    WeaponSlotObject cs;
    cs.SetIndex(kIndexOne, kIndexOne);
    cs.SetRecord(kIndexOne, kSlotA);
    const std::uint64_t got = cs.GetWeaponSlot(kIndexOne);
    EXPECT_NE(got, kFillerBefore);
    EXPECT_NE(got, kFillerAfter);
    EXPECT_EQ(got, kSlotA);
}

// Every bit of the handle, 0 to 15, is part of the entry. The one-bit handle 1 << b (0x0001 to 0x8000) names its own entry, the
// entry names its own record, and the record holds its own slot. The handle with every bit set (0xffff) names one more. A mask
// that drops bit b reads entry 0, which names record 0 (kSlotA), so the EXPECT for that bit fails by name.
TEST(GetWeaponSlot, EveryHandleBitSelectsItsOwnEntry) {
    constexpr std::uint32_t kHandleBits = 16;
    constexpr std::uint16_t kBitRecordBase = 0x0040;     // bit b names record kBitRecordBase + b
    constexpr std::uint64_t kBitSlotBase = 0xb170000000000000;
    constexpr std::uint16_t kAllBitsHandle = 0xffff;
    constexpr std::uint16_t kAllBitsRecord = 0x0060;
    constexpr std::uint64_t kAllBitsSlot = 0xa11b175000000000;

    WeaponSlotObject cs;
    cs.SetIndex(0, 0);
    cs.SetRecord(0, kSlotA);
    for (std::uint32_t bit = 0; bit < kHandleBits; ++bit) {
        const auto handle = static_cast<std::uint16_t>(std::uint32_t{1} << bit);
        const auto record = static_cast<std::uint16_t>(kBitRecordBase + bit);
        cs.SetIndex(handle, record);
        cs.SetRecord(record, kBitSlotBase | bit);
    }
    cs.SetIndex(kAllBitsHandle, kAllBitsRecord);
    cs.SetRecord(kAllBitsRecord, kAllBitsSlot);

    for (std::uint32_t bit = 0; bit < kHandleBits; ++bit) {
        SCOPED_TRACE(::testing::Message() << "handle bit " << bit);
        const auto handle = static_cast<std::uint64_t>(std::uint32_t{1} << bit);
        EXPECT_EQ(cs.GetWeaponSlot(handle), kBitSlotBase | bit);
    }
    SCOPED_TRACE("handle 0xffff, every bit set");
    EXPECT_EQ(cs.GetWeaponSlot(kAllBitsHandle), kAllBitsSlot);
}

// Every index bit is part of the record. Each index 1 << b (0x0001 to 0x4000) is stored in the entry of its own handle (0x0010 + b),
// and the record at that index holds its own slot, so a mask or a stride that moves any of them reads another record. The index
// 0x7fff sets bits 0 to 14 together. Records are kRecordBytes apart, so each index reads its own record at its own stride.
TEST(GetWeaponSlot, EveryIndexBitSelectsItsOwnRecord) {
    constexpr std::uint16_t kFirstHandle = 0x0010;
    constexpr std::uint32_t kIndexBits = 15;             // bits 0 to 14
    constexpr std::uint64_t kIndexSlotBase = 0xa170000000000000;
    constexpr std::uint16_t kCombinedIndex = 0x7fff;

    WeaponSlotObject cs;
    cs.SetIndex(0, 0);
    cs.SetRecord(0, kSlotA);
    for (std::uint32_t bit = 0; bit < kIndexBits; ++bit) {
        const auto index = static_cast<std::uint16_t>(std::uint32_t{1} << bit);
        const auto handle = static_cast<std::uint16_t>(kFirstHandle + bit);
        cs.SetIndex(handle, index);
        cs.SetRecord(index, kIndexSlotBase | index);
    }
    const auto combinedHandle = static_cast<std::uint16_t>(kFirstHandle + kIndexBits);
    cs.SetIndex(combinedHandle, kCombinedIndex);
    cs.SetRecord(kCombinedIndex, kSlotE);

    for (std::uint32_t bit = 0; bit < kIndexBits; ++bit) {
        SCOPED_TRACE(::testing::Message() << "index bit " << bit);
        const auto handle = static_cast<std::uint64_t>(kFirstHandle + bit);
        const auto index = std::uint64_t{1} << bit;
        EXPECT_EQ(cs.GetWeaponSlot(handle), kIndexSlotBase | index);
    }
    SCOPED_TRACE("index 0x7fff, bits 0 to 14 set");
    EXPECT_EQ(cs.GetWeaponSlot(combinedHandle), kSlotE);
}
