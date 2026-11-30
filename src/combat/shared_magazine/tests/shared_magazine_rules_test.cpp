// The decisions of the shared magazine script fix (combat/shared_magazine/shared_magazine_rules.h): the frisbee condition's answer
// (Enables), the frisbee disable's skip (SkipsFrisbeeDisable), which accessor read is recorded (RecordsField, ReadField), the
// condition scope that marks a thread, the two wrapped functions (RunCondition, RunFrisbeeDisable), and the constants the binding's
// rows use. Fake game functions record what they are called with, each in its own variables.
//
// NOT shown here: the rows installed through the script hook table on a fake script under MinHook (Wine:
// src/runtime/tests/test_shared_magazine.cpp), and the shipped script's bytes in a run.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/shared_magazine/shared_magazine_rules.h"
#include "combat/shared_magazine/shared_magazine_targets.h"

namespace {

namespace sm = nevr_combat::shared_magazine;

constexpr std::uint64_t kDet = 0xc8e8d0b1a894e7feULL;  // a CSymbol64 that is neither dot, drone nor arc
constexpr std::uint64_t kOtherHighWord = 0xdeadbeefULL;
constexpr std::uint64_t kLowWordMask = 0xffffffffULL;
constexpr unsigned kWordBits = 32;
// The dot's low dword with other high bits: not the dot (his patch compared 16 bits; this compares the whole symbol).
constexpr std::uint64_t kNotDot = (kOtherHighWord << kWordBits) | (sm::kDot & kLowWordMask);
constexpr std::uint32_t kExecutorRva = 0x11F00;
constexpr std::uint32_t kConditionTwinRva = 0x22230;
constexpr std::uint64_t kNodeId = 0x849d6789ULL;
constexpr std::uint64_t kScriptHash = 0x190ed14fe6c74dd3ULL;  // scripts\190ed14fe6c74dd3.dll
constexpr std::uint32_t kConditionAt = 0x1F290;
constexpr std::uint32_t kSlotAt = 0x2BD60;
constexpr std::uint32_t kFieldIdAt = 0x2B194;
constexpr std::size_t kConditionPinnedLength = 14;
constexpr std::size_t kPinnedLength = 0x39;
constexpr std::size_t kMovR8Offset = 0x2f;  // `49 b8 <imm64>` inside the pinned bytes
constexpr std::size_t kMovR8Imm = 2;
constexpr std::uint8_t kRexWb = 0x49;
constexpr std::uint8_t kMovR8Opcode = 0xb8;
constexpr std::size_t kHeadLength = 10;  // mov r11, rsp; sub rsp, 0x58; mov rax, [rcx]
constexpr std::uint8_t kHead[kHeadLength] = {0x4c, 0x8b, 0xdc, 0x48, 0x83, 0xec, 0x58, 0x48, 0x8b, 0x01};

constexpr std::uint32_t kTypeField = 0x77;
constexpr std::uint64_t kHighBitsOfAnId = 0xffff00000000ULL;  // a register's upper half the condition does not load
constexpr std::uint64_t kEngineResult = 0x55;                 // what the fake engine accessor returns
constexpr std::uint64_t kStockExecutorResult = 0x4d2;         // what the fake stock executor returns

// The fake engine accessor: writes g_engine_writes for any field and records its arguments.
std::uint64_t g_engine_writes = 0;
int g_engine_calls = 0;
void* g_engine_ctx = nullptr;
std::uint64_t g_engine_field = 0;
void* g_engine_out = nullptr;
std::uint64_t FakeEngine(void* ctx, std::uint64_t field, void* out) {
  ++g_engine_calls;
  g_engine_ctx = ctx;
  g_engine_field = field;
  g_engine_out = out;
  if (out != nullptr) std::memcpy(out, &g_engine_writes, sizeof g_engine_writes);
  return kEngineResult;
}

// The fake game condition: reads the type through ReadField as the script does (inside whatever scope its caller opened), on the
// record g_condition_record, and returns the game's own answer (type != arc). It records the argument and the depth it ran at.
sm::TypeRecord* g_condition_record = nullptr;
bool g_condition_reads = true;  // false: the condition reads another field, so no type is recorded
int g_condition_calls = 0;
void* g_condition_arg = nullptr;
int g_condition_depth = 0;
std::uint64_t g_condition_out = 0;  // the condition's out slot ([rsp+0x28] in the script), a static so the fake engine may keep it
bool FakeCondition(void* thread) {
  ++g_condition_calls;
  g_condition_arg = thread;
  g_condition_depth = g_condition_record->depth;
  g_condition_out = 0;
  sm::ReadField(&FakeEngine, kTypeField, *g_condition_record, nullptr, g_condition_reads ? kTypeField : kTypeField + 1,
                &g_condition_out);
  return g_condition_out != sm::kArc;
}

// The fake stock executor: records its argument and returns a value no skip returns.
int g_executor_calls = 0;
void* g_executor_arg = nullptr;
std::uint64_t FakeExecutor(void* entry) {
  ++g_executor_calls;
  g_executor_arg = entry;
  return kStockExecutorResult;
}

class SharedMagazineRules : public ::testing::Test {
 protected:
  void SetUp() override {
    g_engine_writes = 0;
    g_engine_calls = 0;
    g_engine_ctx = nullptr;
    g_engine_field = 0;
    g_engine_out = nullptr;
    g_condition_record = &record_;
    g_condition_reads = true;
    g_condition_calls = 0;
    g_condition_arg = nullptr;
    g_condition_depth = 0;
    g_executor_calls = 0;
    g_executor_arg = nullptr;
  }
  bool Condition(std::uint64_t type) {
    g_engine_writes = type;
    return sm::RunCondition(&FakeCondition, &thread_, record_);
  }
  std::uint64_t Executor(std::uint64_t type, bool* skipped, sm::ConditionFn exploded = &FakeCondition) {
    g_engine_writes = type;
    return sm::RunFrisbeeDisable(exploded, &FakeExecutor, &entry_, record_, skipped);
  }
  sm::TypeRecord record_;
  int thread_ = 0;
  int entry_ = 0;
};

TEST(SharedMagazineDecision, NoFrisbeeForTheDotOrTheDrone) {
  EXPECT_FALSE(sm::Enables(false, true, kDet)) << "the game said no (the arc): no";
  EXPECT_FALSE(sm::Enables(false, false, kDet)) << "the game said no and no type was recorded: no";
  EXPECT_TRUE(sm::Enables(true, false, 0)) << "no type recorded: the game's answer";
  EXPECT_TRUE(sm::Enables(true, false, sm::kDot)) << "a type not recorded by this condition is not used";
  EXPECT_FALSE(sm::Enables(true, true, sm::kDot));
  EXPECT_FALSE(sm::Enables(true, true, sm::kDrone));
  EXPECT_TRUE(sm::Enables(true, true, kDet));
  EXPECT_TRUE(sm::Enables(true, true, kNotDot)) << "the whole symbol is compared";
}

TEST(SharedMagazineFrisbeeDisable, ADotOrADroneWhoseTypeWasReadSkipsTheNode) {
  EXPECT_TRUE(sm::SkipsFrisbeeDisable(true, sm::kDot));
  EXPECT_TRUE(sm::SkipsFrisbeeDisable(true, sm::kDrone));
}

TEST(SharedMagazineFrisbeeDisable, EveryOtherTypeRunsTheStockExecutor) {
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, sm::kArc));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, kDet));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, kNotDot)) << "the type is compared as the qword it is";
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(true, 0));
}

TEST(SharedMagazineFrisbeeDisable, ATypeThatWasNotReadRunsTheStockExecutor) {
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(false, sm::kDot));
  EXPECT_FALSE(sm::SkipsFrisbeeDisable(false, sm::kDrone));
}

TEST(SharedMagazineFrisbeeDisable, TheSkipReturnsWhatAStockSuccessReturns) {
  EXPECT_EQ(sm::kNodeDone, 0u) << "resolve_next_node(849d6789, 0) is the chain's end (0x1849d6789)";
  EXPECT_EQ(sm::kFrisbeeDisableNode, kNodeId);
}

TEST(SharedMagazineFrisbeeDisable, TheRowsAreWhereTheDisassemblyPutThem) {
  EXPECT_EQ(sm::kFrisbeeDisableRva, kExecutorRva);
  EXPECT_EQ(sm::kExplodedConditionRva, kConditionTwinRva);
  EXPECT_NE(sm::kExplodedConditionRva, sm::kConditionRva) << "one owner for each (script, RVA)";
  EXPECT_EQ(sm::kScript, kScriptHash);
  EXPECT_EQ(sm::kConditionRva, kConditionAt);
  EXPECT_EQ(sm::kAccessorSlotRva, kSlotAt);
  EXPECT_EQ(sm::kTypeFieldIdRva, kFieldIdAt);
  EXPECT_EQ(sizeof sm::kConditionPrologue, kConditionPinnedLength);
}

TEST(SharedMagazineFrisbeeDisable, ThePinnedBytesNameTheComponentTheSkipIsFor) {
  ASSERT_EQ(sizeof sm::kFrisbeeDisablePrologue, kPinnedLength);
  EXPECT_EQ(0, std::memcmp(sm::kFrisbeeDisablePrologue, kHead, kHeadLength));
  EXPECT_EQ(sm::kFrisbeeDisablePrologue[kMovR8Offset], kRexWb);
  EXPECT_EQ(sm::kFrisbeeDisablePrologue[kMovR8Offset + 1], kMovR8Opcode);  // mov r8, imm64
  std::uint64_t imm = 0;
  std::memcpy(&imm, sm::kFrisbeeDisablePrologue + kMovR8Offset + kMovR8Imm, sizeof imm);
  EXPECT_EQ(imm, sm::kFrisbeeComponent);
}

TEST(SharedMagazineField, OnlyTheTypeFieldInsideAConditionWithAnOutIsRecorded) {
  int out = 0;
  EXPECT_TRUE(sm::RecordsField(true, kTypeField, kTypeField, &out));
  EXPECT_FALSE(sm::RecordsField(false, kTypeField, kTypeField, &out)) << "outside a condition";
  EXPECT_FALSE(sm::RecordsField(true, kTypeField, kTypeField + 1, &out)) << "another field";
  EXPECT_FALSE(sm::RecordsField(true, kTypeField, kTypeField, nullptr)) << "nowhere to read the value from";
  EXPECT_TRUE(sm::RecordsField(true, kTypeField, kHighBitsOfAnId | kTypeField, &out))
      << "the id is a dword: the register's upper half does not matter";
}

TEST_F(SharedMagazineRules, ReadFieldCallsTheEngineAndRecordsOnlyInsideAScope) {
  static int ctx = 0;
  static std::uint64_t out = 0;
  g_engine_writes = sm::kDot;
  EXPECT_EQ(sm::ReadField(&FakeEngine, kTypeField, record_, &ctx, kTypeField, &out), kEngineResult);
  EXPECT_EQ(g_engine_calls, 1);
  EXPECT_EQ(g_engine_ctx, &ctx);
  EXPECT_EQ(g_engine_field, kTypeField);
  EXPECT_EQ(g_engine_out, &out);
  EXPECT_FALSE(record_.seen) << "depth 0: outside a condition";
  {
    const sm::ConditionScope scope(record_);
    EXPECT_EQ(record_.depth, 1);
    sm::ReadField(&FakeEngine, kTypeField, record_, &ctx, kTypeField + 1, &out);
    EXPECT_FALSE(record_.seen) << "another field";
    g_engine_writes = kNotDot;
    sm::ReadField(&FakeEngine, kTypeField, record_, &ctx, kTypeField, &out);
    EXPECT_TRUE(record_.seen);
    EXPECT_EQ(record_.type, kNotDot) << "the whole qword the engine wrote";
  }
  EXPECT_EQ(record_.depth, 0) << "the scope's end leaves the condition";
  EXPECT_TRUE(record_.seen) << "the record stands after the condition, for its caller to read";
}

TEST_F(SharedMagazineRules, AScopeForgetsWhatAnEarlierConditionRecorded) {
  record_.seen = true;
  record_.type = sm::kDot;
  {
    const sm::ConditionScope outer(record_);
    EXPECT_FALSE(record_.seen);
    {
      const sm::ConditionScope inner(record_);
      EXPECT_EQ(record_.depth, 2) << "scopes nest";
    }
    EXPECT_EQ(record_.depth, 1);
  }
  EXPECT_EQ(record_.depth, 0);
}

TEST_F(SharedMagazineRules, TheWrappedConditionTakesTheGamesAnswerUnlessItRecordedADotOrADrone) {
  EXPECT_FALSE(Condition(sm::kArc)) << "the game said no (the arc)";
  EXPECT_EQ(g_condition_arg, &thread_) << "the game's condition gets the thread it was called with";
  EXPECT_EQ(g_condition_depth, 1) << "the game's condition runs inside a scope";
  EXPECT_EQ(record_.depth, 0);
  EXPECT_FALSE(Condition(sm::kDot));
  EXPECT_FALSE(Condition(sm::kDrone));
  EXPECT_TRUE(Condition(kDet)) << "another ordnance keeps its frisbee";
  EXPECT_TRUE(Condition(kNotDot)) << "the type is read and compared as the qword it is";
  EXPECT_EQ(g_condition_calls, 5);
}

TEST_F(SharedMagazineRules, AConditionThatReadsNoTypeKeepsTheGamesAnswer) {
  EXPECT_FALSE(Condition(sm::kDot)) << "a DOT, recorded";
  g_condition_reads = false;
  EXPECT_TRUE(Condition(sm::kDot)) << "no type read by this condition: the DOT recorded before must not decide this one";
}

TEST_F(SharedMagazineRules, TheDotAndTheDroneSkipTheFrisbeeDisable) {
  bool skipped = true;
  EXPECT_EQ(Executor(sm::kArc, &skipped), kStockExecutorResult) << "the arc has a frisbee component: stock";
  EXPECT_FALSE(skipped);
  EXPECT_EQ(g_executor_arg, &entry_) << "the stock executor gets the node entry";
  EXPECT_EQ(g_condition_arg, &entry_) << "the condition twin is asked about the same node entry";
  EXPECT_EQ(g_condition_depth, 1) << "the twin runs inside a scope";
  EXPECT_EQ(record_.depth, 0);
  EXPECT_EQ(Executor(sm::kDot, &skipped), sm::kNodeDone);
  EXPECT_TRUE(skipped);
  EXPECT_EQ(Executor(sm::kDrone, &skipped), sm::kNodeDone);
  EXPECT_TRUE(skipped);
  EXPECT_EQ(g_executor_calls, 1) << "a skip never asks the engine";
  EXPECT_EQ(Executor(kDet, &skipped), kStockExecutorResult) << "another ordnance: stock";
  EXPECT_FALSE(skipped);
  EXPECT_EQ(Executor(kNotDot, &skipped), kStockExecutorResult) << "the type is compared as the qword it is";
}

TEST_F(SharedMagazineRules, AnExecutorWithNoConditionToAskOrNoTypeReadRunsStock) {
  bool skipped = true;
  EXPECT_EQ(Executor(sm::kDot, &skipped, nullptr), kStockExecutorResult) << "no module base: nothing to ask";
  EXPECT_FALSE(skipped);
  EXPECT_EQ(g_condition_calls, 0);
  record_.seen = true;
  record_.type = sm::kDot;  // a DOT an earlier condition recorded
  g_condition_reads = false;
  EXPECT_EQ(Executor(sm::kDot, &skipped), kStockExecutorResult) << "the twin read no type: the earlier DOT does not decide";
  EXPECT_FALSE(skipped);
}

}  // namespace
