// Tests for the inert PC binding of the shared magazine (src/runtime/combat/bindings/shared_magazine.cpp). Its rows must equal the
// rows the old registration (src/runtime/combat/shared_magazine.cpp, Register) installs, in every value they name: the script, the
// RVA, the prologue bytes and their length, for the three hook rows and the accessor slot. The names are string literals of the old
// .cpp, which no test can read: they are copied verbatim and checked by review. The decision the rules header holds is compared with
// the old header's SkipsFrisbeeDisable over every magazine type the skip meets.
//
// The old header and the old rules header are included inside a namespace of their own (old_side), as ADR 0050 section 10 includes
// a body, so the two copies are compared in one translation unit. The binding is included first, at global scope, so its standard
// headers are in place before the old headers' includes run.
#include "runtime/combat/bindings/shared_magazine.cpp"

namespace old_side {
#include "runtime/combat/shared_magazine.h"
#include "runtime/combat/shared_magazine_rules.h"
}  // namespace old_side

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace {

namespace old = old_side::nevr_combat::shared_magazine;
namespace rules = nevr_combat::shared_magazine_rules;
namespace targets = nevr_combat::shared_magazine_targets;
namespace binding = binding_shared_magazine;

constexpr std::size_t kRowCount = 3;
constexpr std::size_t kSlotCount = 1;
constexpr std::size_t kConditionRow = 0;  // the condition's hook
constexpr std::size_t kExecutorRow = 1;   // node 849d6789's executor
constexpr std::size_t kPinRow = 2;        // node 5cb3552e's condition, pinned
constexpr std::size_t kSlotRow = 0;       // the field accessor
constexpr std::size_t kExecutorPrologueLen = 0x39;   // the executor's pinned bytes (the rules header's comment)
constexpr std::size_t kConditionPrologueLen = 14;    // the condition's pinned bytes, shared with the pin row
constexpr std::uint64_t kDetPlain = 0xc8e8d0b1a894e7feULL;  // a CSymbol64 that is neither dot nor drone
constexpr std::uint64_t kOtherHighWord = 0xdeadbeefULL;     // high bits that make a type not the dot
constexpr std::uint64_t kLowWordMask = 0xffffffffULL;
constexpr unsigned kWordBits = 32;

// The bytes at `a` and `b` are the same: both present, the same length, the same content.
bool SameBytes(const std::uint8_t* a, std::size_t a_len, const std::uint8_t* b, std::size_t b_len) {
  return a != nullptr && b != nullptr && a_len == b_len && std::memcmp(a, b, a_len) == 0;
}

TEST(SharedMagazineBinding, TheRowCountsAreTheOldRegistrations) {
  EXPECT_EQ(std::size(binding::kRows), kRowCount);
  EXPECT_EQ(std::size(binding::kSlots), kSlotCount);
}

TEST(SharedMagazineBinding, TheConditionRowIsTheOldConditionHook) {
  const auto& row = binding::kRows[kConditionRow];
  EXPECT_EQ(row.script, old::kScript);
  EXPECT_EQ(row.rva, old::kConditionRva);
  EXPECT_EQ(row.expected_len, kConditionPrologueLen);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, old::kConditionPrologue, sizeof old::kConditionPrologue));
}

TEST(SharedMagazineBinding, TheExecutorRowIsTheOldFrisbeeDisableHook) {
  const auto& row = binding::kRows[kExecutorRow];
  EXPECT_EQ(row.script, old::kScript);
  EXPECT_EQ(row.rva, old::kFrisbeeDisableRva);
  EXPECT_EQ(row.expected_len, kExecutorPrologueLen);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, old::kFrisbeeDisablePrologue, sizeof old::kFrisbeeDisablePrologue));
}

TEST(SharedMagazineBinding, ThePinRowIsTheOldExplodedCondition) {
  const auto& row = binding::kRows[kPinRow];
  EXPECT_EQ(row.script, old::kScript);
  EXPECT_EQ(row.rva, old::kExplodedConditionRva);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, old::kConditionPrologue, sizeof old::kConditionPrologue));
}

TEST(SharedMagazineBinding, TheSlotIsTheOldFieldAccessor) {
  const auto& slot = binding::kSlots[kSlotRow];
  EXPECT_EQ(slot.script, old::kScript);
  EXPECT_EQ(slot.rva, old::kAccessorSlotRva);
}

TEST(SharedMagazineBinding, TheTargetsAreTheOldValues) {
  EXPECT_EQ(targets::kScript, old::kScript);
  EXPECT_EQ(targets::kConditionRva, old::kConditionRva);
  EXPECT_EQ(targets::kAccessorSlotRva, old::kAccessorSlotRva);
  EXPECT_EQ(targets::kTypeFieldIdRva, old::kTypeFieldIdRva);
  EXPECT_TRUE(SameBytes(targets::kConditionPrologue, sizeof targets::kConditionPrologue, old::kConditionPrologue,
                        sizeof old::kConditionPrologue));
}

TEST(SharedMagazineBinding, TheRulesAreTheOldValues) {
  EXPECT_EQ(rules::kFrisbeeDisableRva, old::kFrisbeeDisableRva);
  EXPECT_EQ(rules::kExplodedConditionRva, old::kExplodedConditionRva);
  EXPECT_EQ(rules::kFrisbeeDisableNode, old::kFrisbeeDisableNode);
  EXPECT_EQ(rules::kFrisbeeComponent, old::kFrisbeeComponent);
  EXPECT_EQ(rules::kNodeDone, old::kNodeDone);
  EXPECT_EQ(rules::kDot, old::kDot);
  EXPECT_EQ(rules::kDrone, old::kDrone);
  EXPECT_TRUE(SameBytes(rules::kFrisbeeDisablePrologue, sizeof rules::kFrisbeeDisablePrologue, old::kFrisbeeDisablePrologue,
                        sizeof old::kFrisbeeDisablePrologue));
}

TEST(SharedMagazineBinding, TheSkipDecidesWhatTheOldSkipDecides) {
  const std::uint64_t kNotDot = (kOtherHighWord << kWordBits) | (old::kDot & kLowWordMask);
  const std::uint64_t types[] = {old::kArc, old::kDot, old::kDrone, kDetPlain, kNotDot, 0};
  for (const std::uint64_t type : types) {
    for (const bool seen : {false, true}) {
      EXPECT_EQ(rules::SkipsFrisbeeDisable(seen, type), old::SkipsFrisbeeDisable(seen, type))
          << "seen=" << seen << " type=0x" << std::hex << type;
    }
  }
}

}  // namespace
