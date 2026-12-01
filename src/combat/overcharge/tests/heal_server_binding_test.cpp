// Tests for the PC binding of HealServer (src/runtime/combat/bindings/heal_server.cpp): the pin, the prologue gate, and the detour
// that runs the body. Nothing installs the binding in this seam (the cutover seam does), so the tests call the gate and the detour
// directly, on a fake image: a byte array holding the pinned prologue, and a fake object laid out at the offsets the body reads.
//
// Basis for running the body: HealServer is proven, and its code is the same on PC and Quest apart from its addresses (heal_server.cpp:3).
// The PC callee addresses and the invalid-handle word the body relies on were read from echovr.exe (heal_server_targets.h kHealCallees).
//
// Every fake writes its arguments and its `this` into its own vectors, so no two fakes share a record. The object is a byte array
// at the offsets heal_server.cpp reads, so a mutant that reads another offset reads zeros or other fields and fails a named case.

#include "runtime/combat/bindings/heal_server.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace {

namespace bh = nevr_combat::binding_heal_server;
namespace pin = nevr_combat_overcharge;

// The reconstructed body, called directly: what the entry runs for every amount once EnableBody has run.
void Detour(void* self, std::uint32_t id, float amount, std::uint64_t healer) {
  bh::Heal(reinterpret_cast<char**>(self), id, amount, static_cast<std::uint32_t>(healer));
}

// Named literals of this file (AGENTS.md "No magic numbers").
// The live PowerBoost check's bytes and RVA: powerboost.cpp:107 (HEAL_RVA) and :108 (HEAL_BYTES). powerboost.cpp includes windows.h,
// so its values are copied here with their lines, and the pin test compares the header with them.
constexpr std::size_t kPrologueLength = 13;
constexpr std::array<std::uint8_t, kPrologueLength> kPowerBoostHealBytes = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x56, 0x57,
                                                                             0x41, 0x56, 0x48, 0x83, 0xec, 0x70};
constexpr std::uint64_t kPowerBoostHealRva = 0xCECC40ull;
constexpr std::uint64_t kImageBase = 0x140000000ull;
constexpr std::uint64_t kHealVa = 0x140CECC40ull;

constexpr std::uint8_t kFlipMask = 0xffu;  // XOR with this changes every bit of the byte it touches

constexpr std::uint32_t kHealId = 0x00000002u;   // the damageable index the body looks up at [this+0xd0] + id * 4
constexpr std::size_t kIndexStride = 4;          // heal_server.cpp:44: the index table is read at id * 4
constexpr std::size_t kIndexSlots = kHealId + 1;
constexpr float kHealthMax = 100.0f;             // the definition's max health (def + 0x24)
constexpr float kAmount = 20.0f;                 // requested heal
constexpr float kDoubledMultiplier = 2.0f;       // what the fake UpdateWeaponSystem returns in the multiplier case
constexpr float kFullMultiplier = 1.0f;
constexpr std::uint32_t kUnassignedNo = 0;
constexpr std::uint32_t kUnassignedYes = 1;
constexpr std::uint32_t kTargetHandle = 0x00010002u;
constexpr std::uint32_t kHealerHandle = 0x00020003u;
constexpr std::uint32_t kHealerHighBits = 0x00000007u;  // above the handle: the body takes the low 32 bits only
constexpr std::uint32_t kInvalidHandle = 0xffffffffu;   // the body's g_InvalidHandle in this binding
constexpr std::uint64_t kHealMessageHash = 0x9fe9183334399f50ull;  // heal_server.cpp:24
constexpr std::uint32_t kMessageBytes = 0x10u;                     // heal_server.cpp:109, the size of the message
constexpr std::uint64_t kSendMask = ~std::uint64_t{0};
constexpr std::uint32_t kSendFlags = 1u;
constexpr std::uint64_t kKeyHead = 0x1122334455667788ull;  // the game's word at +0x58 (heal_server.cpp:87)
constexpr std::uint64_t kKeyTail = 0x99aabbccddeeff00ull;  // what the vtable getter returns (heal_server.cpp:91)

// The object layout the body reads (heal_server.cpp:41-109).
constexpr std::size_t kObjectBytes = 0x200;
constexpr std::size_t kGameBytes = 0x60;
constexpr std::size_t kOffVtable = 0x0;
constexpr std::size_t kOffGame = 0x80;
constexpr std::size_t kOffGameKey = 0x58;
constexpr std::size_t kOffTable = 0xb8;
constexpr std::size_t kOffDefs = 0xc0;
constexpr std::size_t kOffIndex = 0xd0;
constexpr std::size_t kOffEntries = 0x100;
constexpr std::size_t kOffSync = 0x15c;
constexpr std::size_t kGetKeyOffset = 0x1e0;
constexpr std::size_t kVtableSlots = kGetKeyOffset / sizeof(void*) + 1;
constexpr std::size_t kEntryStride = 0xb8;
constexpr std::size_t kEntryArmour = 0x1c;
constexpr std::size_t kEntryHealth = 0x20;
constexpr std::size_t kDefStride = 0x38;
constexpr std::size_t kDefMaxArmour = 0x20;
constexpr std::size_t kDefMaxHealth = 0x24;
constexpr std::size_t kEntryCount = 1;
constexpr std::size_t kDefCount = 1;
constexpr std::size_t kMessageHealer = 0x04;
constexpr std::size_t kMessageTotal = 0x08;

using GetKeyFn = std::uint64_t* (*)(char**, std::uint64_t*, std::uint32_t);

// Fakes. Each writes its own arguments and `this` into its own vectors (trap 23c).
std::vector<void*> g_update_self;
std::vector<std::uint32_t> g_update_id;
float g_update_result = kFullMultiplier;
float FakeUpdateWeaponSystem(void* self, std::uint32_t id) {
  g_update_self.push_back(self);
  g_update_id.push_back(id);
  return g_update_result;
}

std::vector<void*> g_unassigned_self;
std::vector<std::uint32_t> g_unassigned_id;
int g_unassigned_result = static_cast<int>(kUnassignedNo);
int FakeIsPlayerUnassigned(void* self, std::uint32_t id) {
  g_unassigned_self.push_back(self);
  g_unassigned_id.push_back(id);
  return g_unassigned_result;
}

std::vector<void*> g_compare_self;
std::vector<std::uint32_t> g_compare_id;
void FakeCompareSyncFields(void* self, std::uint32_t id) {
  g_compare_self.push_back(self);
  g_compare_id.push_back(id);
}

// The two 64-bit argument slots the body reads (the 16-byte key).
constexpr std::size_t kHealArgsBytes = 2 * sizeof(std::uint64_t);

std::vector<void*> g_resolve_table;
std::vector<std::uint32_t*> g_resolve_out;
std::vector<std::array<std::uint8_t, kHealArgsBytes>> g_resolve_key;
void FakeResolveHandle(void* table, std::uint32_t* out_handle, const void* key16) {
  g_resolve_table.push_back(table);
  g_resolve_out.push_back(out_handle);
  std::array<std::uint8_t, kHealArgsBytes> key{};
  std::memcpy(key.data(), key16, key.size());
  g_resolve_key.push_back(key);
  *out_handle = kTargetHandle;
}

std::vector<void*> g_send_target;
std::vector<std::uint64_t> g_send_hash;
std::vector<std::uint32_t> g_send_size;
std::vector<std::uint64_t> g_send_mask;
std::vector<std::uint32_t> g_send_flags;
std::vector<std::array<std::uint8_t, kMessageBytes>> g_send_payload;
void FakeSendMessage(void* target, std::uint64_t hash, const void* payload, std::uint32_t size, std::uint64_t mask,
                     std::uint32_t flags) {
  g_send_target.push_back(target);
  g_send_hash.push_back(hash);
  g_send_size.push_back(size);
  g_send_mask.push_back(mask);
  g_send_flags.push_back(flags);
  std::array<std::uint8_t, kMessageBytes> bytes{};
  std::memcpy(bytes.data(), payload, bytes.size());
  g_send_payload.push_back(bytes);
}

std::uint64_t* FakeGetKey(char** self, std::uint64_t* tmp, std::uint32_t id) {
  (void)self;
  (void)id;
  *tmp = kKeyTail;
  return tmp;
}

// The stock HealServer the entry falls back to: it records each call into its own vector, and heals nothing.
struct StockCall {
  void* self;
  std::uint32_t id;
  float amount;
  std::uint64_t a4;
  std::uint64_t a5;
};
std::vector<StockCall> g_stock_calls;
void FakeStockHeal(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5) {
  g_stock_calls.push_back({self, id, amount, a4, a5});
}

constexpr std::uint64_t kStackArg = 0x5555;

template <typename T>
T Get(const std::uint8_t* base, std::size_t offset) {
  T value{};
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

template <typename T>
void Put(std::uint8_t* base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

class HealBindingFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    g_update_self.clear();
    g_update_id.clear();
    g_update_result = kFullMultiplier;
    g_unassigned_self.clear();
    g_unassigned_id.clear();
    g_unassigned_result = static_cast<int>(kUnassignedYes);
    g_compare_self.clear();
    g_compare_id.clear();
    g_resolve_table.clear();
    g_resolve_out.clear();
    g_resolve_key.clear();
    g_send_target.clear();
    g_send_hash.clear();
    g_send_size.clear();
    g_send_mask.clear();
    g_send_flags.clear();
    g_send_payload.clear();

    g_stock_calls.clear();
    bh::g_stock_heal = &FakeStockHeal;
    bh::g_body_enabled.store(false);
    bh::g_pc = {};
    bh::g_pc.update_weapon_system = &FakeUpdateWeaponSystem;
    bh::g_pc.is_player_unassigned_weapon_state = &FakeIsPlayerUnassigned;
    bh::g_pc.compare_sync_fields = &FakeCompareSyncFields;
    bh::g_pc.resolve_handle = &FakeResolveHandle;
    bh::g_pc.send_message = &FakeSendMessage;

    std::memset(object_.data(), 0, object_.size());
    std::memset(game_.data(), 0, game_.size());
    std::memset(vtable_.data(), 0, sizeof vtable_);
    std::memcpy(&vtable_[kGetKeyOffset / sizeof(void*)], &get_key_, sizeof(void*));
    index_.assign(kIndexSlots * kIndexStride, std::uint8_t{0});
    entries_.assign(kEntryCount * kEntryStride, std::uint8_t{0});
    defs_.assign(kDefCount * kDefStride, std::uint8_t{0});
    def_base_ = defs_.data();
    table_bytes_.assign(kIndexStride, std::uint8_t{0});

    Put<void*>(object_.data(), kOffVtable, static_cast<void*>(vtable_.data()));
    Put<void*>(object_.data(), kOffGame, static_cast<void*>(game_.data()));
    Put<std::uint64_t>(game_.data(), kOffGameKey, kKeyHead);
    Put<void*>(object_.data(), kOffTable, static_cast<void*>(table_bytes_.data()));
    Put<std::uint8_t**>(object_.data(), kOffDefs, &def_base_);
    Put<void*>(object_.data(), kOffIndex, static_cast<void*>(index_.data()));
    Put<void*>(object_.data(), kOffEntries, static_cast<void*>(entries_.data()));
    // The one entry: definition 0, no armour and no health yet.
    Put<std::uint16_t>(entries_.data(), 0, 0);
    Put<float>(entries_.data(), kEntryArmour, 0.0f);
    Put<float>(entries_.data(), kEntryHealth, 0.0f);
    // The one definition: max armour 0 (the armour step is skipped), max health kHealthMax.
    Put<float>(defs_.data(), kDefMaxArmour, 0.0f);
    Put<float>(defs_.data(), kDefMaxHealth, kHealthMax);
  }

  void TearDown() override {
    bh::g_pc = {};
    bh::g_stock_heal = nullptr;
    bh::g_body_enabled.store(false);
  }

  // The health the body wrote to the one entry (entry + 0x20).
  float Health() const { return Get<float>(entries_.data(), kEntryHealth); }

  GetKeyFn get_key_ = &FakeGetKey;
  std::array<std::uint8_t, kObjectBytes> object_{};
  std::array<std::uint8_t, kGameBytes> game_{};
  std::array<void*, kVtableSlots> vtable_{};
  std::vector<std::uint8_t> index_;
  std::vector<std::uint8_t> entries_;
  std::vector<std::uint8_t> defs_;
  std::vector<std::uint8_t> table_bytes_;
  std::uint8_t* def_base_ = nullptr;
};

// The pin: the header's RVA, VA and bytes are the ones the live PowerBoost check uses.
TEST(HealServerBindingPin, PinIsTheLivePowerBoostCheck) {
  EXPECT_EQ(pin::kHealServerRva, kPowerBoostHealRva);
  EXPECT_EQ(pin::kHealServerImageBase, kImageBase);
  EXPECT_EQ(pin::kHealServerVa, kHealVa);
  EXPECT_EQ(pin::kHealServerPrologueBytes, kPrologueLength);
  EXPECT_EQ(pin::kHealServerPrologue, kPowerBoostHealBytes);
}

// The callee pins: each VA is the CALL target in HealServer's disassembly (echovr.exe 0x140cecc40: CALL 0x140cece70 at 0x140cecc80,
// CALL 0x140d09db0 at 0x140cecd20, CALL 0x140d43c70 at 0x140cecd3b, CALL 0x1401c92d0 at 0x140cecd95, CALL 0x1405100a0 at 0x140cece48;
// `MOV EAX, [0x141ffcea0]` at 0x140cecd9a), in the order the binding's PcFunctions lists them.
TEST(HealServerBindingPin, CalleePinsAreTheCallTargetsInTheDisassembly) {
  constexpr std::array<std::uint64_t, pin::kHealCalleeCount> kCallTargets = {0x140cece70ull, 0x140d09db0ull, 0x140d43c70ull,
                                                                             0x1401c92d0ull, 0x1405100a0ull};
  constexpr std::uint64_t kInvalidHandleVa = 0x141ffcea0ull;
  for (std::size_t i = 0; i < pin::kHealCalleeCount; ++i) {
    SCOPED_TRACE(pin::kHealCallees[i].name);
    EXPECT_EQ(pin::kHealServerImageBase + pin::kHealCallees[i].rva, kCallTargets[i]);
  }
  EXPECT_EQ(pin::kHealServerImageBase + pin::kHealInvalidHandleRva, kInvalidHandleVa);
}

// The gate: a matching prologue installs, and a change at any one byte refuses, naming that byte.
TEST(HealServerBindingGate, MatchingPrologueIsInstallable) {
  std::array<std::uint8_t, kPrologueLength> live = pin::kHealServerPrologue;
  const bh::InstallCheck check = bh::CheckInstall(live.data());
  EXPECT_EQ(check.result, bh::InstallResult::kInstall);
  EXPECT_EQ(check.first_difference, kPrologueLength);
}

TEST(HealServerBindingGate, EveryChangedByteRefusesAndIsNamed) {
  for (std::size_t i = 0; i < kPrologueLength; ++i) {
    SCOPED_TRACE(i);
    std::array<std::uint8_t, kPrologueLength> live = pin::kHealServerPrologue;
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
    const bh::InstallCheck check = bh::CheckInstall(live.data());
    EXPECT_EQ(check.result, bh::InstallResult::kPrologueMismatch);
    EXPECT_EQ(check.first_difference, i);
  }
}

// The detour runs the body: the entry's health is raised, and the heal message goes to the game with the two handles and the total.
TEST_F(HealBindingFixture, DetourCallsTheBodyAndSendsTheHeal) {
  Detour(object_.data(), kHealId, kAmount, kHealerHandle);
  EXPECT_EQ(Health(), kAmount);
  ASSERT_EQ(g_send_hash.size(), 1u);
  EXPECT_EQ(g_send_target[0], static_cast<void*>(game_.data()));
  EXPECT_EQ(g_send_hash[0], kHealMessageHash);
  EXPECT_EQ(g_send_size[0], kMessageBytes);
  EXPECT_EQ(g_send_mask[0], kSendMask);
  EXPECT_EQ(g_send_flags[0], kSendFlags);
  EXPECT_EQ(Get<std::uint32_t>(g_send_payload[0].data(), 0), kTargetHandle) << "target handle at +0";
  EXPECT_EQ(Get<std::uint32_t>(g_send_payload[0].data(), kMessageHealer), kHealerHandle) << "healer handle at +4";
  EXPECT_EQ(Get<float>(g_send_payload[0].data(), kMessageTotal), kAmount) << "total healed at +8";
}

// The adapter forwards the multiplier the callee returns, and the arguments the body passes it.
TEST_F(HealBindingFixture, UpdateWeaponSystemMultiplierScalesTheHealAndGetsTheArguments) {
  g_update_result = kDoubledMultiplier;
  Detour(object_.data(), kHealId, kAmount, kHealerHandle);
  EXPECT_EQ(Health(), kAmount * kDoubledMultiplier);
  ASSERT_EQ(g_update_self.size(), 1u);
  EXPECT_EQ(g_update_self[0], static_cast<void*>(object_.data()));
  EXPECT_EQ(g_update_id[0], kHealId);
}

// An unassigned weapon state of zero runs the sync comparison, with the same two arguments.
TEST_F(HealBindingFixture, ZeroUnassignedStateRunsCompareSyncFields) {
  g_unassigned_result = static_cast<int>(kUnassignedNo);
  Detour(object_.data(), kHealId, kAmount, kHealerHandle);
  ASSERT_EQ(g_compare_self.size(), 1u);
  EXPECT_EQ(g_compare_self[0], static_cast<void*>(object_.data()));
  EXPECT_EQ(g_compare_id[0], kHealId);
  EXPECT_EQ(Get<std::uint32_t>(object_.data(), kOffSync), 0u);
}

// A non-zero unassigned state sets the flag and does not run the comparison.
TEST_F(HealBindingFixture, NonZeroUnassignedStateSetsTheFlagAndSkipsCompare) {
  g_unassigned_result = static_cast<int>(kUnassignedYes);
  Detour(object_.data(), kHealId, kAmount, kHealerHandle);
  EXPECT_TRUE(g_compare_self.empty());
  EXPECT_EQ(Get<std::uint32_t>(object_.data(), kOffSync), kUnassignedYes);
}

// No resolved target: the handle is the invalid one, the body returns before the send, and the health is still written.
TEST_F(HealBindingFixture, UnresolvedTargetRefusesTheSend) {
  bh::g_pc.resolve_handle = nullptr;
  Detour(object_.data(), kHealId, kAmount, kHealerHandle);
  EXPECT_TRUE(g_send_hash.empty());
  EXPECT_EQ(Health(), kAmount);
}

// The healer handle is 64 bits in the register; the body takes its low 32 bits, and the message carries them.
TEST_F(HealBindingFixture, HealerHandleTakesTheLowBits) {
  const std::uint64_t wide = (static_cast<std::uint64_t>(kHealerHighBits) << 32) | kHealerHandle;
  Detour(object_.data(), kHealId, kAmount, wide);
  ASSERT_EQ(g_send_hash.size(), 1u);
  EXPECT_EQ(Get<std::uint32_t>(g_send_payload[0].data(), kMessageHealer), kHealerHandle);
}

// The entry before EnableBody: an ordinary amount runs the stock function with its arguments unchanged, and the body does nothing.
TEST_F(HealBindingFixture, EntryRunsTheStockFunctionUntilTheBodyIsEnabled) {
  EXPECT_FALSE(bh::BodyEnabled());
  bh::HealServerEntry(object_.data(), kHealId, kAmount, kHealerHandle, kStackArg);
  ASSERT_EQ(g_stock_calls.size(), 1u);
  EXPECT_EQ(g_stock_calls[0].self, static_cast<void*>(object_.data()));
  EXPECT_EQ(g_stock_calls[0].id, kHealId);
  EXPECT_EQ(g_stock_calls[0].amount, kAmount);
  EXPECT_EQ(g_stock_calls[0].a4, kHealerHandle);
  EXPECT_EQ(g_stock_calls[0].a5, kStackArg);
  EXPECT_EQ(Health(), 0.0f);
  EXPECT_TRUE(g_send_hash.empty());
}

// EnableBody wires the five callees and the invalid-handle word, and turns the body on.
TEST_F(HealBindingFixture, EnableBodyWiresTheCalleesAndTheInvalidHandle) {
  bh::g_pc = {};
  bh::g_InvalidHandle = 0;
  bh::HealCallees callees{};
  callees.update_weapon_system = reinterpret_cast<void*>(&FakeUpdateWeaponSystem);
  callees.is_player_unassigned_weapon_state = reinterpret_cast<void*>(&FakeIsPlayerUnassigned);
  callees.compare_sync_fields = reinterpret_cast<void*>(&FakeCompareSyncFields);
  callees.resolve_handle = reinterpret_cast<void*>(&FakeResolveHandle);
  callees.send_message = reinterpret_cast<void*>(&FakeSendMessage);
  callees.invalid_handle = kInvalidHandle;
  bh::EnableBody(callees);
  EXPECT_TRUE(bh::BodyEnabled());
  EXPECT_TRUE(bh::g_pc.update_weapon_system == &FakeUpdateWeaponSystem);
  EXPECT_TRUE(bh::g_pc.is_player_unassigned_weapon_state == &FakeIsPlayerUnassigned);
  EXPECT_TRUE(bh::g_pc.compare_sync_fields == &FakeCompareSyncFields);
  EXPECT_TRUE(bh::g_pc.resolve_handle == &FakeResolveHandle);
  EXPECT_TRUE(bh::g_pc.send_message == &FakeSendMessage);
  EXPECT_EQ(bh::g_InvalidHandle, kInvalidHandle);
}

// With the body enabled an ordinary amount runs the body, with the healer handle the stock function takes in R9D, and not the stock function.
TEST_F(HealBindingFixture, EntryRunsTheBodyForAnOrdinaryHealOnceEnabled) {
  bh::g_body_enabled.store(true);
  const std::uint64_t wide = (static_cast<std::uint64_t>(kHealerHighBits) << 32) | kHealerHandle;
  bh::HealServerEntry(object_.data(), kHealId, kAmount, wide, kStackArg);
  EXPECT_TRUE(g_stock_calls.empty());
  EXPECT_EQ(Health(), kAmount);
  ASSERT_EQ(g_send_hash.size(), 1u);
  EXPECT_EQ(Get<std::uint32_t>(g_send_payload[0].data(), kMessageHealer), kHealerHandle);
}

// A marker never reaches the body or the stock function, enabled or not: it is routed (here to no sink) and the heal does not happen.

// A heal of a million or more is not a heal (the content set's POWER BOOST marker): neither the body nor the stock function runs, and the
// entry counts it. One just under the bound is still a heal.
TEST_F(HealBindingFixture, AnAmountOfAMillionIsDroppedAndCountedNotRunAsAHeal) {
  (void)bh::TakeLargeHealDrops();
  for (const bool enabled : {false, true}) {
    SCOPED_TRACE(enabled);
    bh::g_body_enabled.store(enabled);
    bh::HealServerEntry(object_.data(), kHealId, 1020010.0f, kHealerHandle, 0);
    bh::HealServerEntry(object_.data(), kHealId, std::numeric_limits<float>::quiet_NaN(), kHealerHandle, 0);
    EXPECT_TRUE(g_stock_calls.empty());
    EXPECT_EQ(Health(), 0.0f);
    EXPECT_EQ(bh::TakeLargeHealDrops(), 2u);
    EXPECT_EQ(bh::TakeLargeHealDrops(), 0u) << "reading clears it";
  }
}

TEST_F(HealBindingFixture, AnAmountJustUnderAMillionStillRunsTheBody) {
  (void)bh::TakeLargeHealDrops();
  bh::g_body_enabled.store(true);
  bh::HealServerEntry(object_.data(), kHealId, 999999.0f, kHealerHandle, 0);
  EXPECT_EQ(bh::TakeLargeHealDrops(), 0u);
  EXPECT_EQ(Health(), kHealthMax) << "the body ran and filled health to its maximum";
}

}  // namespace
