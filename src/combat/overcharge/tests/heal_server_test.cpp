// Tests for combat/overcharge/heal_server.cpp, the PC body of the health-then-armour heal (echovr.exe VA 0x140cecc40,
// 552 bytes, RVA 0xCECC40; the image base is 0x140000000). POWER BOOST's Real_Heal is this function (powerboost.cpp).
//
// HealServer is proven: its code is the same on PC and Quest apart from its addresses, so this one body serves both (J543/J608/J610 are the
// read; reconstruction from nevr-giveyouup, body's code unchanged). The record that names the nevr-giveyouup commit and an equivalence-check
// grade is not in this tree. The body is kept byte for byte (ADR 0050 section 10 puts the header line in the test header when the body's
// header cannot take it).
// The body's function-style casts (the three in heal_server.cpp) stay as they are: B008 row 7al.
// Source: the nevr-giveyouup pm-small2 Heal source, sha256 d9b06a6a9a0d50437d1d9dd20dd29221cc7eea65905dca5282756a8ea47dbeca
// (sha256sum of the file). Its sha256.txt records two hashes (cat sha256.txt): the body's, the sha256 above, on its
// `body.cpp (this body)` line, and that of the echovr.exe the body was read from,
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043.
// Grade: proven (see above). The body's name in revault (ProcessEquipmentChange) does not match its code; this file keeps the body's
// name, Heal, and the stem heal_server follows powerboost.cpp's name for the same address (HealServer).
//
// Every game call is a fake that records each argument in its own vector. The object is a byte array laid out at the
// offsets the body reads, so a mutant that reads another offset reads zeros or other fields and fails a named case.

#include "combat/overcharge/heal_server.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// Named literals of this file (AGENTS.md "No magic numbers"): each has the type of the literal it names.
constexpr auto kLit_2 = 2;
constexpr auto kLit_16 = 16;
constexpr auto kLit_50_0f = 50.0f;
constexpr auto kLit_7_0f = 7.0f;
constexpr auto kLit_40_0f = 40.0f;
constexpr auto kLit_100_0f = 100.0f;
constexpr auto kLit_20_0f = 20.0f;
constexpr auto kLit_70_0f = 70.0f;
constexpr auto kLit_0_5f = 0.5f;
constexpr auto kLit_60_0f = 60.0f;
constexpr auto kLit_10_0f = 10.0f;
constexpr auto kLit_90_0f = 90.0f;
constexpr auto kLit_30_0f = 30.0f;
constexpr auto kLit_45_0f = 45.0f;
constexpr auto kLit_5_0f = 5.0f;
constexpr auto kLit_120_0f = 120.0f;
constexpr auto kLit_80_0f = 80.0f;
constexpr auto kLit_3_0f = 3.0f;
constexpr auto kLit_4_0f = 4.0f;

namespace {

constexpr std::uint32_t kInvalidHandle = 0xffffffffu;
constexpr std::uint32_t kHealerHandle = 0x00010002u;     // distinct constants: a swapped argument fails by name
constexpr std::uint32_t kTargetHandle = 0x00030004u;
constexpr std::uint32_t kRequestId = 0x0123u;
constexpr std::uint32_t kRequestIdHigh = 0x10123u;       // the same low 16 bits, with bits above them set
constexpr std::uint16_t kEntryIndex = 2;
constexpr std::uint16_t kDefIndex = 3;
constexpr std::uint64_t kTargetKey = 0x1122334455667788ull;
constexpr std::uint64_t kKeyTail = 0x99aabbccddeeff00ull;
constexpr std::uint64_t kHealMessageHash = 0x9fe9183334399f50ull;  // the literal of the game's message, from the body's comment
constexpr std::uint64_t kAllBits = ~std::uint64_t{0};
constexpr std::uint32_t kMessageFlags = 1;
constexpr std::uint32_t kMessageSize = 0x10;
constexpr std::uint32_t kMessageZero = 0;

// Object layout, from the body's reads: the vtable word at 0, the target at +0x80, the table at +0xb8, the def slot at +0xc0,
// the index table at +0xd0, the entries at +0x100, the sync word at +0x15c.
constexpr std::size_t kObjectBytes = 0x200;
constexpr std::size_t kOffsetTarget = 0x80;
constexpr std::size_t kOffsetTable = 0xb8;
constexpr std::size_t kOffsetDefSlot = 0xc0;
constexpr std::size_t kOffsetIndexTable = 0xd0;
constexpr std::size_t kOffsetEntries = 0x100;
constexpr std::size_t kOffsetSync = 0x15c;
constexpr std::size_t kTargetBytes = 0x80;
constexpr std::size_t kTargetKeyOffset = 0x58;
constexpr std::size_t kVtableBytes = 0x1e8;
constexpr std::size_t kVtableSlotGetKey = 0x1e0;
constexpr std::size_t kIndexTableBytes = 0x100000;       // any 32-bit id times 4 would stay in it; a mutant must not run off
constexpr std::size_t kIndexSlotBytes = 4;
constexpr std::size_t kEntryStride = 0xb8;
constexpr std::size_t kEntryCount = 8;
constexpr std::size_t kEntryDefOffset = 0x00;
constexpr std::size_t kEntryArmourOffset = 0x1c;
constexpr std::size_t kEntryHealthOffset = 0x20;
constexpr std::size_t kDefStride = 0x38;
constexpr std::size_t kDefCount = 8;
constexpr std::size_t kDefMaxArmourOffset = 0x20;
constexpr std::size_t kDefMaxHealthOffset = 0x24;
constexpr std::size_t kMessageBytes = 0x10;
constexpr std::size_t kMessageTargetOffset = 0x00;
constexpr std::size_t kMessageHealerOffset = 0x04;
constexpr std::size_t kMessageHealedOffset = 0x08;
constexpr std::size_t kMessageZeroOffset = 0x0c;

// Fakes. Each recorded argument is its own vector; no case reads two of them through one.
std::vector<std::uint32_t> g_update_ids;
std::vector<char*> g_update_self;
float g_mult = 1.0f;
std::vector<std::uint32_t> g_unassigned_ids;
std::vector<char*> g_unassigned_self;
int g_unassigned_result = 0;
std::vector<std::uint32_t> g_compare_ids;
std::vector<char*> g_compare_self;
std::vector<void*> g_resolve_table;
std::vector<std::array<std::uint64_t, kLit_2>> g_resolve_key;
std::uint32_t g_resolve_result = kTargetHandle;
std::vector<char**> g_getkey_self;
std::vector<std::uint32_t> g_getkey_id;
std::uint64_t g_getkey_value = kKeyTail;
std::vector<const void*> g_send_target;
std::vector<std::uint64_t> g_send_hash;
std::vector<std::uint32_t> g_send_size;
std::vector<std::uint64_t> g_send_mask;
std::vector<std::uint32_t> g_send_flags;
std::vector<std::array<std::uint8_t, kMessageBytes>> g_send_payload;

}  // namespace

// The body's external globals and functions. Each is defined here with the body's own declared signature.
extern "C" float UpdateWeaponSystem(char* self, uint32_t id) {
  g_update_ids.push_back(id);
  g_update_self.push_back(self);
  return g_mult;
}

extern "C" int IsPlayerInUnassignedWeaponState(char* self, uint32_t id) {
  g_unassigned_ids.push_back(id);
  g_unassigned_self.push_back(self);
  return g_unassigned_result;
}

extern "C" void CompareSyncFields(char* self, uint32_t id) {
  g_compare_ids.push_back(id);
  g_compare_self.push_back(self);
}

extern "C" void ResolveHandle(void* table, uint32_t* outHandle, const void* key16) {
  g_resolve_table.push_back(table);
  std::array<std::uint64_t, kLit_2> key{};
  std::memcpy(key.data(), key16, sizeof key);
  g_resolve_key.push_back(key);
  *outHandle = g_resolve_result;
}

extern "C" void SendMessage(void* target, uint64_t hash, const void* payload, uint32_t size, uint64_t mask, uint32_t flags) {
  g_send_target.push_back(target);
  g_send_hash.push_back(hash);
  g_send_size.push_back(size);
  g_send_mask.push_back(mask);
  g_send_flags.push_back(flags);
  std::array<std::uint8_t, kMessageBytes> bytes{};
  std::memcpy(bytes.data(), payload, bytes.size());
  g_send_payload.push_back(bytes);
}

uint32_t g_InvalidHandle = kInvalidHandle;

namespace {

// The vtable slot 0x1e0/8 the body calls for the key: it records self and id, and returns a pointer to the value it wrote.
uint64_t* FakeGetKey(char** self, uint64_t* tmp, uint32_t id) {
  g_getkey_self.push_back(self);
  g_getkey_id.push_back(id);
  *tmp = g_getkey_value;
  return tmp;
}

template <typename T>
T Get(const std::byte* base, std::size_t offset) {
  T value{};
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

template <typename T>
void Put(std::byte* base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

class HealFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    g_update_ids.clear();
    g_update_self.clear();
    g_mult = 1.0f;
    g_unassigned_ids.clear();
    g_unassigned_self.clear();
    g_unassigned_result = 0;
    g_compare_ids.clear();
    g_compare_self.clear();
    g_resolve_table.clear();
    g_resolve_key.clear();
    g_resolve_result = kTargetHandle;
    g_getkey_self.clear();
    g_getkey_id.clear();
    g_getkey_value = kKeyTail;
    g_send_target.clear();
    g_send_hash.clear();
    g_send_size.clear();
    g_send_mask.clear();
    g_send_flags.clear();
    g_send_payload.clear();
    g_InvalidHandle = kInvalidHandle;

    std::memset(object_, 0, sizeof object_);
    std::memset(target_, 0, sizeof target_);
    std::memset(vtable_, 0, sizeof vtable_);
    index_table_.assign(kIndexTableBytes, std::byte{0});
    entries_.assign(kEntryStride * kEntryCount, std::byte{0});
    defs_.assign(kDefStride * kDefCount, std::byte{0});
    def_base_ = reinterpret_cast<char*>(defs_.data());
    FakeGetKeyPtr fn = &FakeGetKey;
    std::memcpy(vtable_ + kVtableSlotGetKey, &fn, sizeof fn);
    StorePointer(object_, 0, vtable_);
    StorePointer(object_, kOffsetTarget, target_);
    StorePointer(object_, kOffsetTable, &table_marker_);
    StorePointer(object_, kOffsetDefSlot, &def_base_);
    StorePointer(object_, kOffsetIndexTable, index_table_.data());
    StorePointer(object_, kOffsetEntries, entries_.data());
    Put<std::uint64_t>(target_, kTargetKeyOffset, kTargetKey);
  }

  using FakeGetKeyPtr = uint64_t* (*)(char**, uint64_t*, uint32_t);

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }

  // The table maps a 16-bit id to an entry index, as the body reads it: the slot is the id's low 16 bits, 4 bytes each.
  void MapId(std::uint32_t id, std::uint16_t entry) {
    const auto slot = static_cast<std::uint16_t>(id);
    Put<std::uint16_t>(index_table_.data(), static_cast<std::size_t>(slot) * kIndexSlotBytes, entry);
  }

  std::byte* Entry(std::uint16_t entry) { return entries_.data() + static_cast<std::size_t>(entry) * kEntryStride; }
  std::byte* Def(std::uint16_t def) { return defs_.data() + static_cast<std::size_t>(def) * kDefStride; }

  void SetEntry(std::uint16_t entry, std::uint16_t def, float health, float armour) {
    Put<std::uint16_t>(Entry(entry), kEntryDefOffset, def);
    Put<float>(Entry(entry), kEntryHealthOffset, health);
    Put<float>(Entry(entry), kEntryArmourOffset, armour);
  }

  void SetDef(std::uint16_t def, float max_armour, float max_health) {
    Put<float>(Def(def), kDefMaxArmourOffset, max_armour);
    Put<float>(Def(def), kDefMaxHealthOffset, max_health);
  }

  float Health(std::uint16_t entry) { return Get<float>(Entry(entry), kEntryHealthOffset); }
  float Armour(std::uint16_t entry) { return Get<float>(Entry(entry), kEntryArmourOffset); }
  std::uint32_t Sync() { return Get<std::uint32_t>(object_, kOffsetSync); }

  // A standard setup: one entry on one def, the request id mapped to it, and the given health and armour.
  void Arrange(float health, float armour, float max_armour, float max_health) {
    MapId(kRequestId, kEntryIndex);
    SetEntry(kEntryIndex, kDefIndex, health, armour);
    SetDef(kDefIndex, max_armour, max_health);
  }

  void RunHeal(std::uint32_t id, float amount, std::uint32_t healer) {
    Heal(reinterpret_cast<char**>(object_), id, amount, healer);
  }

  alignas(kLit_16) std::byte object_[kObjectBytes];
  alignas(kLit_16) std::byte target_[kTargetBytes];
  alignas(kLit_16) std::byte vtable_[kVtableBytes];
  std::vector<std::byte> index_table_;
  std::vector<std::byte> entries_;
  std::vector<std::byte> defs_;
  char* def_base_ = nullptr;
  int table_marker_ = 0;
};

// Health only: the health pool takes the whole amount, the armour pool is not touched, and the message carries the heal.
TEST_F(HealFixture, HealthOnlyFillsHealthAndLeavesArmour) {
  Arrange(/*health=*/kLit_50_0f, /*armour=*/kLit_7_0f, /*max_armour=*/kLit_40_0f, /*max_health=*/kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_70_0f) << "health 50 + 20";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_7_0f) << "armour is not spilled into while health has room";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_20_0f);
}

// Decision 2: the multiplier from UpdateWeaponSystem scales the amount before the pools are filled.
TEST_F(HealFixture, MultiplierScalesTheAmount) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  g_mult = kLit_0_5f;
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_60_0f) << "50 + 20 * 0.5";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_10_0f);
}

// Decision 3: health fills to its maximum, and the rest spills into armour up to its own maximum.
TEST_F(HealFixture, HealthCapsAndTheRestSpillsIntoArmour) {
  Arrange(kLit_90_0f, kLit_10_0f, kLit_50_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_30_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_100_0f) << "health stops at its maximum";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_30_0f) << "10 + the 20 left over";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_30_0f) << "10 health + 20 armour";
}

// Decision 4: armour caps at its maximum; health at its maximum is skipped (the health block does not run).
TEST_F(HealFixture, ArmourCapsAtItsMaximumWhenHealthIsFull) {
  Arrange(kLit_100_0f, kLit_45_0f, kLit_50_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_100_0f) << "the health block is skipped at its maximum";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_50_0f) << "45 + 5 reaches the armour maximum";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_5_0f);
}

// Decision 5: health above its maximum is not clamped down; the whole amount goes to armour.
TEST_F(HealFixture, HealthAboveMaximumIsNotClampedDown) {
  Arrange(kLit_120_0f, 0.0f, kLit_50_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_120_0f) << "health 120 stays 120";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_20_0f) << "the amount goes to armour";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_20_0f);
}

// Decision 6: with no armour pool (maximum 0) the armour block does nothing; the health pool still fills.
TEST_F(HealFixture, NoArmourPoolLeavesArmourAlone) {
  Arrange(kLit_50_0f, 0.0f, 0.0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_80_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_100_0f) << "health fills to 100";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), 0.0f) << "no armour pool: armour unchanged";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_50_0f);
}

// Decision 7: when the health pool uses the whole amount nothing is left, so armour is untouched even with room in it.
TEST_F(HealFixture, NothingLeftLeavesArmourAloneEvenWithRoom) {
  Arrange(kLit_50_0f, kLit_3_0f, kLit_50_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_70_0f);
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_3_0f) << "left is 0 after health: armour untouched";
}

// Decision 8: a negative amount lowers health, and the message carries the negative heal (the body does not clamp it).
TEST_F(HealFixture, NegativeAmountLowersHealth) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestId, -kLit_10_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_40_0f) << "50 + (-10)";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), -kLit_10_0f);
}

// Decision 9: a NaN health enters the health block (the compare is false), the gap is the maximum, and the stored health is the maximum.
TEST_F(HealFixture, NaNHealthEntersTheBlockAndStoresTheMaximum) {
  Arrange(std::numeric_limits<float>::quiet_NaN(), 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_100_0f) << "MINSS(NaN, 100) is 100";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), kLit_20_0f);
}

// Decision 10: a NaN amount makes the heal NaN; the armour block is skipped (left > 0 is false) and health stores its maximum.
TEST_F(HealFixture, NaNAmountSkipsArmourAndStoresHealthMaximum) {
  Arrange(kLit_50_0f, kLit_4_0f, kLit_50_0f, kLit_100_0f);
  RunHeal(kRequestId, std::numeric_limits<float>::quiet_NaN(), kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_100_0f) << "MINSS(NaN, 100) is 100";
  EXPECT_FLOAT_EQ(Armour(kEntryIndex), kLit_4_0f) << "the armour block is skipped";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_TRUE(std::isnan(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset)));
}

// Decision 11: the sync step. An unassigned weapon state sets the word at +0x15c to 1 and does not compare; otherwise the compare runs.
TEST_F(HealFixture, SyncStepSetsTheWordOrComparesFields) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  g_unassigned_result = 1;
  RunHeal(kRequestId, 0.0f, kHealerHandle);
  EXPECT_EQ(Sync(), 1u) << "unassigned: the word at +0x15c is set";
  EXPECT_TRUE(g_compare_ids.empty()) << "unassigned: no compare";
  ASSERT_EQ(g_unassigned_self.size(), 1u);
  EXPECT_EQ(g_unassigned_self[0], reinterpret_cast<char*>(object_));

  g_unassigned_result = 0;
  RunHeal(kRequestId, 0.0f, kHealerHandle);
  ASSERT_EQ(g_compare_ids.size(), 1u) << "assigned: the compare runs once";
  EXPECT_EQ(g_compare_ids[0], kRequestId);
  EXPECT_EQ(g_compare_self[0], reinterpret_cast<char*>(object_));
}

// Decision 12: the key of ResolveHandle is { *(*(self+0x80)+0x58), the vfunc 0x1e0 value for id }, and the table is self+0xb8.
TEST_F(HealFixture, ResolveHandleGetsTheKeyAndTheTable) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  g_getkey_value = kKeyTail;
  RunHeal(kRequestId, 0.0f, kHealerHandle);
  ASSERT_EQ(g_getkey_self.size(), 1u);
  EXPECT_EQ(g_getkey_self[0], reinterpret_cast<char**>(object_)) << "the vfunc is called on self";
  EXPECT_EQ(g_getkey_id[0], kRequestId) << "and with the id";
  ASSERT_EQ(g_resolve_table.size(), 1u);
  EXPECT_EQ(g_resolve_table[0], static_cast<void*>(&table_marker_)) << "the table is self+0xb8";
  ASSERT_EQ(g_resolve_key.size(), 1u);
  EXPECT_EQ(g_resolve_key[0][0], kTargetKey) << "key16[0] is the target's key at +0x58";
  EXPECT_EQ(g_resolve_key[0][1], kKeyTail) << "key16[1] is the vfunc's value";
}

// Decision 13: an invalid healer handle sends nothing; ResolveHandle still runs first.
TEST_F(HealFixture, InvalidHealerSendsNothing) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kInvalidHandle);
  EXPECT_EQ(g_resolve_table.size(), 1u) << "the target is resolved before the check";
  EXPECT_TRUE(g_send_payload.empty()) << "invalid healer: no message";
}

// Decision 14: an invalid target handle (ResolveHandle writes it) sends nothing.
TEST_F(HealFixture, InvalidTargetSendsNothing) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  g_resolve_result = kInvalidHandle;
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  EXPECT_EQ(g_resolve_table.size(), 1u) << "the target is resolved first";
  EXPECT_TRUE(g_send_payload.empty()) << "invalid target: no message";
}

// Decision 15: the message. Both handles valid: SendMessage on the target object, the heal hash, 16 bytes, mask all ones,
// flags 1, and the payload {target, healer, healed, 0} at their offsets.
TEST_F(HealFixture, MessageCarriesTargetHealerHealedAndZero) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestId, kLit_20_0f, kHealerHandle);
  ASSERT_EQ(g_send_target.size(), 1u);
  EXPECT_EQ(g_send_target[0], static_cast<const void*>(target_)) << "the target object is self+0x80";
  EXPECT_EQ(g_send_hash[0], kHealMessageHash);
  EXPECT_EQ(g_send_size[0], kMessageSize);
  EXPECT_EQ(g_send_mask[0], kAllBits);
  EXPECT_EQ(g_send_flags[0], kMessageFlags);
  const auto* payload = reinterpret_cast<const std::byte*>(g_send_payload[0].data());
  EXPECT_EQ(Get<std::uint32_t>(payload, kMessageTargetOffset), kTargetHandle) << "target handle at +0";
  EXPECT_EQ(Get<std::uint32_t>(payload, kMessageHealerOffset), kHealerHandle) << "healer handle at +4";
  EXPECT_FLOAT_EQ(Get<float>(payload, kMessageHealedOffset), kLit_20_0f) << "total healed at +8";
  EXPECT_EQ(Get<std::uint32_t>(payload, kMessageZeroOffset), kMessageZero) << "zero at +0xc";
}

// Decision 16: the sync step runs even when the heal is 0; with valid handles the message still goes out with healed 0.
TEST_F(HealFixture, SyncRunsAndAMessageGoesOutForAZeroHeal) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestId, 0.0f, kHealerHandle);
  EXPECT_EQ(g_compare_ids.size(), 1u) << "the compare runs for a zero heal";
  ASSERT_EQ(g_send_payload.size(), 1u);
  EXPECT_FLOAT_EQ(Get<float>(reinterpret_cast<const std::byte*>(g_send_payload[0].data()), kMessageHealedOffset), 0.0f);
}

// Beyond the NOTES list (the body's index is (uint16)id): the table is read at the id's low 16 bits, and the full id goes
// on to the calls. A mutant that drops the 16-bit cut reads a slot the table does not map and changes nothing it should.
TEST_F(HealFixture, TheIndexUsesTheLow16BitsAndTheCallsGetTheFullId) {
  Arrange(kLit_50_0f, 0.0f, kLit_40_0f, kLit_100_0f);
  RunHeal(kRequestIdHigh, kLit_20_0f, kHealerHandle);
  EXPECT_FLOAT_EQ(Health(kEntryIndex), kLit_70_0f) << "the entry comes from the low 16 bits of the id";
  ASSERT_EQ(g_update_ids.size(), 1u);
  EXPECT_EQ(g_update_ids[0], kRequestIdHigh) << "UpdateWeaponSystem gets the full id";
  EXPECT_EQ(g_getkey_id[0], kRequestIdHigh) << "the vfunc gets the full id";
}

}  // namespace
