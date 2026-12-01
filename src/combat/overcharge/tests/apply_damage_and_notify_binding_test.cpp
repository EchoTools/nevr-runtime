// Tests for the PC binding of ApplyDamageAndNotify (src/runtime/combat/bindings/apply_damage_and_notify.cpp). The binding includes the
// body (src/combat/overcharge/apply_damage_and_notify.cpp, kept byte for byte) and defines what the PC build supplies: the two
// continuation chunks, through PcFunctions; the install gate (CheckInstall); the Rule 6 line of a refused install; and the detour.
// The body's own test is apply_damage_and_notify_test.cpp; this file tests the binding.
#include "runtime/combat/bindings/apply_damage_and_notify.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace bapply = nevr_combat::binding_apply_damage_and_notify;

namespace {

// Named literals of this file (AGENTS.md "No magic numbers").
constexpr std::uint8_t kFlipMask = 0xff;                 // XOR mask that changes one prologue byte
constexpr std::size_t kObjectBytes = 0x200;
constexpr std::size_t kOffsetDefSlot = 0xc0;             // [self+0xc0] -> pointer to the def base pointer
constexpr std::size_t kOffsetIndexTable = 0xd0;          // [self+0xd0] -> u16 index table, 4 bytes per slot
constexpr std::size_t kOffsetEntries = 0x100;            // [self+0x100] -> entries
constexpr std::size_t kIndexSlotBytes = 4;
constexpr std::size_t kIndexTableBytes = 0x40000;        // every 16-bit slot
constexpr std::uint32_t kSlotMask = 0xffff;
constexpr std::size_t kEntryStride = 0xb8;
constexpr std::size_t kEntryCount = 8;
constexpr std::size_t kEntryDefOffset = 0;
constexpr std::size_t kEntryFlagsOffset = 2;
constexpr std::size_t kDefStride = 0x38;
constexpr std::size_t kDefCount = 4;
constexpr std::size_t kDefFlagsOffset = 0x18;
constexpr std::uint8_t kEntryHeadFlag = 0x04;            // entry flag bit 2: the def check follows
constexpr std::uint8_t kDefGateFlag = 0x40;              // def flag bit 6: the early return is not taken
constexpr std::uint8_t kNoFlag = 0x00;
constexpr std::uint32_t kId = 0x00000123;
constexpr std::uint16_t kEntryIndex = 3;
constexpr std::uint16_t kDefIndex = 2;
constexpr float kDamage = 37.5f;
constexpr std::uint64_t kArg4 = 0x0badc0ffee123456ull;
constexpr std::size_t kPinnedPrologueBytes = 13;
constexpr std::size_t kChunksOpen = 2;
constexpr std::size_t kNoOpenCallee = 0;
constexpr std::size_t kOneOpenCallee = 1;
constexpr std::size_t kFirstByte = 0;
constexpr const char* kExpectedRule6Line =
    "[NEVR.PATCH] hook failed name=ApplyDamageAndNotify va=0x140CC10B0 expected=f30f1154241889542410535556 "
    "actual=0c0f1154241889542410535556 first_difference=0 "
    "consequence=binding not installed; the stock damage path runs unchanged";

// Fakes. Each records its arguments in its own record (trap 23c): a variable two fakes share would hide a swapped argument.
struct Chunk1110Record {
  int calls = 0;
  char* self = nullptr;
  std::uint32_t id = 0;
  float damage = 0.0f;
  std::uint64_t arg4 = 0;
  char* entry = nullptr;
  char* def = nullptr;
};
Chunk1110Record g_record_1110;
void FakeChunk1110(char* self, std::uint32_t id, float damage, std::uint64_t arg4, char* entry, char* def) {
  ++g_record_1110.calls;
  g_record_1110.self = self;
  g_record_1110.id = id;
  g_record_1110.damage = damage;
  g_record_1110.arg4 = arg4;
  g_record_1110.entry = entry;
  g_record_1110.def = def;
}

int g_calls_1395 = 0;
void FakeChunk1395() { ++g_calls_1395; }

class BindingFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    bapply::g_pc = bapply::PcFunctions{};
    g_record_1110 = Chunk1110Record{};
    g_calls_1395 = 0;

    std::memset(object_, 0, sizeof object_);
    index_table_.assign(kIndexTableBytes, std::byte{0});
    entries_.assign(kEntryStride * kEntryCount, std::byte{0});
    defs_.assign(kDefStride * kDefCount, std::byte{0});
    def_base_ = reinterpret_cast<char*>(defs_.data());
    StorePointer(kOffsetDefSlot, &def_base_);
    StorePointer(kOffsetIndexTable, index_table_.data());
    StorePointer(kOffsetEntries, entries_.data());

    const auto slot = static_cast<std::size_t>(kId & kSlotMask);
    std::memcpy(index_table_.data() + slot * kIndexSlotBytes, &kEntryIndex, sizeof kEntryIndex);
    SetEntry(kEntryIndex, kDefIndex, kNoFlag);
    SetDef(kDefIndex, kNoFlag);
  }

  void StorePointer(std::size_t offset, const void* value) { std::memcpy(object_ + offset, &value, sizeof value); }

  std::byte* Entry(std::uint16_t entry) { return entries_.data() + static_cast<std::size_t>(entry) * kEntryStride; }
  std::byte* Def(std::uint16_t def) { return defs_.data() + static_cast<std::size_t>(def) * kDefStride; }

  void SetEntry(std::uint16_t entry, std::uint16_t def, std::uint8_t flags) {
    std::memcpy(Entry(entry) + kEntryDefOffset, &def, sizeof def);
    std::memcpy(Entry(entry) + kEntryFlagsOffset, &flags, sizeof flags);
  }
  void SetDef(std::uint16_t def, std::uint8_t flags) { std::memcpy(Def(def) + kDefFlagsOffset, &flags, sizeof flags); }

  char* Self() { return reinterpret_cast<char*>(object_); }

  std::byte object_[kObjectBytes];
  std::vector<std::byte> index_table_;
  std::vector<std::byte> entries_;
  std::vector<std::byte> defs_;
  char* def_base_ = nullptr;
};

// ---- the pins --------------------------------------------------------------------------------------------------------------

// The 13 bytes are the ones powerboost.cpp:114 (APPLY_BYTES) compares; this case writes them out again, so a change to either copy fails.
TEST(ApplyBindingPins, PrologueIsTheThirteenBytesThePowerBoostCheckCompares) {
  const std::array<std::uint8_t, kPinnedPrologueBytes> pinned = {0xf3, 0x0f, 0x11, 0x54, 0x24, 0x18, 0x89,
                                                                 0x54, 0x24, 0x10, 0x53, 0x55, 0x56};
  EXPECT_EQ(bapply::kPrologueBytes, kPinnedPrologueBytes);
  EXPECT_EQ(std::memcmp(bapply::kApplyDamageAndNotifyPrologue.data(), pinned.data(), kPinnedPrologueBytes), 0);
}

TEST(ApplyBindingPins, TwoChunksAreOpen) { EXPECT_EQ(bapply::kOpenCalleeCount, kChunksOpen); }

// ---- the gate --------------------------------------------------------------------------------------------------------------

TEST(ApplyBindingGate, InstallsOnlyWhenThePrologueMatchesAndNoCalleeIsOpen) {
  auto live = bapply::kApplyDamageAndNotifyPrologue;
  const auto check = bapply::CheckInstall(live.data(), kNoOpenCallee);
  EXPECT_EQ(check.result, bapply::InstallResult::kInstall);
  EXPECT_EQ(check.first_difference, bapply::kPrologueBytes);
}

TEST(ApplyBindingGate, RefusesAChangedByteAndNamesTheFirstByteThatDiffers) {
  for (std::size_t i = 0; i < bapply::kPrologueBytes; ++i) {
    SCOPED_TRACE(::testing::Message() << "prologue byte " << i);
    auto live = bapply::kApplyDamageAndNotifyPrologue;
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
    const auto check = bapply::CheckInstall(live.data(), kNoOpenCallee);
    EXPECT_EQ(check.result, bapply::InstallResult::kPrologueMismatch);
    EXPECT_EQ(check.first_difference, i);
  }
}

TEST(ApplyBindingGate, RefusesWhileAnyCalleeIsOpen) {
  const auto live = bapply::kApplyDamageAndNotifyPrologue;
  for (const std::size_t open : {kOneOpenCallee, bapply::kOpenCalleeCount}) {
    SCOPED_TRACE(::testing::Message() << "open callees " << open);
    const auto check = bapply::CheckInstall(live.data(), open);
    EXPECT_EQ(check.result, bapply::InstallResult::kUnestablished);
    EXPECT_EQ(check.first_difference, bapply::kPrologueBytes);
  }
}

TEST(ApplyBindingGate, AChangedPrologueIsReportedBeforeAnOpenCallee) {
  auto live = bapply::kApplyDamageAndNotifyPrologue;
  live[kFirstByte] = static_cast<std::uint8_t>(live[kFirstByte] ^ kFlipMask);
  const auto check = bapply::CheckInstall(live.data(), bapply::kOpenCalleeCount);
  EXPECT_EQ(check.result, bapply::InstallResult::kPrologueMismatch);
  EXPECT_EQ(check.first_difference, kFirstByte);
}

// ---- the Rule 6 line -------------------------------------------------------------------------------------------------------

TEST(ApplyBindingRule6, MismatchLineNamesTheHookItsBytesTheDifferenceAndTheConsequence) {
  auto live = bapply::kApplyDamageAndNotifyPrologue;
  live[kFirstByte] = static_cast<std::uint8_t>(live[kFirstByte] ^ kFlipMask);
  const auto check = bapply::CheckInstall(live.data(), kNoOpenCallee);
  ASSERT_EQ(check.result, bapply::InstallResult::kPrologueMismatch);
  EXPECT_EQ(bapply::Rule6MismatchLine(live.data(), check.first_difference), std::string(kExpectedRule6Line));
}

// ---- the detour ------------------------------------------------------------------------------------------------------------

TEST_F(BindingFixture, DetourCallsTheBodyWithTheSameArguments) {
  bapply::g_pc.chunk_1110 = &FakeChunk1110;
  bapply::g_pc.chunk_1395 = &FakeChunk1395;
  bapply::ApplyDamageAndNotifyDetour(Self(), kId, kDamage, kArg4);
  ASSERT_EQ(g_record_1110.calls, 1) << "the body runs the chunk at 0x140CC1110 once";
  EXPECT_EQ(g_record_1110.self, Self()) << "RCX reaches the body as self";
  EXPECT_EQ(g_record_1110.id, kId) << "EDX reaches the body as id";
  EXPECT_EQ(g_record_1110.damage, kDamage) << "XMM2 reaches the body as damage";
  EXPECT_EQ(g_record_1110.arg4, kArg4) << "R9 reaches the body as arg4";
  EXPECT_EQ(g_record_1110.entry, reinterpret_cast<char*>(Entry(kEntryIndex)));
  EXPECT_EQ(g_record_1110.def, reinterpret_cast<char*>(Def(kDefIndex)));
  EXPECT_EQ(g_calls_1395, 0) << "the epilogue is not taken on this path";
}

TEST_F(BindingFixture, DetourTakesTheEpilogueWhenTheEntryFlagIsSetAndTheDefFlagIsClear) {
  bapply::g_pc.chunk_1110 = &FakeChunk1110;
  bapply::g_pc.chunk_1395 = &FakeChunk1395;
  SetEntry(kEntryIndex, kDefIndex, kEntryHeadFlag);
  SetDef(kDefIndex, kNoFlag);
  bapply::ApplyDamageAndNotifyDetour(Self(), kId, kDamage, kArg4);
  EXPECT_EQ(g_calls_1395, 1) << "the early return runs the epilogue chunk";
  EXPECT_EQ(g_record_1110.calls, 0) << "the chunk at 0x140CC1110 is not entered on the early return";
}

TEST_F(BindingFixture, DetourEntersTheChunkWhenBothFlagsAreSet) {
  bapply::g_pc.chunk_1110 = &FakeChunk1110;
  bapply::g_pc.chunk_1395 = &FakeChunk1395;
  SetEntry(kEntryIndex, kDefIndex, kEntryHeadFlag);
  SetDef(kDefIndex, kDefGateFlag);
  bapply::ApplyDamageAndNotifyDetour(Self(), kId, kDamage, kArg4);
  EXPECT_EQ(g_record_1110.calls, 1) << "the def flag set lets the body enter the chunk at 0x140CC1110";
  EXPECT_EQ(g_calls_1395, 0);
}

// With no chunk wired the detour returns without a call (the null guards); once one is wired the same call reaches it.
TEST_F(BindingFixture, DetourWithNoChunkWiredReturnsAndCallsOnceWired) {
  bapply::ApplyDamageAndNotifyDetour(Self(), kId, kDamage, kArg4);
  EXPECT_EQ(g_record_1110.calls, 0);
  EXPECT_EQ(g_calls_1395, 0);
  bapply::g_pc.chunk_1110 = &FakeChunk1110;
  bapply::ApplyDamageAndNotifyDetour(Self(), kId, kDamage, kArg4);
  EXPECT_EQ(g_record_1110.calls, 1) << "once the chunk is wired, the same detour call reaches it";
}

}  // namespace
