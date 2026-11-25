// Tests for combat/overcharge/apply_damage_and_notify.cpp, the PC body of CR15NetDamageableCS::ApplyDamageAndNotify (echovr.exe VA
// 0x140cc10b0, 96 bytes, RVA 0xCC10B0; the image base is 0x140000000). Its only call out is the chained chunk at 0x140cc1110,
// which this body does not reconstruct: the body hands the state on to it, and the chunk is a fake here.
//
// Unproven on J543/J608/J610 terms (B008 7l); the faked callees (the two chunks) are B008 7ae; reconstruction from nevr-giveyouup, body unchanged. The body is kept byte for byte
// (ADR 0050 section 10 puts the header line in the test header when the body's header cannot take it).
// Source: the nevr-giveyouup pm-small3 ApplyDamageAndNotify source, sha256 a8bf711b9a72267f22b574c139f1e46662199700fe7c26971d8156d4fa2acdba
// (sha256sum of the file). Its sha256.txt records the body's hash (cat sha256.txt: the sha256 above, on its `body.cpp` line)
// and that of the echovr.exe the body was read from,
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, with the hash of the source's NOTES.md.
// The decision numbers in the test names are those of the source's NOTES.md (decisions 1 and 2, with cases 1a, 1b, 2a, 2b, and 3).
//
// Every chunk fake records each argument in its own vector. The objects are byte arrays laid out at the offsets the body reads.

#include "combat/overcharge/apply_damage_and_notify.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Named literals of this file (AGENTS.md "No magic numbers"): each has the type of the literal it names.
constexpr auto kLit_16 = 16;

namespace {

// Object layout, from the body's reads: the index table at +0xd0, the entries at +0x100, the def slot at +0xc0.
constexpr std::size_t kObjectBytes = 0x200;
constexpr std::size_t kOffsetDefSlot = 0xc0;
constexpr std::size_t kOffsetIndexTable = 0xd0;
constexpr std::size_t kOffsetEntries = 0x100;
constexpr std::size_t kIndexSlotBytes = 4;               // the table maps (u16)id to a u16 entry index, 4 bytes per slot
constexpr std::size_t kIndexTableBytes = 0x40000;        // every 16-bit slot
constexpr std::size_t kEntryStride = 0xb8;
constexpr std::size_t kEntryDefOffset = 0x00;            // u16: the def index
constexpr std::size_t kEntryFlagsOffset = 0x02;          // byte: bit 2 gates the def check
constexpr std::uint8_t kEntryFlagBit = 0x04;
constexpr std::size_t kDefStride = 0x38;
constexpr std::size_t kDefFlagsOffset = 0x18;            // byte: bit 6 gates the early return
constexpr std::uint8_t kDefFlagBit = 0x40;
constexpr std::size_t kEntryCount = 32;                  // enough for every entry the cases name
constexpr std::size_t kDefCount = 16;
constexpr std::size_t kBitsOfSlot = 16;

// Values. Distinct constants, so a swapped argument fails by name.
constexpr std::uint32_t kId = 0x00000123u;
constexpr std::uint32_t kHighId = 0x00010002u;           // the low 16 bits are slot 2; the high bits must reach the chunk unchanged
constexpr std::uint16_t kSlotHigh = 2;
constexpr std::uint16_t kEntryIndex = 3;
constexpr std::uint16_t kDefIndex = 2;
constexpr std::uint16_t kEntryIndexHigh = 5;             // the entry the high id's slot names
constexpr std::uint16_t kDefIndexHigh = 3;
constexpr float kDamage = 37.5f;
constexpr std::uint64_t kArg4 = 0x0badc0ffee123456ull;
constexpr std::uint8_t kNoFlag = 0x00;

// Fakes: each chunk records its arguments in its own vectors.
std::vector<char*> g_chunk_self;
std::vector<std::uint32_t> g_chunk_id;
std::vector<float> g_chunk_damage;
std::vector<std::uint64_t> g_chunk_arg4;
std::vector<char*> g_chunk_entry;
std::vector<char*> g_chunk_def;
int g_chunk_1395_calls = 0;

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

}  // namespace

// The chained chunks of the body's function, defined with the body's declared signatures.
void ApplyDamageAndNotify_Chunk_140CC1110(char* self, uint32_t id, float damage, uint64_t arg4, char* entry, char* def) {
  g_chunk_self.push_back(self);
  g_chunk_id.push_back(id);
  g_chunk_damage.push_back(damage);
  g_chunk_arg4.push_back(arg4);
  g_chunk_entry.push_back(entry);
  g_chunk_def.push_back(def);
}

void ApplyDamageAndNotify_Chunk_140CC1395() { ++g_chunk_1395_calls; }

namespace {

class ApplyFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    g_chunk_self.clear();
    g_chunk_id.clear();
    g_chunk_damage.clear();
    g_chunk_arg4.clear();
    g_chunk_entry.clear();
    g_chunk_def.clear();
    g_chunk_1395_calls = 0;

    std::memset(object_, 0, sizeof object_);
    index_table_.assign(kIndexTableBytes, std::byte{0});
    entries_.assign(kEntryStride * kEntryCount, std::byte{0});
    defs_.assign(kDefStride * kDefCount, std::byte{0});
    def_base_ = reinterpret_cast<char*>(defs_.data());
    StorePointer(object_, kOffsetDefSlot, &def_base_);
    StorePointer(object_, kOffsetIndexTable, index_table_.data());
    StorePointer(object_, kOffsetEntries, entries_.data());

    // The default: the id's slot names entry kEntryIndex, which names def kDefIndex; neither flag is set.
    MapSlot(static_cast<std::uint16_t>(kId), kEntryIndex);
    SetEntry(kEntryIndex, kDefIndex, kNoFlag);
    SetDef(kDefIndex, kNoFlag);
  }

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }

  void MapSlot(std::uint16_t slot, std::uint16_t entry) {
    Put<std::uint16_t>(index_table_.data(), static_cast<std::size_t>(slot) * kIndexSlotBytes, entry);
  }

  std::byte* Entry(std::uint16_t entry) { return entries_.data() + static_cast<std::size_t>(entry) * kEntryStride; }
  std::byte* Def(std::uint16_t def) { return defs_.data() + static_cast<std::size_t>(def) * kDefStride; }

  void SetEntry(std::uint16_t entry, std::uint16_t def, std::uint8_t flags) {
    Put<std::uint16_t>(Entry(entry), kEntryDefOffset, def);
    Put<std::uint8_t>(Entry(entry), kEntryFlagsOffset, flags);
  }

  void SetDef(std::uint16_t def, std::uint8_t flags) { Put<std::uint8_t>(Def(def), kDefFlagsOffset, flags); }

  void Run(std::uint32_t id) {
    ApplyDamageAndNotify(reinterpret_cast<char*>(object_), id, kDamage, kArg4);
  }

  alignas(kLit_16) std::byte object_[kObjectBytes];
  std::vector<std::byte> index_table_;
  std::vector<std::byte> entries_;
  std::vector<std::byte> defs_;
  char* def_base_ = nullptr;
};

// Decision 1, case 1a: the entry's flag bit 2 is clear. The chunk at 0x140cc1110 is entered with the entry and the def; the def's
// flags are not read (the chunk gets the def without a check).
TEST_F(ApplyFixture, Decision1aEntryFlagClearEntersTheChunkWithoutTheDefCheck) {
  SetEntry(kEntryIndex, kDefIndex, kNoFlag);
  SetDef(kDefIndex, kDefFlagBit);  // a set def flag must not matter here
  Run(kId);
  ASSERT_EQ(g_chunk_self.size(), 1u) << "the chunk runs once";
  EXPECT_EQ(g_chunk_self[0], reinterpret_cast<char*>(object_));
  EXPECT_EQ(g_chunk_id[0], kId);
  EXPECT_EQ(g_chunk_damage[0], kDamage);
  EXPECT_EQ(g_chunk_arg4[0], kArg4) << "r9 is carried as arg4";
  EXPECT_EQ(g_chunk_entry[0], reinterpret_cast<char*>(Entry(kEntryIndex)));
  EXPECT_EQ(g_chunk_def[0], reinterpret_cast<char*>(Def(kDefIndex)));
  EXPECT_EQ(g_chunk_1395_calls, 0) << "the shared epilogue is not taken";
}

// Decision 1, case 1b with 2a: the entry's flag bit 2 is set and the def's flag bit 6 is clear. The early return runs the shared
// epilogue chunk; the chunk at 0x140cc1110 is not entered.
TEST_F(ApplyFixture, Decision1bEntryFlagSetAndDefFlagClearEndsInTheEpilogue) {
  SetEntry(kEntryIndex, kDefIndex, kEntryFlagBit);
  SetDef(kDefIndex, kNoFlag);
  Run(kId);
  EXPECT_EQ(g_chunk_1395_calls, 1) << "the early return runs the epilogue chunk";
  EXPECT_TRUE(g_chunk_self.empty()) << "the chunk at 0x140cc1110 is not entered";
}

// Decision 2, case 2b: the entry's flag bit 2 is set and the def's flag bit 6 is set. The chunk at 0x140cc1110 is entered.
TEST_F(ApplyFixture, Decision2bEntryFlagSetAndDefFlagSetEntersTheChunk) {
  SetEntry(kEntryIndex, kDefIndex, kEntryFlagBit);
  SetDef(kDefIndex, kDefFlagBit);
  Run(kId);
  ASSERT_EQ(g_chunk_self.size(), 1u) << "the chunk runs";
  EXPECT_EQ(g_chunk_1395_calls, 0);
  EXPECT_EQ(g_chunk_def[0], reinterpret_cast<char*>(Def(kDefIndex)));
}

// Decision 3: the index arithmetic. The id keeps its high bits (the chunk gets it unchanged), the table is read at the id's low 16
// bits, and the entry and def are scaled by the body's strides.
TEST_F(ApplyFixture, Decision3IndexArithmeticKeepsTheFullIdAndUsesTheLow16Bits) {
  MapSlot(kSlotHigh, kEntryIndexHigh);
  SetEntry(kEntryIndexHigh, kDefIndexHigh, kNoFlag);
  SetDef(kDefIndexHigh, kNoFlag);
  Run(kHighId);
  ASSERT_EQ(g_chunk_self.size(), 1u);
  EXPECT_EQ(g_chunk_id[0], kHighId) << "the chunk gets the full id";
  EXPECT_EQ(g_chunk_entry[0], reinterpret_cast<char*>(Entry(kEntryIndexHigh))) << "entry = entries + 5 * 0xb8";
  EXPECT_EQ(g_chunk_def[0], reinterpret_cast<char*>(Def(kDefIndexHigh))) << "def = defs + 3 * 0x38";
}

// Beyond the NOTES list: every single bit of the 16-bit slot selects its own entry (a mask or a stride that loses a bit reads a
// different entry and fails the named case for that bit).
TEST_F(ApplyFixture, EveryBitOfTheSlotSelectsItsEntry) {
  for (std::size_t bit = 0; bit < kBitsOfSlot; ++bit) {
    SCOPED_TRACE(::testing::Message() << "slot bit " << bit);
    g_chunk_entry.clear();
    const auto slot = static_cast<std::uint16_t>(std::uint16_t{1} << bit);
    const auto entry = static_cast<std::uint16_t>(bit + 1);
    MapSlot(slot, entry);
    SetEntry(entry, kDefIndex, kNoFlag);
    Run(slot);
    ASSERT_EQ(g_chunk_entry.size(), 1u);
    EXPECT_EQ(g_chunk_entry[0], reinterpret_cast<char*>(Entry(entry)));
  }
}

}  // namespace
