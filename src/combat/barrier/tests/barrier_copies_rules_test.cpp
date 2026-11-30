// Tests for the barrier copies' decisions (src/combat/barrier/barrier_copies_rules.h). The expected bytes are written here as the
// values src/runtime/combat/barrier_copies.h (the module this replaces) holds, not computed from the header under test, so a changed
// marker or show byte fails a named case.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "combat/barrier/barrier_copies_rules.h"
#include "combat/barrier/barrier_copies_targets.h"

namespace rules = nevr_combat::barrier_copies_rules;
namespace targets = nevr_combat::barrier_copies_targets;

namespace {

// The old module's values (src/runtime/combat/barrier_copies.h): the markers as little-endian imm32 bytes.
constexpr std::size_t kSymbolLen = 8;
constexpr std::uint8_t kOldSmokeSymbol[kSymbolLen] = {0x48, 0xc7, 0x45, 0xd7, 0x4b, 0x4f, 0x4d, 0x53};  // 0x534D4F4B
constexpr std::uint8_t kOldPointSymbol[kSymbolLen] = {0x48, 0xc7, 0x45, 0xd7, 0x50, 0x4f, 0x49, 0x4e};  // 0x4E494F50
constexpr std::uint8_t kOldShowOn[5] = {0xc6, 0x44, 0x24, 0x48, 0x01};
constexpr std::uint8_t kOldShowOff[5] = {0xc6, 0x44, 0x24, 0x48, 0x00};
constexpr std::size_t kOpcodeBytes = 4;
constexpr std::size_t kCopies = 2;
constexpr std::size_t kRowsPerCopy = 3;
constexpr std::size_t kFirstRow = 0;
constexpr std::size_t kSecondRow = 1;
constexpr std::size_t kThirdRow = 2;
constexpr std::size_t kFourthRow = 3;
constexpr std::size_t kFifthRow = 4;
constexpr std::size_t kSixthRow = 5;

}  // namespace

TEST(BarrierCopiesRules, SmokeMarkerIsTheOldFileValueLittleEndian) {
  const auto symbol = rules::kSmokeParamSymbol;
  ASSERT_EQ(symbol.size(), kSymbolLen);
  for (std::size_t i = 0; i < kSymbolLen; ++i) {
    EXPECT_EQ(symbol[i], kOldSmokeSymbol[i]) << "byte " << i;
  }
}

TEST(BarrierCopiesRules, PointMarkerIsTheOldFileValueLittleEndian) {
  const auto symbol = rules::kPointParamSymbol;
  ASSERT_EQ(symbol.size(), kSymbolLen);
  for (std::size_t i = 0; i < kSymbolLen; ++i) {
    EXPECT_EQ(symbol[i], kOldPointSymbol[i]) << "byte " << i;
  }
}

TEST(BarrierCopiesRules, ParamSymbolKeepsTheStockOpcode) {
  for (std::size_t i = 0; i < kOpcodeBytes; ++i) {
    EXPECT_EQ(rules::kSmokeParamSymbol[i], targets::kParamSymbolStock[i]) << "byte " << i;
    EXPECT_EQ(rules::kPointParamSymbol[i], targets::kParamSymbolStock[i]) << "byte " << i;
  }
}

TEST(BarrierCopiesRules, ShowOnAndOffAreTheVeilFxBytes) {
  for (std::size_t i = 0; i < sizeof kOldShowOn; ++i) {
    EXPECT_EQ(rules::kShowOn[i], kOldShowOn[i]) << "byte " << i;
    EXPECT_EQ(rules::kShowOff[i], kOldShowOff[i]) << "byte " << i;
  }
}

TEST(BarrierCopiesRules, SixRowsThreeSitesPerCopy) {
  ASSERT_EQ(rules::kRowCount, kCopies * kRowsPerCopy);
  for (std::size_t i = 0; i < rules::kRowCount; ++i) {
    const bool smoke = i < kRowsPerCopy;
    EXPECT_EQ(rules::kPatchRules[i].script, smoke ? targets::kSmokeScript : targets::kPointScript) << "row " << i;
  }
  EXPECT_EQ(rules::kPatchRules[kFirstRow].site, rules::Site::kParamSmoke);
  EXPECT_EQ(rules::kPatchRules[kFirstRow].rva, targets::kParamSymbolRva);
  EXPECT_EQ(rules::kPatchRules[kSecondRow].site, rules::Site::kPriming);
  EXPECT_EQ(rules::kPatchRules[kSecondRow].rva, targets::kPrimingShowRvaA);
  EXPECT_EQ(rules::kPatchRules[kThirdRow].site, rules::Site::kPriming);
  EXPECT_EQ(rules::kPatchRules[kThirdRow].rva, targets::kPrimingShowRvaB);
  EXPECT_EQ(rules::kPatchRules[kFourthRow].site, rules::Site::kParamPoint);
  EXPECT_EQ(rules::kPatchRules[kFourthRow].rva, targets::kParamSymbolRva);
  EXPECT_EQ(rules::kPatchRules[kFifthRow].site, rules::Site::kPriming);
  EXPECT_EQ(rules::kPatchRules[kFifthRow].rva, targets::kPrimingShowRvaA);
  EXPECT_EQ(rules::kPatchRules[kSixthRow].site, rules::Site::kPriming);
  EXPECT_EQ(rules::kPatchRules[kSixthRow].rva, targets::kPrimingShowRvaB);
}

TEST(BarrierCopiesRules, TwoSendRowsCountEachCopyInItsOwnCell) {
  // #2870: the item-use relay reads the veil and point use counters, so each copy's send is counted in its own cell. One row per
  // copy; the cells are the numbers ec_rules.h names (0x2104F00 and 0x2104F80, written here, not read from the header under test).
  EXPECT_EQ(rules::kHookCount, 2U);
  EXPECT_EQ(rules::kHookRules[0].script, targets::kSmokeScript);
  EXPECT_EQ(rules::kHookRules[0].useCounterRva, 0x2104F00U);
  EXPECT_EQ(rules::kHookRules[1].script, targets::kPointScript);
  EXPECT_EQ(rules::kHookRules[1].useCounterRva, 0x2104F80U);
  EXPECT_NE(rules::kHookRules[0].script, rules::kHookRules[1].script);
  EXPECT_NE(rules::kHookRules[0].useCounterRva, rules::kHookRules[1].useCounterRva);
  EXPECT_STREQ(rules::kHookRules[0].name, "BARRIER COPY: UMBRAL VEIL use counter (SendCustomParams)");
  EXPECT_STREQ(rules::kHookRules[1].name, "BARRIER COPY: NEUTRON use counter (SendCustomParams)");
}

TEST(BarrierCopiesRules, EverySiteIsOwnedOnce) {
  // ADR 0039: one owner per (script, rva). A second row on a site would be a second owner of its bytes.
  for (std::size_t i = 0; i < rules::kRowCount; ++i) {
    for (std::size_t j = i + 1; j < rules::kRowCount; ++j) {
      const bool same = rules::kPatchRules[i].script == rules::kPatchRules[j].script &&
                        rules::kPatchRules[i].rva == rules::kPatchRules[j].rva;
      EXPECT_FALSE(same) << "rows " << i << " and " << j;
    }
  }
}
