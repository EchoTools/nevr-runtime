// Tests for the PC binding of the shared magazine script fix (src/runtime/combat/bindings/shared_magazine.cpp). The test compiles the
// binding's translation unit into itself, runs its Register and records what it hands the script hook table (the two detour rows,
// the pin row and the slot, every value they name) and the line it logs, then calls its detours as the installed hooks would, with
// fake game functions standing in for the trampolines, the engine's accessor and the script's condition twin. The table and Log are
// fakes that record and do nothing: nothing is installed in any process.
//
// NOT shown here: the rows installed under MinHook on a fake script (Wine: src/runtime/tests/test_shared_magazine.cpp), and the
// shipped script's bytes in a run.

#include "runtime/combat/bindings/shared_magazine.cpp"

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace binding = nevr_combat::binding_shared_magazine;
namespace sm = nevr_combat::shared_magazine;

namespace {

constexpr std::size_t kLogBufferBytes = 2048;
constexpr std::size_t kRowCount = 3;
constexpr std::size_t kSlotCount = 1;
constexpr std::size_t kConditionRow = 0;  // the condition's hook
constexpr std::size_t kExecutorRow = 1;   // node 849d6789's executor
constexpr std::size_t kPinRow = 2;        // node 5cb3552e's condition, pinned
constexpr std::size_t kSlotRow = 0;       // the field accessor
constexpr std::size_t kExecutorPrologueLen = 0x39;  // the executor's pinned bytes (the rules header's comment)
constexpr std::size_t kConditionPrologueLen = 14;   // the condition's pinned bytes, shared with the pin row
constexpr std::uint64_t kDet = 0xc8e8d0b1a894e7feULL;  // a CSymbol64 that is neither dot, drone nor arc
constexpr std::uint32_t kTypeField = 0x77;
constexpr std::uint64_t kEngineResult = 0x55;          // what the fake engine accessor returns
constexpr std::uint64_t kStockExecutorResult = 0x4d2;  // what the fake stock executor returns
constexpr const char* kRegisteredLine =
    "[NEVR.COMBAT] shared magazine fix registered script=190ed14fe6c74dd3 hooks=2 slots=1 pins=1 (a thrown DOT FIELD or drone no "
    "longer asks for a frisbee component it does not have, nor, when it explodes, asks the engine to disable one; installed when "
    "the shared magazine script loads)";
constexpr const char* kSkippedDotLine =
    "[NEVR.COMBAT] frisbee disable skipped node=849d6789 type=0xc8e8d0b1a894edfe (a dot or a drone has no frisbee component, so the "
    "explode no longer asks the engine to disable one)";

// What the fakes record, each in its own variable.
std::vector<nevr_script_hooks::Hook> g_rows;
std::vector<nevr_script_hooks::Slot> g_slots;
std::size_t g_row_calls = 0;
std::size_t g_slot_calls = 0;
std::vector<std::string> g_logged;
std::vector<EchoVR::LogLevel> g_levels;

}  // namespace

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  ++g_row_calls;
  g_rows.assign(rows, rows + count);
}
void Register(const Slot* slots, std::size_t count) {
  ++g_slot_calls;
  g_slots.assign(slots, slots + count);
}
}  // namespace nevr_script_hooks

VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
  char line[kLogBufferBytes];
  std::va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof line, format, args);
  va_end(args);
  g_levels.push_back(level);
  g_logged.emplace_back(line);
}

namespace {

// The fake engine accessor: writes g_engine_writes and records its arguments.
std::uint64_t g_engine_writes = 0;
int g_engine_calls = 0;
void* g_engine_ctx = nullptr;
std::uint64_t g_engine_field = 0;
std::uint64_t EngineAccessor(void* ctx, std::uint64_t field, void* out) {
  ++g_engine_calls;
  g_engine_ctx = ctx;
  g_engine_field = field;
  std::memcpy(out, &g_engine_writes, sizeof g_engine_writes);
  return kEngineResult;
}

// The fake game condition (the condition's trampoline, and the twin the executor finds at the module base): reads the type field
// through the binding's own record, as the script does through the replaced slot, and returns the game's answer (type != arc).
int g_condition_calls = 0;
void* g_condition_arg = nullptr;
bool FakeCondition(void* thread) {
  ++g_condition_calls;
  g_condition_arg = thread;
  std::uint64_t out = 0;
  sm::ReadField(&EngineAccessor, kTypeField, binding::t_record, nullptr, kTypeField, &out);
  return out != sm::kArc;
}

// The fake stock executor (the trampoline).
int g_executor_calls = 0;
void* g_executor_arg = nullptr;
std::uint64_t FakeExecutor(void* entry) {
  ++g_executor_calls;
  g_executor_arg = entry;
  return kStockExecutorResult;
}

// The bytes at `a` and `b` are the same: both present, the same length, the same content.
bool SameBytes(const std::uint8_t* a, std::size_t a_len, const std::uint8_t* b, std::size_t b_len) {
  return a != nullptr && b != nullptr && a_len == b_len && std::memcmp(a, b, a_len) == 0;
}

class SharedMagazineBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g_rows.clear();
    g_slots.clear();
    g_row_calls = 0;
    g_slot_calls = 0;
    g_logged.clear();
    g_levels.clear();
    g_engine_writes = 0;
    g_engine_calls = 0;
    g_engine_ctx = nullptr;
    g_engine_field = 0;
    g_condition_calls = 0;
    g_condition_arg = nullptr;
    g_executor_calls = 0;
    g_executor_arg = nullptr;
    binding::ResetForTest();
  }
  void TearDown() override { binding::ResetForTest(); }

  // Registers, then stands in for the table's install: the detours' originals become the fakes.
  void Install() {
    binding::Register();
    *g_rows.at(kConditionRow).original = reinterpret_cast<void*>(&FakeCondition);
    *g_rows.at(kExecutorRow).original = reinterpret_cast<void*>(&FakeExecutor);
    *g_slots.at(kSlotRow).original = reinterpret_cast<void*>(&EngineAccessor);
  }
  // The module base at which the executor's condition twin is FakeCondition.
  static void* ModuleWhoseTwinIsTheFake() {
    return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(&FakeCondition) - sm::kExplodedConditionRva);
  }
  bool Condition(std::uint64_t type) {
    g_engine_writes = type;
    return reinterpret_cast<bool (*)(void*)>(g_rows.at(kConditionRow).detour)(&thread_);
  }
  std::uint64_t Executor(std::uint64_t type) {
    g_engine_writes = type;
    return reinterpret_cast<std::uint64_t (*)(void*)>(g_rows.at(kExecutorRow).detour)(&entry_);
  }
  int thread_ = 0;
  int entry_ = 0;
};

TEST_F(SharedMagazineBinding, RegisterHandsTheTableThreeRowsAndOneSlotOnce) {
  binding::Register();
  binding::Register();
  EXPECT_EQ(g_row_calls, 1u) << "a second Register adds nothing";
  EXPECT_EQ(g_slot_calls, 1u);
  ASSERT_EQ(g_rows.size(), kRowCount);
  ASSERT_EQ(g_slots.size(), kSlotCount);
}

TEST_F(SharedMagazineBinding, TheConditionRowWrapsTheFrisbeeCondition) {
  binding::Register();
  const auto& row = g_rows.at(kConditionRow);
  EXPECT_EQ(row.script, sm::kScript);
  EXPECT_EQ(row.rva, sm::kConditionRva);
  EXPECT_EQ(row.expected_len, kConditionPrologueLen);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, sm::kConditionPrologue, sizeof sm::kConditionPrologue));
  EXPECT_EQ(row.detour, reinterpret_cast<void*>(&binding::ConditionHook));
  EXPECT_EQ(row.original, reinterpret_cast<void**>(&binding::g_condition));
  EXPECT_STREQ(row.name, "shared magazine: no frisbee for the dot or the drone");
}

TEST_F(SharedMagazineBinding, TheExecutorRowWrapsTheFrisbeeDisable) {
  binding::Register();
  const auto& row = g_rows.at(kExecutorRow);
  EXPECT_EQ(row.script, sm::kScript);
  EXPECT_EQ(row.rva, sm::kFrisbeeDisableRva);
  EXPECT_EQ(row.expected_len, kExecutorPrologueLen);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, sm::kFrisbeeDisablePrologue, sizeof sm::kFrisbeeDisablePrologue));
  EXPECT_EQ(row.detour, reinterpret_cast<void*>(&binding::FrisbeeDisableHook));
  EXPECT_EQ(row.original, reinterpret_cast<void**>(&binding::g_frisbee_disable));
  EXPECT_STREQ(row.name, "shared magazine: no frisbee disable for the dot or the drone (node 849d6789)");
}

TEST_F(SharedMagazineBinding, ThePinRowChecksTheConditionTwinAndInstallsNothing) {
  binding::Register();
  const auto& row = g_rows.at(kPinRow);
  EXPECT_EQ(row.script, sm::kScript);
  EXPECT_EQ(row.rva, sm::kExplodedConditionRva);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, sm::kConditionPrologue, sizeof sm::kConditionPrologue));
  EXPECT_EQ(row.detour, nullptr);
  EXPECT_EQ(row.original, nullptr);
  EXPECT_STREQ(row.name, "shared magazine: node 5cb3552e's condition, called by the frisbee disable (pin)");
}

TEST_F(SharedMagazineBinding, TheSlotReplacesTheFieldAccessor) {
  binding::Register();
  const auto& slot = g_slots.at(kSlotRow);
  EXPECT_EQ(slot.script, sm::kScript);
  EXPECT_EQ(slot.rva, sm::kAccessorSlotRva);
  EXPECT_EQ(slot.replacement, reinterpret_cast<void*>(&binding::Accessor));
  EXPECT_EQ(slot.original, &binding::g_accessor);
  EXPECT_EQ(slot.module, &binding::g_module);
  EXPECT_STREQ(slot.name, "shared magazine: field accessor (records the magazine type inside the frisbee condition)");
}

TEST_F(SharedMagazineBinding, RegisterLogsOneInfoLine) {
  binding::Register();
  ASSERT_EQ(g_logged.size(), 1u);
  EXPECT_EQ(g_levels.at(0), EchoVR::LogLevel::Info);
  EXPECT_EQ(g_logged.at(0), kRegisteredLine);
}

TEST_F(SharedMagazineBinding, TheConditionDetourGivesTheDotAndTheDroneNoFrisbee) {
  Install();
  EXPECT_FALSE(Condition(sm::kArc)) << "the game said no (the arc)";
  EXPECT_EQ(g_condition_arg, &thread_) << "the trampoline gets the thread";
  EXPECT_FALSE(Condition(sm::kDot));
  EXPECT_FALSE(Condition(sm::kDrone));
  EXPECT_TRUE(Condition(kDet)) << "another ordnance keeps its frisbee";
  EXPECT_EQ(binding::t_record.depth, 0) << "the condition's scope ended";
}

TEST_F(SharedMagazineBinding, TheExecutorDetourSkipsADotOrADroneAndLogsIt) {
  Install();
  binding::g_module.store(ModuleWhoseTwinIsTheFake());
  g_logged.clear();
  g_levels.clear();
  EXPECT_EQ(Executor(sm::kDot), sm::kNodeDone);
  EXPECT_EQ(g_condition_arg, &entry_) << "the twin at the module base is asked about the node entry";
  EXPECT_EQ(g_executor_calls, 0) << "a skip never asks the engine";
  ASSERT_EQ(g_logged.size(), 1u);
  EXPECT_EQ(g_levels.at(0), EchoVR::LogLevel::Debug);
  EXPECT_EQ(g_logged.at(0), kSkippedDotLine);
  EXPECT_EQ(Executor(sm::kDrone), sm::kNodeDone);
  EXPECT_EQ(Executor(sm::kArc), kStockExecutorResult) << "the arc has a frisbee component: stock";
  EXPECT_EQ(g_executor_arg, &entry_) << "the trampoline gets the node entry";
  EXPECT_EQ(g_logged.size(), 2u) << "a stock run logs nothing";
}

TEST_F(SharedMagazineBinding, TheExecutorDetourRunsStockWithNoModuleBase) {
  Install();
  g_logged.clear();
  EXPECT_EQ(Executor(sm::kDot), kStockExecutorResult) << "the slot is not replaced: no twin to ask";
  EXPECT_EQ(g_condition_calls, 0);
  EXPECT_TRUE(g_logged.empty());
}

TEST_F(SharedMagazineBinding, TheAccessorRecordsTheTypeFieldTheLoadedScriptNames) {
  Install();
  std::vector<std::uint8_t> image(sm::kTypeFieldIdRva + sizeof(std::uint32_t));
  std::memcpy(image.data() + sm::kTypeFieldIdRva, &kTypeField, sizeof kTypeField);
  binding::g_module.store(image.data());
  static int ctx = 0;  // static: the fake engine keeps its address
  std::uint64_t out = 0;
  g_engine_writes = sm::kDrone;
  {
    const sm::ConditionScope scope(binding::t_record);
    EXPECT_EQ(binding::Accessor(&ctx, kTypeField, &out), kEngineResult) << "the engine's value is returned";
  }
  EXPECT_EQ(g_engine_ctx, &ctx);
  EXPECT_EQ(g_engine_field, kTypeField);
  std::uint64_t type = 0;
  EXPECT_TRUE(binding::RecordedType(&type)) << "the id the script holds at kTypeFieldIdRva is the field recorded";
  EXPECT_EQ(type, sm::kDrone);
}

TEST_F(SharedMagazineBinding, TheAccessorRecordsNothingWithNoModuleBase) {
  Install();
  std::uint64_t out = 0;
  g_engine_writes = sm::kDot;
  {
    const sm::ConditionScope scope(binding::t_record);
    binding::Accessor(nullptr, kTypeField, &out);
  }
  EXPECT_EQ(g_engine_calls, 1) << "the engine is still asked";
  std::uint64_t type = 0;
  EXPECT_FALSE(binding::RecordedType(&type)) << "no loaded script: no type field to compare with";
}

}  // namespace
