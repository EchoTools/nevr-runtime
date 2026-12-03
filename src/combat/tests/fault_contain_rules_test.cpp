// The combat fault containment's code list (src/runtime/combat/fault_contain_rules.h): it catches the faults an x64 read or call
// through a stale game pointer raises, and not the bounds fault no x64 instruction raises.
#include <gtest/gtest.h>

#include <cstdint>

#include "runtime/combat/fault_contain_rules.h"

namespace {

namespace rules = ::nevr_combat::contain_rules;

// winnt.h's values for the codes the containment must pass on.
constexpr std::uint32_t kArrayBoundsExceeded = 0xC000008Cu;  // EXCEPTION_ARRAY_BOUNDS_EXCEEDED (BOUND, invalid in 64-bit mode)
constexpr std::uint32_t kBreakpoint = 0x80000003u;           // EXCEPTION_BREAKPOINT
constexpr std::uint32_t kSingleStep = 0x80000004u;           // EXCEPTION_SINGLE_STEP
constexpr std::uint32_t kStackOverflow = 0xC00000FDu;        // EXCEPTION_STACK_OVERFLOW
constexpr std::uint32_t kMsvcCxxException = 0xE06D7363u;     // the MSVC C++ exception code
constexpr std::uint32_t kNoCode = 0u;

TEST(FaultContainRules, CatchesTheFaultsOfAStaleRead) {
  EXPECT_TRUE(rules::Caught(rules::kAccessViolation));
  EXPECT_TRUE(rules::Caught(rules::kInPageError));
  EXPECT_TRUE(rules::Caught(rules::kDatatypeMisalignment));
  EXPECT_TRUE(rules::Caught(rules::kIllegalInstruction));
  EXPECT_TRUE(rules::Caught(rules::kPrivInstruction));
  EXPECT_TRUE(rules::Caught(rules::kIntDivideByZero));
  EXPECT_TRUE(rules::Caught(rules::kIntOverflow));
}

TEST(FaultContainRules, PassesOnACodeNoX64InstructionRaises) {
  EXPECT_FALSE(rules::Caught(kArrayBoundsExceeded));
}

TEST(FaultContainRules, PassesOnTrapsCxxExceptionsAndStackOverflow) {
  EXPECT_FALSE(rules::Caught(kBreakpoint));
  EXPECT_FALSE(rules::Caught(kSingleStep));
  EXPECT_FALSE(rules::Caught(kStackOverflow));
  EXPECT_FALSE(rules::Caught(kMsvcCxxException));
  EXPECT_FALSE(rules::Caught(kNoCode));
}

}  // namespace
